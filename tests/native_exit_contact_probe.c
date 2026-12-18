/* Exercise the original small floor-level exit chains, not synthetic scripts.
   Other sensors are disabled to isolate contact geometry from combat/setup. */
#include "../source/native/director.c"
#include <assert.h>
CampaignProp campaign_props[CAMPAIGN_PROPS];
static const char *assets;
FILE *campaign_file(const char *name){char path[1024];snprintf(path,sizeof path,"%s/%s",assets,name);return fopen(path,"rb");}
unsigned campaign_room_id(void){return director.state[0].room;}
static void open_exit(const char *stage,unsigned *sensor,Player *p){
    assert(director_open(stage,NULL,NULL));
    const char *name=!strcmp(stage,"p3_l2b-1")?"::valves::end_trigger":
        !strcmp(stage,"p3_l2b-2")?"::11_corridor::end_trigger":
        "::00_xfilescorridor02::d_door04::end_trigger";
    *sensor=director_find(name);assert(*sensor<director.count && prog.capsule_contacts[*sensor]);
    Point at;director_pose(*sensor,&at,NULL,NULL);
    *p=(Player){.position=at};
    // These three original sensors are placed directly on their corridor floor.
    // Max's torso is 90 cm above that floor, outside a 50 cm sensor + 38 cm body.
    Point center=at;center.y+=.9f;
    assert(!trigger_contact(center,at,director.def[*sensor].radius));
    for(unsigned i=1;i<director.count;i++)director.state[i].enabled=false;
    director.controls=true;
}
static void step(void){for(unsigned i=0;i<60 && !director.next_level;i++)director_tick(1.f/30);}
int main(int argc,char **argv){
    assert(argc>=2);assets=argv[1];
    const char *stages[]={"p3_l2b-1","p3_l2b-2","p3_l5-3"};
    const char *next[]={"p3_l2b-2","p3_l2b-3","p3_l5b-1"};
    for(unsigned i=0;i<3;i++){
        unsigned sensor;Player p;open_exit(stages[i],&sensor,&p);
        unsigned room=director.state[sensor].room;
        // Disabled contacts and contacts in unrelated rooms stay inactive.
        director_player(&p,room,false);step();assert(!director.next_level);
        director.state[sensor].enabled=true;
        director_player(&p,127,false);step();assert(!director.next_level);
        Player away=p;away.position.z+=3;
        director_player(&away,room,false);step();assert(!director.next_level);
        away=p;away.position.y-=3;
        director_player(&away,room,false);step();assert(!director.next_level);
        // A standing approach to the floor sensor runs its original fade/timer.
        director_player(&p,room,false);assert(director.state[sensor].inside);
        step();assert(!strcmp(director_text(director.next_level),next[i]));
        director_close();
        open_exit(stages[i],&sensor,&p);room=director.state[sensor].room;
        director.state[sensor].enabled=true;p.crouched=true;
        director_player(&p,room,false);step();
        assert(!strcmp(director_text(director.next_level),next[i]));director_close();
        printf("Floor exit standing/crouched and rejection cases passed: %s -> %s\n",stages[i],next[i]);
    }
    // Retain the bridge regression: the kill sphere below its deck does not
    // gain the capsule extension, and still detects a genuine fall.
    assert(!trigger_contact((Point){-27.375f,-2.1f,2.48255f},(Point){-27.375f,-8.74985f,2.48255f},6));
    assert(trigger_contact((Point){-27.375f,-7.f,2.48255f},(Point){-27.375f,-8.74985f,2.48255f},6));
    unsigned contacts=0,relays=0,doors=0;
    for(int stage=2;stage<argc;stage++){
        assert(director_open(argv[stage],NULL,NULL));
        unsigned activate=text_id("t_activate");
        for(unsigned id=0;id<director.count;id++)if(prog.capsule_contacts[id]){
            assert((prog.def[id].trigger==1 || prog.def[id].trigger==3) &&
                   !damaging_event(prog.def+id,activate,false));
            if(!transition_event(id,EV_ENTITY,activate,0)){
                if(player_door_sensor(id)){
                    assert(prog.def[id].trigger==1 && push_leaf(prog.def+id)<director.count);
                    doors++;
                    continue;
                }
                assert(arms_push_sensor(prog.def+id,activate));
                relays++;
                continue;
            }
            printf("TRANSITION\t%s\t%s\t%.3f\n",argv[stage],director_text(prog.def[id].name),prog.def[id].radius);contacts++;
        }
        director_close();
    }
    printf("Checked %d maps, %u exit contacts, %u door sensors and %u relay%s. Damage contacts retain their original range.\n",
           argc-2,contacts,doors,relays,relays==1?"":"s");
}
