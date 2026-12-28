#include "campaign_world.h"
#include "campaign_bounds.h"
#include "director.h"
#include "death_motion.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

FILE *campaign_file(const char *name){return fopen(name,"rb");}

static void open_stage(const char *stage,unsigned room){
    assert(campaign_open(stage,false) && director_open(stage,NULL,stderr));
    director_contact_frame(campaign_contact_frame);
    director_mesh_contact(campaign_body_contact);
    director_motion_guard(campaign_panel_blocked);
    director_collision_relevance(campaign_collision_relevant);
    assert(campaign_enter(room));
    campaign_bind_items();
    director.state[0].room=room;
    director_start();
    director.controls=true;
}
static void advance(unsigned ticks,unsigned hz){
    for(unsigned i=0;i<ticks;i++){
        director_tick(1.f/hz);
        assert(!director.failed);
        campaign_update_moving_rooms();
        if(director.collision_dirty){
            assert(campaign_collision());
            director.collision_dirty=false;
        }
    }
}
static unsigned prop_of(const char *name){
    unsigned id=director_find(name);
    assert(id<director.count && director.def[id].prop<CAMPAIGN_PROPS);
    return director.def[id].prop;
}

static void lab_lasers(void){
    open_stage("p3_l3-3",9);
    unsigned laser=director_find("::lower_lab::d_mine08::d_laser");
    unsigned mine=prop_of("::lower_lab::d_mine08");
    assert(laser<director.count);
    Player p={.position={-9.69f,-2.5f,7.47f}};
    director_player(&p,9,false);
    assert(!director.state[laser].inside && !campaign_props[mine].hidden);
    p.position.x=-7.17f;
    director_player(&p,9,false);
    advance(6,30);
    assert(campaign_props[mine].hidden);
    director_close();campaign_close();
}

static void weapon_ledge(void){
    open_stage("p1_l4-2",2);
    Point at={1.051f,.245f,.749f};
    assert(!campaign_has_ground(2,at));
    assert(campaign_projectile_supported(2,at,true));
    assert(campaign_projectile_supported(2,at,false));
    at.y+=.21f; // Between the ledge at .209 and the platform at .75.
    assert(!campaign_projectile_supported(2,at,true));
    director_close();campaign_close();
}

static void kitchen_window(void){
    open_stage("p1_l3-3",4);
    unsigned glass=prop_of("::alley::new mesh 00");
    const Point from={-3.329f,-.211f,-.115f},travel={-.177f,0,0};
    Player p={.position=from};
    director_player(&p,4,false);
    advance(1,30);
    assert(campaign_props[glass].solid);
    CampaignContact touch={.panel=17};
    assert(campaign_crossing(&p,from,(Point){0},director.exits,&touch)<0 && touch.panel==-1);
    p.position=(Point){-3.506f,-.150f,-.116f};
    assert(campaign_crossing(&p,from,travel,director.exits,&touch)==CAMPAIGN_CROSS_BLOCKED);
    assert(touch.panel==(int)glass && campaign_props[glass].solid);
    // Physics rejects that step, but the touch must still arrive on the
    // glass in the adjoining room. A stationary retry cannot find it.
    p.position=from;
    director_player_move(&p,4,false,touch.panel);
    advance(15,30);
    assert(!campaign_props[glass].solid);
    p.position=(Point){-3.506f,-.150f,-.116f};
    int slot=campaign_crossing(&p,from,travel,director.exits,&touch);
    assert(slot>=0 && campaign_exit(slot)->room==11 && touch.panel==-1);
    director_close();campaign_close();
}

static void garage_post(const char *stage,unsigned source,unsigned destination){
    open_stage(stage,source);
    unsigned barrier=director_find("::driveway05::new mesh 00");
    if(source==0 && barrier<director.count){
        director_event(barrier,EV_ENTITY,"do_charactercollides");
        advance(1,30);
    }
    // At the foot of the ramp the dividing post is part of the next room.
    // A crossing through its centre would leave the player inside the post.
    for(int lane=0;lane<3;lane++){
        Point from={-18.434f,-8.975f,-.694f+(lane==0?0:lane==1?1.f:-1.f)};
        Point travel={-.175f,0,-.014f};
        Player p={.position={from.x+travel.x,-9.f,from.z+travel.z}};
        CampaignContact touch={.panel=17};
        int slot=campaign_crossing(&p,from,travel,director.exits,&touch);
        assert(touch.panel==-1);
        const CampaignExit *exit=campaign_exit(1);
        assert(exit && exit->room==destination);
        Point npc=from,target=campaign_transform(exit,(Point){from.x+travel.x,-9.f,from.z+travel.z},false);
        uint16_t room=source;
        float yaw,distance;
        bool passed=campaign_npc_passage(&room,&npc,destination,target,false,.19f,&yaw,&distance);
        if(lane==0){
            assert(slot==CAMPAIGN_CROSS_BLOCKED && p.position.x==from.x && p.position.z==from.z);
            assert(fabsf(touch.slide.x)<1.e-5f && fabsf(touch.slide.z-travel.z)<1.e-5f);
            assert(!passed && room==source);
        }else{
            assert(slot>=0 && campaign_exit(slot)->room==destination);
            assert(passed && room==destination);
            campaign_cross(&p,campaign_exit(slot),&from);
            assert(p.position.x<6.50f && fabsf(p.position.y+4.f)<.01f);
        }
    }
    director_close();campaign_close();
}

