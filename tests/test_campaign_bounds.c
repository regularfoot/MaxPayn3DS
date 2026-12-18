#include <assert.h>
#include "../source/native/campaign_bounds.c"

CampaignProp campaign_props[CAMPAIGN_PROPS];
static const char *directory;
FILE *campaign_file(const char *name){
    char path[1024];
    if(!directory || snprintf(path,sizeof path,"%s/%s",directory,name)>=(int)sizeof path)return NULL;
    return fopen(path,"rb");
}

static void test_footprints(void){
    // A triangular prism, then the same detector after a quarter turn.
    Bounds prism={.prop=1,.count=2,.lo={0,0,0},.hi={4,2,4}};
    Face caps[]={{{0,0,0},{0,0,4},{4,0,0}},{{4,2,0},{0,2,4},{0,2,0}}};
    faces=caps;by_prop[1]=&prism;
    campaign_props[1]=(CampaignProp){.solid=true};
    assert(has_footprint(&prism));
    assert(!campaign_bounds_character(1,(Point){3,.9f,3},1.65f));
    assert(campaign_bounds_character(1,(Point){2,.9f,2.3f},1.65f));
    assert(!campaign_bounds_character(1,(Point){2,.9f,2.4f},1.65f));
    assert(campaign_bounds_capsule(1,(Point){2,0,2.1f},.2f,.09f));
    assert(!campaign_bounds_capsule(1,(Point){2,0,2.3f},.2f,.09f));
    // At the top rim the rounded capsule end has less horizontal reach.
    assert(campaign_bounds_character(1,(Point){1,2.9f,1},.95f));
    assert(!campaign_bounds_character(1,(Point){2,2.9f,2.3f},.95f));
    campaign_props[1]=(CampaignProp){.solid=true,.moved=true,
        .matrix={0,0,-1,0,1,0,1,0,0,10,3,2}};
    assert(campaign_bounds_character(1,(Point){11,3.9f,1},1.65f));
    assert(!campaign_bounds_character(1,(Point){13,3.9f,-1},1.65f));
    // Different outlines of equal area, slopes and incomplete floor data
    // must retain the conservative box check.
    caps[1].c=(Point){4,2,4};assert(!has_footprint(&prism));
    caps[1].c=(Point){0,1,0};assert(!has_footprint(&prism));
    prism.count=1;assert(!has_footprint(&prism));
    prism.hi.y=0;assert(has_footprint(&prism));
    campaign_props[1].moved=false;
    assert(campaign_bounds_character(1,(Point){1,.9f,1},.95f));
    assert(!campaign_bounds_character(1,(Point){3,.9f,3},.95f));
    faces=NULL;by_prop[1]=NULL;contact_shape[1]=UNCHECKED;
}

static void test_campaign_sensors(void){
    // Each outside point is inside the old box. Check diagonal, concave,
    // zero-thickness and differently triangulated sensors across all parts.
    const struct {const char *stage;unsigned prop;Point outside,inside;} cases[]={
        {"p1_l3b-3",4,{2.4f,0,1},{3.25f,0,-.44f}},
        {"p2_l2b-1",2,{41,-2.85f,-39},{20,-2.85f,0}},
        {"p2_l3-1",26,{0,-2,0},{0,-2,5.5f}},
        {"p2_l3-2",7,{-6.9f,-1,-.5f},{-5.25f,-1,-.5f}},
        {"p2_l3-2",7,{-6.9f,-1,-.5f},{-6.9f,-1,1.75f}},
        {"p3_l7-2",17,{9.5f,-8,21},{7.5f,-8,27}}
    };
    for(unsigned i=0;i<sizeof cases/sizeof cases[0];i++){
        unsigned prop=cases[i].prop;
        assert(campaign_bounds_open(cases[i].stage));
        campaign_props[prop]=(CampaignProp){.solid=true};
        assert(campaign_bounds_overlap(prop,cases[i].outside,0) || by_prop[prop]->lo.y==by_prop[prop]->hi.y);
        assert(!campaign_bounds_character(prop,cases[i].outside,1.65f));
        assert(campaign_bounds_character(prop,cases[i].inside,1.65f));
        assert(campaign_bounds_character(prop,cases[i].inside,.95f));
        campaign_bounds_close();
    }
    puts("Campaign contact footprints verified across all three parts.");
}

static void test_tripwires(void){
    // Inside the broad-phase box but clear of the actual beam, then on it.
    // The first point was a lethal false contact leaving the lab lift.
    const struct {const char *stage;unsigned prop;Point clear,hit;} cases[]={
        {"p3_l3-3",77,{-9.69f,-2.5f,7.47f},{-7.17f,-2.5f,7.47f}},
        {"p3_l3-3",79,{-9.1f,-2.5f,4.2f},{-5.84f,-2.5f,4.2f}},
        {"p3_l3-3",116,{-6.f,-2.5f,-.8f},{-9.9f,-2.5f,-.8f}},
        {"p3_l3-3",24,{-1.f,.0f,-1.f},{1.17f,.0f,-2.59f}},
        {"p3_l5b-2",44,{-2.f,-6.5f,-.9f},{1.76f,-6.5f,-1.54f}},
        {"p3_l5b-3",14,{12.74f,-6.5f,-.55f},{12.74f,-6.5f,-1.26f}},
        // Slanted upwards in the vertical plane. The low end hits a
        // standing actor, but he can walk under the high end.
        {"p3_l3-3",67,{6.f,-2.5f,-1.97f},{0,-2.5f,-1.97f}}
    };
    for(unsigned i=0;i<sizeof cases/sizeof cases[0];i++){
        unsigned prop=cases[i].prop;
        assert(campaign_bounds_open(cases[i].stage));
        campaign_props[prop]=(CampaignProp){.solid=true};
        assert(!campaign_bounds_capsule(prop,cases[i].clear,1.65f,.22f));
        assert(campaign_bounds_capsule(prop,cases[i].hit,1.65f,.22f));
        assert(!campaign_bounds_capsule(prop,cases[i].clear,.95f,.22f));
        campaign_bounds_close();
    }
}

int main(int argc,char **argv){
    test_footprints();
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
    // The same contact used by corpses and pickups follows translation and
    // rotation, including a support drawn through a neighbouring room.
    campaign_props[7]=(CampaignProp){.solid=true,.moved=true,
        .matrix={1,0,0,0,1,0,0,0,1,2,1,-3}};
    Point feet={3,1,-3};PlatformContact contact=campaign_platform_contact(7,feet);
    const float turned[]={0,0,-1,0,1,0,1,0,0,5,2,4};
    memcpy(campaign_props[7].matrix,turned,sizeof turned);
    campaign_ride(contact,&feet);
    assert(feet.x==5 && feet.y==2 && feet.z==3);
    const float placement[]={1,0,0,0,1,0,0,0,1,-4,1,7};
    feet=(Point){1,3,10};contact=campaign_platform_placed(7,feet,placement);
    campaign_props[7].matrix[9]+=3;campaign_ride(contact,&feet);
    assert(feet.x==4 && feet.y==3 && feet.z==10);
    contact=campaign_platform_placed(7,feet,placement);campaign_props[7].hidden=true;
    campaign_props[7].matrix[10]+=2;campaign_ride(contact,&feet);
    assert(feet.x==4 && feet.y==3 && feet.z==10);
    puts("Standing and crouched landing contacts reach thin floor sensors.");
    if(argc==2){directory=argv[1];test_campaign_sensors();test_tripwires();}
    return 0;
}
