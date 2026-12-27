/* Generic sharing operates on copies of existing local containers. No foreign
 * metadata or keys are imported. Unknown game-level ownership bindings remain
 * possible: passing container checks is not a promise of in-game compatibility. */
#ifndef __FreeBSD__
#define _POSIX_C_SOURCE 200809L
#endif
#include "sharing.h"
#include "restore.h"
#include "snapshot.h"
#include "managed.h"
#include "mount.h"
#include "savemeta.h"
#include "appmeta.h"
#include "zip.h"
#include "slotcreate.h"
#include "log.h"
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <openssl/evp.h>
#ifndef PSCLOUD_HOST_TEST
#include <ps5/kernel.h>
#endif
#include <stdarg.h>
#define SLOTS PSCLOUD_SHARE_SLOTS
#define FILES 4096
/* Save operations are serialized by the caller, so one shared reason buffer suffices. */
static char share_error[200];
const char *pscloud_share_error(void) {return share_error;}
static void refuse(const char *format,...) {
    va_list args;va_start(args,format);vsnprintf(share_error,sizeof share_error,format,args);va_end(args);
    pscloud_log("ERROR","%s",share_error);
}
/* Any PS5 firmware the SDK runs on, stored as 0xMMmm0000 in BCD (11.40 = 0x11400000).
 * The format carries no firmware-specific data, so packages move between all of them. */