static void construction_post(void){
    open_stage("p1_l4-3",11);
    Player p={.position={-10.754f,-3.f,2.060f}};
    Point travel={-.153f,0,.036f};
    Jump jump={0};
    int step=0;
    for(;step<15;step++){
        Point previous=p.position;
        CampaignContact touch;
        scene_move_gravity(&p,&jump,travel.x,travel.z,1.f/30,false,20,7.5f);
        int slot=campaign_crossing(&p,previous,travel,director.exits,&touch);
        if(slot>=0){assert(campaign_exit(slot)->room==3);break;}
        if(slot==CAMPAIGN_CROSS_BLOCKED){
            assert(touch.panel==-1 && touch.slide.z>.03f);
            jump=(Jump){0};
            scene_move_gravity(&p,&jump,touch.slide.x,touch.slide.z,1.f/30,false,20,7.5f);
        }
    }
    assert(step>0 && step<15 && p.position.z>2.32f);
    director_close();campaign_close();
}

static void attic_stairs(unsigned hz){
    open_stage("p1_l5-2",3);
    Player p={.position={-5.078f,3.422f,.68f}};
    Jump jump={0};
    bool upstairs=false;
    for(unsigned step=0;step<hz*2/3;step++){
        Point previous=p.position,wish={3.6f/hz,0,step*30<5*hz?-3.57f/hz:0};
        scene_move_player(&p,&jump,wish.x,wish.z,1.f/hz,false);
        int slot=campaign_crossing(&p,previous,wish,director.exits,NULL);
        if(slot>=0){
            CampaignExit exit=*campaign_exit(slot);
            assert(!upstairs && exit.room==5);
            campaign_cross(&p,&exit,&previous);
            assert(campaign_enter(exit.room));
            assert(scene_settle_step(&p,&jump));
            upstairs=true;
        }
        assert(!jump.airborne);
    }
    assert(upstairs && p.position.x>-2.25f && fabsf(p.position.y+1.50f)<.01f);
    director_close();campaign_close();
}

static void tunnel_rubble(void){
    open_stage("p1_l1b-2",2);
    Player p={.position={3.995f,-1.848f,2.620f}};
    Jump jump={0};
    for(unsigned i=0;i<8;i++){
        scene_move_player(&p,&jump,.053f,.148f,1.f/30,false);
        assert(!jump.airborne);
    }
    assert(p.position.z>3.45f);
    director_close();campaign_close();
}

static void backstage_floor(void){
    open_stage("p1_l5-3",2);
    // Narrow gaps between boards expose a diagonal brace 59 cm below.
    // The full footprint still rests on the same pair of boards.
    for(int dir=-1;dir<=1;dir+=2){
        Player p={.position={-15.065f-dir*.035f,-6.50f,1.965f}};
        Jump jump={0};
        for(unsigned step=0;step<4;step++){
            scene_move_player(&p,&jump,dir*.035f,0,1.f/30,false);
            assert(!jump.airborne && fabsf(p.position.y+6.50f)<.001f);
        }
        assert((p.position.x+15.065f)*dir>.09f);
    }
    director_close();campaign_close();
}

static void push_doors(void){
    open_stage("p1_l2b-2",6);
    unsigned left=prop_of("::startroom::door3"),right=prop_of("::startroom::door4");
    Player p={.position={-1.25f,-1.50f,-5.f}};
    director_player(&p,6,false);advance(2,30);
    assert(!campaign_props[left].moved && !campaign_props[right].moved);
    // At the seam the two hand-height sensors are both outside a sphere
    // centred on the torso, even when Max is pushing against both leaves.
    p.position.z=-6.06f;
    director_player(&p,6,false);advance(15,30);
    assert(campaign_props[left].moved && campaign_props[right].moved);
    director_close();campaign_close();
}

