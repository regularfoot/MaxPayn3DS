#include "game_rules.h"
#include "campaign_file.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
typedef struct {uint32_t saves;float pill;GameTuning tiers[3];} Profile;
typedef struct {
    char stage[32],chapter[48];
    float seconds,bonus,low_health,high_health,few_deaths,many_deaths,fast,slow,hard_health,hard_deaths,hard_time,gravity;
} LevelRules;
static Profile profiles[GAME_MODES];
static LevelRules level;
GameRun game_run;
enum GameMode selected_mode;
float game_gravity(void){return level.gravity;}
/* Both games put two intermediate levels between each pair of the listed ones,
   so a chapter moves the difficulty by a third of the way. */
const GameTuning *game_tuning(void){
    static GameTuning now;
    const GameTuning *middle=profiles[game_run.mode].tiers+1,*end=middle+(game_run.tier<0?-1:1);
    float share=fabsf((float)game_run.tier)/TIER_STEPS;
    const float *a=(const float*)middle,*b=(const float*)end;float *out=(float*)&now;
    for(unsigned i=0;i<sizeof now/sizeof(float);i++)out[i]=a[i]+(b[i]-a[i])*share;
    return &now;
}
unsigned game_save_limit(void){return profiles[game_run.mode].saves;}
float game_pill_fraction(void){return profiles[game_run.mode].pill;}
unsigned game_kill_bonus(void){return (unsigned)level.bonus;}
bool game_run_valid(const GameRun *s) {
    return s->mode<GAME_MODES && s->tier>=-TIER_STEPS && s->tier<=TIER_STEPS && isfinite(s->remaining) &&
           isfinite(s->elapsed) && isfinite(s->chapter_time) && isfinite(s->health_sum) &&
           isfinite(s->health_time) && s->health_time>=0 && s->elapsed>=0 && s->chapter_time>=0 &&
           memchr(s->chapter,0,sizeof s->chapter) && !strcmp(s->chapter,level.chapter);
}
static bool find_level(const char *stage,LevelRules *level) {
    FILE *f=campaign_file("difficulty.bin");if(!f)return false;
    struct {char tag[4];unsigned count;} h;
    bool found=false;
    if(fread(&h,sizeof h,1,f)==1 && (!memcmp(h.tag,"MPR1",4) || !memcmp(h.tag,"MPR2",4)) && h.count<=128 &&
       fread(profiles,sizeof(Profile),GAME_MODES,f)==GAME_MODES) {
        for(unsigned i=0;i<h.count;i++) {
            size_t bytes=h.tag[3]=='2'?sizeof *level:sizeof *level-sizeof(float);
            level->gravity=20;
            if(fread(level,bytes,1,f)!=1 || !isfinite(level->gravity) || level->gravity<=0 || !memchr(level->stage,0,sizeof level->stage) ||
               !memchr(level->chapter,0,sizeof game_run.chapter))break;
            if(!strcmp(level->stage,stage)){found=true;break;}
        }
    }
    fclose(f);return found;
}
bool game_rules_enter(const char *stage) {
    if(!find_level(stage,&level))return false;
    if(strcmp(game_run.chapter,level.chapter)) {
        memcpy(game_run.chapter,level.chapter,sizeof game_run.chapter);
        game_run.health_sum=game_run.health_time=0;
        game_run.saves=game_run.deaths=0;game_run.chapter_time=0;game_run.remaining=level.seconds;
    }
    return true;
}
void game_rules_watch(float health,float seconds) {
    game_run.health_sum+=health*seconds;game_run.health_time+=seconds;
}
/* The games' own rule, read from their programs. Health is the average over the
   chapter and counts the painkillers in hand, so it can exceed the full bar. */
void game_rules_finish(const char *next_stage,float health) {
    LevelRules next;
    // The Xbox game splits some chapters into several maps.
    if(next_stage && find_level(next_stage,&next) && !strcmp(next.chapter,level.chapter))return;
    if(game_run.health_time>0)health=game_run.health_sum/game_run.health_time;
    float deaths=game_run.deaths,seconds=game_run.chapter_time;
    int good=(health>level.high_health)+(deaths<level.few_deaths)+(seconds<level.fast);
    int bad=(health<level.low_health)+(deaths>level.many_deaths)+(seconds>level.slow);
    bool expert=health>level.hard_health || deaths<level.hard_deaths || seconds<level.hard_time;
    if(good>=2 || expert){if(game_run.tier<TIER_STEPS)game_run.tier++;}
    else if(bad>=2 && game_run.tier>-TIER_STEPS)game_run.tier--;
}
