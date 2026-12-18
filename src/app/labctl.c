#include "lab/core.h"
#include "lab/platform.h"
#include "lab/agent_server.h"
#include <stdio.h>
#include <string.h>

int main(int argc,char **argv) {
    if(!lab_paths_init(argv[0])){fputs("Cannot resolve application paths\n",stderr);return 1;}
    if(argc>1&&!strcmp(argv[1],"system-info")){printf("{\"os\":\"%s\",\"architecture\":\"%s\",\"renderer_backend\":\"%s\",\"framebuffer_scale\":null,\"application_version\":\"%s\",\"engineering_api_version\":2,\"document_write_version\":%d,\"document_read_versions\":[%d]}\n",lab_platform_os(),lab_platform_arch(),lab_platform_renderer(),LAB_PRODUCT_VERSION,LAB_DOCUMENT_VERSION,LAB_DOCUMENT_VERSION);return 0;}
    if(argc==2&&(!strcmp(argv[1],"--help")||!strcmp(argv[1],"-h"))){
        puts("labctl [--load directory.lab] [--script commands.txt] (default: read commands from stdin)\n"
             "labctl system-info\nlabctl serve [--load directory.lab] (--stdio | --socket PATH) [--read-only]\n"
             "labctl api-info|tools|describe-tool|session|call|request SOCKET ...");
        return 0;
    }
    if(argc>1 && argv[1][0]!='-')return lab_agent_cli(argc,argv);
    LabEditor *editor=lab_editor_create(); if(!editor) return 1;
    FILE *input=stdin; int result=0,owner=-1;
    for(int i=1;i<argc;i++) {
        if(!strcmp(argv[i],"--load") && i+1<argc) {
            if(owner>=0)lab_project_writer_unlock(owner);
            owner=lab_project_writer_lock(argv[++i]);if(owner<0){fputs("PROJECT_BUSY: use the live API host\n",stderr);result=1;goto done;}
            LabResult r=lab_load(editor,argv[i]);
            if(r.code) { fprintf(stderr,"%s: %s\n",lab_code_name(r.code),r.message); result=1; goto done; }
        } else if(!strcmp(argv[i],"--script") && i+1<argc && input==stdin) {
            input=fopen(argv[++i],"r"); if(!input) { perror("script"); result=1; goto done; }
        } else { fprintf(stderr,"usage: labctl [--load directory.lab] [--script commands.txt]\n"); result=1; goto done; }
    }
    char line[2048],output[65536];
    while(fgets(line,sizeof line,input)) {
        if(!strchr(line,'\n') && !feof(input)) { fputs("INVALID_ARGUMENT: input line too long\n",stderr); result=1; break; }
        if(line[0]=='#' || line[0]=='\n') continue;
        LabResult r=lab_console(editor,line,output,sizeof output); puts(output);
        if(r.code) { result=1; break; }
    }
    if(input && ferror(input)) result=1;
    if(lab_in_transaction(editor)) { fputs("CONFLICT: uncommitted transaction rolled back\n",stderr); (void)lab_rollback(editor); result=1; }
done:
    if(input && input!=stdin) fclose(input);
    lab_editor_destroy(editor);if(owner>=0)lab_project_writer_unlock(owner); return result;
}
