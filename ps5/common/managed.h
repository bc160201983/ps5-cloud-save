#ifndef PSCLOUD_MANAGED_H
#define PSCLOUD_MANAGED_H
#include "snapshot.h"
int pscloud_random_id(char id[33]);
int pscloud_copy_image(int source,int destination);
int pscloud_no_foreign_mount(void);
/* 1 running, 0 closed, -1 unknown. NULL target asks about any game. */
int pscloud_game_status(const char *target,char current[16]);
/* NULL only when replacement is safe. Check before staging and immediately before commit. */
const char *pscloud_restore_blocked(int committing);
int pscloud_active_marker(int parent);
/* Clears a .mount-active left by an interrupted read of a disposable save copy. */
int pscloud_recover_copy_marker(int parent);
/* Selected identity must come from a verified cloud commit. Caller confirms closure. */
int pscloud_managed_restore(const char *home,const char *root,const struct pscloud_snapshot *s,const char *archive);
#endif
