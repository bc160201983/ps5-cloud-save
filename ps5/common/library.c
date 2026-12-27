/* Build an index of complete profile/title groups before applying page limits.
 * Display labels are never used to identify files or restore destinations. */
#ifndef __FreeBSD__
#define _POSIX_C_SOURCE 200809L
#endif
#include "library.h"
#include "restore.h"
#include "snapshot.h"
#include "appmeta.h"
#include <sys/stat.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

static int order_game(const void *a,const void *b) {
    const struct pscloud_game *x=a,*y=b;
    int profile=strcmp(x->user,y->user);
    return profile?profile:strcmp(x->title,y->title);
}
static int order_slot(const void *a,const void *b) {return strcmp(a,b);}
static int get_slots(int parent,struct pscloud_game *game) {
    int fd=openat(parent,game->title,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(fd<0)return errno==ENOENT||errno==ENOTDIR||errno==ELOOP?0:-1;
    DIR *dir=fdopendir(fd);if(!dir) {close(fd);return -1;}
    size_t capacity=0;int bad=0;
    for(;;) {
        errno=0;struct dirent *e=readdir(dir);
        if(!e) {if(errno)bad=1;break;}
        if(strncmp(e->d_name,"sdimg_",6)||!strncmp(e->d_name,"sdimg_sce_bu_",13))continue;
        const char *name=e->d_name+6;size_t n=strlen(name);
        if(!n||n>63||strspn(name,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")!=n)continue;
        struct stat st;
        if(fstatat(fd,e->d_name,&st,AT_SYMLINK_NOFOLLOW)||!S_ISREG(st.st_mode))continue;
        if(game->count==capacity) {
            capacity=capacity?capacity*2:8;
            void *next=realloc(game->slots,capacity*sizeof *game->slots);
            if(!next) {bad=1;break;}
            game->slots=next;
        }
        memcpy(game->slots[game->count++],name,n+1);
    }
    closedir(dir);
    if(game->count>1)qsort(game->slots,game->count,sizeof *game->slots,order_slot);
    return bad?-1:0;
}
void pscloud_library_free(struct pscloud_library *lib) {
    for(size_t i=0;i<lib->count;i++)free(lib->games[i].slots);
    free(lib->games);lib->games=NULL;lib->count=0;
}
int pscloud_library_scan(struct pscloud_library *lib,const char *home,const char *profile,const char *title) {
    memset(lib,0,sizeof *lib);
    int fd=pscloud_open_directory(home);if(fd<0)return -1;
    DIR *users=fdopendir(fd);if(!users) {close(fd);return -1;}
    size_t capacity=0;int bad=0;
    while(!bad) {
        errno=0;struct dirent *u=readdir(users);
        if(!u) {if(errno)bad=1;break;}
        size_t n=strlen(u->d_name);
        if(!n||n>16||strspn(u->d_name,"0123456789abcdef")!=n||(*profile&&strcmp(profile,u->d_name)))continue;
        char path[1400];snprintf(path,sizeof path,"%s/%s/savedata_prospero",home,u->d_name);
        int sub=pscloud_open_directory(path);if(sub<0)continue;
        DIR *titles=fdopendir(sub);if(!titles) {close(sub);bad=1;break;}
        while(!bad) {
            errno=0;struct dirent *t=readdir(titles);
            if(!t) {if(errno)bad=1;break;}
            if(!pscloud_title_valid(t->d_name)||(*title&&strcmp(title,t->d_name)))continue;
            struct pscloud_game g={0};
            memcpy(g.user,u->d_name,n+1);memcpy(g.title,t->d_name,10);
            if(get_slots(sub,&g)) {free(g.slots);bad=1;break;}
            if(!g.count) {free(g.slots);continue;}
            if(lib->count==capacity) {
                capacity=capacity?capacity*2:32;
                void *next=realloc(lib->games,capacity*sizeof *lib->games);
                if(!next) {free(g.slots);bad=1;break;}
                lib->games=next;
            }
            lib->games[lib->count++]=g;
        }
        closedir(titles);
    }
    closedir(users);
    if(bad) {pscloud_library_free(lib);return -1;}
    if(lib->count>1)qsort(lib->games,lib->count,sizeof *lib->games,order_game);
    return 0;
}
/* Read only identity sidecars and file metadata. This is a list of known local
 * backups and last upload state, not a cloud availability or integrity check. */
static void local_backups(struct pscloud_game *games,size_t count,const char *root) {
    char path[1400];snprintf(path,sizeof path,"%s/spool",root);
    int fd=pscloud_open_directory(path);if(fd<0)return;
    DIR *dir=fdopendir(fd);if(!dir) {close(fd);return;}
    struct dirent *e;
    while((e=readdir(dir))) {
        size_t n=strlen(e->d_name);
        if(n<14||n>=140||strcmp(e->d_name+n-13,".zip.identity"))continue;
        struct pscloud_snapshot s;
        if(pscloud_snapshot_read(fd,e->d_name,&s))continue;
        struct pscloud_game key={0};strcpy(key.user,s.user);strcpy(key.title,s.title);
        struct pscloud_game *g=bsearch(&key,games,count,sizeof *games,order_game);
        if(!g||g->last_backup>s.created)continue;
        char file[160];struct stat st;
        snprintf(file,sizeof file,"%.*s.ready",(int)n-9,e->d_name);
        int uploaded=fstatat(fd,file,&st,AT_SYMLINK_NOFOLLOW)!=0;
        if(uploaded) {
            snprintf(file,sizeof file,"%.*s.sent",(int)n-9,e->d_name);
            if(fstatat(fd,file,&st,AT_SYMLINK_NOFOLLOW))continue;
        }
        if(!S_ISREG(st.st_mode)||st.st_size<=0)continue;
        if(s.created>g->last_backup||!uploaded) {g->last_backup=s.created;g->uploaded=uploaded;}
    }
    closedir(dir);
}
static void custom_label(const char *root,struct pscloud_game *g) {
    char path[1400];snprintf(path,sizeof path,"%s/labels/%s",root,g->title);
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return;
    char name[128];ssize_t n=read(fd,name,sizeof name);close(fd);
    if(n<=0||(size_t)n>=sizeof name)return;
    for(ssize_t i=0;i<n;i++)if((unsigned char)name[i]<32)return;
    name[n]=0;strcpy(g->custom,name);
}
struct title_group {struct pscloud_game *games;size_t count;};
static void database_label(void *ctx,const char *title,const char *name) {
    struct title_group *group=ctx;
    for(size_t i=0;i<group->count;i++) {
        struct pscloud_game *g=&group->games[i];if(strcmp(title,g->title))continue;
        if(!g->name[0])snprintf(g->name,sizeof g->name,"%s",name);
        else if(strcmp(g->name,name))g->name_conflict=1;
        break;
    }
}
void pscloud_library_describe(struct pscloud_game *games,size_t count,const char *home,
                              const char *root,const char *appmeta,const char *system_root) {
    if(!count)return;
    local_backups(games,count,root);
    for(size_t start=0;start<count;) {
        size_t end=start+1;
        while(end<count&&!strcmp(games[start].user,games[end].user))end++;
        char db[1400];snprintf(db,sizeof db,"%s/system_data/savedata_prospero/%s/db/user/savedata.db",system_root,games[start].user);
        struct title_group group={games+start,end-start};
        pscloud_save_db_labels(db,database_label,&group);
        start=end;
    }
    for(size_t i=0;i<count;i++) {
        struct pscloud_game *g=&games[i];char name[256],meta[1400];
        g->installed=!pscloud_app_meta_dir(appmeta,g->title,meta,sizeof meta);
        pscloud_app_name(appmeta,g->title,name,sizeof name);
        if(!g->installed||!strcmp(name,g->title))pscloud_save_title_name(home,g->user,g->title,name,sizeof name);
        if(strcmp(name,g->title)||!g->name[0]||g->name_conflict)strcpy(g->name,name);
        custom_label(root,g);
    }
}