static void player_door(const char *stage,unsigned room,const char *name,Point feet){
    open_stage(stage,room);
    unsigned door=prop_of(name);
    Player p={.position=feet,.crouched=true};
    director_player(&p,room,false);advance(2,30);
    assert(!campaign_props[door].moved);
    p.crouched=false;
    director_player(&p,room,false);advance(12,30);
    assert(campaign_props[door].moved);
    director_close();campaign_close();
}

static void kitchen_door(void){
    open_stage("p2_l4-2",5);
    unsigned relay=director_find("::kitchen::enable_doortriggers");
    unsigned leaf=prop_of("::table::door06::door2");
    assert(relay<director.count);
    Player p={.position={.44f,-1.875f,-5.80f},.crouched=true};
    director_player(&p,5,false);advance(2,30);
    assert(director.state[relay].enabled && !campaign_props[leaf].moved);
    p.crouched=false;
    director_player(&p,5,false);advance(1,30);
    assert(!director.state[relay].enabled);
    director_player(&p,5,false);advance(15,30);
    assert(campaign_props[leaf].moved);
    director_close();campaign_close();
}

static void bridge(unsigned hz){
    open_stage("p2_l2a-3",7);
    const unsigned deck=prop_of("::16_bridge::bridge02");
    director_event(director_find("::15_backdrop::exit trigger"),EV_ENTITY,"t_activate");
    advance(hz*9,hz);
    director_pierce_prop(prop_of("::5::wheel"),0,20);
    advance(hz*17,hz);
    assert(campaign_props[deck].moved);
    for(unsigned i=0;i<3;i++){
        assert(campaign_enter(7));
        Point from={6.031f+.46f*i,-3.3f,7.276f};
        Hit floor;int prop;
        assert(campaign_floor_trace(7,from,1,&floor,&prop) && prop==(int)deck);
        from.y=floor.point.y;
        Player p={.position=from};
        int slot=campaign_crossing(&p,from,(Point){0,0,.12f},director.exits,NULL);
        assert(slot>=0 && campaign_exit(slot)->room==8);
        Point next=from,npc=from;
        next.z+=1;
        Point goal=campaign_transform(campaign_exit(slot),next,false);
        goal.y=-4.5f;
        uint16_t room=7;
        float yaw,travel;
        for(unsigned n=0;n<3 && room==7;n++)
            assert(campaign_npc_passage(&room,&npc,8,goal,false,.14f,&yaw,&travel) && travel>.001f);
        assert(room==8 && fabsf(npc.y+4.5f)<.01f);
        Player airborne=p;
        campaign_cross(&airborne,campaign_exit(slot),NULL);
        assert(fabsf(airborne.position.y-(from.y-1))<.001f);
        campaign_cross(&p,campaign_exit(slot),&from);
        assert(campaign_enter(8));
        Jump jump={0};
        assert(scene_settle_step(&p,&jump));
        assert(fabsf(p.position.y+4.5f)<.01f);
        for(unsigned j=0;j<hz/2;j++){
            scene_move_gravity(&p,&jump,0,2.f/hz,1.f/hz,false,20,7.5f);
            assert(!jump.airborne && p.position.y>=-4.501f);
        }
    }
    assert(!director.reload);
    director_close();campaign_close();
}

static void display_case(void){
    // The Ingram is just above the glass, but is not part of the panel.
    // Moving or breaking it must leave the pickup inside the cabinet.
    open_stage("p1_l3-1",3);
    const unsigned gun=director_find("::pawnshop::gun");
    CampaignProp *pane=campaign_props+prop_of("::pawnshop::glass");
    assert(gun<director.count && !director.state[gun].enabled);
    Point before,after;
    director_pose(gun,&before,NULL,NULL);
    pane->moved=true;
    pane->matrix[0]=pane->matrix[4]=pane->matrix[8]=1;
    pane->matrix[9]=1;
    director_pose(gun,&after,NULL,NULL);
    assert(fabsf(after.x-before.x)<.001f);
    director_close();campaign_close();
}

static void drawer_item(void){
    open_stage("p2_l4-3",12);
    const unsigned item=director_find("::startroom::new mesh 69::drawer::item");
    const unsigned sensor=director_find("::startroom::new mesh 69::drawer::drawer_trigger");
    assert(item<director.count && sensor<director.count);
    const Point initial=director.state[item].position;
    assert(!director_item_near(item,initial));
    director_event(sensor,EV_ENTITY,"t_activate");
    advance(60,30);
    Point current;
    director_pose(item,&current,NULL,NULL);
    assert(current.z<initial.z-.25f && fabsf(current.x-initial.x)<.01f);
    Point feet={current.x,current.y-1,current.z-director.def[item].radius};
    assert(director_item_near(item,feet));
    assert(initial.z-feet.z>director.def[item].radius+.15f);
    director_close();campaign_close();
}

