#include "localization.h"
#include "campaign_file.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Two captions as older versions converted them on Windows.
FILE *campaign_file(const char *name){
    static const char data[]="MPT1\2\0\0\0\x0c\0\0\0" "a\0one\r\0" "b1\0\r";
    (void)name;FILE *f=tmpfile();assert(f && fwrite(data,sizeof data,1,f)==1);rewind(f);return f;
}
int main(void){
    char out[16];
    assert(localization_open());
    localization_read("a",out,sizeof out);assert(!strcmp(out,"one"));
    localization_read("b1",out,sizeof out);assert(!*out);
    const char *key=localization_key_for_saved_text("one\r",sizeof out); // from an older save
    assert(key && !strcmp(key,"a"));
    key=localization_key_for_saved_text("one",sizeof out);assert(key && !strcmp(key,"a"));
    localization_close();puts("captions drop the line endings of Windows");return 0;
}
