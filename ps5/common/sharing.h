#ifndef PSCLOUD_SHARING_H
#define PSCLOUD_SHARING_H
#include <stddef.h>
#define PSCLOUD_SHARE_LIMIT (512U*1024U*1024U)
#define PSCLOUD_SHARE_SLOTS 128
struct pscloud_share_result {
    unsigned written,skipped,failed;
    char committed[PSCLOUD_SHARE_SLOTS][64];
    char omitted[PSCLOUD_SHARE_SLOTS][64];
    char errors[PSCLOUD_SHARE_SLOTS][64];
};
/* Optional behavior; NULL means the strict defaults (all slots, exact version,
 * every package slot must exist on the receiver). */
struct pscloud_share_options {
    const char *only;   /* export: comma-separated slot names, NULL/empty = all */
    int allow_version;  /* check/restore: accept a package from an older or unknown game version */
    int skip_missing;   /* check/restore: skip package slots the receiver profile does not have */
    int create_missing; /* restore: create package slots the profile lacks (check: they are skipped) */
    int not_installed;  /* check/restore: the game is not installed here; write without a version check */
    const char *into;   /* check/restore: "SOURCE=TARGET,..." puts a package slot into an existing slot with another name */
    int live;           /* export only: the game may be running; a copy of each save file is read */
    const char *system_root; /* "" on the PS5; tests point it at a folder (save list database) */
    struct pscloud_share_result *result; /* optional per-slot outcome for a live restore */
    const char *sync_file;
    int (*source_current)(const char *user,const char *title,const char *file,const char *sha);
    /* Save editor only. The caller provides 65 bytes. Export fills the revision.
     * Both the staged check and the final restore require the same revision. */
    char *edit_revision;
};
/* Generic decrypted, multi-slot format; distinct from same-console backups.
 * mode: 0 export, 1 staged check, 2 explicitly confirmed live restore.
 * Export of a game that is not installed records GAME_VERSION=unknown.
 * Caller must establish game closure and require confirmation for mode 2. */
int pscloud_share_game(const char *home,const char *root,const char *appmeta,
                      const char *user,const char *title,int mode,
                      const unsigned char *archive,size_t size,
                      const struct pscloud_share_options *options,
                      char published[128],char checksum[65]);
int pscloud_share_validate(const unsigned char *archive,size_t size,const char *title);
/* For peer snapshots, require an exact one-to-one archive/slot-time match. */
int pscloud_share_validate_times(const unsigned char *archive,size_t size,const char *title,const char *times);
/* Reason for the last refusal (empty when none was recorded). */
const char *pscloud_share_error(void);
int pscloud_firmware_valid(unsigned fw);
#endif