static void boarding(unsigned hz){
    open_stage("p2_l2b-1",2);
    const unsigned deck=prop_of("::cr::ride");
    const unsigned rifle=director_find("::cr::ride::item 02");
    assert(rifle<director.count);
    Point initial=director.state[rifle].position;
    assert(director_item_near(rifle,initial));
    const float speed=5.25f/hz;
    Player p={.position={29,.5f,-38.5f}};
    Jump jump={0};
    // Walking off the dock before the crane arrives must still be a fall.
    for(unsigned i=0;i<hz/2 && !jump.airborne;i++)
        scene_move_gravity(&p,&jump,0,speed,1.f/hz,false,20,7.5f);
    assert(jump.airborne);
    director_event(director_find("::startroom::swing_door_dummy2::t1"),EV_ENTITY,"t_activate");
    advance(hz*13,hz);
    assert(campaign_props[deck].moved);
    assert(campaign_standing_on((Point){29,.375f,-35}).prop==(int)deck);
    for(unsigned n=0;n<3;n++){
        char name[64];snprintf(name,sizeof name,"::cr::ride::item 0%u",n);
        unsigned id=director_find(name);
        assert(id<director.count);
        Point item;
        director_pose(id,&item,NULL,NULL);
        assert(item.z<-30 && !director_item_near(id,director.state[id].position));
        Point feet=item;feet.y=.375f;
        assert(director_item_near(id,feet));
        Hit floor;int prop;
        item.y+=.10f;
        assert(campaign_floor_trace(2,item,.22f,&floor,&prop) && prop==(int)deck);
    }
    for(int lane=-1;lane<=1;lane++){
        p.position=(Point){29+lane*.76f,.5f,-38.5f};
        jump=(Jump){0};
        // A railing spans the edge. Step into it, stop, then jump on.
        for(unsigned i=0;i<hz/2;i++){
            scene_move_gravity(&p,&jump,0,speed,1.f/hz,false,20,7.5f);
            assert(!jump.airborne && p.position.y==.5f && p.position.z<=-37.78f);
        }
        scene_move_gravity(&p,&jump,0,0,1.f/hz,false,20,7.5f);
        assert(!jump.airborne);
        p.position.z=-38.98f;
        for(unsigned i=0;i<hz && (i==0 || jump.airborne);i++)
            scene_move_gravity(&p,&jump,0,speed,1.f/hz,i==0,20,7.5f);
        assert(!jump.airborne && campaign_standing_on(p.position).prop==(int)deck);
    }
    director_close();campaign_close();
}

