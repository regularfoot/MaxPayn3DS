// Run from a directory containing romfs:/ with lower.ui, menu.ui and weapons.ui from a personal game build.
#include <assert.h>
#include <stddef.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdio.h>
// Like the console's SD card: a rename never replaces an existing file.
static int sd_rename(const char *from,const char *to){
    if(!access(to,F_OK))return -1;
    return rename(from,to);
}
#define rename sd_rename
#include "../source/native/ui.c"
#undef rename
static unsigned step,steps;
static uint32_t inputs[64],flips;
static touchPosition taps[64];
static uint16_t fb[400*240];
bool gspIsPresentPending(int dev){(void)dev;return false;}
void gspWaitForVBlank(void){}
void *gfxGetFramebuffer(int s,int e,void *w,void *h){(void)s;(void)e;(void)w;(void)h;return fb;}
void GSPGPU_FlushDataCache(void *p,size_t i){(void)p;(void)i;}
void gfxScreenSwapBuffers(int dev,bool f){(void)dev;(void)f;flips++;}
void gfxSetScreenFormat(int d,int f){(void)d;(void)f;}
void gfxSet3D(bool b){(void)b;}
void gfxFlushBuffers(void){}
void gfxSetDoubleBuffering(int d,bool f){(void)d;(void)f;}
bool aptMainLoop(void){return step<steps;}
void hidScanInput(void){assert(step<steps);step++;}
uint32_t hidKeysDown(void){return inputs[step-1];}
uint32_t hidKeysHeld(void){return hidKeysDown();}
void hidTouchRead(touchPosition *p){*p=taps[step-1];}
u64 svcGetSystemTick(void){return SYSCLOCK_ARM11*(u64)(step+1)/60;}
static unsigned pose_count;
unsigned pose_bank_count(void){return pose_count;}
static int16_t applied_bias[3];
void gyro_set_bias(const int16_t bias[3]){memcpy(applied_bias,bias,sizeof applied_bias);}
void gyro_prepare(bool enabled){(void)enabled;}
bool gyro_calibration_begin(void){return false;}
GyroCalibration gyro_calibration_tick(float dt,int16_t bias[3]){(void)dt;(void)bias;return GYRO_CALIBRATION_UNAVAILABLE;}
bool movie_play(const char *p){(void)p;return true;}
void bank_tick(void){}
unsigned bank_voice_languages(void){return 3;}
void room_pause_image(bool b){(void)b;}
void room_pause_overlay(bool b){(void)b;}
FILE *campaign_file(const char *p){(void)p;return NULL;}
enum GameMode selected_mode;


