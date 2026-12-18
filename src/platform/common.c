#include "lab/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
LabDisplayMetrics lab_display_metrics(int w,int h,float dpi){
    if(!isfinite(dpi)||dpi<=0)dpi=1;
    if(w<1)w=1;
    if(h<1)h=1;
    int lw=(int)lroundf(w/dpi),lh=(int)lroundf(h/dpi);
    if(lw<1)lw=1;
    if(lh<1)lh=1;
    return (LabDisplayMetrics){lw,lh,w,h,(float)w/lw,(float)h/lh};
}
void lab_display_point(const LabDisplayMetrics *m,float *x,float *y){*x/=m->scale_x;*y/=m->scale_y;}
LabAction lab_shortcut(bool mac,int key,bool ctrl,bool command,bool shift){
    if(!(mac?command:ctrl))return LAB_ACTION_NONE;
    switch(key){case 'Z':return shift?LAB_ACTION_REDO:LAB_ACTION_UNDO;case 'Y':return mac?LAB_ACTION_NONE:LAB_ACTION_REDO;case 'S':return LAB_ACTION_SAVE;case 'A':return LAB_ACTION_SELECT_ALL;case 'C':return LAB_ACTION_COPY;case 'V':return LAB_ACTION_PASTE;default:return LAB_ACTION_NONE;}
}
bool lab_path_join(char *out,size_t cap,const char *base,const char *leaf){
    if(!out||!cap||!base||!leaf||leaf[0]=='/')return false;
    size_t n=strlen(base);while(n>1&&base[n-1]=='/')n--;
    int written=snprintf(out,cap,"%.*s%s%s",(int)n,base,n&&base[n-1]!='/'?"/":"",leaf);
    return written>=0&&(size_t)written<cap;
}
bool lab_secret_read(LabSecretBackend backend,const char *ref,char *out,size_t cap){
    if(!out||!cap)return false;
    out[0]=0;if(backend!=LAB_SECRET_ENVIRONMENT||!ref||!*ref)return false;
    const char *value=getenv(ref);if(!value||strlen(value)>=cap)return false;
    strcpy(out,value);return true;
}

bool lab_default_state_path(char *out,size_t cap,bool mac,const char *home,const char *xdg){
    char base[LAB_PATH_CAP];
    if(!mac&&xdg&&xdg[0]=='/'){if(strlen(xdg)>=sizeof base)return false;strcpy(base,xdg);}
    else if(!home||!lab_path_join(base,sizeof base,home,mac?"Library/Application Support":".local/state"))return false;
    return lab_path_join(out,cap,base,LAB_PRODUCT_ID);
}