// A shotgun throws an enemy 3.6 m unless a wall or furniture stops the body.
static void thrown_body(const char *stage,unsigned room,Point at,unsigned hz){
    open_stage(stage,room);
    float farthest=0;
    for(unsigned turn=0;turn<16;turn++){
        float yaw=turn*.3926991f,moved=0;
        Player body={.position=at};Jump jump={0};
        for(unsigned i=0;i<3*hz && !jump.airborne;i++){
            Point step=death_travel("death_shotgun_a",2.54f,3.64f,yaw,(float)i/hz,(float)(i+1)/hz);
            Point before=body.position;
            campaign_slide_body(room,&body,&jump,&step);
            assert(isfinite(body.position.x+body.position.y+body.position.z));
            // Never through a wall: the way just travelled stays open.
            float d=hypotf(body.position.x-before.x,body.position.z-before.z);
            if(d>.0001f){
                Point from=before,way={(body.position.x-before.x)/d,0,(body.position.z-before.z)/d};from.y+=1;
                Hit wall;int prop;
                assert(!campaign_ray_wall(room,from,way,d,&wall,&prop));
            }
        }
        moved=hypotf(body.position.x-at.x,body.position.z-at.z);
        assert(moved<3.65f);
        farthest=fmaxf(farthest,moved);
    }
    assert(farthest>3.6f);
    director_close();campaign_close();
}
// A body that reaches through a doorway is drawn past the edge of the opening.
static void body_in_doorway(const char *stage){
    open_stage(stage,1);
    unsigned across=0;
    for(unsigned id=1;id<director.count;id++){
        unsigned room=director.state[id].room;
        if(!(director.def[id].flags&4) || !campaign_enter(room))continue;
        for(int x=-6;x<=6;x++)for(int z=-6;z<=6;z++)for(unsigned turn=0;turn<8;turn++){
            const Point e=director.state[id].position;Hit floor,wall;int prop;CampaignExit exit;
            if(!campaign_enter(room) || !campaign_support_trace(room,(Point){e.x+x*.5f,e.y+1.2f,e.z+z*.5f},3,&floor,&prop))continue;
            Point feet=floor.point,way={sinf(turn*.785398f),0,cosf(turn*.785398f)},from={feet.x,feet.y+.16f,feet.z};
            Point head={feet.x+1.45f*way.x,feet.y+.12f,feet.z+1.45f*way.z};float limit=1.45f;
            if(campaign_ray_wall(room,from,way,limit,&wall,&prop) || !campaign_ray_exit(room,from,way,&limit,NULL,&exit) ||
               exit.room==room || !campaign_enter(exit.room))continue;
            bool whole=false;
            for(unsigned view=campaign_first_view(room);view!=255;view=campaign_next_view(view)){
                assert(campaign_lying_view(view,feet,feet)==view); // standing
                whole|=!campaign_lying_view(view,feet,head);
            }
            assert(whole);across++;
        }
    }
    assert(across>50);
    director_close();campaign_close();
}
static void crane_pit(unsigned hz){
    open_stage("p2_l2b-1",2);
    const unsigned detector=prop_of("::cr::kill_trigger");
    const unsigned deck=prop_of("::cr::ride");
    assert(director_lethal_contact(detector) && director_lethal_contact(prop_of("::cr::ride::kill")));
    assert(!director_lethal_contact(deck));
    // A pre-fix checkpoint can leave the dead rider and his weapon at
    // deck height after that deck has already moved several metres away.
    Point feet={30.153326f,.375f,-21.064095f};
    Hit hit;int prop;
    for(unsigned room=0;room<=2;room+=2){
        assert(campaign_enter(room));
        assert(campaign_floor_trace(2,feet,10,&hit,&prop) && prop==(int)detector);
        assert(fabsf(hit.point.y+3.75f)<.001f);
        assert(!campaign_has_ground(2,hit.point) && campaign_actor_support(2,hit.point).prop<0);
        assert(campaign_support_trace(2,feet,10,&hit,&prop) && prop<0);
        assert(fabsf(hit.point.y+7.5f)<.001f);
        assert(campaign_has_ground(2,hit.point));
    }
    Player body={.position=feet};
    Jump jump={0};HorizontalVelocity drift={0};
    for(unsigned i=0;i<hz*2;i++)
        scene_move_corpse(&body,&jump,&drift,(Point){0},1.f/hz,20,2,NULL);
    assert(!jump.airborne && fabsf(body.position.y+7.5f)<.001f);
    // The trigger remains reachable on a normal live fall.
    Player live={.position=feet};
    jump=(Jump){.airborne=true};
    for(unsigned i=0;i<hz && jump.airborne;i++)
        scene_move_gravity(&live,&jump,0,0,1.f/hz,false,20,7.5f);
    assert(!jump.airborne && fabsf(live.position.y+3.75f)<.001f);
    director_player(&live,2,false);
    assert(director.state[0].dead);
    director_close();campaign_close();
}

int main(void){
    lab_lasers();
    weapon_ledge();
    drawer_item();display_case();
    kitchen_window();
    garage_post("p3_l4-3",3,1);
    garage_post("p3_l4-3",0,2);
    garage_post("p3_l4-2",0,2);
    construction_post();
    backstage_floor();
    tunnel_rubble();
    attic_stairs(30);attic_stairs(20);attic_stairs(60);
    push_doors();
    kitchen_door();
    player_door("p3_l5-1",4,"::sec::sec_door",(Point){-.855f,-2.f,-.272f});
    player_door("p3_l5-2",2,"::startroom::d_door03",(Point){1.029f,-2.f,7.962f});
    player_door("p3_l5-2",1,"::corr04::d_door03",(Point){11.21f,-2.5f,2.11f});
    player_door("p3_l5-3",12,"::stairs01::d_door03",(Point){-1.957f,-1.5f,2.038f});
    bridge(20);bridge(30);bridge(60);
    boarding(20);boarding(30);boarding(60);
    crane_pit(20);crane_pit(30);crane_pit(60);
    thrown_body("p1_l1-1",4,(Point){12.15f,-1.5f,-.1f},20);thrown_body("p1_l1-1",4,(Point){12.15f,-1.5f,-.1f},60);
    body_in_doorway("p1_l1-1");body_in_doorway("p1_l3-3");
    puts("Window contacts, drawbridge crossings, crane boarding and passive support passed.");
    return 0;
}
