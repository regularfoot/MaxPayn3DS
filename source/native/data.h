#ifndef MP_DATA_H
#define MP_DATA_H
#include <stdbool.h>
// The game's data lies beside the program: /3ds/maxpayne/pc/ or xbox/, each
// with basic.dat (menus, Max, basic sounds), campaign/ and its own saves.
// DATA_OWN is the older layout: everything in or beside maxpayne.3dsx.
typedef enum { DATA_PC,DATA_XBOX,DATA_OWN } DataVersion;
enum { DATA_BOTH=(1<<DATA_PC)|(1<<DATA_XBOX) };
// One bit per version that is complete and in the program's language.
unsigned data_find(void);
bool data_open(DataVersion version);
void data_close(void);
// The version played last.
DataVersion data_last(DataVersion otherwise);
void data_remember(DataVersion version);
// Copies the saves that belong to this version from the shared folder, once.
void data_import_saves(DataVersion version,void (*begin)(void));
#endif
