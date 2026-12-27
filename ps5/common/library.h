#ifndef PSCLOUD_LIBRARY_H
#define PSCLOUD_LIBRARY_H
#include <stddef.h>
struct pscloud_game {
    char user[17],title[10],name[256],custom[128];
    char (*slots)[64];
    size_t count;
    int installed,name_conflict,uploaded;
    long long last_backup;
};
struct pscloud_library {struct pscloud_game *games;size_t count;};
int pscloud_library_scan(struct pscloud_library *lib,const char *home,const char *profile,const char *title);
void pscloud_library_describe(struct pscloud_game *games,size_t count,const char *home,
                              const char *root,const char *appmeta,const char *system_root);
void pscloud_library_free(struct pscloud_library *lib);
#endif