static void tap(unsigned x,unsigned y){inputs[steps]=KEY_TOUCH;taps[steps++]=(touchPosition){x,y};inputs[steps++]=0;}
static UiChoice pause_input(uint32_t key,int x,bool can_save){
    step=steps=0;
    if(key==KEY_TOUCH)tap(x,20);
    else inputs[steps++]=key;
    inputs[steps++]=KEY_START; // Resume if the shortcut is disabled.
    ui_save_slot=0;
    return menu_loop(true,can_save,NULL,NULL);
}
static void options_checks(void){
    // Every option fits on one page. Only a loaded game has animations.
    for(unsigned model=0;model<2;model++){
        new_model=model;
        assert(menu_entries(OPTIONS)==7 && menu_rows(OPTIONS)==7);
        assert(!entry_rect(OPTIONS,6,false).w);
        assert(entry_rect(OPTIONS,6,true).w==300);
        assert(!menu_selectable(OPTIONS,6,false) && !menu_selectable(OPTIONS,6,true));
        pose_count=1;
        for(int i=0;i<6;i++)assert(menu_selectable(OPTIONS,i,false));
        for(int i=4;i<=5;i++){
            int column=0;
            assert(menu_move(OPTIONS,i,KEY_DDOWN,true,&column)==6);
            assert(menu_move(OPTIONS,6,KEY_DUP,true,&column)==i);
        }
        step=steps=0;tap(50,165);tap(100,220);
        assert(menu_loop(true,false,NULL,NULL)==UI_ANIMATIONS);
        pose_count=0;
    }
    new_model=false;
}
static void quicksave_checks(void){
    char scratch[48];
    snprintf(scratch,sizeof scratch,"quickslot-%ld",(long)getpid());
    assert(!mkdir(scratch,0700) && !chdir(scratch));
    assert(!mkdir("sdmc:",0700) && !mkdir("sdmc:/3ds",0700) && !mkdir("sdmc:/3ds/maxpayne",0700));
    options_checks();
    for(int row=ROOT_QUICKSAVE;row<=ROOT_QUICKLOAD;row++){
        TouchRect r=entry_rect(ROOT,row,true);
        assert(text_width(root[row].name,14)<=r.w-18 && !entry_rect(ROOT,row,false).w);
    }
    assert(pause_input(KEY_Y,0,true)==UI_RESUME);
    assert(pause_input(KEY_TOUCH,235,true)==UI_RESUME);
    assert(pause_input(KEY_X,0,false)==UI_RESUME);
    assert(pause_input(KEY_TOUCH,140,false)==UI_RESUME);
    assert(pause_input(KEY_X,0,true)==UI_SAVE && ui_save_slot==1);
    assert(pause_input(KEY_TOUCH,140,true)==UI_SAVE && ui_save_slot==1);
    assert(save_write(ui_save_slot,"tutorial","entry",1,"test",4));
    assert(pause_input(KEY_Y,0,false)==UI_LOAD && ui_save_slot==1);
    assert(pause_input(KEY_TOUCH,235,true)==UI_LOAD && ui_save_slot==1);
    step=steps=0;
    inputs[steps++]=KEY_DUP;inputs[steps++]=0;
    inputs[steps++]=KEY_DRIGHT;inputs[steps++]=KEY_A;
    assert(menu_loop(true,true,NULL,NULL)==UI_LOAD && ui_save_slot==1);
    // Both headers remain readable. The menu and hotkey must use the same
    // intact generation as the loader, even across a chapter change.
    assert(save_write(1,"p3_l3-3","storage",42,"next",4));
    FILE *bad=fopen("sdmc:/3ds/maxpayne/save01b.dat","rb+");
    assert(bad && !fseek(bad,sizeof(SaveHeader),SEEK_SET) && fputc('!',bad)!=EOF && !fclose(bad));
    step=steps=0;tap(230,110);tap(60,102);
    assert(menu_loop(true,true,NULL,NULL)==UI_LOAD && ui_save_slot==1);
    assert(slot_valid[1] && !strcmp(slot_info[1].stage,"tutorial") && !strcmp(slot_info[1].room,"entry"));
    assert(pause_input(KEY_Y,0,false)==UI_LOAD && ui_save_slot==1);
    assert(!remove("sdmc:/3ds/maxpayne/save01a.dat"));
    assert(pause_input(KEY_Y,0,false)==UI_RESUME && !slot_valid[1] && !any_save);
    assert(!remove("sdmc:/3ds/maxpayne/save01b.dat"));
    assert(!rmdir("sdmc:/3ds/maxpayne") && !rmdir("sdmc:/3ds") && !rmdir("sdmc:"));
    assert(!chdir("..") && !rmdir(scratch));
}
static void navigation_checks(void){
    memset(slot_valid,0,sizeof slot_valid);slot_valid[0]=true;
    any_save=allow_save=cleared=true;modes=15;
    int column=0,at=menu_first(ROOT,false);assert(at==0);
    const uint32_t directions[]={KEY_DDOWN,KEY_DRIGHT,KEY_DDOWN,KEY_DLEFT,KEY_DDOWN,KEY_DRIGHT,KEY_DUP,KEY_DUP,KEY_DUP,KEY_DDOWN};
    const int expected[]={2,3,5,1,6,7,5,3,0,3};
    for(unsigned i=0;i<sizeof expected/sizeof *expected;i++){
        at=menu_move(ROOT,at,directions[i],false,&column);assert(at==expected[i]);
    }
    assert(menu_move(ROOT,0,KEY_DLEFT,false,&column)==0);
    column=0;assert(menu_move(ROOT,0,KEY_DDOWN,true,&column)==4);
    assert(menu_move(ROOT,4,KEY_DRIGHT,true,&column)==3);
    assert(menu_move(ROOT,3,KEY_DDOWN,true,&column)==7);
    assert(menu_move(ROOT,7,KEY_DLEFT,true,&column)==5);
    assert(menu_move(ROOT,5,KEY_DDOWN,true,&column)==6);
    assert(menu_move(ROOT,6,KEY_DRIGHT,true,&column)==2);
    allow_save=false;column=0;assert(menu_move(ROOT,0,KEY_DDOWN,true,&column)==3);
    column=0;at=0;
    at=menu_move(OPTIONS,at,KEY_DRIGHT,false,&column);assert(at==1);
    at=menu_move(OPTIONS,at,KEY_DDOWN,false,&column);assert(at==3);
    at=menu_move(OPTIONS,at,KEY_DDOWN,false,&column);assert(at==5);
    at=menu_move(OPTIONS,at,KEY_DDOWN,false,&column);assert(at==5); // No gallery from the title screen.
    at=menu_move(OPTIONS,at,KEY_DUP,false,&column);assert(at==3);
    column=0;assert(menu_move(SETS,0,KEY_DDOWN,false,&column)==2);
    assert(menu_move(SETS,2,KEY_DRIGHT,false,&column)==3);
    assert(menu_move(SETS,3,KEY_DUP,false,&column)==1);
    for(int i=2;i<=3;i++){
        column=0;
        assert(menu_move(SETS,i,KEY_DDOWN,false,&column)==TUROK);
        assert(menu_move(SETS,TUROK,KEY_DUP,false,&column)==i);
    }
    column=0;assert(menu_move(SAVE_SLOTS,3,KEY_DDOWN,false,&column)==4);
    assert(menu_move(SAVE_SLOTS,4,KEY_DUP,false,&column)==3);
    assert(menu_move(SAVE_SLOTS,0,KEY_DUP,false,&column)==0);
    assert(menu_move(SAVE_SLOTS,menu_entries(SAVE_SLOTS)-1,KEY_DDOWN,false,&column)==menu_entries(SAVE_SLOTS)-1);
    memset(slot_valid,0,sizeof slot_valid);slot_valid[2]=slot_valid[5]=true;
    column=0;assert(menu_move(LOAD_SLOTS,2,KEY_DDOWN,false,&column)==5);
    assert(menu_valid_position(LOAD_SLOTS,4,false)==5);
    assert(next_menu_page(LOAD_SLOTS,0,false)==5);
    assert(next_menu_page(LOAD_SLOTS,4,false)==2); // Empty trailing pages wrap.
    slot_valid[12]=true;
    assert(next_menu_page(LOAD_SLOTS,4,false)==12 && next_menu_page(LOAD_SLOTS,12,false)==2);
    slot_valid[12]=false;
    assert(menu_first(ROOT,false)==2); // No autosave: start on New Game, not Tutorial.
    assert(menu_keys(KEY_CPAD_UP)==KEY_DUP && menu_keys(KEY_CPAD_RIGHT|KEY_A)==(KEY_DRIGHT|KEY_A));
    MenuRepeat repeat={0};
    assert(menu_repeat(&repeat,KEY_DDOWN,KEY_DDOWN,0,true,false)==KEY_DDOWN);
    assert(!menu_repeat(&repeat,0,KEY_DDOWN,SYSCLOCK_ARM11/4,true,false));
    assert(menu_repeat(&repeat,0,KEY_DDOWN,SYSCLOCK_ARM11/3,true,false)==KEY_DDOWN);
    assert(!menu_repeat(&repeat,0,0,SYSCLOCK_ARM11,true,false) && !repeat.key);
    assert(menu_repeat(&repeat,KEY_DRIGHT,KEY_DRIGHT,0,false,false)==KEY_DRIGHT);
    assert(!menu_repeat(&repeat,0,KEY_DRIGHT,SYSCLOCK_ARM11,false,false)); // Toggles do not oscillate while held.
    assert(menu_repeat(&repeat,KEY_DRIGHT,KEY_DRIGHT,0,true,true)==KEY_DRIGHT);
    assert(menu_repeat(&repeat,0,KEY_DRIGHT,SYSCLOCK_ARM11/4,true,true)==KEY_DRIGHT);
    repeat=(MenuRepeat){0};
    assert(menu_repeat(&repeat,KEY_DUP,KEY_DUP,0,true,false)==KEY_DUP);
    assert(!menu_repeat(&repeat,KEY_DRIGHT,KEY_DUP,1,true,false));
    assert(menu_repeat(&repeat,0,KEY_DRIGHT,2,true,false)==KEY_DRIGHT);
    // Every available entry remains reachable, including incomplete grid rows.
    for(unsigned i=0;i<=SAVE_BONUS;i++)slot_valid[i]=true;
    for(unsigned paused=0;paused<2;paused++)for(enum Page page=ROOT;page<=GYRO_SENSITIVITY;page++){
        if(!menu_entries(page))continue;
        bool reached[64]={0};int queue[64],head=0,tail=0;
        int first=menu_first(page,paused);reached[first]=true;queue[tail++]=first;
        while(head<tail){
            int from=queue[head++];
            const uint32_t arrows[]={KEY_DUP,KEY_DDOWN,KEY_DLEFT,KEY_DRIGHT};
            for(unsigned d=0;d<4;d++){
                int lane=0,to=menu_move(page,from,arrows[d],paused,&lane);
                if(!reached[to]){reached[to]=true;queue[tail++]=to;}
            }
        }
        for(int i=0;i<menu_entries(page);i++)if(menu_selectable(page,i,paused))assert(reached[i]);
    }
}
static void submenu_checks(void){
    uint8_t horizontal=ui_settings.stick_horizontal,gyro=ui_settings.gyro;
    ui_settings.stick_horizontal=100;ui_settings.gyro=1;
    // Enter through Controls, then use both Back actions.
    step=steps=0;tap(230,172);tap(50,165); // Controls
    tap(230,115); // Gyroscope
    tap(50,100); // Gyro sensitivity
    inputs[steps++]=KEY_B;inputs[steps++]=KEY_B;
    tap(50,165); // Controls -> Aim Sensitivity
    tap(64,105); // minimum horizontal sensitivity
    tap(270,20); // back to Controls
    tap(230,115);tap(50,60); // Gyroscope -> toggle
    assert(menu_loop(false,false,NULL,NULL)==UI_EXIT);
    assert(ui_settings.stick_horizontal==MIN_PERCENT && !ui_settings.gyro);
    ui_settings.stick_horizontal=horizontal;ui_settings.gyro=gyro;
}
static void stick_checks(void){
    UiSettings original=ui_settings;
    assert(!ui_settings.swap_sticks);
    new_model=true;
    assert(menu_entries(CONTROLS)==6 && controls[5].argument==SWAP_STICKS);
    GameSticks standard=ui_game_sticks(0,150,-80,24,-150);
    assert(standard.x==1 && standard.z<0 && standard.turn==0 && standard.pitch==-1);
    // Title menu, touch the full-width switch.
    step=steps=0;tap(230,172);tap(50,165);tap(270,212);
    assert(menu_loop(false,false,NULL,NULL)==UI_EXIT && swapped_sticks());
    GameSticks swapped=ui_game_sticks(0,150,-80,24,-150);
    assert(swapped.x==standard.turn && swapped.z==standard.pitch);
    assert(swapped.turn==standard.x && swapped.pitch==standard.z);
    assert(strstr(binding_label(&movement[0]),"C-Stick"));
    assert(ui_game_sticks(0,0,0,20,-20).x==0 && ui_game_sticks(0,0,0,20,-20).z==0);
    const char *path=config,*temp=config_temp;
    config="stick-test.bin";config_temp="stick-test.tmp";
    write_settings();assert(!settings_dirty);
    ui_settings.swap_sticks=0;
    assert(read_current_settings(config) && swapped_sticks());
    new_model=false;
    assert(menu_entries(CONTROLS)==5 && !swapped_sticks());
    assert(ui_game_sticks(0,150,0,0,0).x==1 && ui_settings.swap_sticks==1);
    assert(strstr(binding_label(&movement[0]),"Circle Pad"));
    // Pause menu, reach the switch by D-Pad and toggle with A.
    new_model=true;step=steps=0;tap(50,165);tap(50,165);
    for(int i=0;i<3;i++){inputs[steps++]=KEY_DDOWN;inputs[steps++]=0;}
    inputs[steps++]=KEY_A;
    assert(menu_loop(true,false,NULL,NULL)==UI_EXIT && !swapped_sticks());
    write_settings();assert(!settings_dirty);
    ui_settings.swap_sticks=1;
    assert(read_current_settings(config) && !swapped_sticks());
    // A complete temporary file is newer than the one it could not replace.
    ui_settings.swap_sticks=1;config="stick-test.new";settings_dirty=true;write_settings();config="stick-test.bin";
    assert(!rename("stick-test.new",config_temp));ui_settings.swap_sticks=0;
    read_settings();assert(swapped_sticks() && access(config_temp,F_OK));
    ui_settings.swap_sticks=0;assert(read_current_settings(config) && swapped_sticks());
    ui_settings.swap_sticks=0;settings_dirty=true;write_settings();assert(!settings_dirty);
    for(int model=0;model<2;model++){
        new_model=model;
        ui_settings.scheme=0;
        ui_settings.swap_sticks=1;
        step=steps=0;tap(230,172);tap(230,165);tap(160,170);
        assert(menu_loop(false,false,NULL,NULL)==UI_EXIT && turok());
        assert(menu_entries(CONTROLS)==5 && !swapped_sticks());
        assert(ui_game_keys(KEY_A|KEY_B|KEY_X|KEY_Y)==0);
        assert(ui_game_keys(KEY_X|KEY_R)==KEY_L);
        assert(ui_game_keys(KEY_L)==KEY_R);
        assert(ui_game_keys(KEY_X|KEY_L|KEY_R)==(KEY_R|KEY_L));
        assert(strstr(binding_label(&movement[5]),"/ R"));
        assert(ui_game_keys(KEY_DUP)==KEY_A && ui_game_keys(KEY_DDOWN)==KEY_B);
        assert(ui_game_keys(KEY_DRIGHT)==KEY_X && ui_game_keys(KEY_DLEFT)==KEY_Y);
        GameSticks diagonal=ui_game_sticks(KEY_X|KEY_Y,150,-150,150,150);
        assert(diagonal.x<-.7f && diagonal.z>.7f && diagonal.turn==1 && diagonal.pitch==-1);
        assert(fabsf(diagonal.x*diagonal.x+diagonal.z*diagonal.z-1)<.001f);
        GameSticks opposite=ui_game_sticks(KEY_A|KEY_Y|KEY_B|KEY_X,0,0,150,150);
        assert(!opposite.x && !opposite.z && !opposite.turn && !opposite.pitch);
        assert(ui_game_sticks(KEY_A,0,0,0,0).x==1 && ui_game_sticks(KEY_B,0,0,0,0).z==-1);
        write_settings();ui_settings.scheme=0;
        assert(read_current_settings(config) && turok());
        ui_settings.scheme=0;assert(swapped_sticks()==new_model);
    }
    remove(config);config=path;config_temp=temp;
    ui_settings=original;new_model=false;
}
int main(void){
    assert(ui_init(NULL,false));
    // Both alphabets retain partial edge coverage at every native font size.
    for(int px=FONT_FIRST;px<=FONT_LAST;px++){
        box(0,0,W,H,BLACK);text_px(3,3,px,"Menu / Меню 123",WHITE,200);
        unsigned softened=0,solid=0;
        for(int x=0;x<W;x++)for(int y=0;y<H;y++){
            uint16_t pixel=screen[x*H+H-1-y];
            softened+=pixel!=BLACK && pixel!=WHITE;solid+=pixel==WHITE;
        }
        assert(softened && solid);
        box(0,0,W,H,BLACK);text_px(-3,-5,px,"Clipping / Обрезка",WHITE,40);
        for(int x=40;x<W;x++)for(int y=0;y<H;y++)assert(screen[x*H+H-1-y]==BLACK);
    }
    // A damaged or stale packed font must fail validation, never read beyond its bitmap.
    FILE *bad_font=tmpfile();assert(bad_font);
    uint32_t header[]={FONT_FIRST,FONT_LAST,FONT_COUNT,1};
    Glyph saved=font[0][0];font[0][0].offset=2;
    assert(fwrite(header,sizeof header,1,bad_font)==1 && fwrite(font,sizeof font,1,bad_font)==1);
    rewind(bad_font);assert(!load_font(bad_font));fclose(bad_font);font[0][0]=saved;
    bad_font=tmpfile();assert(bad_font);header[3]=1024*1024;
    assert(fwrite(header,sizeof header,1,bad_font)==1 && fwrite(font,sizeof font,1,bad_font)==1);
    rewind(bad_font);assert(!load_font(bad_font));fclose(bad_font);
    unsigned initial_voice=ui_settings.voice;
    tap(230,172); // Main menu -> Options.
    tap(50,65); // Aim sensitivity.
    tap(285,105); // Increase stick X.
    tap(256,105); // Maximum of stick X track.
    tap(260,20); // Back -> Options.
    tap(240,65); // Gyroscope.
    tap(260,60); // Enable gyro.
    tap(100,100); // Gyro sensitivity submenu.
    tap(280,105); // Increase gyro X.
    tap(260,20); // Back -> Gyroscope.
    tap(280,170); // Increase gyro dead zone.
    tap(256,170); // Drag to maximum.
    tap(64,170); // Drag to zero (the sensitivity slider starts at 25 instead).
    tap(280,170); // One half-degree step from zero.
    tap(260,20); // Back -> Options.
    tap(50,120); // Gameplay.
    tap(220,135); // Auto Aim.
    tap(230,221); // Second page.
    tap(200,62); // Auto weapon switch.
    tap(260,20); // Back -> Options.
    tap(240,120); // Sound.
    tap(250,186); // Voice language.
    tap(260,20); // Back -> Options.
    tap(260,20); // Back -> Main menu.
    assert(menu_loop(false,false,NULL,NULL)==UI_EXIT);
    assert(ui_settings.stick_horizontal==250);
    assert(ui_settings.stick_vertical==100);
    assert(ui_settings.gyro==1 && ui_settings.gyro_deadzone==1);
    assert(ui_settings.gyro_horizontal==105 && ui_settings.gyro_vertical==100);
    assert(ui_settings.sky_textures==0 && ui_settings.world_textures==0);
    assert(ui_settings.autoaim && ui_settings.autoswitch);
    assert(ui_settings.voice!=initial_voice);
    for(enum Page p=ROOT;p<=GYRO_SENSITIVITY;p++){
        for(unsigned paused=0;paused<2;paused++)for(int i=0;i<menu_rows(p);i++){
            TouchRect a=entry_rect(p,i,paused);if(!a.w)continue;
            assert(a.x>=0 && a.y>=0 && a.x+a.w<=320 && a.y+a.h<=240);
            if(p!=ROOT)assert(!inside(a,back_rect.x,back_rect.y));
            for(int j=0;j<i;j++){
                TouchRect b=entry_rect(p,j,paused);if(!b.w)continue;
                assert(a.x>=b.x+b.w || b.x>=a.x+a.w || a.y>=b.y+b.h || b.y>=a.y+a.h);
            }
        }
    }
    // Updating the closed weapon tile must never paint outside its touch bounds.
    uint16_t outside[320*240];TouchRect weapon_rect=touch_rects[TOUCH_WEAPON];
    for(int gun=0;gun<TOUCH_WEAPON_COUNT;gun++){
        ui_hud("Chapter 5","Find the exit.","Weapon",76,3,0,7,80,false,0,true,0,0,false);
        memcpy(outside,screen,sizeof outside);ui_weapon_palette(0x7fff,0x7fff,gun);
        for(int x=0;x<320;x++)for(int y=0;y<240;y++)if(!inside(weapon_rect,x,y))
            assert(screen[x*240+239-y]==outside[x*240+239-y]);
    }
    // Reload/empty status never changes the actual icon pixels or its position.
    uint16_t normal[76*21];
    for(unsigned variant=0;variant<3;variant++){
        ui_hud("Chapter 5","Find a way out of the hotel. Reach the street through the courtyard.","Pump Shotgun",76,3,0,variant?0:5,26,variant==1,0,true,0,0,false);
        ui_weapon_palette(0x7fff,0x7fff,3);
        unsigned i=0;for(int y=9;y<30;y++)for(int x=174;x<250;x++,i++){
            if(!variant)normal[i]=screen[x*240+239-y];else assert(normal[i]==screen[x*240+239-y]);
        }
    }
    // New and both older MPS2 sizes preserve existing controls and voice.
    UiSettings original=ui_settings;
    const size_t sizes[]={offsetof(UiSettings,voice),offsetof(UiSettings,gyro_deadzone),offsetof(UiSettings,gyro_bias),STICK_OFFSET,SETTINGS_BYTES};
    for(unsigned version=0;version<5;version++){
        UiSettings saved=original;saved.swap_sticks=1;saved.gyro_deadzone=8;saved.gyro_bias[0]=1500;saved.gyro_bias[1]=-2500;
        FILE *f=fopen("ui-settings-roundtrip.tmp","wb");assert(f);
        assert(fwrite("MPS2",1,4,f)==4 && fwrite(&saved,1,sizes[version],f)==sizes[version]);fclose(f);
        ui_settings=original;ui_settings.gyro_deadzone=GYRO_DEADZONE_DEFAULT;
        assert(read_current_settings("ui-settings-roundtrip.tmp"));
        assert(ui_settings.swap_sticks==(version==4));
        assert(ui_settings.gyro_deadzone==(version>=2?8:GYRO_DEADZONE_DEFAULT));
        assert(ui_settings.stick_horizontal==original.stick_horizontal && ui_settings.voice==original.voice);
        assert(ui_settings.gyro_bias[0]==(version>=3?1500:0) && applied_bias[1]==(version>=3?-2500:0));
        remove("ui-settings-roundtrip.tmp");
    }
    ui_settings=original;
    ui_settings.gyro_deadzone=0;assert(!change(GYRO_DEADZONE,-1));
    assert(change(GYRO_DEADZONE,1) && ui_settings.gyro_deadzone==1);
    ui_settings.gyro_deadzone=GYRO_DEADZONE_MAX;assert(!change(GYRO_DEADZONE,1));
    assert(change(GYRO_DEADZONE,-1) && ui_settings.gyro_deadzone==GYRO_DEADZONE_MAX-1);
    ui_settings=original;
    unsigned preferred=ui_settings.voice;
    UiSettings old=ui_settings;old.stick_horizontal=175;
    FILE *migration=fopen("ui-settings-migration.tmp","wb");assert(migration);
    assert(fwrite("MPS2",1,4,migration)==4);
    assert(fwrite(&old,1,offsetof(UiSettings,voice),migration)==offsetof(UiSettings,voice));fclose(migration);
    ui_settings.stick_horizontal=100;
    assert(read_current_settings("ui-settings-migration.tmp"));remove("ui-settings-migration.tmp");
    assert(ui_settings.stick_horizontal==175 && ui_settings.voice==preferred);
    assert(change(VOICE,1) && ui_settings.voice!=preferred);
    stick_checks();
    navigation_checks();
    quicksave_checks();
    submenu_checks();
    step=steps=0;memset(inputs,0,sizeof inputs);full_training=false;
    inputs[steps++]=KEY_CPAD_DOWN;inputs[steps++]=0;inputs[steps++]=KEY_A;
    assert(menu_loop(false,false,NULL,NULL)==UI_TUTORIAL);
    full_training=true;
    for(unsigned practice=0;practice<=1;practice++){
        step=steps=0;memset(inputs,0,sizeof inputs);
        inputs[steps++]=KEY_CPAD_DOWN;inputs[steps++]=0;inputs[steps++]=KEY_A;inputs[steps++]=0;
        if(practice){inputs[steps++]=KEY_CPAD_RIGHT;inputs[steps++]=0;}
        inputs[steps++]=KEY_A;
        assert(menu_loop(false,false,NULL,NULL)==(practice?UI_PRACTICE:UI_ORIGINAL_TUTORIAL));
    }
    puts("Native UI: spatial button navigation, paging, disabled entries, Circle Pad, repeat, antialiased text, touch navigation and settings passed");
    return 0;
}
