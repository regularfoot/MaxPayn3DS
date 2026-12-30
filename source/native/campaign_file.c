#include "campaign_file.h"
#include <string.h>
FILE *campaign_file(const char *relative) {
    if(!relative || !*relative || relative[0]=='/' || strstr(relative,"..") || strchr(relative,':')) return NULL;
    const char *roots[]={"romfs:/campaign/","sdmc:/3ds/maxpayne/campaign/"};
    char path[192];
    for(unsigned i=0;i<sizeof roots/sizeof roots[0];i++) {
        if(snprintf(path,sizeof path,"%s%s",roots[i],relative)>=(int)sizeof path)return NULL;
        FILE *file=fopen(path,"rb");
        if(file){
            // newlib sizes the buffer from the file system's block, and then
            // sends one SD request per kilobyte or less, even for large reads.
            setvbuf(file,NULL,_IOFBF,16*1024);
            return file;
        }
    }
    return NULL;
}
