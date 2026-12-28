#ifndef MP_COMIC_CUES_H
#define MP_COMIC_CUES_H

#include <string.h>

// These pages lead into a cutscene that speaks their last caption. The original
// first shows a variant without it ("<name>cine") and turns that page before
// the recording gets there. The full page is only for rereading later.
// The times are the lengths of the variants' page animations.
typedef struct { const char *name; unsigned ms; } ComicCue;
static const ComicCue comic_cues[]={
    {"p1l0a_005",7600},{"p1l1a_004",6600},{"p1l1b_002",11800},{"p1l2a_005",5100},
    {"p1l2b_002",5600},{"p1l3a_004",4600},{"p1l3b_002",5100},{"p1l4a_003",8500},
    {"p1l5a_003",11500},{"p1l5b_002",12100},{"p2l0a_006",12100},{"p2l1a_006",9600},
    {"p2l2a_006",13400},{"p2l3a_004",9700},{"p2l4a_005",4400},{"p3l1a_003",13600},
    {"p3l2a_005",8100},{"p3l3a_002",9700},{"p3l4a_006",4600},{"p3l5a_005",5700},
    {"p3l5b_002",6400},{"p3l6a_004",15300}};

// How long the page plays before its cutscene takes over, 0 for all others.
static inline unsigned comic_cue_ms(const char *name){
    for(unsigned i=0;i<sizeof comic_cues/sizeof *comic_cues;i++)
        if(!strcmp(comic_cues[i].name,name))return comic_cues[i].ms;
    return 0;
}
#endif
