#ifndef MP_SAVE_H
#define MP_SAVE_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
enum { SAVE_COUNT=13,SAVE_TRAINING=13,SAVE_BONUS=14,SAVE_DATA_LIMIT=384*1024 };
typedef struct {
    char tag[4],stage[32],room[48];
    uint32_t generation,signature,bytes,crc;
} SaveHeader;
// Saves of one version of the game. Unlocked modes, race times and settings
// always stay in the shared folder.
#define SAVE_SHARED "sdmc:/3ds/maxpayne"
extern const char *save_folder;
// Copies intact saves that belong to this version from the shared folder. Never
// replaces a save, never touches the originals, and does it only once.
void save_import(bool (*belongs)(const SaveHeader *header),void (*begin)(void));
uint32_t save_hash(const void *data,size_t size);
bool save_race_time(unsigned seconds,unsigned *best);
unsigned save_unlocked_modes(void);
bool save_unlock_mode(unsigned mode);
bool save_completed(void);
bool save_completion(void);
bool save_info(unsigned slot,SaveHeader *header);
// Includes payload verification and the same fallback selection as save_read.
bool save_loadable_info(unsigned slot,SaveHeader *header);
// For menu labels only. The loader always rechecks the data on disk.
bool save_menu_info(unsigned slot,SaveHeader *header);
bool save_loadable(unsigned slot);
unsigned save_autosave_slot(const char *stage);
void save_begin_run(void);
// Most recent intact save actually loaded or written in this run for the mode.
int save_latest(unsigned automatic_slot);
void *save_read(unsigned slot,SaveHeader *header);
bool save_write(unsigned slot,const char *stage,const char *room,uint32_t signature,const void *data,size_t size);
#endif
