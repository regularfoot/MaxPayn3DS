#ifndef MP_CAMPAIGN_H
#define MP_CAMPAIGN_H
#include "ui.h"
#include "actor.h"
#include <citro3d.h>
#include <stdio.h>
bool campaign_play(const char *stage,int load_slot,UiChoice *next,FILE *journal);
ActorLight room_model_light(unsigned room,const Player *body,bool campaign,bool cinematic);
ActorLight campaign_model_light(unsigned slot);
float campaign_flash_source(Point *src,Point *dir);
Point campaign_actor_feet(unsigned slot);
unsigned campaign_actor_view(unsigned slot,unsigned view,bool crouched);
// Turns the model of a dead body onto the stairs or the slope it lies on.
void campaign_lay_down(unsigned slot,C3D_Mtx *model);
bool campaign_actor_grounded_room(unsigned slot);
uint32_t campaign_actor_light(unsigned slot);
void campaign_draw_items(int uniform,const C3D_Mtx *combined);
bool campaign_reticle_visible(void);
void campaign_draw_weapon(unsigned instance,const Animation *animation,int uniform,const C3D_Mtx *body);
void campaign_prepare_weapon_effects(unsigned visible,unsigned count);
#endif
