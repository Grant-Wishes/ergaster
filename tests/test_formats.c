#include "lab/experiment.h"
#include "lab/structural.h"
#include "lab/cfd.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Obsolete archives require only safe rejection, never migration fixtures. */
int main(void){
    char directory[]="build/unsupported-result-XXXXXX",path[256];
    assert(mkdtemp(directory));
    snprintf(path,sizeof path,"%s/metadata.txt",directory);
    FILE *f=fopen(path,"w");assert(f);fputs("LAB_FEM_RESULT 1\n",f);assert(!fclose(f));
    LabStructuralResult *fem=NULL;
    assert(lab_structural_load_result(directory,&fem).code==LAB_RESULT_FORMAT_UNSUPPORTED&&!fem);
    f=fopen(path,"w");assert(f);fputs("LAB_CFD_RESULT 1\n",f);assert(!fclose(f));
    LabCfd *cfd=NULL;assert(lab_cfd_load(directory,&cfd).code==LAB_RESULT_FORMAT_UNSUPPORTED&&!cfd);
    assert(!unlink(path));snprintf(path,sizeof path,"%s/metadata",directory);
    for(unsigned v=1;v<=5;v++){
        f=fopen(path,"w");assert(f);fprintf(f,"LAB_EXPERIMENT %u\n",v);assert(!fclose(f));
        LabExperiment *experiment=NULL;
        assert(lab_experiment_load(directory,&experiment).code==LAB_RESULT_FORMAT_UNSUPPORTED&&!experiment);
    }
    assert(!unlink(path));assert(!rmdir(directory));
    puts("PASS obsolete FEM/CFD/experiment formats rejected without constructing results");
}
