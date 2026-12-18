#include "lab/platform.h"
#include "lab/spice.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
static void node(FILE *f,const LabProject *p,LabId net) {
    if(lab_enet(p,net)->ground)fputs("0",f);
    else fprintf(f,"n%llu",(unsigned long long)net);
}
LabResult lab_spice_export(const LabProject *p,const char *path) {
    if(!p||!path)return lab_result(LAB_INVALID,0,"missing SPICE export arguments");
    if(lab_controller_count(p)||lab_logic_count(p)||lab_sensor_count(p))return lab_result(LAB_INVALID,0,"controller/digital/coupled models have no SPICE subset equivalent");
    double vt=0;
    for(size_t i=0;i<lab_device_count(p);i++) {
        const LabElectricalDevice *d=lab_device_at(p,i);
        if(d->type>LAB_E_DIODE||d->type==LAB_E_SWITCH||d->control)return lab_result(LAB_INVALID,d->id,"unsupported SPICE model: export refused without approximation");
        if((d->type==LAB_E_VOLTAGE||d->type==LAB_E_CURRENT)&&
           ((d->waveform==LAB_WAVE_PULSE&&(d->wave[5]<=0||d->wave[3]<d->wave[5]))||
            (d->waveform==LAB_WAVE_SINE&&d->wave[4]>0&&d->wave[3]!=0)))
            return lab_result(LAB_INVALID,d->id,"waveform has no exact supported SPICE export");
        if(d->type==LAB_E_DIODE) {
            if(d->parameter[3]!=0||(vt&&vt!=d->parameter[2]))return lab_result(LAB_INVALID,d->id,"SPICE diode export requires zero gmin and common Vt");
            vt=d->parameter[2];
        }
        for(unsigned k=0;k<2;k++) {
            const LabElectricalTerminal *t=lab_device_terminal(p,d->id,k);
            if(!t||!t->net)return lab_result(LAB_CONFLICT,d->id,"connect all terminals before export");
        }
    }
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
    if(fd<0)return lab_result(LAB_IO,0,"cannot create exclusive SPICE file");
    FILE *f=fdopen(fd,"w");
    if(!f) {
        close(fd);
        unlink(path);
        return lab_result(LAB_IO,0,"SPICE stream allocation failed");
    }
    fputs(LAB_PRODUCT_NAME " supported electrical models / SI\n",f);
    if(vt)fprintf(f,".temp %.17g\n",vt/(1.380649e-23/1.602176634e-19)-273.15);
    const char prefix[]="RCLVISD";
    for(size_t i=0;i<lab_device_count(p);i++) {
        const LabElectricalDevice *d=lab_device_at(p,i);
        fprintf(f,"%c%llu ",prefix[d->type],(unsigned long long)d->id);
        node(f,p,lab_device_terminal(p,d->id,0)->net);
        fputc(' ',f);
        node(f,p,lab_device_terminal(p,d->id,1)->net);
        fputc(' ',f);
        if(d->type==LAB_E_DIODE) {
            fprintf(f,"DM%llu\n.model DM%llu D(IS=%.17g N=%.17g TNOM=%.17g)\n",(unsigned long long)d->id,(unsigned long long)d->id,d->parameter[0],d->parameter[1],vt/(1.380649e-23/1.602176634e-19)-273.15);
            continue;
        }
        if(d->type<LAB_E_VOLTAGE) {
            fprintf(f,"%.17g",d->parameter[0]);
            if(d->type==LAB_E_CAPACITOR||d->type==LAB_E_INDUCTOR)fprintf(f," IC=%.17g",d->parameter[1]);
        }
        else if(d->waveform==LAB_WAVE_DC)fprintf(f,"DC %.17g",d->parameter[0]);
        else if(d->waveform==LAB_WAVE_SINE)fprintf(f,"SIN(%.17g %.17g %.17g %.17g 0 %.17g)",d->wave[0],d->wave[1],d->wave[2],d->wave[4],d->wave[3]*180/LAB_PI);
        else if(d->waveform==LAB_WAVE_PULSE)fprintf(f,"PULSE(%.17g %.17g %.17g %.17g %.17g %.17g %.17g)",d->wave[0],d->wave[1],d->wave[2],d->wave[5],d->wave[5],d->wave[3]-d->wave[5],d->wave[4]);
        else  {
            fclose(f);
            unlink(path);
            return lab_result(LAB_INVALID,d->id,"step source requires explicit SPICE pulse approximation; export refused");
        }
        fputc('\n',f);
    }
    fputs(".end\n",f);
    bool ok=!ferror(f);
    if(fclose(f))ok=false;
    if(!ok) {
        unlink(path);
        return lab_result(LAB_IO,0,"SPICE export write failed");
    }
    return lab_result(LAB_OK,0,"SPICE subset exported");
}
typedef struct {
    char name[64];
    LabId id;
}
NetName;
static bool numeric(const char *s,double *v) {
    char *end;
    errno=0;
    double n=strtod(s,&end),scale=1;
    if(end==s||errno||!isfinite(n))return false;
    if(*end) {
        if(!strcasecmp(end,"meg"))scale=1e6;
        else if(!strcasecmp(end,"k"))scale=1e3;
        else if(!strcasecmp(end,"m"))scale=1e-3;
        else if(!strcasecmp(end,"u"))scale=1e-6;
        else if(!strcasecmp(end,"n"))scale=1e-9;
        else if(!strcasecmp(end,"p"))scale=1e-12;
        else if(!strcasecmp(end,"f"))scale=1e-15;
        else return false;
    }
    *v=n*scale;
    return isfinite(*v);
}
LabResult lab_spice_import(LabEditor *e,const char *path) {
    if(!e||!path)return lab_result(LAB_INVALID,0,"missing SPICE import arguments");
    if(lab_in_transaction(e)||lab_enet_count(lab_project(e))||lab_device_count(lab_project(e)))return lab_result(LAB_CONFLICT,0,"import requires empty electrical graph and no transaction");
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    struct stat st;
    if(fd<0)return lab_result(LAB_IO,0,"cannot open SPICE source");
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size>131072) {
        close(fd);
        return lab_result(LAB_INVALID,0,"SPICE source must be a regular file <=128 KiB");
    }
    FILE *f=fdopen(fd,"r");
    if(!f) {
        close(fd);
        return lab_result(LAB_OOM,0,"SPICE stream failed");
    }
    NetName *nets=calloc(1024,sizeof *nets);
    if(!nets) {
        fclose(f);
        return lab_result(LAB_OOM,0,"SPICE names allocation failed");
    }
    LabResult r=lab_begin(e);
    size_t count=0,records=0;
    unsigned line=0;
    char input[512];
    bool ended=false;
    while(!r.code&&fgets(input,sizeof input,f)) {
        line++;
        if(!strchr(input,'\n')&&!feof(f)) {
            r=lab_result(LAB_MALFORMED,line,"SPICE line too long");
            break;
        }
        if(line==1)continue;
        /* SPICE first line is always a title. */ char *s=input;
        while(isspace((unsigned char)*s))s++;
        if(!*s||*s=='*')continue;
        char *token[8],*save=NULL;
        size_t n=0;
        for(char *t=strtok_r(s," \t\r\n",&save);t&&n<8;t=strtok_r(NULL," \t\r\n",&save))token[n++]=t;
        if(!n)continue;
        if(!strcasecmp(token[0],".end")&&n==1) {
            ended=true;
            break;
        }
        unsigned type;
        switch(toupper((unsigned char)token[0][0])) {
            case 'R':type=LAB_E_RESISTOR;
            break;
            case 'C':type=LAB_E_CAPACITOR;
            break;
            case 'L':type=LAB_E_INDUCTOR;
            break;
            case 'V':type=LAB_E_VOLTAGE;
            break;
            case 'I':type=LAB_E_CURRENT;
            break;
            default:r=lab_result(LAB_INVALID,line,"SPICE import supports R/C/L and DC V/I only");
            continue;
        }
        if(n<4||n>5||strlen(token[0])>=96||strlen(token[1])>=64||strlen(token[2])>=64||++records>512) {
            r=lab_result(LAB_MALFORMED,line,"invalid SPICE record or size limit");
            break;
        }
        for(size_t i=0;i<lab_device_count(lab_project(e));i++)if(!strcasecmp(lab_device_at(lab_project(e),i)->name,token[0])){r=lab_result(LAB_MALFORMED,line,"duplicate SPICE device name");break;}
        if(r.code)break;
        LabElectricalDevice d=lab_device_default(type);
        strcpy(d.name,token[0]);
        unsigned value=3;
        if(type>=LAB_E_VOLTAGE&&n==5&&!strcasecmp(token[3],"DC"))value=4;
        if(!numeric(token[value],&d.parameter[0])||(type>=LAB_E_VOLTAGE&&n==5&&value!=4)) {
            r=lab_result(LAB_MALFORMED,line,"unsupported or invalid SPICE value");
            break;
        }
        if(type<LAB_E_VOLTAGE&&n==5) {
            if(type==LAB_E_RESISTOR||strncasecmp(token[4],"IC=",3)||!numeric(token[4]+3,&d.parameter[1])) {
                r=lab_result(LAB_MALFORMED,line,"invalid initial condition");
                break;
            }
        }
        LabId net[2]= {
            0
        };
        for(unsigned k=0;k<2&&!r.code;k++) {
            size_t j=0;
            for(;j<count;j++)if(!strcasecmp(nets[j].name,token[k+1]))break;
            if(j==count) {
                if(count==1024) {
                    r=lab_result(LAB_CONFLICT,line,"SPICE net limit");
                    break;
                }
                LabCommand c= {
                    .kind=LAB_SET_ENET
                };
                strcpy(c.enet.name,token[k+1]);
                c.enet.ground=!strcmp(token[k+1],"0");
                r=lab_apply(e,&c);
                if(r.code)break;
                strcpy(nets[count].name,token[k+1]);
                nets[count++].id=r.id;
            }
            net[k]=nets[j].id;
        }
        if(r.code)break;
        r=lab_apply(e,&(LabCommand) {
            .kind=LAB_SET_DEVICE,.device=d
        });
        LabId id=r.id;
        for(unsigned k=0;k<2&&!r.code;k++) {
            LabElectricalTerminal t=*lab_device_terminal(lab_project(e),id,k);
            t.net=net[k];
            r=lab_apply(e,&(LabCommand) {
                .kind=LAB_SET_TERMINAL,.id=t.id,.terminal=t
            });
        }
    }
    if(!r.code&&(!ended||ferror(f)))r=lab_result(LAB_MALFORMED,line,"SPICE .end required / read failed");
    fclose(f);
    free(nets);
    if(!r.code)r=lab_commit(e);
    else if(lab_in_transaction(e))(void)lab_rollback(e);
    return r;
}
