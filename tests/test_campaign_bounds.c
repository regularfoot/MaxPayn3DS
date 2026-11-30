#include <assert.h>
#include "../source/native/campaign_bounds.c"

CampaignProp campaign_props[CAMPAIGN_PROPS];
FILE *campaign_file(const char *name){(void)name;return NULL;}

int main(void){
    Bounds sensor={.room=4,.prop=51,.lo={-4.625f,1.5f,-4.375f},.hi={-1.875f,1.5f,1.375f}};
    by_prop[51]=&sensor;campaign_props[51].solid=true;
    // A zero-thickness floor detector must fire when Max lands on it.
    Point center={-3.75f,1.5f+.9f,-.5f};
    assert(campaign_bounds_character(51,center,1.65f));
    assert(campaign_bounds_character(51,center,.95f));
    center.y+=.01f;
    assert(!campaign_bounds_character(51,center,1.65f));
    center.y-=.02f;
    assert(campaign_bounds_character(51,center,1.65f));
    campaign_props[51].solid=false;
    assert(!campaign_bounds_character(51,center,1.65f));
    puts("Standing and crouched landing contacts reach thin floor sensors.");
    return 0;
}
