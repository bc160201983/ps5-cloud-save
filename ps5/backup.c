/* Console-owned staged mount -> archive -> checked unmount -> queue publication.
 * No write-back to /user/home and no Windows Save Mounter dependency. */
#ifndef __FreeBSD__
#define _POSIX_C_SOURCE 200809L
#endif
#include "common/mount.h"
#include "common/restore.h"
#include "common/zip.h"
#include "common/log.h"
#include "common/snapshot.h"
#include "common/managed.h"
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#ifndef PSCLOUD_HOST_TEST
#include <ps5/kernel.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
int sceKernelGetAppInfo(pid_t pid,void *info);
int sceSystemServiceGetAppIdOfRunningBigApp(void);
int sceSystemServiceGetAppTitleId(int app_id,char *title_id);
#endif
struct selection {char user[17],title[10],slot[64];};
static char published_archive[144];
const char *pscloud_backup_archive(void) {return published_archive;}
static int select_save(const char *path,struct selection *s) {
    int fd=open(path,O_RDONLY | O_NOFOLLOW | O_NONBLOCK);struct stat st;
    if(fd<0)return -1;
    if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size>2048) {close(fd);return -1;}
    FILE *f=fdopen(fd,"r");if(!f) {close(fd);return -1;}
    char confirmed[8]={0},line[256];unsigned seen=0;int failed=0;
    const char *keys[]={"USER_ID","TITLE","SAVE_NAME","CONFIRM_GAME_CLOSED"};
    char *values[]={s->user,s->title,s->slot,confirmed};
    size_t sizes[]={sizeof s->user,sizeof s->title,sizeof s->slot,sizeof confirmed};
    while(fgets(line,sizeof line,f)) {
        size_t n=strlen(line);
        if(n==sizeof line-1 && line[n-1]!='\n') {failed=1;break;}
        while(n && (line[n-1]=='\n' || line[n-1]=='\r'))line[--n]=0;
        if(!n || line[0]=='#')continue;
        char *eq=strchr(line,'=');if(!eq) {failed=1;break;}*eq++=0;
        unsigned i;for(i=0;i<4;i++)if(!strcmp(line,keys[i]))break;
        if(i==4 || (seen&(1U<<i)) || !*eq || strlen(eq)>=sizes[i]) {failed=1;break;}
        strcpy(values[i],eq);seen|=1U<<i;
    }
    if(ferror(f))failed=1;
    fclose(f);
    if(failed || seen!=15 || strcmp(confirmed,"yes") || strcmp(s->title,"PPSA02433") ||
       (strcmp(s->slot,"PlayerSaveSlot0Save") && strcmp(s->slot,"PlayerSaveProfileSaveData")))return -1;
    for(const char *p=s->user;*p;p++)if(!strchr("0123456789abcdef",*p))return -1;
    return 0;
}
int pscloud_random_id(char id[33]) {
    unsigned char b[16];int fd=open("/dev/urandom",O_RDONLY);if(fd<0)return -1;
    size_t have=0;
    while(have<sizeof b) {
        ssize_t n=read(fd,b+have,sizeof b-have);
        if(n<0 && errno==EINTR)continue;
        if(n<=0) {close(fd);return -1;}have+=(size_t)n;
    }
    close(fd);for(unsigned i=0;i<16;i++)snprintf(id+i*2,3,"%02x",b[i]);return 0;
}
int pscloud_copy_image(int source,int destination) {
    struct stat before,after;
    if(fstat(source,&before) || !S_ISREG(before.st_mode) || before.st_size<0x860 ||
       before.st_size>2LL*1024*1024*1024)return -1;
    unsigned char type;
    if(pread(source,&type,1,0)!=1 || type!=2)return -1;
    unsigned char data[65536];off_t copied=0;
    while(copied<before.st_size) {
        ssize_t n=read(source,data,sizeof data);
        if(n<0 && errno==EINTR)continue;
        if(n<=0)return -1;
        size_t have=0;
        while(have<(size_t)n) {
            ssize_t w=write(destination,data+have,(size_t)n-have);
            if(w<0 && errno==EINTR)continue;
            if(w<=0)return -1;
            have+=(size_t)w;
        }
        copied+=n;
    }
    if(fstat(source,&after) || after.st_size!=before.st_size ||
       after.st_mtim.tv_sec!=before.st_mtim.tv_sec || after.st_mtim.tv_nsec!=before.st_mtim.tv_nsec ||
       after.st_ctim.tv_sec!=before.st_ctim.tv_sec || after.st_ctim.tv_nsec!=before.st_ctim.tv_nsec)return -1;
    return fsync(destination);
}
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
const char *pscloud_restore_blocked(int committing) {
#ifdef PSCLOUD_HOST_TEST
    if(committing&&getenv("PSCLOUD_TEST_REOPEN_BEFORE_COMMIT"))return "Game reopened during staging. Close it and retry";
#else
    (void)committing;
#endif
    /* Use the dashboard's all-games rule. Some editions save under a different title ID. */
    int state=pscloud_game_status(NULL,NULL);
    if(state<0)return "Cannot verify game closure. Wait for game detection and retry";
    if(state>0)return "Close the running game before replacing saves";
    if(pscloud_no_foreign_mount())return "Cannot confirm all saves are unmounted. Close the game and retry";
    return NULL;
}
int pscloud_no_foreign_mount(void) {
#ifdef PSCLOUD_HOST_TEST
    return getenv("PSCLOUD_TEST_FOREIGN_MOUNT")?-1:0;
#else
    DIR *d=opendir("/mnt/pfs");if(!d)return -1;
    struct dirent *e;int busy=0;
    errno=0;
    while((e=readdir(d)))if(strcmp(e->d_name,".") && strcmp(e->d_name,".."))busy=1;
    if(errno)busy=1;
    closedir(d);return busy?-1:0;
#endif
}
int pscloud_active_marker(int parent) {
    int scan=openat(parent,".",O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if(scan<0)return -1;
    DIR *d=fdopendir(scan);if(!d) {close(scan);return -1;}
    struct dirent *entry;int found=0;
    while(1) {
        errno=0;entry=readdir(d);
        if(!entry) {if(errno)found=-1;break;}
        if(!strcmp(entry->d_name,".mount-active") || !strcmp(entry->d_name,".restore-active")) {found=1;break;}
    }
    closedir(d);return found;
}
/* A .mount-active naming <root>/portable-stage-<id>/mount-<n> or share-stage-... only ever
 * covers a mounted disposable copy: sharing journals live replacement in .restore-active.
 * When PSCloud stopped mid-read and the copy is no longer mounted (for example after a PS5
 * restart), that marker is cleared so later operations are not blocked. Any other marker is
 * kept. Returns 0 when no .mount-active remains, 1 otherwise. */
int pscloud_recover_copy_marker(int parent) {
    int lock=openat(parent,".mount.lock",O_CREAT|O_RDWR|O_NOFOLLOW,0600),result=1;
    if(lock<0)return 1;
    if(flock(lock,LOCK_EX|LOCK_NB)) {close(lock);return 1;}
    struct stat st,here,named,s,m;char text[1600];
    if(!fstatat(parent,".restore-active",&st,AT_SYMLINK_NOFOLLOW))goto done;
    int fd=openat(parent,".mount-active",O_RDONLY|O_NOFOLLOW);
    if(fd<0) {if(errno==ENOENT)result=0;goto done;}
    ssize_t n=read(fd,text,sizeof text-1);close(fd);if(n<=0)goto done;text[n]=0;
    char *mount=strrchr(text,'/');if(!mount||mount==text)goto done;*mount++=0;
    char *stage=strrchr(text,'/');if(!stage)goto done;*stage++=0;
    const char *id=!strncmp(stage,"portable-stage-",15)?stage+15:!strncmp(stage,"share-stage-",12)?stage+12:NULL;
    size_t digits=strlen(mount)>6?strlen(mount+6):0;
    if(!id||strlen(id)!=32||strspn(id,"0123456789abcdef")!=32||strncmp(mount,"mount-",6)||!digits||digits>2||strspn(mount+6,"0123456789")!=digits)goto done;
    if(fstat(parent,&here)||stat(*text?text:"/",&named)||here.st_dev!=named.st_dev||here.st_ino!=named.st_ino)goto done;
    int stagefd=openat(parent,stage,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(stagefd<0&&errno!=ENOENT)goto done;
    if(stagefd>=0) {
        int mounted=fstat(stagefd,&s)||(!fstatat(stagefd,mount,&m,AT_SYMLINK_NOFOLLOW)&&m.st_dev!=s.st_dev);close(stagefd);
        if(mounted) {pscloud_log("WARN","An interrupted read left a save copy mounted (%s/%s); restart the PS5 to release it",stage,mount);goto done;}
    }
    if(unlinkat(parent,".mount-active",0)||fsync(parent))goto done;
    pscloud_log("WARN","Cleared the marker of an interrupted read of a save copy (%s/%s); live saves were not being changed",stage,mount);
    result=0;
done:
    close(lock);return result;
}
#ifdef PSCLOUD_BACKUP_EMBEDDED
int pscloud_backup_main(int argc,char **argv) {
#else
int main(int argc,char **argv) {
#endif
#ifdef PSCLOUD_HOST_TEST
    published_archive[0]=0;
    if(argc!=5)return 2;
    const char *config=argv[1],*home=argv[2],*root=argv[3],*log=argv[4];
#else
    (void)argc;(void)argv;
    published_archive[0]=0;
    const char *config="/data/pscloud/backup.conf",*home="/user/home",
        *root="/data/pscloud",*log="/data/pscloud/pscloud.log";
#endif
    pscloud_log_open(log);pscloud_notify("Console-managed backup started");
    struct selection s={0};int result=1;const char *phase="selection validation";
#ifndef PSCLOUD_HOST_TEST
    if((kernel_get_fw_version()&0xffff0000U)!=0x11400000U)goto config_error;
#endif
    if(select_save(config,&s))goto config_error;
    phase="foreign mount check";
    if(pscloud_no_foreign_mount()) {pscloud_notify("Backup stopped: unmount other saves first");goto finish;}
    phase="source directory";
    char sourcepath[1400];snprintf(sourcepath,sizeof sourcepath,"%s/%s/savedata_prospero/%s",home,s.user,s.title);
    int sourceparent=pscloud_open_directory(sourcepath);
    if(sourceparent<0)goto finish;
    phase="source image";
    char image_name[80];snprintf(image_name,sizeof image_name,"sdimg_%s",s.slot);
    int original=openat(sourceparent,image_name,O_RDONLY | O_NOFOLLOW | O_NONBLOCK);close(sourceparent);
    if(original<0)goto finish;
    phase="backup root";
    int parent=pscloud_open_directory(root);
    if(parent<0) {close(original);goto finish;}
    phase="lifecycle lock";
    int lock=openat(parent,".mount.lock",O_CREAT | O_RDWR | O_NOFOLLOW,0600);
    if(lock<0 || flock(lock,LOCK_EX | LOCK_NB)) {
        if(lock>=0)close(lock);
        close(parent);close(original);goto finish;
    }
    if(pscloud_active_marker(parent)!=0) {
        pscloud_notify("Backup stopped: prior staged mount requires inspection");
        close(lock);close(parent);close(original);goto finish;
    }
    phase="staging and spool directories";
    /* Resolve/open afterward: this validates both existing and newly created
     * directories without depending on the target's errno translation. */
    (void)mkdirat(parent,"staging",0700);
    (void)mkdirat(parent,"spool",0700);
    char stagebase[1400],spoolpath[1400];
    snprintf(stagebase,sizeof stagebase,"%s/staging",root);snprintf(spoolpath,sizeof spoolpath,"%s/spool",root);
    int stages=pscloud_open_directory(stagebase);
    int spool=pscloud_open_directory(spoolpath);
    char id[33],stage[1500],image[1600],mount[1600],name[128],part[1800],ready[1800];
    int created=0;struct pscloud_mount_state state={0};int part_created=0;
    int marker_created=0,mount_attempted=0,unmounted=0;
    if(stages<0 || spool<0 || pscloud_random_id(id))goto cleanup;
    phase="unique staging directory";
    if(mkdirat(stages,id,0700))goto cleanup;
    created=1;
    snprintf(stage,sizeof stage,"%s/%s",stagebase,id);
    snprintf(image,sizeof image,"%s/image",stage);snprintf(mount,sizeof mount,"%s/mount",stage);
    snprintf(name,sizeof name,"ps5-11.40-%s-%s.zip",s.title,id);
    snprintf(part,sizeof part,"%s/%s.part",spoolpath,name);snprintf(ready,sizeof ready,"%s/%s.ready",spoolpath,name);
    phase="staging file creation";
    int stagefd=pscloud_open_directory(stage);
    if(stagefd<0)goto cleanup;
    int destination=openat(stagefd,"image",O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW,0600);
    phase="stable source image copy";
    int copied=destination>=0 && pscloud_copy_image(original,destination)==0;
    if(destination>=0 && close(destination))copied=0;
    if(!copied || mkdirat(stagefd,"mount",0700) || fsync(stagefd)) {close(stagefd);goto cleanup;}
    close(stagefd);close(original);original=-1;
    pscloud_log("INFO","Selection: user=%s title=%s save=%s; staged copy=%s",s.user,s.title,s.slot,image);
    phase="payload credentials";
    if(pscloud_mount_begin(&state))goto cleanup;
    phase="active marker publication";
    int marker=openat(parent,".mount-active",O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW,0600);
    if(marker<0)goto cleanup;
    marker_created=1;
    size_t mountlen=strlen(mount);
    int marker_bad=write(marker,mount,mountlen)!=(ssize_t)mountlen || fsync(marker);
    if(close(marker))marker_bad=1;
    if(marker_bad || fsync(parent))goto cleanup;
    mount_attempted=1;
    phase="staged image mount";
    if(pscloud_mount_copy(&state,image,mount))goto cleanup;
    const char *payload=mount;
#ifdef PSCLOUD_HOST_TEST
    payload=getenv("PSCLOUD_TEST_PAYLOAD");if(!payload)goto cleanup;
#endif
    phase="mounted payload directory";
    int mounted=pscloud_open_directory(payload);
    if(mounted<0)goto cleanup;
    unsigned files=0;unsigned long long bytes=0;
    part_created=1;
    phase="ZIP export";
    int exported=pscloud_zip_export(mounted,part,&files,&bytes)==0;close(mounted);
    if(!exported)goto cleanup;
    struct pscloud_snapshot snapshot={0};
    strcpy(snapshot.user,s.user);strcpy(snapshot.title,s.title);strcpy(snapshot.slot,s.slot);
    snapshot.created=(long long)time(NULL);if(snapshot.created<0)snapshot.created=0;
    char part_name[144];snprintf(part_name,sizeof part_name,"%s.part",name);
    int archive_fd=openat(spool,part_name,O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    int hashed=archive_fd>=0 && pscloud_file_hash(archive_fd,snapshot.sha256)==0;
    if(archive_fd>=0)close(archive_fd);
    if(!hashed)goto cleanup;
    phase="checked unmount";
    if(pscloud_mount_end(&state,mount))goto cleanup;
    unmounted=1;
    phase="credential restoration";
    if(pscloud_mount_leave(&state))goto cleanup;
    struct pscloud_dedup_stats stats;
    int same=pscloud_snapshot_exists_checked(spool,&snapshot,&stats);
    if(same<0)goto cleanup;
    if(same) {
        if(pscloud_snapshot_requeue(spool,stats.archive))goto cleanup;
        size_t n=strlen(stats.archive),suffix=!strcmp(stats.archive+n-6,".ready")?6:5;
        snprintf(published_archive,sizeof published_archive,"%.*s.ready",(int)(n-suffix),stats.archive);
        result=0;pscloud_notify("Save unchanged - duplicate skipped; existing backup queued for cloud presence check");goto cleanup;
    }
    /* Bind the queue snapshot to its exact user/title/slot in a local sidecar. */
    phase="queue identity and archive publication";
    char identity[160];snprintf(identity,sizeof identity,"%s.identity",name);
    int meta=openat(spool,identity,O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW,0600);
    if(meta<0)goto cleanup;
    FILE *out=fdopen(meta,"w");if(!out) {close(meta);goto cleanup;}
    int bad=fprintf(out,"USER_ID=%s\nTITLE=%s\nSAVE_NAME=%s\nSHA256=%s\nCREATED_UNIX=%lld\n",s.user,s.title,s.slot,snapshot.sha256,snapshot.created)<0;
    if(fflush(out) || fsync(meta))bad=1;
    if(fclose(out))bad=1;
    if(bad || rename(part,ready) || fsync(spool))goto cleanup;
    snprintf(published_archive,sizeof published_archive,"%s.ready",name);part_created=0;result=0;pscloud_notify("Console backup ready: %u files - original untouched",files);
cleanup:
    if(result)pscloud_log("ERROR","Backup stopped at %s: errno=%d",phase,errno);
    if(state.mounted) {
        if(pscloud_mount_end(&state,mount)) {
            result=1;pscloud_log("ERROR","Unmount failed; staged image retained for inspection");
        } else unmounted=1;
    }
    if(pscloud_mount_leave(&state))result=1;
    if(marker_created && (!mount_attempted || unmounted)) {
        if(unlinkat(parent,".mount-active",0) || fsync(parent))result=1;
    }
    if(part_created)unlink(part);
    /* Keep failed images/mounts for diagnosis; never delete a mounted image. */
    if(created && !state.mounted && result==0) {
        unlink(image);rmdir(mount);rmdir(stage);
    }
    if(stages>=0)close(stages);
    if(spool>=0)close(spool);
    close(lock);close(parent);if(original>=0)close(original);
    goto finish;
config_error:
    result=2;pscloud_notify("Backup stopped: firmware/config/game-closed confirmation invalid");
finish:
    if(result==1) {pscloud_log("ERROR","Failed phase: %s",phase);pscloud_notify("Console backup failed - original save was not replaced");}
    pscloud_log_close();return result;
}
