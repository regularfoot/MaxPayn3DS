#include "../source/native/scene.h"
#include "../source/native/portal.h"
#include "../source/native/touch.h"
#include "../source/native/trigger_contact.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// A running jump retains its launch speed, including when the stick is released.
static void test_air_control_and_void(void){
    HorizontalVelocity run={0,5.25f},forward={0,1};
    HorizontalVelocity air=scene_air_velocity(run,forward,2.5f);
    assert(fabsf(air.z-5.25f)<.0001f);
    air=scene_air_velocity(run,(HorizontalVelocity){0},2.5f);
    assert(air.x==0 && air.z==run.z);
    air=scene_air_velocity(run,(HorizontalVelocity){1,0},2.5f);
    assert(air.x>0 && air.z>0 && hypotf(air.x,air.z)<=5.251f);
    air=scene_air_velocity((HorizontalVelocity){0},forward,2.5f);
    assert(air.x==0 && air.z==2.5f);
    const Triangle floors[]={
        {{-3,-25,-3},{0,-25,3},{3,-25,-3},1},
        {{-3,-21,-3},{0,-21,3},{3,-21,-3},1}
    };
    const uint8_t masks[]={SCENE_BODY,SCENE_SHOT};
    assert(scene_open_masks(floors,2,masks));
    Point roof={0,0,0};
    assert(!scene_fell_outside((Point){0,-13,0},roof));
    assert(scene_fell_outside((Point){4,-13,0},roof));
    assert(!scene_fell_outside((Point){4,-11,0},roof));
    assert(scene_fell_outside((Point){0,-26,0},roof));
    scene_close();
}

static bool skip_source(unsigned face,void *context){return face!=*(unsigned*)context;}
static void test_sight_blockers(void){
    // The first wall in the mesh is farther away. Cached obstruction tests
    // must not change projectile impacts, or outlive a moving/destructible door.
    Triangle faces[]={
        {{-2,-2,4},{2,-2,4},{0,2,4},0},
        {{-2,-2,1},{2,-2,1},{0,2,1},0}
    };
    uint8_t masks[]={SCENE_SHOT,SCENE_SHOT};
    Point from={0},dir={0,0,1};Hit hit;
    assert(scene_open_masks(faces,2,masks));
    assert(scene_trace_mask(from,dir,6,SCENE_SHOT,NULL));
    assert(scene_trace_mask(from,dir,6,SCENE_SHOT,&hit) && hit.face==1);
    assert(scene_trace_mask(from,dir,2,SCENE_SHOT,NULL));
    assert(!scene_trace_mask(from,dir,.5f,SCENE_SHOT,NULL));
    masks[1]=SCENE_BODY;
    assert(!scene_trace_mask(from,dir,2,SCENE_SHOT,NULL));
    assert(scene_trace_mask(from,dir,2,SCENE_BODY,NULL));
    faces[0].a.x+=4;faces[0].b.x+=4;faces[0].c.x+=4;scene_refit(0,1);
    assert(!scene_trace_mask(from,dir,6,SCENE_SHOT,NULL));
    assert(scene_trace_mask((Point){4,0,0},dir,6,SCENE_SHOT,NULL));
    scene_close();
    assert(!scene_trace_mask(from,dir,6,SCENE_SHOT,NULL));
}
static void test_emitter_collision(void){
    // Rejecting a source mesh must not shorten the ray or hide another wall
    // immediately behind it. Ordinary bullets must still hit the source.
    const Triangle faces[]={
        {{-1,-1,.1f},{1,-1,.1f},{0,1,.1f},0},
        {{-1,-1,.101f},{1,-1,.101f},{0,1,.101f},0}
    };
    assert(scene_open(faces,2));Hit hit;unsigned source=0;
    assert(scene_trace_mask((Point){0},(Point){0,0,1},1,SCENE_SHOT,&hit));
    assert(hit.face==0 && fabsf(hit.distance-.1f)<.00001f);
    assert(scene_trace_filtered((Point){0},(Point){0,0,1},1,SCENE_SHOT,&hit,skip_source,&source));
    assert(hit.face==1 && fabsf(hit.distance-.101f)<.00001f);
    scene_close();
}
static void test_script_camera(void){
    Camera c={0};
    Point eye={3,-4,2};
    // Camera_02 in the Part II prologue rolls 90 degrees. Its old right
    // vector was parallel to its up vector, collapsing camera-facing quads.
    scene_script_camera(&c,eye,(Point){0,0,1},(Point){-1,0,0});
    assert(c.eye.x==3 && c.eye.y==-4 && c.eye.z==2);
    assert(c.right.y==1 && c.up.x==-1 && c.forward.z==1);
    // Animation interpolation can skew and scale both matrix rows.
    scene_script_camera(&c,eye,(Point){0,0,2},(Point){-3,4,.2f});
    assert(fabsf(c.right.x-.8f)<1e-5f && fabsf(c.right.y-.6f)<1e-5f);
    assert(fabsf(c.up.x+.6f)<1e-5f && fabsf(c.up.y-.8f)<1e-5f && c.up.z==0);
    scene_script_camera(&c,eye,(Point){0,1,0},(Point){0,1,0});
    assert(c.forward.y==1 && fabsf(c.right.x)==1 && fabsf(c.up.z)==1);
}
static void test_pause_camera(void){
    assert(scene_open(NULL,0));
    for(unsigned crouch=0;crouch<2;crouch++){
        const Player player={.position={3,2,-4},.yaw=.6f,.pitch=.4f,.crouched=crouch};
        Camera entry={0};scene_camera(&entry,&player,0);Camera saved=entry;
        PauseCamera orbit;scene_pause_begin(&orbit,&entry,&player);
        Point start=entry.eye;
        scene_pause_step(&orbit,0,scene_trace);
        assert(!memcmp(&orbit.view,&saved,sizeof saved));
        for(unsigned frame=0;frame<1800;frame++){
            Camera before=orbit.view;
            scene_pause_step(&orbit,1.f/60,scene_trace);
            const Camera *c=&orbit.view;
            Point delta={orbit.pivot.x-c->eye.x,orbit.pivot.y-c->eye.y,orbit.pivot.z-c->eye.z};
            float length=hypotf(delta.x,hypotf(delta.y,delta.z));
            assert(length>1.85f && length<2.9f);
            assert(hypotf(c->eye.x-before.eye.x,hypotf(c->eye.y-before.eye.y,c->eye.z-before.eye.z))<.055f);
            assert(c->forward.x*before.forward.x+c->forward.y*before.forward.y+c->forward.z*before.forward.z>.999f);
            // Ease out of the shoulder view before centring the frozen pose.
            if(frame>=48)assert((delta.x*c->forward.x+delta.y*c->forward.y+delta.z*c->forward.z)/length>.999f);
            assert(fabsf(c->forward.x*c->right.x+c->forward.y*c->right.y+c->forward.z*c->right.z)<.0001f);
        }
        assert(hypotf(orbit.view.eye.x-start.x,orbit.view.eye.z-start.z)>.5f);
        assert(!memcmp(&entry,&saved,sizeof entry));
    }
    scene_close();
    // A full-height side wall stops the orbit; the camera must reverse without
    // crossing the wall, jumping to the opposite side or advancing the player.
    const Triangle wall[]={{{1,-5,-10},{1,8,-10},{1,8,10},0},{{1,-5,-10},{1,8,10},{1,-5,10},0}};
    assert(scene_open(wall,2));Player player={0};Camera entry={0};scene_camera(&entry,&player,0);
    PauseCamera orbit;scene_pause_begin(&orbit,&entry,&player);bool reversed=false;
    for(unsigned frame=0;frame<2400;frame++){
        Point previous=orbit.view.eye;float before=orbit.direction;
        scene_pause_step(&orbit,1.f/60,scene_trace);
        if(before!=orbit.direction)reversed=true;
        assert(orbit.view.eye.x<.91f);
        assert(hypotf(orbit.view.eye.x-previous.x,orbit.view.eye.z-previous.z)<.03f);
        assert(!player.position.x && !player.position.y && !player.position.z);
    }
    assert(reversed);scene_close();

    // In a narrow corridor the old full-radius requirement froze the view.
    const Triangle rear[]={{{-8,-4,-1.45f},{8,-4,-1.45f},{8,6,-1.45f},0},
                           {{-8,-4,-1.45f},{8,6,-1.45f},{-8,6,-1.45f},0}};
    assert(scene_open(rear,2));
    scene_camera(&entry,&player,0);
    scene_pause_begin(&orbit,&entry,&player);
    for(unsigned frame=0;frame<90;frame++){
        scene_pause_step(&orbit,1.f/30,scene_trace);
        assert(orbit.view.eye.z> -1.45f);
    }
    assert(orbit.orbiting && fabsf(orbit.view.eye.x-entry.eye.x)>.25f);
    scene_close();

    // A zoomed first-person view has no horizontal arm. Pull out behind
    // Max at any heading, preserving the original camera for instant resume.
    assert(scene_open(NULL,0));
    player.yaw=1.57079633f;scene_scope(&entry,&player);
    Camera saved=entry;scene_pause_begin(&orbit,&entry,&player);
    scene_pause_step(&orbit,1.f/60,scene_trace);
    assert(orbit.view.eye.x< -1 && orbit.view.forward.x>.99f);
    assert(!memcmp(&entry,&saved,sizeof saved));
    scene_close();

    // Zooming with Max backed against a wall still finds a clear pause view.
    const Triangle close_wall[]={{{-.4f,-4,-8},{-.4f,6,-8},{-.4f,6,8},0},
                                 {{-.4f,-4,-8},{-.4f,6,8},{-.4f,-4,8},0}};
    assert(scene_open(close_wall,2));
    scene_pause_begin(&orbit,&entry,&player);
    scene_pause_step(&orbit,1.f/60,scene_trace);
    assert(orbit.orbiting && orbit.view.distance>.65f && orbit.view.eye.x>-.4f);
    scene_close();
}
static void test_training_ledge(float height,int crossing){
 Triangle t[]={
 {{-10,0,-5},{10,0,5},{10,0,-5},1},{{-10,0,-5},{-10,0,5},{10,0,5},1},
 {{0,0,-5},{0,height,-5},{0,height,5},0},{{0,0,-5},{0,height,5},{0,0,5},0},
 {{0,height,-5},{2,height,5},{2,height,-5},1},{{0,height,-5},{0,height,5},{2,height,5},1}};
 assert(scene_open(t,6));Player p={.position={-.6f,0,0}};Jump j={0};float apex=0;
 for(unsigned f=0;f<55;f++){
  scene_move_gravity(&p,&j,2.5f/40,0,1.f/40,f==0,20,7.5f);apex=fmaxf(apex,p.position.y);
 }
 printf("height %.2f x %.3f y %.3f apex %.3f\n",height,p.position.x,p.position.y,apex);
 if(crossing)assert(p.position.x>1.0f);else assert(p.position.x<0);
 assert(apex<1.61f);scene_close();
}

