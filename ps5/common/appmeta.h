#ifndef PSCLOUD_APPMETA_H
#define PSCLOUD_APPMETA_H
#include <stddef.h>
#include <stdio.h>
int pscloud_title_valid(const char *title);
int pscloud_app_name(const char *metadata_root,const char *title,char *name,size_t max);
int pscloud_app_meta_dir(const char *metadata_root,const char *title,char *out,size_t max);
/* Name a game that is not installed by the title its saves agree on (save param.sfo MAINTITLE). */
int pscloud_save_title_name(const char *home,const char *user,const char *title,char *name,size_t max);
/* The PS5's own labels for one save slot (param.sfo MAINTITLE, SUBTITLE, DETAIL). */
int pscloud_save_slot_info(const char *home,const char *user,const char *title,const char *slot,char *main,size_t main_max,char *sub,size_t sub_max,char *detail,size_t detail_max);
typedef void (*pscloud_label_fn)(void *ctx,const char *title,const char *name);
void pscloud_save_db_labels(const char *path,pscloud_label_fn visitor,void *ctx);
/* When the game last saved each slot of a title, from the PS5's save database (read-only). */
struct pscloud_db_slot {char slot[64];long long saved;};
int pscloud_save_db_times(const char *path,const char *title,struct pscloud_db_slot *out,int max);
/* Diagnostic: write the save database's layout and its first rows (of one title, or any when NULL) to out (read-only). */
int pscloud_save_db_describe(const char *path,const char *title,int rows,FILE *out);
int pscloud_app_version(const char *metadata_root,const char *title,char *version,size_t max);
#endif
