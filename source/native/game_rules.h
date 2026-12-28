#ifndef MP_GAME_RULES_H
#define MP_GAME_RULES_H
#include <stdbool.h>
#include <stdint.h>
enum GameMode { FUGITIVE,HARD_BOILED,DEAD_ON_ARRIVAL,NEW_YORK_MINUTE,GAME_MODES };
typedef struct {
    float enemy_health,ammo,player_health,aim_radius,aim_height,regenerate,immediate,bullet_gain;
} GameTuning;
typedef struct {
    uint32_t mode,saves,deaths;
    int32_t tier;  // steps from the default, -TIER_STEPS..TIER_STEPS
    float remaining,elapsed,chapter_time;
    char chapter[40];
    float health_sum,health_time;  // these were unused zeroes in older saves
} GameRun;
enum { TIER_STEPS=3 };
extern GameRun game_run;
extern enum GameMode selected_mode;
const GameTuning *game_tuning(void);
float game_gravity(void);
bool game_rules_enter(const char *stage);
bool game_run_valid(const GameRun *run);
void game_rules_watch(float health_fraction,float seconds);
void game_rules_finish(const char *next_stage,float health_fraction);
unsigned game_save_limit(void);
float game_pill_fraction(void);
unsigned game_kill_bonus(void);
#endif