int pscloud_firmware_valid(unsigned fw) {
    unsigned major=fw>>24,minor=(fw>>16)&255;
    return !(fw&0xffffU)&&major&&(major>>4)<10&&(major&15)<10&&(minor>>4)<10&&(minor&15)<10;
}
struct entry {char name[1024];const unsigned char *data;size_t size;};
struct package {unsigned count,fw,v2;char version[32];char slots[SLOTS][64];size_t capacity[SLOTS];struct entry entries[2*SLOTS+1];struct entry sys[SLOTS];};
static unsigned u16(const unsigned char *p) {return p[0]|((unsigned)p[1]<<8);}
static uint32_t u32(const unsigned char *p) {return u16(p)|((uint32_t)u16(p+2)<<16);}
static uint32_t crc(const unsigned char *p,size_t n) {uint32_t c=0xffffffffU;while(n--) {c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^(0xedb88320U&(0U-(c&1U)));}return c^0xffffffffU;}
static int digest(const unsigned char *p,size_t n,char hex[65]) {unsigned char d[32];unsigned length=0;if(!EVP_Digest(p,n,d,&length,EVP_sha256(),NULL)||length!=32)return -1;for(unsigned i=0;i<32;i++)snprintf(hex+i*2,3,"%02x",d[i]);return 0;}
static int word(const char *p,size_t max) {if(!*p||strlen(p)>max)return 0;for(;*p;p++)if(!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-",*p))return 0;return 1;}
static int path_valid(const char *name) {
    if(!*name||strlen(name)>1000||name[0]=='/'||strchr(name,'\\'))return 0;
    char copy[1024];strcpy(copy,name);char *save=NULL;unsigned depth=0;
    for(char *p=strtok_r(copy,"/",&save);p;p=strtok_r(NULL,"/",&save)) {
        if(++depth>32||!strcmp(p,".")||!strcmp(p,"..")||!strcmp(p,"sce_sys")||!strncmp(p,".pscloud",8))return 0;
        for(const unsigned char *q=(const unsigned char *)p;*q;q++)if(*q<32||*q==127||*q==':')return 0;
    }
    return !strstr(name,"//")&&name[strlen(name)-1]!='/';
}
/* Stored ZIP only, exact local/central agreement, no aliases or special files. */
static int zip_index(const unsigned char *a,size_t size,struct entry *out,unsigned limit,unsigned *count) {
    if(size<22||size>PSCLOUD_SHARE_LIMIT)return -1;
    const unsigned char *end=a+size-22;
    if(u32(end)!=0x06054b50||u16(end+4)||u16(end+6)||u16(end+20)||u16(end+8)!=u16(end+10))return -1;
    unsigned n=u16(end+8);size_t central=u32(end+16),pos=central,local=0;
    if(!n||n>limit||central>size-22||u32(end+12)!=size-22-central)return -1;
    for(unsigned i=0;i<n;i++) {
        if(pos>size-22||size-22-pos<46||local>central||central-local<30)return -1;
        const unsigned char *c=a+pos,*l=a+local;size_t len=u16(c+28),bytes=u32(c+24);
        if(!len||len>=sizeof out[i].name||46+len>size-22-pos||30+len>central-local||bytes>central-local-30-len)return -1;
        if(u32(c)!=0x02014b50||u32(l)!=0x04034b50||u16(c+8)!=u16(l+6)||(u16(c+8)!=0&&u16(c+8)!=0x800)||u16(c+10)||u16(l+8)||u16(c+30)||u16(c+32)||u16(c+34)||u32(c+38)||u32(c+42)!=local||u16(l+26)!=len||u16(l+28)||u32(c+20)!=bytes||u32(l+18)!=bytes||u32(l+22)!=bytes||u32(c+16)!=u32(l+14)||memcmp(c+46,l+30,len))return -1;
        memcpy(out[i].name,c+46,len);out[i].name[len]=0;
        if(strlen(out[i].name)!=len||!path_valid(out[i].name))return -1;
        for(unsigned j=0;j<i;j++) {
            size_t other=strlen(out[j].name);
            if(!strcmp(out[j].name,out[i].name)||(other<len&&!strncmp(out[j].name,out[i].name,other)&&out[i].name[other]=='/')||(len<other&&!strncmp(out[j].name,out[i].name,len)&&out[j].name[len]=='/'))return -1;
        }
        out[i].data=l+30+len;out[i].size=bytes;
        if(crc(out[i].data,bytes)!=u32(c+16))return -1;
        pos+=46+len;local+=30+len+bytes;
    }
    if(pos!=size-22||local!=central)return -1;
    *count=n;return 0;
}
static int package_parse(const unsigned char *a,size_t size,const char *title,struct package *p) {
    unsigned n=0;if(zip_index(a,size,p->entries,2*SLOTS+1,&n)||n<2||strcmp(p->entries[0].name,"manifest.txt")||p->entries[0].size>30000)return -1;
    char text[30001],expected[30001];memcpy(text,p->entries[0].data,p->entries[0].size);text[p->entries[0].size]=0;
    if(strlen(text)!=p->entries[0].size)return -1;
    char parsed_title[10];unsigned count=0,format=0;int used=0;
    if(sscanf(text,"FORMAT=PSCLOUD_PORTABLE_GAME_V%u\nTITLE=%9s\nSOURCE_FIRMWARE=%8x\nGAME_VERSION=%31s\nSLOTS=%u\n%n",&format,parsed_title,&p->fw,p->version,&count,&used)!=5||!used||(format!=1&&format!=2)||strcmp(parsed_title,title)||!count||count>SLOTS||(format==1?count+1:2*count+1)!=n||!pscloud_firmware_valid(p->fw))return -1;
    p->v2=format==2;
    int length=snprintf(expected,sizeof expected,"FORMAT=PSCLOUD_PORTABLE_GAME_V%u\nTITLE=%s\nSOURCE_FIRMWARE=%08x\nGAME_VERSION=%s\nSLOTS=%u\n",format,title,p->fw,p->version,count);
    if(length!=used||memcmp(expected,text,(size_t)used))return -1;
    const char *line=text+used;
    for(unsigned i=0;i<count;i++) {
        unsigned index=0;unsigned long long capacity=0;char hash[65],actual[65],name[80];used=0;
        if(sscanf(line,"SLOT=%u:%63[^:]:%llu:%64s\n%n",&index,p->slots[i],&capacity,hash,&used)!=4||!used||index!=i||!word(p->slots[i],63)||capacity<0x860||capacity>PSCLOUD_SHARE_LIMIT||strlen(hash)!=64)return -1;
        for(unsigned j=0;j<i;j++)if(!strcmp(p->slots[i],p->slots[j]))return -1;
        snprintf(name,sizeof name,"slot-%u.zip",i);if(strcmp(p->entries[i+1].name,name)||digest(p->entries[i+1].data,p->entries[i+1].size,actual)||strcmp(hash,actual))return -1;
        length=snprintf(expected,sizeof expected,"SLOT=%u:%s:%llu:%s\n",i,p->slots[i],capacity,hash);
        if(length!=used||memcmp(line,expected,(size_t)used))return -1;
        line+=used;p->capacity[i]=(size_t)capacity;
        struct entry *files=calloc(FILES,sizeof *files);unsigned number=0;
        int bad=!files||zip_index(p->entries[i+1].data,p->entries[i+1].size,files,FILES,&number);free(files);if(bad)return -1;
    }
    /* V2: each slot's sce_sys (param.sfo, keystone), used only to create a slot the receiver lacks. */
    for(unsigned i=0;p->v2&&i<count;i++) {
        unsigned index=0;char hash[65],actual[65],name[80];used=0;
        if(sscanf(line,"SYS=%u:%64s\n%n",&index,hash,&used)!=2||!used||index!=i||strlen(hash)!=64)return -1;
        length=snprintf(expected,sizeof expected,"SYS=%u:%s\n",i,hash);if(length!=used||memcmp(line,expected,(size_t)used))return -1;
        struct entry *e=&p->entries[count+1+i];snprintf(name,sizeof name,"sys-%u.zip",i);
        if(strcmp(e->name,name)||digest(e->data,e->size,actual)||strcmp(hash,actual))return -1;
        struct entry files[8];unsigned number=0;if(zip_index(e->data,e->size,files,8,&number))return -1;
        p->sys[i]=*e;line+=used;
    }
    if(*line)return -1;
    p->count=count;return 0;
}
/* A file from a slot's sce_sys archive in the package (NULL when absent). */
static const unsigned char *sys_file(const struct entry *sys,const char *name,size_t *size) {
    struct entry files[8];unsigned n=0;if(!sys->data||zip_index(sys->data,sys->size,files,8,&n))return NULL;
    for(unsigned i=0;i<n;i++)if(!strcmp(files[i].name,name)) {*size=files[i].size;return files[i].data;}
    return NULL;
}
static int matching_slot_times(const struct package *p,const char *times) {
    unsigned char used[SLOTS]={0};
    for(unsigned i=0;i<p->count;i++) {
        const char *colon=strchr(times,':');if(!colon||colon==times||colon-times>63)return 0;
        size_t n=(size_t)(colon-times);
        unsigned j=0;while(j<p->count&&(strlen(p->slots[j])!=n||memcmp(p->slots[j],times,n)))j++;
        if(j==p->count||used[j])return 0;
        used[j]=1;
        if(colon[1]<'1'||colon[1]>'9')return 0;
        errno=0;char *end=NULL;long long when=strtoll(colon+1,&end,10);
        if(errno||when<=0||*end!=(i+1==p->count?'\0':';'))return 0;
        if(*end)times=end+1;
    }
    return 1;
}
int pscloud_share_validate_times(const unsigned char *a,size_t size,const char *title,const char *times) {
    /* Avoid hashing entire legacy encrypted images just to detect their type. */
    if(size<42||u32(a)!=0x04034b50||u16(a+26)!=12||memcmp(a+30,"manifest.txt",12))return -1;
    struct package *p=calloc(1,sizeof *p);if(!p)return -1;
    int bad=!pscloud_title_valid(title)||package_parse(a,size,title,p)||(times&&!matching_slot_times(p,times));
    free(p);return bad?-1:0;
}
int pscloud_share_validate(const unsigned char *a,size_t size,const char *title) {
    return pscloud_share_validate_times(a,size,title,NULL);
}
static int copy_fd(int input,int output) {
    if(lseek(input,0,SEEK_SET)<0)return -1;
    unsigned char buffer[65536];
    for(;;) {ssize_t n=read(input,buffer,sizeof buffer);if(n<0&&errno==EINTR)continue;if(n<0)return -1;if(!n)break;size_t at=0;
        while(at<(size_t)n) {ssize_t w=write(output,buffer+at,(size_t)n-at);if(w<0&&errno==EINTR)continue;if(w<=0)return -1;at+=(size_t)w;}}
    return fsync(output);
}
static int write_bytes(int dir,const char *name,const unsigned char *data,size_t size) {
    int fd=openat(dir,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return -1;size_t at=0;int bad=0;
    while(at<size) {ssize_t n=write(fd,data+at,size-at);if(n<0&&errno==EINTR)continue;if(n<=0) {bad=1;break;}at+=(size_t)n;}
    if(fsync(fd))bad=1;
    if(close(fd))bad=1;
    return bad?-1:0;
}
/* Only called for a mounted, disposable copied image, never a live directory. */
static int clear_payload(int dir,unsigned depth) {
    if(depth>32)return -1;
    int scan=openat(dir,".",O_RDONLY|O_DIRECTORY|O_NOFOLLOW);DIR *d=scan<0?NULL:fdopendir(scan);if(!d) {if(scan>=0)close(scan);return -1;}
    struct dirent *e;int bad=0;
    while((e=readdir(d))) {
        if(!strcmp(e->d_name,".")||!strcmp(e->d_name,"..")||(!depth&&!strcmp(e->d_name,"sce_sys")))continue;
        struct stat st;if(fstatat(dir,e->d_name,&st,AT_SYMLINK_NOFOLLOW)) {bad=1;break;}
        /* Preserve existing directory ownership/permissions; empty old folders
         * are harmless and are not imported from the source package. */
        if(S_ISDIR(st.st_mode)) {int child=openat(dir,e->d_name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);bad=child<0||clear_payload(child,depth+1);if(child>=0)close(child);}
        else if(S_ISREG(st.st_mode)&&st.st_nlink==1)bad=unlinkat(dir,e->d_name,0);
        else bad=1;
        if(bad)break;
    }
    closedir(d);return bad?-1:fsync(dir);
}
/* Counts regular files outside the local metadata namespace; anything else is an error. */
static int count_payload(int dir,unsigned depth,unsigned long *total) {
    if(depth>32)return -1;
    int scan=openat(dir,".",O_RDONLY|O_DIRECTORY|O_NOFOLLOW);DIR *d=scan<0?NULL:fdopendir(scan);if(!d) {if(scan>=0)close(scan);return -1;}
    struct dirent *e;int bad=0;
    while((e=readdir(d))) {
        if(!strcmp(e->d_name,".")||!strcmp(e->d_name,"..")||(!depth&&!strcmp(e->d_name,"sce_sys")))continue;
        struct stat st;if(fstatat(dir,e->d_name,&st,AT_SYMLINK_NOFOLLOW)) {bad=1;break;}
        if(S_ISDIR(st.st_mode)) {int child=openat(dir,e->d_name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);bad=child<0||count_payload(child,depth+1,total);if(child>=0)close(child);}
        else if(S_ISREG(st.st_mode))(*total)++;
        else bad=1;
        if(bad)break;
    }
    closedir(d);return bad?-1:0;
}
static int existing_attributes(int dir,const char *path,struct stat *st) {
    char copy[1024];strcpy(copy,path);char *save=NULL,*part=strtok_r(copy,"/",&save);int current=dup(dir);
    if(current<0)return -1;
    while(part) {
        char *next=strtok_r(NULL,"/",&save);
        if(fstatat(current,part,st,AT_SYMLINK_NOFOLLOW)) {close(current);return -1;}
        if(!next) {close(current);return S_ISREG(st->st_mode)&&st->st_nlink==1?0:-1;}
        if(!S_ISDIR(st->st_mode)) {close(current);return -1;}
        int child=openat(current,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);close(current);if(child<0)return -1;current=child;part=next;
    }
    close(current);return -1;
}
static int extract_payload(int dir,const struct entry *archive) {
    struct entry *files=calloc(FILES,sizeof *files);unsigned count=0;struct stat owner;
    int bad=!files||fstat(dir,&owner)||zip_index(archive->data,archive->size,files,FILES,&count);
    struct stat *attributes=bad?NULL:calloc(count,sizeof *attributes);if(!attributes)bad=1;
    for(unsigned i=0;!bad&&i<count;i++) {
        if(existing_attributes(dir,files[i].name,&attributes[i])) {attributes[i]=owner;attributes[i].st_mode=0600;}
    }
    unsigned long leftover=0;
    if(!bad)bad=clear_payload(dir,0)||count_payload(dir,0,&leftover)||leftover;
    for(unsigned i=0;!bad&&i<count;i++) {
        char name[1024];strcpy(name,files[i].name);char *last=strrchr(name,'/');int target=dup(dir);
        if(target<0) {bad=1;break;}
        if(last) {*last++=0;char *save=NULL;for(char *part=strtok_r(name,"/",&save);part;part=strtok_r(NULL,"/",&save)) {
            /* Console mkdir may report an existing directory without errno.
             * The no-follow directory open below is the authoritative check. */
            struct stat previous;int existed=!fstatat(target,part,&previous,AT_SYMLINK_NOFOLLOW)&&S_ISDIR(previous.st_mode);
            (void)mkdirat(target,part,0700);
            int next=openat(target,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);if(next<0) {bad=1;break;}
            if((!existed&&fchown(next,owner.st_uid,owner.st_gid))||fsync(target))bad=1;
            close(target);target=next;if(bad)break;
        }} else last=name;
        if(!bad)bad=write_bytes(target,last,files[i].data,files[i].size);
        /* This file was just created in the staged copy. Metadata changes
         * must be flushed with a writable descriptor (also required on MSYS). */
        int fd=bad?-1:openat(target,last,O_RDWR|O_NOFOLLOW);char hash[65],expected[65];
        if(fd<0)bad=1;
        if(fd>=0) {if(fchown(fd,attributes[i].st_uid,attributes[i].st_gid)||fchmod(fd,attributes[i].st_mode&0777)||fsync(fd)||pscloud_file_hash(fd,hash)||digest(files[i].data,files[i].size,expected)||strcmp(hash,expected))bad=1;close(fd);}
        if(fsync(target))bad=1;
        close(target);
    }
    /* The finished tree must contain exactly the package files and nothing else. */
    unsigned long present=0;
    if(!bad)bad=count_payload(dir,0,&present)||present!=count;
    free(attributes);free(files);return bad?-1:fsync(dir);
}
static int order(const void *a,const void *b) {return strcmp(a,b);}
/* Known files only, after a successful no-live-change operation and clean
 * unmounts. Never recursively remove mounts, failures or restore rollback. */
static void discard_completed_stage(int parent,int stage,const char *name,unsigned count,int exporting) {
    int clean=1;
    for(unsigned i=0;i<count;i++) {
        char file[64];snprintf(file,sizeof file,"before-%u.img",i);if(unlinkat(stage,file,0))clean=0;
        snprintf(file,sizeof file,"image-%u.img",i);if(unlinkat(stage,file,0))clean=0;
        if(exporting) {snprintf(file,sizeof file,"slot-%u.zip",i);if(unlinkat(stage,file,0))clean=0;snprintf(file,sizeof file,"sys-%u.zip",i);if(unlinkat(stage,file,0))clean=0;}
        snprintf(file,sizeof file,"mount-%u",i);if(unlinkat(stage,file,AT_REMOVEDIR))clean=0;
    }
    if(exporting&&unlinkat(stage,"manifest.txt",0))clean=0;
    if(fsync(stage))clean=0;
    if(clean&&unlinkat(parent,name,AT_REMOVEDIR))clean=0;
    if(fsync(parent))clean=0;
    pscloud_log(clean?"INFO":"WARN",clean?"Completed sharing temporary copies removed; portable package retained":"Temporary cleanup incomplete; retained directory requires inspection");
}
/* After a committed replace only before-N.img (the original save) is needed. Drop the
 * imported copies and empty mount points, label the folder, and file it under rollback/ as
 * restore-<title>-<user>-<id>. Then keep the 3 newest such copies for this game and profile. */
#define KEEP_ROLLBACKS 3
static void prune_rollbacks(int rollback,const char *title,const char *user) {
    char prefix[64];snprintf(prefix,sizeof prefix,"restore-%s-%s-",title,user);
    struct item {char name[96];time_t when;} items[64];unsigned n=0;
    int scan=dup(rollback);DIR *d=scan<0?NULL:fdopendir(scan);if(!d) {if(scan>=0)close(scan);return;}
    struct dirent *e;
    while((e=readdir(d))&&n<64) {
        if(strncmp(e->d_name,prefix,strlen(prefix))||strlen(e->d_name)>=sizeof items[0].name)continue;
        struct stat st;if(fstatat(rollback,e->d_name,&st,AT_SYMLINK_NOFOLLOW)||!S_ISDIR(st.st_mode))continue;
        strcpy(items[n].name,e->d_name);items[n].when=st.st_mtime;n++;
    }
    closedir(d);
    while(n>KEEP_ROLLBACKS) {
        unsigned oldest=0;for(unsigned i=1;i<n;i++)if(items[i].when<items[oldest].when)oldest=i;
        int dir=openat(rollback,items[oldest].name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
        if(dir>=0) { /* only the files this code writes; anything else keeps the folder */
            for(unsigned i=0;i<SLOTS;i++) {char file[32];snprintf(file,sizeof file,"before-%u.img",i);if(unlinkat(dir,file,0)&&errno==ENOENT)break;}
            (void)unlinkat(dir,"info.txt",0);fsync(dir);close(dir);
            if(!unlinkat(rollback,items[oldest].name,AT_REMOVEDIR))pscloud_log("INFO","Removed older restore safety copy %s (keeping the newest %d)",items[oldest].name,KEEP_ROLLBACKS);
        }
        items[oldest]=items[--n];
    }
    fsync(rollback);
}
static void retain_rollback(int parent,int stage,const char *stage_name,const struct package *p,const char *user,const char *title,const char *id,char *stage_path,size_t path_max) {
    for(unsigned i=0;i<p->count;i++) {
        char file[32];snprintf(file,sizeof file,"image-%u.img",i);(void)unlinkat(stage,file,0);
        snprintf(file,sizeof file,"mount-%u",i);(void)unlinkat(stage,file,AT_REMOVEDIR);
    }
    char info[30000];int n=snprintf(info,sizeof info,"KIND=restore safety copy\nTITLE=%s\nUSER_ID=%s\nCREATED_UNIX=%lld\nSLOTS=%u\n",title,user,(long long)time(NULL),p->count);
    for(unsigned i=0;i<p->count&&n>0&&(size_t)n<sizeof info;i++)n+=snprintf(info+n,sizeof info-(size_t)n,"SLOT=%u:%s\n",i,p->slots[i]);
    if(n>0&&(size_t)n<sizeof info)(void)write_bytes(stage,"info.txt",(const unsigned char *)info,(size_t)n);
    fsync(stage);
    (void)mkdirat(parent,"rollback",0700);int rollback=openat(parent,"rollback",O_RDONLY|O_DIRECTORY|O_NOFOLLOW);if(rollback<0)return;
    char name[96];snprintf(name,sizeof name,"restore-%s-%s-%s",title,user,id);
    if(!renameat(parent,stage_name,rollback,name)) {
        fsync(parent);fsync(rollback);
        char *slash=strrchr(stage_path,'/');if(slash)snprintf(slash,path_max-(size_t)(slash-stage_path),"/rollback/%s",name);
        prune_rollbacks(rollback,title,user);
    }
    close(rollback);
}
static int metadata_read(int dir,const char *title,const char *slot,struct pscloud_save_meta *meta,char hash[65]) {
    if(pscloud_save_meta_local(dir,meta,hash))return -1;
    if((*meta->title&&strcmp(meta->title,title))||(*meta->slot&&strcmp(meta->slot,slot)))return -1;
    /* Never import metadata. Anchor ownership to existing local user/title/slot,
     * original sealed key and installed version; check readable identity fields.
     * Opaque metadata remains byte-exact, not rewritten or account-converted. */
    pscloud_log("INFO","Local container identity anchored; full metadata namespace guarded");return 0;
}
static int inventory(int source,struct package *p) {
    int scan=openat(source,".",O_RDONLY|O_DIRECTORY|O_NOFOLLOW);DIR *d=scan<0?NULL:fdopendir(scan);if(!d) {if(scan>=0)close(scan);return -1;}
    struct dirent *e;int bad=0;
    for(;;) {
        errno=0;e=readdir(d);
        if(!e) {if(errno)bad=1;break;}
        if(strncmp(e->d_name,"sdimg_",6)||!strncmp(e->d_name,"sdimg_sce_bu_",13))continue;
        if(!word(e->d_name+6,63)||p->count==SLOTS) {bad=1;break;}strcpy(p->slots[p->count++],e->d_name+6);}
    closedir(d);if(bad||!p->count)return -1;qsort(p->slots,p->count,sizeof p->slots[0],order);return 0;
}
/* The editor reads all slots in sorted order and only edits its own copy.
 * Refuse even an extra slot created since that copy was loaded. */
static int editor_inventory(int source,const struct package *p) {
    struct package *actual=calloc(1,sizeof *actual);
    if(!actual)return -1;
    int bad=inventory(source,actual)||actual->count!=p->count;
    for(unsigned i=0;!bad&&i<p->count;i++)bad=strcmp(actual->slots[i],p->slots[i])!=0;
    free(actual);
    return bad?-1:0;
}
/* Reuse the source file hashes already calculated while holding the save lock.
 * The revision stays separate from the portable ZIP and its integrity fields. */
static int editor_revision(const struct package *p,const char *user,const char *title,
                           char baseline[][65],char revision[65]) {
    size_t cap=128+(size_t)p->count*132,used=0;
    char *text=malloc(cap);
    if(!text)return -1;
    int n=snprintf(text,cap,"%s\n%s\n%s\n",user,title,p->version);
    if(n<0||(size_t)n>=cap) {free(text);return -1;}
    used=(size_t)n;
    for(unsigned i=0;i<p->count;i++) {
        n=snprintf(text+used,cap-used,"%s:%s\n",p->slots[i],baseline[i]);
        if(n<0||(size_t)n>=cap-used) {free(text);return -1;}
        used+=(size_t)n;
    }
    int bad=digest((const unsigned char *)text,used,revision);
    free(text);
    return bad;
}
/* Keeps only the named slots (export). Unknown, duplicate or malformed names refuse the export. */
static int select_slots(struct package *p,const char *only) {
    if(!only||!*only)return 0;
    char copy[1024],keep[SLOTS][64];unsigned n=0;if(strlen(only)>=sizeof copy)return -1;
    strcpy(copy,only);char *save=NULL;
    for(char *token=strtok_r(copy,",",&save);token;token=strtok_r(NULL,",",&save)) {
        if(!word(token,63)||n==SLOTS)return -1;
        unsigned found=0;for(unsigned i=0;i<p->count;i++)if(!strcmp(p->slots[i],token))found=1;
        for(unsigned j=0;j<n;j++)if(!strcmp(keep[j],token))return -1;
        if(!found)return -1;
        strcpy(keep[n++],token);
    }
    if(!n)return -1;
    unsigned out=0;
    for(unsigned i=0;i<p->count;i++)for(unsigned j=0;j<n;j++)if(!strcmp(p->slots[i],keep[j])) {if(out!=i)memcpy(p->slots[out],p->slots[i],sizeof p->slots[0]);out++;break;}
    p->count=out;return out?0:-1;
}
/* A journal is durable before the first rename. Retained stage before-N.img
 * files are immutable recovery copies. Interrupted transactions block retries. */
static int commit_run(int parent,int source,int stage,struct package *p,struct stat *before,char baseline[][65],const char *id,const char *stage_path,const char *user,const char *title,const char *sha) {
    char journal[30000];int length=snprintf(journal,sizeof journal,"FORMAT=PSCLOUD_GENERIC_RESTORE_V1\nUSER_ID=%s\nTITLE=%s\nPACKAGE_SHA256=%s\nSTAGE=%s\nSLOTS=%u\n",user,title,sha,stage_path,p->count);
    for(unsigned i=0;i<p->count;i++) {
        char image[48],part[96];snprintf(image,sizeof image,"image-%u.img",i);snprintf(part,sizeof part,".pscloud-%s-%u.new",id,i);
        int input=openat(stage,image,O_RDONLY|O_NOFOLLOW),out=openat(source,part,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
        int bad=input<0||out<0||copy_fd(input,out);if(input>=0)close(input);
        if(out>=0) {if(fchown(out,before[i].st_uid,before[i].st_gid)||fchmod(out,before[i].st_mode&0777)||fsync(out))bad=1;close(out);}
        if(bad)return -1;
        int n=snprintf(journal+length,sizeof journal-(size_t)length,"SLOT=%u:%s:%s\n",i,p->slots[i],baseline[i]);if(n<0||(size_t)n>=sizeof journal-(size_t)length)return -1;length+=n;
    }
    if(fsync(source))return -1;
    for(unsigned i=0;i<p->count;i++) {
        char name[80],hash[65];snprintf(name,sizeof name,"sdimg_%s",p->slots[i]);int fd=openat(source,name,O_RDONLY|O_NOFOLLOW);struct stat st;
        int bad=fd<0||fstat(fd,&st)||st.st_ino!=before[i].st_ino||st.st_dev!=before[i].st_dev||pscloud_file_hash(fd,hash)||strcmp(hash,baseline[i]);if(fd>=0)close(fd);if(bad)return -1;
        snprintf(name,sizeof name,"before-%u.img",i);fd=openat(stage,name,O_RDONLY|O_NOFOLLOW);bad=fd<0||pscloud_file_hash(fd,hash)||strcmp(hash,baseline[i]);if(fd>=0)close(fd);if(bad)return -1;
    }
    /* Staging is slow; confirm again that no save is mounted before the point of no return. */
    const char *block=pscloud_restore_blocked(1);
    if(block) {refuse("%s",block);return -1;}
    if(write_bytes(parent,".restore-active",(const unsigned char *)journal,(size_t)length)||fsync(parent))return -1;
    unsigned changed=0;int failed=0;
    for(unsigned i=0;i<p->count;i++) {
        char live[80],part[96],image[48],hash[65],expected[65];snprintf(live,sizeof live,"sdimg_%s",p->slots[i]);snprintf(part,sizeof part,".pscloud-%s-%u.new",id,i);snprintf(image,sizeof image,"image-%u.img",i);
#ifdef PSCLOUD_HOST_TEST
        if(i==1&&getenv("PSCLOUD_TEST_GENERIC_COMMIT_FAIL")) {failed=1;break;}
#endif
        if(renameat(source,part,source,live)) {failed=1;break;}changed++;
        int a=openat(source,live,O_RDONLY|O_NOFOLLOW),b=openat(stage,image,O_RDONLY|O_NOFOLLOW);
        failed=fsync(source)||a<0||b<0||pscloud_file_hash(a,hash)||pscloud_file_hash(b,expected)||strcmp(hash,expected);if(a>=0)close(a);if(b>=0)close(b);if(failed)break;
    }
    if(failed)for(unsigned i=0;i<changed;i++) {
        char live[80],part[96],image[48],hash[65];snprintf(live,sizeof live,"sdimg_%s",p->slots[i]);snprintf(part,sizeof part,".pscloud-%s-%u.recover",id,i);snprintf(image,sizeof image,"before-%u.img",i);
        int input=openat(stage,image,O_RDONLY|O_NOFOLLOW),out=openat(source,part,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
        int bad=input<0||out<0||copy_fd(input,out);if(input>=0)close(input);
        if(out>=0) {if(fchown(out,before[i].st_uid,before[i].st_gid)||fchmod(out,before[i].st_mode&0777)||fsync(out))bad=1;close(out);}
        if(!bad)bad=renameat(source,part,source,live)||fsync(source);
        int verify=bad?-1:openat(source,live,O_RDONLY|O_NOFOLLOW);bad=bad||verify<0||pscloud_file_hash(verify,hash)||strcmp(hash,baseline[i]);if(verify>=0)close(verify);if(bad)return -1;
    }
    if(unlinkat(parent,".restore-active",0)||fsync(parent))return -1;
    return failed?-1:0;
}
/* Unrenamed .new copies are never needed for recovery (before-N.img is), so any failure discards them. */
static int commit(int parent,int source,int stage,struct package *p,struct stat *before,char baseline[][65],const char *id,const char *stage_path,const char *user,const char *title,const char *sha) {
    int result=commit_run(parent,source,stage,p,before,baseline,id,stage_path,user,title,sha);
    if(result)for(unsigned i=0;i<p->count;i++) {char part[96];snprintf(part,sizeof part,".pscloud-%s-%u.new",id,i);(void)unlinkat(source,part,0);}
    return result;
}
/* Numeric dotted comparison (-1 a older, 0 equal, 1 a newer); -2 when either is not a dotted version. */
static int version_compare(const char *a,const char *b) {
    for(;;) {
        if(*a<'0'||*a>'9'||*b<'0'||*b>'9')return -2;
        char *ea,*eb;unsigned long x=strtoul(a,&ea,10),y=strtoul(b,&eb,10);
        if(x!=y)return x<y?-1:1;
        if(!*ea&&!*eb)return 0;
        if(*ea&&*ea!='.')return -2;
        if(*eb&&*eb!='.')return -2;
        if(!*ea)return -1;
        if(!*eb)return 1;
        a=ea+1;b=eb+1;
    }
}
/* "Put into": the receiver chooses an existing slot of this profile for a package slot with
 * another name, for example a character saved in slot 3 on one profile and a new game that the
 * game saved in slot 0 on another. Text is "SOURCE=TARGET" pairs separated by commas. The target
 * keeps its own sce_sys (keystone and details); only the game's files are replaced. Each target
 * must exist here, be used once, and not be a slot the package also writes itself. */
static int apply_into(int source,struct package *p,const char *into) {
    char text[1024],names[SLOTS][64];
    if(strlen(into)>=sizeof text) {refuse("Too many save choices");return -1;}
    strcpy(text,into);
    for(unsigned i=0;i<p->count;i++)strcpy(names[i],p->slots[i]);
    char *save=NULL;
    for(char *pair=strtok_r(text,",",&save);pair;pair=strtok_r(NULL,",",&save)) {
        char *equals=strchr(pair,'=');if(!equals) {refuse("Invalid save choice %s",pair);return -1;}
        *equals=0;const char *from=pair,*to=equals+1;
        if(!word(from,63)||!word(to,63)||!strncmp(to,"sce_",4)) {refuse("Invalid save choice %s",from);return -1;}
        unsigned i=0;while(i<p->count&&strcmp(p->slots[i],from))i++;
        if(i==p->count) {refuse("This shared save has no save slot %s",from);return -1;}
        for(unsigned j=0;j<p->count;j++)if(!strcmp(p->slots[j],to)&&j!=i) {refuse("Save %s is already written by this shared save; choose another save for %s",to,from);return -1;}
        char name[80];struct stat st;snprintf(name,sizeof name,"sdimg_%s",to);
        if(fstatat(source,name,&st,AT_SYMLINK_NOFOLLOW)||!S_ISREG(st.st_mode)) {refuse("This profile has no save %s to put %s into",to,from);return -1;}
        strcpy(names[i],to);
    }
    for(unsigned i=0;i<p->count;i++)for(unsigned j=0;j<i;j++)if(!strcmp(names[i],names[j])) {refuse("Two saves cannot go into %s; choose a different save for each",names[i]);return -1;}
    for(unsigned i=0;i<p->count;i++)if(strcmp(names[i],p->slots[i])) {
        pscloud_log("EVENT","Save slot %s of the shared save goes into save %s on this profile, by request",p->slots[i],names[i]);
        strcpy(p->slots[i],names[i]);
    }
    return 0;
}
int pscloud_share_game(const char *home,const char *root,const char *appmeta,const char *user,const char *title,int mode,const unsigned char *archive,size_t size,const struct pscloud_share_options *options,char published[128],char checksum[65]) {
    published[0]=0;checksum[0]=0;share_error[0]=0;
    struct pscloud_share_result *outcome=options?options->result:NULL;
    if(outcome)memset(outcome,0,sizeof *outcome);
    struct pscloud_slot_batch batch={0};
    const char *only=options?options->only:NULL;int allow_version=options&&options->allow_version,skip_missing=options&&options->skip_missing;
    int create_missing=options&&options->create_missing,not_installed=options&&options->not_installed,uninstalled=0;
    char *edit=options?options->edit_revision:NULL;
    if(edit&&((only&&*only)||allow_version||skip_missing||create_missing||not_installed||
              (options->into&&*options->into)||options->source_current)) {
        refuse("Edits require the complete original save and game version");
        return -1;
    }
    const char *system_root=options&&options->system_root?options->system_root:"";char created[SLOTS][64];unsigned created_count=0;
    struct pscloud_snapshot identity={0};if(strlen(user)>=sizeof identity.user||strlen(title)>=sizeof identity.title)return -1;
    strcpy(identity.user,user);strcpy(identity.title,title);strcpy(identity.slot,"WholeGame");memset(identity.sha256,'0',64);
    if(!pscloud_snapshot_valid(&identity)||mode<0||mode>2)return -1;
    if(mode==2) {
        const char *block=pscloud_restore_blocked(0);
        if(block) {refuse("%s",block);return -1;}
    }
    unsigned fw=0x11400000U;
#ifndef PSCLOUD_HOST_TEST
    fw=kernel_get_fw_version()&0xffff0000U;
#else
    if(getenv("PSCLOUD_TEST_FIRMWARE"))fw=(unsigned)strtoul(getenv("PSCLOUD_TEST_FIRMWARE"),NULL,16);
#endif
    if(!pscloud_firmware_valid(fw)) {refuse("Unrecognised firmware version %08x",fw);return -1;}
    struct package *p=calloc(1,sizeof *p);if(!p)return -1;
    int result=-1,parent=-1,lock=-1,source=-1,stage=-1,marker=0,attempted=0,unmounted=0;
    char path[1800],stage_path[1600]={0},mount[1800]={0},id[33],stage_name[80],version[32];
    struct pscloud_mount_state state={0};struct pscloud_save_meta first={0};
    struct stat before[SLOTS];char baseline[SLOTS][65];int original[SLOTS];for(unsigned i=0;i<SLOTS;i++)original[i]=-1;
    if(mode&&only&&*only) {refuse("Slot selection applies to export only");goto done;}
    if(pscloud_app_version(appmeta,title,version,sizeof version)) {
        /* Receiver must have the game installed; an uninstalled source may still export. */
        if(mode&&!not_installed) {refuse("Install this game on this console before importing its saves, or choose to write it anyway");goto done;}
        if(mode) {uninstalled=1;pscloud_log("WARN","Game not installed here; writing its saves without a game version check, by request");}
        strcpy(version,"unknown");pscloud_log("WARN","Installed game version unreadable; package records GAME_VERSION=unknown");
    }
    if(mode) {
        if(!archive||package_parse(archive,size,title,p)||digest(archive,size,checksum)) {refuse("Package is damaged or belongs to another game");goto done;}
        if(!uninstalled&&strcmp(p->version,version)) {
            int order=version_compare(p->version,version);
            if(order==1) {refuse("Package is from game version %s but this console has %s; update the game first",p->version,version);goto done;}
            if(!allow_version) {refuse("Package is from game version %s, this console has %s; allow a different game version to continue",p->version,version);goto done;}
            pscloud_log("WARN","Game version differs (package %s, installed %s); continuing by request",p->version,version);
        }
    }
    else {p->fw=fw;strcpy(p->version,version);}
    parent=pscloud_open_directory(root);if(parent<0)goto done;
    (void)pscloud_recover_copy_marker(parent);
    lock=openat(parent,".mount.lock",O_CREAT|O_RDWR|O_NOFOLLOW,0600);
    if(lock>=0&&!flock(lock,LOCK_EX|LOCK_NB)&&pscloud_active_marker(parent)) {refuse("An interrupted PSCloud operation is still marked active; restart the PS5, then retry");goto done;}
    if(lock<0||flock(lock,LOCK_EX|LOCK_NB)||pscloud_active_marker(parent)||(!(mode==0&&options&&options->live)&&pscloud_no_foreign_mount())) {refuse("A save is mounted or another save operation is active; close the game and retry");goto done;}
    snprintf(path,sizeof path,"%s/%s/savedata_prospero/%s",home,user,title);source=pscloud_open_directory(path);
    if(source<0&&mode&&create_missing&&errno!=ENOENT) {refuse("Could not verify the destination save directory");goto done;}
    if(source<0&&mode==1&&create_missing) {pscloud_log("INFO","No save of this game in this profile yet; all slots will be created when the save is written");result=0;goto done;}
    if(source<0&&mode==2&&create_missing) {
        for(unsigned i=0;i<p->count;i++) {
            const char *why="";struct pscloud_source_sys from={0};
            from.sfo=sys_file(&p->sys[i],"param.sfo",&from.sfo_size);from.keystone=sys_file(&p->sys[i],"keystone",&from.keystone_size);
            if(pscloud_create_slot(&batch,home,system_root,root,user,title,p->slots[i],p->capacity[i],&from,&why)) {refuse("Slot %s could not be created: %s",p->slots[i],why);goto done;}
            strcpy(created[created_count++],p->slots[i]);
        }
        source=pscloud_open_directory(path);
    }
    if(source<0) {refuse("This profile has no saves for this game; play it once to create a save");goto done;}
    if(mode&&options&&options->into&&*options->into&&apply_into(source,p,options->into))goto done;
    if(!mode&&inventory(source,p)) {refuse("No exportable save slots found for this game");goto done;}
    if(!mode&&select_slots(p,only)) {refuse("Selected slots are invalid or no longer exist");goto done;}
    if(mode) {
        /* Optionally drop package slots this profile lacks; entries stay aligned with slots. */
        unsigned kept=0;
        for(unsigned i=0;i<p->count;i++) {
            char name[80];struct stat st;snprintf(name,sizeof name,"sdimg_%s",p->slots[i]);
            if(fstatat(source,name,&st,AT_SYMLINK_NOFOLLOW)) {
                if(errno!=ENOENT) {refuse("Could not verify slot %s",p->slots[i]);goto done;}
                if(create_missing&&mode==1) {
                    pscloud_log("INFO","Slot %s will be created when the save is written",p->slots[i]);
                    continue;
                }
                if(create_missing) {
                    const char *why="";struct pscloud_source_sys from={0};
                    from.sfo=sys_file(&p->sys[i],"param.sfo",&from.sfo_size);
                    from.keystone=sys_file(&p->sys[i],"keystone",&from.keystone_size);
                    if(pscloud_create_slot(&batch,home,system_root,root,user,title,p->slots[i],p->capacity[i],&from,&why)) {
                        if(outcome)strcpy(outcome->errors[outcome->failed++],p->slots[i]);
                        if(batch.stopped||!skip_missing) {refuse("Slot %s could not be created: %s",p->slots[i],why);goto done;}
                        pscloud_log("WARN","Slot %s not created (%s)",p->slots[i],why);
                        continue;
                    }
                    strcpy(created[created_count++],p->slots[i]);
                } else {
                    if(!skip_missing) {refuse("This profile has no save slot %s; play further to create it or skip missing slots",p->slots[i]);goto done;}
                    if(outcome)strcpy(outcome->omitted[outcome->skipped++],p->slots[i]);
                    pscloud_log("WARN","Receiver has no slot %s; skipped by request",p->slots[i]);continue;
                }
            }
            if(kept!=i) {memcpy(p->slots[kept],p->slots[i],sizeof p->slots[0]);p->capacity[kept]=p->capacity[i];p->entries[kept+1]=p->entries[i+1];p->sys[kept]=p->sys[i];}
            kept++;
        }
        if(mode==1&&!kept&&create_missing) {pscloud_log("INFO","Every slot in this package is new here; they are created when the save is written");result=0;goto done;}
        if(!kept) {refuse("None of the package save slots could be written. No slots were restored");goto done;}
        p->count=kept;
    }
    size_t total=0;
    for(unsigned i=0;i<p->count;i++) {
        char name[80];snprintf(name,sizeof name,"sdimg_%s",p->slots[i]);original[i]=openat(source,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if(original[i]<0||fstat(original[i],&before[i])||!S_ISREG(before[i].st_mode)||before[i].st_nlink!=1||before[i].st_size<0x860||before[i].st_size>PSCLOUD_SHARE_LIMIT||pscloud_file_hash(original[i],baseline[i])) {refuse("Save slot %s could not be read safely",p->slots[i]);goto done;}
        /* A smaller receiver container is tried on the disposable copy; a payload that does not fit fails there. */
        if(mode&&(size_t)before[i].st_size<p->capacity[i])pscloud_log("WARN","Receiver slot %s is smaller than the source container; checking whether the data fits",p->slots[i]);
        if(!mode)p->capacity[i]=(size_t)before[i].st_size;
        total+=(size_t)before[i].st_size;if(total>PSCLOUD_SHARE_LIMIT)goto done;
    }
    if(edit) {
        char current[65];
        if(editor_inventory(source,p)||editor_revision(p,user,title,baseline,current)||
           (mode&&strcmp(edit,current))) {
            refuse("The save changed since you loaded this copy. Load the current save and review your edits again");
            goto done;
        }
        if(!mode)memcpy(edit,current,sizeof current);
    }
    if(pscloud_random_id(id))goto done;
    snprintf(stage_name,sizeof stage_name,"portable-stage-%s",id);if(mkdirat(parent,stage_name,0700))goto done;
    stage=openat(parent,stage_name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);if(stage<0)goto done;snprintf(stage_path,sizeof stage_path,"%s/%s",root,stage_name);
    for(unsigned i=0;i<p->count;i++) {
        char image[1800],name[64];snprintf(name,sizeof name,"before-%u.img",i);
        int out=openat(stage,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);int bad=out<0||lseek(original[i],0,SEEK_SET)<0||pscloud_copy_image(original[i],out);if(out>=0)close(out);if(bad)goto done;
        snprintf(name,sizeof name,"image-%u.img",i);out=openat(stage,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);bad=out<0||lseek(original[i],0,SEEK_SET)<0||pscloud_copy_image(original[i],out);if(out>=0)close(out);if(bad)goto done;
        snprintf(image,sizeof image,"%s/%s",stage_path,name);snprintf(name,sizeof name,"mount-%u",i);if(mkdirat(stage,name,0700))goto done;snprintf(mount,sizeof mount,"%s/%s",stage_path,name);
        if(write_bytes(parent,".mount-active",(const unsigned char *)mount,strlen(mount)))goto done;
        marker=1;attempted=0;unmounted=0;if(fsync(parent)||pscloud_mount_begin(&state))goto done;attempted=1;if(pscloud_mount_copy(&state,image,mount))goto done;
        const char *payload=mount;
#ifdef PSCLOUD_HOST_TEST
        /* A host fixture stands in for a mounted image. Tests that load again
         * after a check can give its disposable mount a separate directory. */
        char fixture[1800];
        const char *fixtures=mode==1?getenv("PSCLOUD_TEST_CHECK_PAYLOADS"):NULL;
        if(!fixtures)fixtures=getenv("PSCLOUD_TEST_GENERIC_PAYLOADS");
        if(fixtures) {snprintf(fixture,sizeof fixture,"%s/%s",fixtures,p->slots[i]);payload=fixture;}
#endif
        int dir=pscloud_open_directory(payload);struct pscloud_save_meta meta;char metadata[65],after[65];
        bad=dir<0||metadata_read(dir,title,p->slots[i],&meta,metadata);
        if(bad)refuse("Save slot %s metadata does not belong to this game and profile",p->slots[i]);
        if(!bad&&meta.account_size&&first.account_size&&(meta.account_size!=first.account_size||memcmp(meta.account,first.account,meta.account_size))) {bad=1;refuse("Save slot %s belongs to a different account than the other slots",p->slots[i]);}
        if(!bad&&meta.account_size&&!first.account_size)first=meta;
        if(!bad&&mode&&extract_payload(dir,&p->entries[i+1])) {bad=1;refuse("Slot %s data could not be written into this console's save container (too large or unsafe)",p->slots[i]);}
        if(!bad&&mode&&(metadata_read(dir,title,p->slots[i],&meta,after)||strcmp(metadata,after))) {bad=1;refuse("Slot %s metadata changed during import; nothing was replaced",p->slots[i]);}
        if(!bad&&!mode) {unsigned files=0;unsigned long long bytes=0;snprintf(path,sizeof path,"%s/slot-%u.zip",stage_path,i);bad=pscloud_zip_export(dir,path,&files,&bytes);if(bad)refuse("Slot %s could not be exported",p->slots[i]);}
        if(!bad&&!mode) {
            /* The slot's sce_sys travels too, so a console that never had this game can create the slot. */
            int sys=openat(dir,"sce_sys",O_RDONLY|O_DIRECTORY|O_NOFOLLOW);unsigned files=0;unsigned long long bytes=0;
            snprintf(path,sizeof path,"%s/sys-%u.zip",stage_path,i);
            if(sys<0)bad=1;
            else {bad=pscloud_zip_export(sys,path,&files,&bytes);close(sys);}
            if(bad)refuse("Slot %s metadata could not be exported",p->slots[i]);
        }
        if(dir>=0)close(dir);
        if(bad)goto done;
        if(pscloud_mount_end(&state,mount))goto done;
        unmounted=1;if(pscloud_mount_leave(&state))goto done;
        if(unlinkat(parent,".mount-active",0)||fsync(parent))goto done;
        marker=0;
        int copy=open(image,O_RDONLY|O_NOFOLLOW);unsigned char a[0x60],b[0x60];bad=copy<0||pread(original[i],a,sizeof a,0x800)!=(ssize_t)sizeof a||pread(copy,b,sizeof b,0x800)!=(ssize_t)sizeof b||memcmp(a,b,sizeof a);if(copy>=0)close(copy);if(bad)goto done;
    }
    for(unsigned i=0;i<p->count;i++) {
        char hash[65],name[80];struct stat current;snprintf(name,sizeof name,"sdimg_%s",p->slots[i]);
        if(fstatat(source,name,&current,AT_SYMLINK_NOFOLLOW)||current.st_ino!=before[i].st_ino||current.st_dev!=before[i].st_dev||pscloud_file_hash(original[i],hash)||strcmp(hash,baseline[i])) {refuse("The game saved while PSCloud was reading slot %s; try again in a moment",p->slots[i]);goto done;}
    }
    if(!mode) {
        char manifest[30000];int length=snprintf(manifest,sizeof manifest,"FORMAT=PSCLOUD_PORTABLE_GAME_V2\nTITLE=%s\nSOURCE_FIRMWARE=%08x\nGAME_VERSION=%s\nSLOTS=%u\n",title,fw,version,p->count);
        char names[2*SLOTS+1][64];const char *ordered[2*SLOTS+1];strcpy(names[0],"manifest.txt");ordered[0]=names[0];
        for(unsigned i=0;i<p->count;i++) {char hash[65];snprintf(names[i+1],sizeof names[i+1],"slot-%u.zip",i);ordered[i+1]=names[i+1];int fd=openat(stage,names[i+1],O_RDONLY|O_NOFOLLOW);int bad=fd<0||pscloud_file_hash(fd,hash);if(fd>=0)close(fd);if(bad)goto done;
            int n=snprintf(manifest+length,sizeof manifest-(size_t)length,"SLOT=%u:%s:%zu:%s\n",i,p->slots[i],p->capacity[i],hash);if(n<0||(size_t)n>=sizeof manifest-(size_t)length)goto done;length+=n;}
        for(unsigned i=0;i<p->count;i++) {char hash[65];snprintf(names[p->count+1+i],sizeof names[0],"sys-%u.zip",i);ordered[p->count+1+i]=names[p->count+1+i];int fd=openat(stage,names[p->count+1+i],O_RDONLY|O_NOFOLLOW);int bad=fd<0||pscloud_file_hash(fd,hash);if(fd>=0)close(fd);if(bad)goto done;
            int n=snprintf(manifest+length,sizeof manifest-(size_t)length,"SYS=%u:%s\n",i,hash);if(n<0||(size_t)n>=sizeof manifest-(size_t)length)goto done;length+=n;}
        if(write_bytes(stage,"manifest.txt",(const unsigned char *)manifest,(size_t)length))goto done;
        (void)mkdirat(parent,"share",0700);
        int share_directory=openat(parent,"share",O_RDONLY|O_DIRECTORY|O_NOFOLLOW);struct stat share_stat;
        int directory_bad=share_directory<0||fstat(share_directory,&share_stat)||!S_ISDIR(share_stat.st_mode);
        if(share_directory>=0)close(share_directory);
        if(directory_bad)goto done;
        snprintf(published,128,"portable-%s-%s.zip",title,id);snprintf(path,sizeof path,"%s/share/%s",root,published);unsigned files=0;unsigned long long bytes=0;
        if(pscloud_zip_export_named(stage,path,ordered,2*p->count+1,&files,&bytes))goto done;
        int fd=open(path,O_RDONLY|O_NOFOLLOW);struct stat st;int bad=fd<0||fstat(fd,&st)||st.st_size>PSCLOUD_SHARE_LIMIT||pscloud_file_hash(fd,checksum);if(fd>=0)close(fd);if(bad) {published[0]=0;goto done;}
        unsigned char *verified=NULL;size_t verified_size=0;char directory[1400];snprintf(directory,sizeof directory,"%s/share",root);
        int share=pscloud_open_directory(directory);bad=share<0||pscloud_read_archive(share,published,&verified,&verified_size)||pscloud_share_validate(verified,verified_size,title);
        if(share>=0)close(share);
        free(verified);if(bad) {published[0]=0;goto done;}
    }
    if(edit&&editor_inventory(source,p)) {
        refuse("The save slots changed during staging. Load the current save again");
        goto done;
    }
    if(mode==2&&options&&options->source_current&&
       (!options->sync_file||!options->source_current(user,title,options->sync_file,checksum))) {
        refuse("The checked sync source changed during staging. Compare the saves again");
        goto done;
    }
    if(mode==2&&commit(parent,source,stage,p,before,baseline,id,stage_path,user,title,checksum)) {if(!*share_error)refuse("Live replacement stopped. Check Activity and the rollback files before retrying");goto done;}
    if(mode==2&&outcome) {
        outcome->written=p->count;
        for(unsigned i=0;i<p->count;i++)strcpy(outcome->committed[i],p->slots[i]);
    }
    if(mode==2&&!marker&&!state.mounted)retain_rollback(parent,stage,stage_name,p,user,title,id,stage_path,sizeof stage_path);
    pscloud_log("EVENT",mode==2?"GENERIC_RESTORE_COMMITTED=yes; rollback=%s":"LIVE_SAVES_UNCHANGED=yes; generic sharing passed; stage=%s",stage_path);result=0;
    /* Games are not yet confirmed to accept a slot PSCloud created, so say what to do if one is refused. */
    for(unsigned i=0;mode==2&&i<created_count;i++)
        pscloud_log("WARN","Slot %s was created by PSCloud. If the game says this save is corrupted, delete it in Settings > Saved Data, start the game once in this profile so the game creates the slot, then import again",created[i]);
    if(mode!=2&&!marker&&!state.mounted&&!state.credentials_saved)discard_completed_stage(parent,stage,stage_name,p->count,!mode);
done:
    if(state.mounted) {if(pscloud_mount_end(&state,mount))result=-1;else unmounted=1;}
    /* Slots made for this import go away again when it did not complete. */
    if(result&&!state.mounted)for(unsigned i=0;i<created_count;i++)(void)pscloud_remove_created_slot(home,system_root,user,title,created[i]);
    if(pscloud_mount_leave(&state))result=-1;
    if(marker&&(!attempted||unmounted)&&!state.mounted&&!state.credentials_saved&&parent>=0) {if(unlinkat(parent,".mount-active",0)||fsync(parent))result=-1;}
    for(unsigned i=0;i<SLOTS;i++)if(original[i]>=0)close(original[i]);
    if(stage>=0)close(stage);
    if(source>=0)close(source);
    if(lock>=0)close(lock);
    if(parent>=0)close(parent);
    free(p);return result;
}
