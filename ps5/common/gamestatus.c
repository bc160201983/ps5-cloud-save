#ifndef __FreeBSD__
#define _POSIX_C_SOURCE 200809L
#endif
#include "managed.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef PSCLOUD_HOST_TEST
#include <ps5/kernel.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
int sceKernelGetAppInfo(pid_t pid,void *info);
int sceSystemServiceGetAppIdOfRunningBigApp(void);
int sceSystemServiceGetAppTitleId(int app_id,char *title_id);
#endif

/* A game can unmount between autosaves. Never infer closure from mounts alone. */
/* A process may still have an app ID after it exits, until its parent
 * collects it. Suspended processes still count as running. */
static int process_exited(int status) {
#ifdef SZOMB
    return status==SZOMB;
#else
    /* sys/user.h on some SDKs omits the FreeBSD sys/proc.h symbols. */
    return status==5;
#endif
}
static int game_match(const char *id,const char *target,char current[16]) {
    if(strncmp(id,"PPSA",4)||strspn(id+4,"0123456789")!=5||id[9])return 0;
    if(target&&strcmp(id,target))return 0;
    if(current)memcpy(current,id,10);
    return 1;
}
int pscloud_game_status(const char *target,char current[16]) {
    if(current)current[0]=0;
#ifdef PSCLOUD_HOST_TEST
    const char *path=getenv("PSCLOUD_TEST_RUNNING_TITLES");
    if(!path)return 0;
    FILE *f=fopen(path,"r");if(!f)return -1;
    char list[512]={0};size_t n=fread(list,1,sizeof list-1,f);
    int failed=ferror(f)||n==sizeof list-1;fclose(f);
    if(failed||strstr(list,"unavailable"))return -1;
    char *save=NULL;
    for(char *id=strtok_r(list," \t\r\n,",&save);id;id=strtok_r(NULL," \t\r\n,",&save)) {
        int status=!strncmp(id,"exited:",7)?5:1;
        if(process_exited(status)) {
            if(!game_match(id+7,NULL,NULL))return -1;
            continue;
        }
        if(game_match(id,target,current))return 1;
        if(!game_match(id,NULL,NULL))return -1;
    }
    return 0;
#else
    int app=sceSystemServiceGetAppIdOfRunningBigApp();
    if(app>0) {
        char id[16]={0};
        if(sceSystemServiceGetAppTitleId(app,id))return -1;
        id[15]=0;
        if(game_match(id,target,current))return 1;
        if(!target)return -1; /* An active app with no usable game ID. */
    }
    int mib[4]={CTL_KERN,KERN_PROC,KERN_PROC_PROC,0};size_t size=0;
    if(sysctl(mib,4,NULL,&size,NULL,0)||!size)return -1;
    size+=size/4;char *buffer=malloc(size);if(!buffer)return -1;
    if(sysctl(mib,4,buffer,&size,NULL,0)) {free(buffer);return -1;}
    int found=0,known=0,uncertain=0;size_t offset=0;
    while(offset<size) {
        if(size-offset<sizeof(int)) {uncertain=1;break;}
        struct kinfo_proc *ki=(struct kinfo_proc *)(buffer+offset);
        if(ki->ki_structsize<=0||(size_t)ki->ki_structsize>size-offset||
           (size_t)ki->ki_structsize<offsetof(struct kinfo_proc,ki_comm)+sizeof ki->ki_comm) {uncertain=1;break;}
        offset+=(size_t)ki->ki_structsize;
        if(process_exited(ki->ki_stat))continue;
        char info[256]={0};
        if(sceKernelGetAppInfo(ki->ki_pid,info)) {
            if(!strncmp(ki->ki_comm,"eboot.bin",sizeof ki->ki_comm))uncertain=1;
            continue;
        }
        known=1;
        if(!strncmp(ki->ki_comm,"eboot.bin",sizeof ki->ki_comm)&&(!info[0x10]||(!strncmp(info+0x10,"PPSA",4)&&!game_match(info+0x10,NULL,NULL))))uncertain=1;
        /* The app title is at offset 0x10 in the existing PSCloud process check. */
        if(game_match(info+0x10,target,current)) {found=1;break;}
    }
    free(buffer);return found?1:known&&!uncertain?0:-1;
#endif
}