static void test_weapon_picker(void){
    unsigned seen=0;
    for(unsigned slot=0;slot<16;slot++){
        TouchRect a=touch_weapon_rect(slot);
        assert(a.x>=0 && a.y>=45 && a.x+a.w<=320 && a.y+a.h<=240);
        for(unsigned j=0;j<slot;j++){
            TouchRect b=touch_weapon_rect(j);
            assert(a.x>=b.x+b.w || b.x>=a.x+a.w || a.y>=b.y+b.h || b.y>=a.y+a.h);
        }
        int gun=touch_weapon_order[slot];
        if(gun>=0){assert(gun<TOUCH_WEAPON_COUNT && !(seen&(1u<<gun)));seen|=1u<<gun;}
    }
    assert(seen==(1u<<TOUCH_WEAPON_COUNT)-1);
    for(unsigned gun=0;gun<TOUCH_WEAPON_COUNT;gun++){
        WeaponPicker picker={0};
        WeaponChoice choice=touch_weapon_update(&picker,true,200,24,true,0x7fff,0);
        assert(choice.consumed && choice.changed && picker.open);
        unsigned slot=0;while(touch_weapon_order[slot]!=(int)gun)slot++;
        TouchRect r=touch_weapon_rect(slot);
        choice=touch_weapon_update(&picker,true,r.x+10,r.y+10,true,0x7fff,0);
        assert(choice.consumed && choice.changed && !picker.open && choice.selected==(int)gun);
    }
    WeaponPicker picker={0};
    touch_weapon_update(&picker,true,200,24,true,1,0);
    TouchRect unavailable=touch_weapon_rect(1);
    WeaponChoice choice=touch_weapon_update(&picker,true,unavailable.x+10,unavailable.y+10,true,1,0);
    assert(picker.open && choice.selected==0 && !choice.changed && choice.consumed);
    choice=touch_weapon_update(&picker,true,318,238,true,1,0);
    assert(choice.consumed && choice.changed && !picker.open);
    touch_weapon_update(&picker,true,200,24,true,1,0);
    choice=touch_weapon_update(&picker,false,0,0,false,1,0);
    assert(!picker.open && choice.changed);
}

static void test_touch(void) {
    for(unsigned vertical=0;vertical<2;vertical++){
        float stick=touch_look_angle(.6f,0,.02f,100,100,vertical);
        float touch=touch_look_angle(0,11,.02f,100,100,vertical);
        assert(fabsf(touch_look_angle(.6f,11,.02f,25,250,vertical)-(.25f*stick+2.5f*touch))<1e-6f);
        assert(fabsf(touch_look_angle(.6f,11,.02f,250,25,vertical)-(2.5f*stick+.25f*touch))<1e-6f);
        for(unsigned setting=0;setting<=4;setting++){
            unsigned percent=50+25*setting;
            assert(fabsf(touch_look_angle(.6f,11,.02f,percent,percent,vertical)-
                         (stick+touch)*(.5f+.25f*setting))<1e-6f);
        }
    }
    assert(cstick_axis(24,0)==0 && cstick_axis(-24,1)==0);
    assert(cstick_axis(25,1)>0 && cstick_axis(-25,1)==-cstick_axis(25,1));
    assert(cstick_axis(44,4)==0 && cstick_axis(150,4)==1 && cstick_axis(-156,1)==-1);
    TouchInput state={0};
    unsigned mask=TOUCH_SHORTCUTS|TOUCH_BIT(TOUCH_CROUCH)|TOUCH_BIT(TOUCH_SLOW)|TOUCH_BIT(TOUCH_JOURNAL);
    for(int y=84;y<231;y++){
        for(int x=114;x<310;x++){
            assert(touch_update(&state,true,x,y,mask).pressed==TOUCH_LOOK);
            TouchAction drag=touch_update(&state,true,20,205,mask);
            assert(drag.pressed==TOUCH_NONE && drag.dx==20-x && drag.dy==y-205);
            touch_update(&state,false,0,0,mask);
        }
    }
    for(TouchZone zone=TOUCH_WEAPON;zone<=TOUCH_AIM;zone++){
        TouchRect r=touch_rects[zone];
        if(!r.w || !r.h)continue;
        TouchAction press=touch_update(&state,true,r.x,r.y,mask);
        assert(press.pressed==zone && press.held==zone);
        TouchAction drag=touch_update(&state,true,319,180,mask);
        assert(!drag.dx && !drag.dy && drag.pressed==TOUCH_NONE && drag.held==zone);
        TouchAction release=touch_update(&state,false,0,0,mask);
        assert(release.held==TOUCH_NONE);
        assert(touch_update(&state,true,r.x,r.y,0).pressed==TOUCH_LOOK);
        touch_update(&state,false,0,0,0);
    }
}

