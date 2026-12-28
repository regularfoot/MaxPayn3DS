#ifndef MP_CAMPAIGN_FILE_H
#define MP_CAMPAIGN_FILE_H
#include <stdio.h>
// Where files are that the mounted resources do not contain.
extern const char *campaign_folder;
FILE *campaign_file(const char *relative);
#endif