static void test_moving_collision(void) {
    Triangle faces[33];
    uint8_t masks[33];
    for(unsigned i=0;i<33;i++){
        faces[i]=(Triangle){{-1,-1,2},{1,-1,2},{0,2,2},0};
        masks[i]=SCENE_BODY|SCENE_SHOT;
    }
    assert(scene_open_masks(faces,33,masks));
    for(unsigned i=15;i<=16;i++){
        float x=i==15?12:-12;
        faces[i].a.x+=x;faces[i].b.x+=x;faces[i].c.x+=x;
    }
    scene_refit(15,2);
    Hit hit;
    assert(scene_trace((Point){12,0,0},(Point){0,0,1},3,&hit) && hit.face==15);
    assert(scene_trace((Point){-12,0,0},(Point){0,0,1},3,&hit) && hit.face==16);
    masks[15]=SCENE_SHOT;
    assert(!scene_trace((Point){12,0,0},(Point){0,0,1},3,&hit));
    faces[32].a.x+=24;faces[32].b.x+=24;faces[32].c.x+=24;
    scene_refit(32,1);
    assert(scene_trace((Point){24,0,0},(Point){0,0,1},3,&hit) && hit.face==32);
    assert(scene_trace((Point){0,0,0},(Point){0,0,1},3,&hit));
    scene_close();
    assert(scene_open(NULL,0));
    assert(!scene_trace((Point){0,0,0},(Point){0,0,1},3,&hit));
    scene_close();
}
static void test_panel_contact(void) {
    // One swinging cupboard leaf over a static floor.
    Triangle faces[]={
        {{-3,0,-3},{3,0,-3},{0,0,3},1},
        {{0,.40f,-1},{0,1.60f,-1},{0,1.60f,1},0},
        {{0,.40f,-1},{0,1.60f,1},{0,.40f,1},0},
    };
    uint8_t masks[]={SCENE_BODY,SCENE_BODY|SCENE_SHOT,SCENE_BODY|SCENE_SHOT};
    assert(scene_open_masks(faces,3,masks));
    Player below={0};
    Triangle overhead={{-1,1.6f,-1},{1,1.6f,-1},{0,1.6f,1},1};
    assert(isinf(scene_panel_distance(&overhead,&below)));
    assert(scene_overhead_distance(&overhead,&below)==0);
    below.position.y=-.3f;
    assert(isinf(scene_overhead_distance(&overhead,&below)));
    for(unsigned crouch=0;crouch<2;crouch++){
        Player max={.position={-.04f,0,0},.crouched=crouch},npc=max;
        Jump jump={0};
        assert(isinf(scene_panel_distance(faces,&max)));
        assert(fabsf(fminf(scene_panel_distance(faces+1,&max),scene_panel_distance(faces+2,&max))-.04f*.04f)<.00001f);
        assert(scene_wall_overlap(1,2,&max,false));
        masks[1]|=SCENE_PLAYER_OVERLAP;masks[2]|=SCENE_PLAYER_OVERLAP;
        room_move(&npc,.04f,0);
        assert(npc.position.x==-.04f);
        Hit hit;
        assert(scene_trace((Point){-.5f,.8f,0},(Point){1,0,0},1,&hit));
        scene_move_player(&max,&jump,.10f,0,1.f/60,false);
        assert(max.position.x==-.04f);
        scene_move_player(&max,&jump,0,.1f,1.f/60,false);
        assert(fabsf(max.position.z-.1f)<.00001f);
        for(unsigned i=0;i<7;i++)scene_move_player(&max,&jump,-.05f,0,1.f/60,false);
        assert(max.position.x<-.25f && !scene_wall_overlap(1,2,&max,false) && !jump.airborne);
        masks[1]=masks[2]=SCENE_BODY|SCENE_SHOT;
        for(unsigned i=0;i<12;i++)scene_move_player(&max,&jump,.05f,0,1.f/60,false);
        assert(max.position.x<=-.22f);
        max.position=(Point){-.3f,0,0};
        scene_move_player(&max,&jump,.6f,0,1.f/60,false);
        assert(max.position.x==-.3f);
    }
    scene_close();
}
static void test_ajar_door(void){
    for(unsigned crouch=0;crouch<2;crouch++)for(unsigned airborne=0;airborne<2;airborne++){
        Player body={.position={0,0,-.4f},.crouched=crouch};
        for(unsigned open=0;open<2;open++){
            float angle=(open?90.f:15.f)*3.14159265f/180.f;
            Point hinge={-.6f,0,0},edge={-.6f+1.2f*cosf(angle),0,1.2f*sinf(angle)};
            Triangle faces[]={
                {hinge,{hinge.x,2,hinge.z},{edge.x,2,edge.z},0},
                {hinge,{edge.x,2,edge.z},edge,0}
            };
            bool blocked=scene_panel_blocks(faces,&body,(Point){0,0,.5f},airborne) ||
                         scene_panel_blocks(faces+1,&body,(Point){0,0,.5f},airborne);
            assert(blocked==!open);
        }
    }
}
static void test_portal_departure(void){
    const Point opening[]={{-1,-1,0},{1,-1,0},{1,2,0},{-1,2,0}};
    uint8_t indices[6];Point n={0,0,-1};float fraction;
    unsigned count=portal_triangles(opening,4,n,indices);
    assert(count==6);
    // Normal motion, a complete high-speed crossing, and platform carry with no input.
    assert(portal_departure(opening,indices,count,n,(Point){0,0,-.1f},(Point){0,0,.1f},(Point){0,0,.2f},&fraction));
    assert(fabsf(fraction-.5f)<.00001f);
    assert(portal_departure(opening,indices,count,n,(Point){0,0,-.1f},(Point){0,0,1},(Point){0,0,1.1f},&fraction));
    assert(portal_departure(opening,indices,count,n,(Point){0,0,-.1f},(Point){0,0,.1f},(Point){0},&fraction));
    // The segment intersects the opening but finishes outside its lateral projection.
    assert(portal_departure(opening,indices,count,n,(Point){0,0,-.1f},(Point){1.2f,0,.1f},(Point){1.2f,0,.2f},&fraction));
    assert(!portal_departure(opening,indices,count,n,(Point){1.2f,0,-.1f},(Point){0,0,-.05f},(Point){-1.2f,0,.05f},&fraction));
    assert(!portal_departure(opening,indices,count,n,(Point){0,0,.1f},(Point){0,0,-.1f},(Point){0,0,-.2f},&fraction));
    assert(!portal_departure(opening,indices,count,n,(Point){0,0,-.1f},(Point){0,0,-.1f},(Point){0},&fraction));
    // Capsule stopped by the source BSP lip, retaining the existing seam support.
    assert(portal_departure(opening,indices,count,n,(Point){0,0,-.22f},(Point){0,0,-.22f},(Point){0,0,.1f},&fraction));
    // A horizontal opening is crossed by gravity, independently of stick direction.
    Point hole[4];for(unsigned i=0;i<4;i++)hole[i]=(Point){opening[i].x,0,opening[i].y};
    n=(Point){0,1,0};count=portal_triangles(hole,4,n,indices);
    assert(portal_departure(hole,indices,count,n,(Point){0,.1f,0},(Point){0,-.1f,0},(Point){0},&fraction));
    assert(!portal_departure(hole,indices,count,n,(Point){0,.06f,0},(Point){0,.015f,0},(Point){0},&fraction));
    Point lower={0,-1,0};
    assert(portal_floor_rim(hole,4,lower,(Point){1.12f,-.1f,0},(Point){1.12f,.1f,0},&fraction));
    assert(!portal_floor_rim(hole,4,lower,(Point){1.3f,-.1f,0},(Point){1.3f,.1f,0},&fraction));
}
static void test_stair_portal(void) {
    // The opening has recessed lower corners on either side of the central stair.
    Point opening[]={{-2,3,0},{2,3,0},{2,-1,0},{1,-1,0},{1,0,0},
                     {0,0,0},{-1,0,0},{-1,-1,0},{-2,-1,0}};
    Point normal={0,0,-1};uint8_t indices[90];
    for(unsigned side=0;side<2;side++){
        unsigned n=portal_triangles(opening,9,normal,indices);
        assert(n && portal_contains(opening,indices,n,normal,(Point){0,1,0}));
        assert(portal_contains(opening,indices,n,normal,(Point){1.5f,-.5f,0}));
        assert(!portal_contains(opening,indices,n,normal,(Point){0,-.5f,0}));
        for(unsigned i=0;i<4;i++){Point tmp=opening[i];opening[i]=opening[8-i];opening[8-i]=tmp;}
        normal.z=-normal.z;
    }
    Triangle tread={.a={-1,.24f,0},.b={1,.24f,0},.c={0,.24f,2},.normal_y=1};
    assert(scene_open(&tread,1));
    Player p={.position={0,0,.01f}};Jump jump={.airborne=true,.velocity=-.6f};
    assert(scene_settle_step(&p,&jump) && !jump.airborne && fabsf(p.position.y-.24f)<.001f);
    p.position=(Point){0,-1,1};assert(!scene_settle_step(&p,&jump));
    p.position=(Point){0,.55f,1};assert(scene_settle_step(&p,&jump) && fabsf(p.position.y-.24f)<.001f);
    p.position=(Point){0,.25f,-.15f};assert(scene_settle_step(&p,&jump) && fabsf(p.position.y-.24f)<.001f);
    p.position=(Point){0,.25f,-.30f};assert(!scene_settle_step(&p,&jump));
    scene_close();
    // Closed overhead leaves can have either winding. A crouched player
    // fits under this one, and opening it must restore the normal step.
    Triangle hatch[]={
        {{-1,0,0},{1,0,0},{0,0,-2},1},
        {{-1,.25f,0},{1,.25f,0},{0,.25f,2},1},
        {{-2,1.8f,-1},{2,1.8f,-1},{0,1.8f,2},-1}
    };
    for(int side=-1;side<=1;side++){
        hatch[2].normal_y=side;
        assert(scene_open(hatch,side?3:2));
        Player walker={.position={0,0,-.01f}};
        room_move(&walker,0,.1f);
        if(side){
            assert(walker.position.z<=0 && walker.position.y==0);
            walker.crouched=true;
            room_move(&walker,0,.1f);
        }
        assert(walker.position.z>0 && fabsf(walker.position.y-.25f)<.001f);
        scene_close();
    }
    // A continuous incline split along a diagonal must have the same height
    // on either side of the seam, even with a higher edge within foot radius.
    Triangle slope[]={
        {.a={0,0,0},.b={1,.5f,0},.c={1,.5f,1},.normal_y=.8944f},
        {.a={0,0,0},.b={1,.5f,1},.c={0,0,1},.normal_y=.8944f}
    };
    assert(scene_open(slope,2));p.position=(Point){.4f,.2f,.5f};
    for(unsigned i=0;i<10;i++){
        scene_move_player(&p,&jump,.02f,0,1.f/60,false);
        assert(!jump.airborne && fabsf(p.position.y-.5f*p.position.x)<.0001f);
    }
    scene_close();
    // A ray from inside a staircase may see the underside of the landing.
    // Only the authored upward face can support a falling actor.
    Triangle pair[]={tread,tread};pair[1].normal_y=-1;
    pair[1].a.y=pair[1].b.y=pair[1].c.y=.52f;
    assert(scene_open(pair,2));Hit floor;
    assert(scene_floor_trace((Point){0,.6f,1},1,&floor) && fabsf(floor.point.y-.24f)<.001f);
    p.position=(Point){0,.24f,-.2f};jump=(Jump){0};
    scene_move_npc_grounded(&p,&jump,0,-.2f);assert(jump.airborne && p.position.z<-.39f);
    Point lip={0,.24f,-.2f},goal={0,-3.26f,-.62f};HorizontalVelocity air={0};
    assert(!scene_npc_drop(&lip,goal,.1f,20,&air) && lip.z==-.2f);
    scene_close();
    Triangle decks[]={tread,{.a={-2,-3.26f,-2},.b={2,-3.26f,-2},.c={0,-3.26f,1},.normal_y=1}};
    assert(scene_open(decks,2));
    assert(!scene_npc_drop(&lip,(Point){0,-5,-.62f},.1f,20,&air));
    assert(!scene_npc_drop(&lip,(Point){0,-2,-.62f},.1f,20,&air));
    assert(!scene_npc_drop(&lip,(Point){0,-3.26f,-2},.1f,20,&air));
    for(unsigned hz=20;hz<=60;hz+=10){
        p=(Player){.position=lip};jump=(Jump){.airborne=true};
        assert(scene_npc_drop(&p.position,goal,.1f,20,&air) && p.position.y==lip.y);
        for(unsigned k=0;k<hz && jump.airborne;k++)
            scene_move_npc_airborne(&p,&jump,air.x/hz,air.z/hz,1.f/hz,20,0,NULL);
        assert(!jump.airborne && fabsf(p.position.y-goal.y)<.01f && fabsf(p.position.z-goal.z)<.1f);
    }
    scene_close();
}
static bool door_jamb(Point start,Point dir,float length,Hit *hit){
    (void)start;
    if(dir.x<.08f || length<.44f)return false;
    hit->distance=.44f;return true;
}
static void test_shoulder_door(void){
    Player p={0};Camera c={0};
    assert(scene_open(NULL,0));
    scene_camera(&c,&p,0);
    assert(c.eye.x>.6f && c.eye.z<-2.24f);
    scene_camera_sweep(&c,&p,1.f/60,door_jamb);
    assert(fabsf(c.eye.x)<.01f && c.eye.z<-2.24f);
    for(unsigned i=0;i<30;i++){
        scene_camera_sweep(&c,&p,1.f/60,door_jamb);
        assert(c.eye.z<-2.24f);
    }
    for(unsigned i=0;i<60;i++)scene_camera(&c,&p,1.f/60);
    assert(c.eye.x>.61f && c.eye.z<-2.24f);
    scene_close();
}
static unsigned follow_probes;
static bool open_camera(Point start,Point dir,float length,Hit *hit){
    (void)start;(void)dir;(void)length;(void)hit;
    follow_probes++;return false;
}
static void test_follow_camera(void){
    // The lift mines can be targeted while still six metres overhead.
    float high=scene_aim_pitch(atan2f(6,1));
    assert(fabsf(high-atan2f(6,1))<.00001f);
    assert(scene_aim_pitch(-2)==-1.25f && scene_aim_pitch(.73f)==.73f);
    for(unsigned i=0;i<8;i++){
        Player up={.yaw=i*.785398f,.pitch=scene_aim_pitch(2)};
        Camera view={0};
        scene_camera_sweep(&view,&up,1.f/60,open_camera);
        assert(view.forward.y>.98f && view.forward.y<1);
        scene_camera_converge(&view,&up,6,1);
        assert(view.forward.y>.97f && fabsf(hypotf(view.right.x,view.right.z)-1)<.0001f);
        scene_scope(&view,&up);
        assert(view.forward.y>.98f && view.forward.y<1);
    }
    // At a steep upward pitch the arm clears the shoulder but the lens
    // cuts the back of the coat. Keep a clear over-the-shoulder view visible.
    Player standing={0};
    Camera close={.distance=.427f,.eye={.091f,1.116f,.285f}};
    assert(scene_camera_hides_player(&close,&standing));
    close.eye=(Point){.274f,1.574f,.277f};
    assert(!scene_camera_hides_player(&close,&standing));
    close.eye=(Point){0,1.57f,.15f};
    assert(scene_camera_hides_player(&close,&standing));
    standing.crouched=true;
    assert(!scene_camera_hides_player(&close,&standing));
    close.eye.y=.83f;
    assert(scene_camera_hides_player(&close,&standing));
    // A fast turn must stay behind the player and use one five-ray sweep.
    Player p={0};Camera c={0};
    scene_camera_sweep(&c,&p,0,open_camera);
    p.yaw=3.14159265f;follow_probes=0;
    scene_camera_sweep(&c,&p,1.f/30,open_camera);
    assert(c.eye.z>2.24f && c.eye.x<-.61f && follow_probes==5);
    // Compare the same 100 ms of stair movement and shoulder recovery.
    float height=0,side=0;
    for(int fps=20;fps<=60;fps+=10){
        p=(Player){0};c=(Camera){0};
        scene_camera_sweep(&c,&p,0,door_jamb);
        p.position.y=.24f;
        for(int i=0;i<fps/10;i++)scene_camera_sweep(&c,&p,1.f/fps,open_camera);
        assert(c.eye.y>1.57f && c.eye.y<1.81f && c.eye.x>0 && c.eye.x<.62f);
        if(fps>20)assert(fabsf(height-c.eye.y)<.001f && fabsf(side-c.eye.x)<.001f);
        height=c.eye.y;side=c.eye.x;
        // The original aim point stays centred during the transition.
        float t=(5.75f-c.eye.z)/c.forward.z;
        assert(fabsf(c.eye.x+t*c.forward.x-.62f)<.001f);
        assert(fabsf(c.eye.y+t*c.forward.y-1.81f)<.001f);
    }
    p.position.y=8;
    scene_camera_sweep(&c,&p,1.f/60,open_camera);
    assert(fabsf(c.eye.y-9.57f)<.001f);
    scene_scope(&c,&p);p.crouched=true;
    scene_camera_sweep(&c,&p,1.f/60,open_camera);
    assert(fabsf(c.eye.y-9.06f)<.001f && c.eye.z<-2.24f);
}
static void test_narrow_ledge_support(void){
    // A lower detector is only 25 cm below the nightmare tread. Its height
    // must not replace the tread while the capsule still overlaps an edge.
    const Triangle geometry[]={
        {{-3,1,-.125f},{3,1,-.125f},{3,1,.125f},1},
        {{-3,1,-.125f},{3,1,.125f},{-3,1,.125f},1},
        {{-3,.75f,-3},{3,.75f,-3},{3,.75f,3},1},
        {{-3,.75f,-3},{3,.75f,3},{-3,.75f,3},1}
    };
    assert(scene_open(geometry,4));
    Player p={.position={0,1,0}};Jump jump={0};
    scene_move_player(&p,&jump,0,.18f,1.f/60,false);
    assert(fabsf(p.position.y-1)<.001f && !jump.airborne);
    scene_move_player(&p,&jump,0,.10f,1.f/60,false);
    assert(fabsf(p.position.y-1)<.001f && !jump.airborne);
    scene_move_player(&p,&jump,0,.20f,1.f/60,false);
    assert(p.position.y<.8f);
    for(unsigned fps=20;fps<=60;fps+=10){
        for(unsigned outside=0;outside<2;outside++){
            p=(Player){.position={0,1,outside?.40f:.29f}};jump=(Jump){0};
            for(unsigned frame=0;frame<2*fps;frame++)
                scene_move_player(&p,&jump,0,0,1.f/fps,frame==0);
            assert(!jump.airborne && fabsf(p.position.y-(outside?.75f:1.f))<.001f);
        }
    }
    scene_close();
}
static void test_npc_railing_shortcut(void){
    const Triangle geometry[]={
        {{-5,0,-5},{5,0,5},{5,0,-5},1},
        {{-5,0,-5},{-5,0,5},{5,0,5},1},
        {{-1,0,0},{1,1,0},{1,0,0},0},
        {{-1,0,0},{-1,1,0},{1,1,0},0}
    };
    assert(scene_open(geometry,4));
    Hit wall;
    // The existing head-height ray sees over this railing. Body movement
    // slides a little sideways, which used to count as a successful shortcut.
    assert(!scene_trace((Point){0,1.3f,-.35f},(Point){0,0,1},1,&wall));
    Player p={.position={0,0,-.35f}},sliding=p;
    room_move(&sliding,.2f,.4f);
    assert(sliding.position.x>.1f && sliding.position.z<-.2f);
    assert(!scene_move_npc_direct(&p,.2f,.4f));
    assert(p.position.x==0 && p.position.y==0 && p.position.z==-.35f);
    // A clear graph edge beyond the railing remains traversable.
    p.position.x=1.4f;
    assert(scene_move_npc_direct(&p,0,.6f) && p.position.z>.2f);
    scene_close();
}
static bool boxed_camera(Point start,Point dir,float length,Hit *hit){
    (void)start;(void)dir;
    if(length<.22f)return false;
    hit->distance=.22f;return true;
}
static void test_death_camera(void){
    const Triangle wall[]={
        {{-5,-2,.38f},{5,-2,.38f},{5,4,.38f},0},
        {{-5,-2,.38f},{5,4,.38f},{-5,4,.38f},0},
    };
    assert(scene_open(wall,2));
    Point center={0,.6f,0};
    DeathCamera orbit={0};
    Camera track={.eye={0,.6f,-2},.forward={0,0,1},.right={1,0,0},.up={0,1,0}};
    assert(scene_death_camera(&orbit,&track,center,1.f/60,scene_trace));
    assert(track.eye.z<=-2 && track.forward.z>.95f);
    orbit=(DeathCamera){0};
    track.eye.z=3;track.forward.z=-1;
    assert(scene_death_camera(&orbit,&track,center,1.f/60,scene_trace));
    assert(track.distance>=1.55f && track.eye.z<.38f);
    assert(fabsf(track.eye.x+track.forward.x*track.distance)<.001f);
    assert(fabsf(track.eye.y+track.forward.y*track.distance-center.y)<.001f);
    assert(fabsf(track.eye.z+track.forward.z*track.distance)<.001f);
    track.eye=center;
    assert(scene_death_camera(&orbit,&track,center,1.f/60,scene_trace) && track.distance>=1.85f);
    assert(!scene_death_camera(&orbit,&track,center,1.f/60,boxed_camera));
    // Both the low player track and the faster NPC tracks cross a wall.
    // Do not jump between sides or leave the body behind on moving supports.
    for(unsigned rate=20;rate<=80;rate*=2){
        orbit=(DeathCamera){0};
        for(unsigned i=0;i<6*rate;i++){
            float t=(float)i/rate,angle=3.0f+t;
            Point pivot={.35f*t,.6f,0},old=orbit.arm;
            track=(Camera){.eye={pivot.x+1.5f*sinf(angle),-.2f,1.5f*cosf(angle)},.forward={0,-.42f,0}};
            assert(scene_death_camera(&orbit,&track,pivot,1.f/rate,scene_trace));
            assert(track.eye.z<.38f && track.eye.y>pivot.y && track.distance>=1.85f);
            assert(fabsf(track.eye.x+track.forward.x*track.distance-pivot.x)<.001f);
            if(i)assert(hypotf(old.x-orbit.arm.x,old.z-orbit.arm.z)<11.f/rate);
        }
    }
    scene_close();
}
static bool other_room_floor(unsigned room,Point origin,Point direction,float length,Hit *hit){
    assert(room==13);
    return scene_trace(origin,direction,length,hit);
}
static void test_jump_height(void){
    const float gravity[]={10,15,20},impulses[]={7.5f,4.5f,3.f};
    Triangle floor={.a={-4,0,-4},.b={4,0,-4},.c={0,0,4},.normal_y=1};
    assert(scene_open(&floor,1));
    for(unsigned rate=30;rate<=120;rate*=2){
        for(unsigned g=0;g<3;g++)for(unsigned v=0;v<3;v++){
            Player p={0};Jump j={0};float apex=0;
            for(unsigned frame=0;frame<2*rate;frame++){
                scene_move_gravity(&p,&j,0,0,1.f/rate,!frame,gravity[g],impulses[v]);
                apex=fmaxf(apex,p.position.y);
            }
            assert(fabsf(apex-impulses[v]*impulses[v]/(2*gravity[g]))<.003f);
            assert(!j.airborne && fabsf(p.position.y)<.0001f);
        }
    }
    // Gognitti's frame-10 impulse must clear the ground, including off-camera.
    for(unsigned remote=0;remote<2;remote++){
        Player p={0};Jump j={.airborne=true,.velocity=6};float apex=0;
        for(unsigned frame=0;frame<60 && j.airborne;frame++){
            scene_move_npc_airborne(&p,&j,.01f,0,1.f/60,20,13,remote?other_room_floor:NULL);
            apex=fmaxf(apex,p.position.y);
        }
        assert(fabsf(apex-.9f)<.003f && !j.airborne && fabsf(p.position.y)<.0001f && p.position.x>.3f);
    }
    scene_close();
}
static void test_death_floor_loss(void){
    Triangle floor[]={{{-4,0,-4},{4,0,-4},{0,0,4},1},
                      {{-4,-.4f,-4},{4,-.4f,-4},{0,-.4f,4},1}};
    uint8_t mask[]={SCENE_BODY,SCENE_BODY};
    assert(scene_open_masks(floor,2,mask));
    Player body={0};Jump jump={0};HorizontalVelocity air={0};
    Point carry={1,0,0};
    scene_move_corpse(&body,&jump,&air,carry,.05f,20,0,NULL);
    assert(!jump.airborne && body.position.y==0 && body.position.x==0);
    mask[0]=0;
    scene_move_corpse(&body,&jump,&air,carry,.05f,20,0,NULL);
    assert(jump.airborne && body.position.y<0 && body.position.y>-.4f && body.position.x>0);
    for(unsigned i=0;i<40;i++)scene_move_corpse(&body,&jump,&air,(Point){0},.05f,20,0,NULL);
    assert(!jump.airborne && fabsf(body.position.y+.4f)<.0001f && body.position.x>.1f && body.position.x<.4f);
    // Dying in a jump keeps the existing velocity and lands in the other room.
    mask[0]=SCENE_BODY;
    body=(Player){.position={0,1,0}};jump=(Jump){.airborne=true,.velocity=2};air=(HorizontalVelocity){0,1};
    scene_move_corpse(&body,&jump,&air,(Point){0},.05f,20,13,other_room_floor);
    assert(jump.airborne && body.position.y>1 && body.position.z>0);
    for(unsigned i=0;i<40;i++)scene_move_corpse(&body,&jump,&air,(Point){0},.05f,20,13,other_room_floor);
    assert(!jump.airborne && fabsf(body.position.y)<.0001f && body.position.z>.3f);
    scene_close();
}
static void test_idle_floor_loss(void){
    Triangle floor={.a={-2,0,-2},.b={2,0,-2},.c={0,0,2},.normal_y=1};
    uint8_t mask=SCENE_BODY;
    assert(scene_open_masks(&floor,1,&mask));
    Player p={0};Jump jump={0};
    scene_move_gravity(&p,&jump,0,0,1.f/60,false,20,7.5f);
    assert(!jump.airborne && p.position.y==0);
    mask=0;
    scene_move_gravity(&p,&jump,0,0,1.f/60,false,20,7.5f);
    assert(jump.airborne);
    scene_move_gravity(&p,&jump,0,0,1.f/60,false,20,7.5f);
    assert(p.position.y<0 && jump.velocity<0);
    scene_close();
}
static void test_wall_seam(void){
    const Point a={22.9200134f,15.8102779f,19.7444916f},b={20.2386246f,17.501194f,17.8606625f};
    const Point c={24.2780972f,15.2047977f,17.444664f},d={21.5967083f,16.8957138f,15.5608339f};
    const Triangle wall[]={{a,b,c,0},{b,d,c,0}};
    const Point start={8.78964806f,27.3816242f,13.4923897f},dir={.757037401f,-.613824248f,.223861963f};
    Hit hit;
    assert(scene_open(wall,2));
    assert(scene_trace(start,dir,19.f,&hit));
    assert(fabsf(hit.distance-18.37933f)<.0001f);
    assert(!scene_trace((Point){start.x,start.y+2.f,start.z},dir,19.f,&hit));
    scene_close();
}

static Triangle floor_at(float x, float y){
    return (Triangle){{x-1,y,-1},{x+1,y,-1},{x,y,1},1};
}
static void test_local_candidates(void){
    enum { N=16*130+3 }; // Includes a partial block and more nearby blocks than fit in the cache.
    static Triangle faces[N];static uint8_t channels[N];
    const Point above={0,2,0},down={0,-1,0};Hit h;
    for(unsigned i=0;i<N;i++){faces[i]=floor_at(20,0);channels[i]=SCENE_BODY;}
    faces[1]=faces[N-1]=floor_at(0,0);
    assert(scene_open_masks(faces,N,channels));
    assert(scene_floor_trace(above,3,&h) && h.face==N-1 && h.distance==2);
    channels[N-1]=SCENE_SHOT;
    assert(scene_ground((Point){0,0,0},&h) && h.face==1);
    assert(scene_trace_mask(above,down,3,SCENE_SHOT,&h) && h.face==N-1);
    // A neighbouring face in the same block can move in or out, even when
    // the block bounds already cover both positions. Refit must clear the mask.
    faces[2]=floor_at(0,1);scene_refit(2,1);
    assert(scene_floor_trace(above,3,&h) && h.face==2 && h.distance==1);
    faces[2]=floor_at(20,1);scene_refit(2,1);
    assert(scene_floor_trace(above,3,&h) && h.face==1 && h.distance==2);
    // Rebinding even the same addresses can mean a completely different room.
    for(unsigned i=0;i<N;i++)faces[i]=floor_at(0,1);
    assert(scene_open_masks(faces,N,channels));
    assert(scene_floor_trace(above,3,&h) && h.face==N-2 && h.distance==1);
    assert(scene_trace_mask(above,down,20,SCENE_SHOT,&h) && h.face==N-1);
    scene_close();
}

static void test_npc_authored_step(void){
    Triangle faces[]={
        {{-2,0,-2},{0,0,-2},{0,0,2},1},{{-2,0,-2},{0,0,2},{-2,0,2},1},
        {{0,0,-2},{0,.5f,-2},{0,.5f,2},0},{{0,0,-2},{0,.5f,2},{0,0,2},0},
        {{0,.5f,-2},{2,.5f,-2},{2,.5f,2},1},{{0,.5f,-2},{2,.5f,2},{0,.5f,2},1},
        {{-2,1.8f,-2},{2,1.8f,2},{2,1.8f,-2},-1},{{-2,1.8f,-2},{-2,1.8f,2},{2,1.8f,2},-1}
    };
    assert(scene_open(faces,6));
    Player p={.position={-.23f,0,0}},normal=p;
    room_move(&normal,.1f,0);assert(normal.position.x==p.position.x);
    assert(!scene_move_npc_step(&p,.1f,0,0)); // No invented climb without a higher route node.
    for(unsigned i=0;i<8;i++){
        Player before=p;room_move(&p,.1f,0);
        if(p.position.x==before.position.x)assert(scene_move_npc_step(&p,.1f,0,.5f));
    }
    assert(p.position.x>.5f && fabsf(p.position.y-.5f)<.001f);
    scene_close();assert(scene_open(faces,8));
    p=(Player){.position={-.23f,0,0}};
    assert(!scene_move_npc_step(&p,.1f,0,.5f) && p.position.y==0); // Ceiling blocks the lift.
    scene_close();
    faces[2].b.y=faces[2].c.y=faces[3].b.y=1.5f;
    assert(scene_open(faces,6));p=(Player){.position={-.23f,0,0}};
    assert(!scene_move_npc_step(&p,.1f,0,.5f) && p.position.x==-.23f); // A tall wall stays solid.
    scene_close();
    // The bunker step has a bevel and a vertical backing face. At 20 FPS
    // the toe reaches the upper floor while the centre is still on the bevel.
    Triangle ramp[]={
        {{-.5f,0,-2},{0,.5f,-2},{0,.5f,2},.707107f},{{-.5f,0,-2},{0,.5f,2},{-.5f,0,2},.707107f}
    };
    faces[2].b.y=faces[2].c.y=faces[3].b.y=.5f;
    assert(scene_open(faces,6));scene_close();
    Triangle bevel[8];memcpy(bevel,faces,6*sizeof *faces);memcpy(bevel+6,ramp,sizeof ramp);
    assert(scene_open(bevel,8));
    for(unsigned fps=20;fps<=60;fps+=10){
        p=(Player){.position={-.3611622f,.1388378f,0}};
        for(unsigned i=0;i<30 && p.position.x<.4f;i++){
            Player before=p;float dx=3.75f/fps;room_move(&p,dx,0);
            if(p.position.x==before.position.x)assert(scene_move_npc_step(&p,dx,0,.5f));
        }
        assert(p.position.x>=.4f && fabsf(p.position.y-.5f)<.001f);
    }
    scene_close();
}
static void test_contact_receiver(void){
    // Two sloping triangles meet on a diagonal and end at a drop to a
    // lower platform. A third, disabled face would bridge the gap.
    const Triangle mesh[]={
        {{-2,-1,-2},{0,0,-2},{0,0,2},.894f},
        {{-2,-1,-2},{0,0,2},{-2,-1,2},.894f},
        {{0,-.2f,-2},{2,-.2f,0},{0,-.2f,2},1},
        {{0,0,-2},{2,1,0},{0,0,2},.894f}};
    uint8_t masks[]={SCENE_BODY,SCENE_BODY,SCENE_BODY,0};
    assert(scene_open_masks(mesh,4,masks));
    Hit floor;assert(scene_floor_trace((Point){-.1f,.2f,0},1,&floor));
    Point patch[72];
    unsigned n=scene_floor_patch(&floor,.4f,patch,72);
    assert(n>=6 && n%3==0);
    float area=0;
    for(unsigned i=0;i<n;i++){
        Point p=patch[i];
        assert(p.x<=.00001f && p.x>=-.50001f && fabsf(p.z)<=.40001f);
        assert(fabsf(p.y-.5f*p.x)<.00001f);
        if(i%3==2){
            Point a=patch[i-2],b=patch[i-1];
            area+=.5f*fabsf((b.x-a.x)*(p.z-a.z)-(b.z-a.z)*(p.x-a.x));
        }
    }
    assert(fabsf(area-.4f)<.0001f);
    assert(!scene_floor_patch(&floor,.4f,patch,3));
    scene_close();
}
static void light_surface_test(void){
    Triangle mesh[]={
        {{-2,0,1},{2,0,1},{2,3,1},0},{{-2,0,1},{2,3,1},{-2,3,1},0},
        {{-2,0,-2},{2,0,2},{2,0,-2},1},{{-2,0,-2},{-2,0,2},{2,0,2},1},
        {{-2,0,1.1f},{2,0,1.1f},{2,3,1.1f},0}};
    assert(scene_open(mesh,5));
    Point src={0,.25f,0},patch[120];Hit h;
    assert(scene_trace(src,(Point){0,0,1},2,&h));
    assert(!scene_wall_patch(&h,.8f,patch,2));
    unsigned n=scene_wall_patch(&h,.8f,patch,120);
    assert(n>=3 && n%3==0);
    for(unsigned i=0;i<n;i++){
        assert(fabsf(patch[i].z-1)<.001f);
        assert(patch[i].y>=0 && patch[i].y<=1.051f && fabsf(patch[i].x)<.801f);
    }
    assert(scene_trace(src,(Point){0,-1,0},2,&h));
    n=scene_floor_patch(&h,.8f,patch,120);
    assert(n>=3);
    for(unsigned i=0;i<n;i++)assert(fabsf(patch[i].y)<.001f);
    scene_close();
}
int main(void) {
    light_surface_test();
    test_contact_receiver();
    test_npc_authored_step();
    test_narrow_ledge_support();
    test_npc_railing_shortcut();
    test_local_candidates();
    // A six-metre fall trigger below the Part II bridge must not reach its deck.
    assert(!trigger_contact((Point){-27.375f,-2.1f,2.48255f},(Point){-27.375f,-8.74985f,2.48255f},6));
    assert(trigger_contact((Point){-27.375f,-7.f,2.48255f},(Point){-27.375f,-8.74985f,2.48255f},6));
    // Side/corner separation, small controls and an NPC entering a sphere.
    assert(!trigger_contact((Point){1,2,1},(Point){0,0,0},1));
    assert(trigger_contact((Point){.4f,1,0},(Point){0,1,0},.2f));
    test_air_control_and_void();
    test_emitter_collision();
    test_sight_blockers();
    test_wall_seam();
    test_portal_departure();
    test_shoulder_door();
    test_follow_camera();
    test_jump_height();
    test_training_ledge(1.5f,1);test_training_ledge(2.f,0);
    test_death_camera();
    test_panel_contact();
    test_ajar_door();
    test_stair_portal();
    test_moving_collision();
    test_idle_floor_loss();
    test_death_floor_loss();
    test_script_camera();
    test_pause_camera();
    test_touch();
    test_weapon_picker();
    // The nearer wall is last in the input to exercise nearest-hit selection.
    const Triangle walls[]={
        {{-4,-2,8},{4,-2,8},{0,6,8},0},
        {{-4,-2,2},{4,-2,2},{0,6,2},0},
    };
    assert(scene_open(walls,2));
    Hit hit={0};
    assert(scene_trace((Point){0,1,0},(Point){0,0,1},10,&hit));
    assert(fabsf(hit.distance-2)<.001f && hit.normal.z<-.99f);
    assert(!scene_trace((Point){0,1,0},(Point){0,0,-1},10,&hit));
    Player aiming={.position={3,1,-2},.yaw=.65f,.pitch=.22f};
    Camera sight={0};
    scene_scope(&sight,&aiming);
    assert(fabsf(sight.eye.x-3)<.001f && fabsf(sight.eye.y-2.52f)<.001f && fabsf(sight.eye.z+2)<.001f);
    assert(sight.distance==0 && fabsf(sight.forward.y-sinf(aiming.pitch))<.001f);
    assert(fabsf(atan2f(sight.forward.x,sight.forward.z)-aiming.yaw)<.001f);
    assert(fabsf(sight.right.x*sight.forward.x+sight.right.z*sight.forward.z)<.001f);
    Camera camera={.eye={0,1,0},.forward={0,0,1}};
    Effects fx={0};
    Point shoulder={0,1,0};
    assert(scene_shot(&fx,&camera,shoulder,(Point){.2f,1,.5f},&hit));
    assert(fabsf(hit.point.z-2)<.001f && fx.marks[0].life>0 && fx.flash>0);
    // A muzzle poking out past nearby cover must hit that cover.
    assert(scene_shot(&fx,&camera,shoulder,(Point){.2f,1,3},&hit));
    assert(fabsf(hit.point.z-2)<.001f);
    ShotTarget targets[]={{.feet={0,0,4},.active=true},{.feet={0,0,1.5f},.active=true}};
    int actor=-1;
    assert(scene_fire(&fx,&camera,shoulder,(Point){.02f,1,.4f},&hit,targets,2,&actor));
    assert(actor==1 && hit.point.z<1.5f);
    assert(scene_bodies((Point){0,.95f,1.5f},(Point){1,0,0},1,targets,2,&hit,&actor));
    assert(actor==1 && hit.distance==0 && hit.normal.x<-.99f);
    assert(scene_bodies((Point){.295f,.895f,0},(Point){0,0,1},2,targets,2,&hit,&actor));
    assert(actor==1 && hit.distance<1.5f);
    targets[1].active=false;
    assert(scene_fire(&fx,&camera,shoulder,(Point){.02f,1,.4f},&hit,targets,2,&actor));
    assert(actor==-1 && fabsf(hit.point.z-2)<.001f);
    scene_age(&fx,20);
    assert(fx.marks[0].life==0 && fx.flash==0);
    Player player={.position={0,0,0}};
    camera=(Camera){0};
    scene_camera(&camera,&player,0);
    assert(fabsf(camera.eye.z+2.25f)<.001f && fabsf(camera.eye.x-.62f)<.001f);
    player.yaw=3.14159265f;
    for (int i=0;i<80;i++) {
        scene_camera(&camera,&player,1.f/60);
        assert(camera.eye.z<2);
    }
    assert(camera.distance<2.1f && camera.distance>1);
    Camera track={.eye={0,1,5},.right={1,0,0},.up={0,1,0},.forward={0,0,-1}};
    scene_clip_camera(&track,(Point){0,1,0},scene_trace);
    assert(fabsf(track.eye.z-1.90f)<.001f && track.forward.z==-1);
    track.eye.z=1.20f;
    scene_clip_camera(&track,(Point){0,1,0},scene_trace);
    assert(fabsf(track.eye.z-1.20f)<.001f);
    player.position.z=-5;
    for (int i=0;i<80;i++) scene_camera(&camera,&player,1.f/60);
    assert(camera.distance>2.24f && camera.distance<2.36f);
    scene_close();
    // The Alley2 exit requires two successive jumps onto 1.4 m and 3.6 m surfaces.
    const Triangle steps[]={
        {{-8,0,-8},{8,0,-8},{0,0,12},1},
        {{0,0,-2},{0,1.4f,-2},{0,1.4f,2},0},{{0,0,-2},{0,1.4f,2},{0,0,2},0},
        {{0,1.4f,-2},{1.5f,1.4f,-2},{1.5f,1.4f,2},1},{{0,1.4f,-2},{1.5f,1.4f,2},{0,1.4f,2},1},
        {{2,0,-2},{2,3.6f,-2},{2,3.6f,2},0},{{2,0,-2},{2,3.6f,2},{2,0,2},0},
        {{2,3.6f,-2},{3,3.6f,-2},{3,3.6f,2},1},{{2,3.6f,-2},{3,3.6f,2},{2,3.6f,2},1}
    };
    assert(scene_open(steps,sizeof steps/sizeof *steps));
    player=(Player){.position={-.65f,0,0}};
    Jump jump={0};
    const float heights[]={1.4f,3.6f,0},goals[]={1,2.65f,3.65f};
    for (int leg=0;leg<3;leg++) {
        for (int frame=0;frame<120;frame++)
            scene_move_player(&player,&jump,fminf(3.4f/60,goals[leg]-player.position.x),0,1.f/60,!frame && leg<2);
        assert(!jump.airborne && fabsf(player.position.x-goals[leg])<.01f && fabsf(player.position.y-heights[leg])<.01f);
    }
    scene_close();
    // A capsule straddles a narrow train/platform gap without falling onto
    // the track. An actually unsupported body must still start falling.
    const Triangle sill[]={
        {{-2,0,-2},{0,0,-2},{0,0,2},1},{{-2,0,-2},{0,0,2},{-2,0,2},1},
        {{.44f,-.065f,-2},{3,-.065f,-2},{3,-.065f,2},1},{{.44f,-.065f,-2},{3,-.065f,2},{.44f,-.065f,2},1}
    };
    assert(scene_open(sill,4));
    for(unsigned fps=20;fps<=60;fps+=10){
        player=(Player){.position={-.5f,0,0}};Jump step={0};
        for(unsigned i=0;i<fps/2;i++){
            scene_move_gravity(&player,&step,4.f/fps,0,1.f/fps,false,20,7.5f);
            assert(!step.airborne && player.position.y>=-.066f);
        }
        assert(player.position.x>1.4f);
    }
    player=(Player){.position={3.5f,-.065f,0}};Jump unsupported={0};
    scene_move_gravity(&player,&unsupported,0,0,1.f/60,false,20,7.5f);assert(unsupported.airborne);
    scene_close();
    puts("Touch controls, native camera, hits, cover, consecutive jumps and landing passed.");
}
