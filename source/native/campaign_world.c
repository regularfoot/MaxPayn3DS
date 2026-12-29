#include "campaign_file.h"
#include "alpha_pass.h"
#include "campaign_world.h"
#include "mesh_order.h"
#include "campaign_bounds.h"
#include "campaign_combat.h"
#include "scene.h"
#include "portal.h"
#include "particles.h"
#include "director.h"
#include "texture.h"
#include "ui.h"
#include "depth_bias.h"
#include "world_depth.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {Point pos;float uv[2],light[2];} Vertex;
typedef struct {uint16_t base,light;int32_t prop;uint32_t count;} Batch;
#include "mesh_split.h"
enum { TEXTURE_INDEX=0x1fff, DEPTH_DECAL=0x2000, BLEND_SOLID_CORE=0x4000, ALPHA_TEST_127=0x8000 };
enum { CULL_BACK_FACES=0x2000 };
// Remote traces have no joined scene buffer. Encode the original face and its
// prop until the impact has been anchored in the receiving room.
enum { GUEST_FACE_SHIFT=17, GUEST_FACE_MASK=(1u<<GUEST_FACE_SHIFT)-1, GUEST_FACE_TAG=CAMPAIGN_PROPS<<GUEST_FACE_SHIFT };
static bool remote_guest_face(unsigned face){return (face&~(GUEST_FACE_TAG-1u))==GUEST_FACE_TAG;}
static unsigned guest_face_prop(unsigned face){return (face-GUEST_FACE_TAG)>>GUEST_FACE_SHIFT;}
typedef struct {Point lo,hi;} RayBounds;
typedef struct {
    Batch *batches;
    RayBounds *bounds;
    float *area; // Per batch, in square metres.
    Vertex *vertices;
    unsigned *starts;  // Per batch: its first vertex, or its first index with INDEXED set.
    uint16_t *indices; // Behind the vertices, in the same allocation.
    unsigned count,total,modes;
    C3D_BufInfo binding;
} Mesh;
typedef struct {
    char magic[4];uint32_t rooms,textures,start,props;Point position;float yaw;
} Header;
typedef struct {char name[64];uint32_t batches,solids,exits,vertices;} RoomInfo;
typedef struct {
    int32_t prop;uint32_t count,first;
    Triangle *original;
    Point lo,hi;
    bool moved,displaced,player_overlap;
    uint8_t mask;bool pierceable;
    float matrix[12];
} Solid;
typedef struct {uint32_t bits[CAMPAIGN_PROPS/32];unsigned count;} PropSet;
typedef struct {
    CampaignExit exit;
    Point verts[PORTAL_VERTICES];
    uint8_t indices[3*(PORTAL_VERTICES-2)];
    unsigned start,count;
    RayBounds box;
    C3D_Mtx inverse;float yaw;
    uint64_t sound_checked;uint32_t sound_revision[2];Point sound_opening;
    bool sound_open,sound_center_open;
} Aperture;
typedef struct GuestMesh {
    unsigned owner;
    C3D_Mtx placement;
    PropSet props;
    PropSet inside; // Those of them that still reach into the room itself.
    struct GuestMesh *next;
} GuestMesh;
// "matrix" and "mask" are those the joined faces were last built with.
typedef struct {const Solid *solid;unsigned owner,first;float placement[12],matrix[12];uint16_t mask;bool built;unsigned shifts;} GuestSolid;
typedef struct {Point position;float radius;Point rgb;} MapLight;
typedef struct {unsigned room;Point position,axis,rgb;float radius,inner_cos,outer_cos;} ConeLight;
typedef struct {
    GuestMesh *guests;
    MapLight *lamps;unsigned lamp_count;
    ConeLight *cones;unsigned cone_count;
    RoomInfo info;
    Aperture *openings;
    Mesh geometry, masks;
    RayBounds bounds;
    uint8_t *solid_data,*materials,*masks_live;
    unsigned solid_bytes,faces;bool check_player,pierceable;
    SceneBounds *blocks,*live_blocks;
    Solid *solids;
    float grid[4];
    uint8_t light[16][3];
} StageRoom;
static StageRoom training_light;
typedef struct {unsigned room,tag,first,second;C3D_Mtx inverse;float yaw;} PortalView;
static struct {
    FILE *file;
    Header h;
    uint32_t *offset;
    C3D_Tex *textures;
    bool *loaded;
    bool enhanced;
    uint32_t optional[32],detail_sky;
    Mesh sky;unsigned blend_view;uint32_t beacon_color;
    StageRoom *rooms;
    uint8_t blast_passable[(CAMPAIGN_PROPS+7)/8];
    PortalView views[CAMPAIGN_VIEWS];
    unsigned view_count;
    uint8_t first_view[128],next_view[CAMPAIGN_VIEWS];
    bool prepared,collision_ready;
    RoomInfo info;
    Solid *solids;
    Triangle *collision;
    uint8_t *collision_masks;
    Triangle *joined;uint8_t *joined_masks;SceneBounds *joined_blocks;
    unsigned joined_capacity,guest_count;
    unsigned joined_room; // current room plus one while the joined buffers start with its faces
    GuestSolid guest_solids[CAMPAIGN_PROPS];
    Aperture *openings;
    unsigned current,camera_path[2],surface_mask,draw_modes;
    struct { RayBounds box; unsigned room; bool used,moved,placed; float matrix[12]; } prop_bounds[CAMPAIGN_PROPS];
} world;
CampaignProp campaign_props[CAMPAIGN_PROPS];
_Static_assert(sizeof(Header)==36 && sizeof(RoomInfo)==80 && sizeof(Batch)==12 && sizeof(CampaignExit)==72,"Campaign scene layout");

static bool read_data(void *out,size_t size,size_t count) {
    return !count || fread(out,size,count,world.file)==count;
}
static bool seek_to(unsigned index) {return fseek(world.file,world.offset[index],SEEK_SET)==0;}
static bool in_vram(const void *p){return (uintptr_t)p-0x1f000000u<0x600000u;}
static void free_mesh(Mesh *mesh) {
    if(mesh->vertices){if(in_vram(mesh->vertices))vramFree(mesh->vertices);else linearFree(mesh->vertices);}
    free(mesh->batches);free(mesh->bounds);free(mesh->area);free(mesh->starts);*mesh=(Mesh){0};
}
static void clear_room(void) {
    scene_close();
    world.solids=NULL;world.collision=NULL;world.collision_masks=NULL;
    world.collision_ready=false;
    world.guest_count=0;world.joined_room=0;
    memset(&world.info,0,sizeof world.info);
}
// The GPU reads textures from main memory slower than it fills pixels. Copies of
// those that cover most of a room go to the video memory that is still free.
// The originals stay, so a copy can be dropped at any time.
static struct {
    struct {unsigned id;void *slow;} copy[32];
    unsigned count,room,waiting,steady; // Rooms plus one; 0 is none.
} fast;
static void fast_drop(unsigned i){
    C3D_Tex *tex=world.textures+fast.copy[i].id;
    vramFree(tex->data);tex->data=fast.copy[i].slow;fast.copy[i]=fast.copy[--fast.count];
}
// Once the view has stayed in another room for a moment. Running through a
// door and back must not copy a megabyte each time.
bool campaign_textures_due(void){
    if(!world.file || !world.enhanced)return false;
    unsigned room=world.views[0].room+1;
    if(room!=fast.waiting){fast.waiting=room;fast.steady=0;}
    return fast.steady<20?(fast.steady++,false):fast.room!=room;
}
static bool set_contains(const PropSet *set,unsigned id);
static void fast_score(float *score,const StageRoom *r,const PropSet *only,float weight){
    for(unsigned i=0;r->geometry.area && i<r->geometry.count;i++){
        const Batch *b=r->geometry.batches+i;
        if((b->prop>=0 && campaign_props[b->prop].hidden) || (only && (b->prop<0 || !set_contains(only,b->prop))))continue;
        score[b->base&TEXTURE_INDEX]+=weight*r->geometry.area[i];
    }
}
// Citro3D queues only 32 GPU commands per frame.
// Only with the GPU idle and no recorded frame waiting: those hold addresses.
void campaign_place_textures(size_t keep){
    fast.room=world.views[0].room+1;
    float *score=calloc(world.h.textures,sizeof *score);if(!score)return;
    const StageRoom *r=world.rooms+world.views[0].room;
    fast_score(score,r,NULL,1);
    // A train that stands here can belong to another room.
    for(const GuestMesh *g=r->guests;g;g=g->next)if(g->inside.count)fast_score(score,world.rooms+g->owner,&g->inside,1);
    for(unsigned i=0;i<r->info.exits;i++)fast_score(score,world.rooms+r->openings[i].exit.room,NULL,.2f);
    unsigned pick[32],picks=0;size_t room=vramSpaceFree();
    for(unsigned i=0;i<fast.count;i++)room+=C3D_TexCalcTotalSize(world.textures[fast.copy[i].id].size,world.textures[fast.copy[i].id].maxLevel);
    while(picks<32){
        // The most area for each byte first, as far as they fit.
        unsigned best=0;float gain=0;
        for(unsigned id=2;id<world.h.textures;id++){
            const C3D_Tex *t=world.textures+id;
            if(score[id]<=0 || !world.loaded[id])continue;
            bool copied=false;
            for(unsigned i=0;i<fast.count;i++)copied|=fast.copy[i].id==id;
            size_t bytes=C3D_TexCalcTotalSize(t->size,t->maxLevel);
            if((in_vram(t->data) && !copied) || bytes+keep>room){score[id]=0;continue;}
            if(score[id]/bytes>gain){gain=score[id]/bytes;best=id;}
        }
        if(!best)break;
        room-=C3D_TexCalcTotalSize(world.textures[best].size,world.textures[best].maxLevel);score[best]=0;pick[picks++]=best;
    }
    free(score);
    for(unsigned i=fast.count;i--;){
        bool stays=false;
        for(unsigned j=0;j<picks;j++)stays|=pick[j]==fast.copy[i].id;
        if(!stays)fast_drop(i);
    }
    unsigned copies=0;
    for(unsigned j=0;j<picks;j++){
        bool there=false;
        for(unsigned i=0;i<fast.count;i++)there|=fast.copy[i].id==pick[j];
        C3D_Tex *tex=world.textures+pick[j];size_t bytes=C3D_TexCalcTotalSize(tex->size,tex->maxLevel);
        if(!there && copies==20){fast.room=0;break;} // The rest follows in the next frame.
        void *to=there?NULL:vramAlloc(bytes);if(!to)continue;
        if(vramSpaceFree()<keep){vramFree(to);continue;}
        // The first one also splits the frame. Within it, copies only join the queue.
        if(copies++)GX_TextureCopy(tex->data,0,to,0,bytes,8);
        else C3D_SyncTextureCopy(tex->data,0,to,0,bytes,8);
        fast.copy[fast.count].id=pick[j];fast.copy[fast.count++].slow=tex->data;tex->data=to;
    }
}
void campaign_close(void) {
    if (!world.file) return;
    while(fast.count)fast_drop(0);
    memset(&fast,0,sizeof fast);
    clear_room();campaign_bounds_close();
    free_mesh(&world.sky);alpha_close();
    if(world.rooms)for(unsigned i=0;i<world.h.rooms;i++){
        StageRoom *r=world.rooms+i;
        if(r->solids)for(unsigned j=0;j<r->info.solids;j++)if(r->solids[j].prop>=0)free(r->solids[j].original);
        while(r->guests){GuestMesh *next=r->guests->next;free(r->guests);r->guests=next;}
        free(r->masks_live);free(r->live_blocks);
        free_mesh(&r->geometry);free_mesh(&r->masks);free(r->openings);free(r->solid_data);free(r->materials);free(r->lamps);free(r->cones);free(r->blocks);free(r->solids);
    }
    free(world.rooms);
    if(world.joined)linearFree(world.joined);
    if(world.joined_masks)linearFree(world.joined_masks);
    if(world.joined_blocks)linearFree(world.joined_blocks);
    if(world.loaded)for(unsigned i=0;i<world.h.textures;i++)if(world.loaded[i])native_world_texture_delete(world.textures+i);
    native_detail_release();
    free(world.textures);free(world.loaded);free(world.offset);
    fclose(world.file);memset(&world,0,sizeof world);
}
static bool prepare_stage(void);
static bool read_surfaces(const char *stage);
static bool read_lamps(const char *stage){
    char path[64];snprintf(path,sizeof path,"%s.lights",stage);
    FILE *f=campaign_file(path);if(!f)return false;
    char tag[4];unsigned rooms;
    bool ok=fread(tag,4,1,f)==1 && !memcmp(tag,"MPL1",4) && fread(&rooms,4,1,f)==1 && rooms==world.h.rooms;
    for(unsigned i=0;ok && i<rooms;i++){
        StageRoom *r=world.rooms+i;
        ok=fread(&r->lamp_count,4,1,f)==1 && r->lamp_count<=4096;
        if(!ok || !r->lamp_count)continue;
        r->lamps=malloc(r->lamp_count*sizeof(MapLight));
        ok=r->lamps && fread(r->lamps,sizeof(MapLight),r->lamp_count,f)==r->lamp_count;
    }
    ok=ok && fgetc(f)==EOF;fclose(f);return ok;
}
static bool read_cones(const char *stage,StageRoom *rooms,unsigned count,int selected){
    char path[64];snprintf(path,sizeof path,"%s.dlg",stage);
    FILE *f=campaign_file(path);if(!f)return true;
    char tag[4];unsigned lights;
    bool ok=fread(tag,4,1,f)==1 && !memcmp(tag,"DLG1",4) && fread(&lights,4,1,f)==1 && lights<=4096;
    for(unsigned i=0;ok && i<lights;i++){
        ConeLight light;
        ok=fread(&light,sizeof light,1,f)==1 && light.room<count && isfinite(light.radius);
        if(!ok || (selected>=0 && light.room!=(unsigned)selected))continue;
        StageRoom *r=selected>=0?rooms:rooms+light.room;
        ConeLight *tmp=realloc(r->cones,(r->cone_count+1)*sizeof light);
        if(!tmp){ok=false;break;}
        r->cones=tmp;r->cones[r->cone_count++]=light;
    }
    ok=ok && fgetc(f)==EOF;fclose(f);return ok;
}
// The standalone training rooms use the same local axes as their campaign originals.
void campaign_training_light(RoomId id){
    static const unsigned room_ids[]={8,1,6,5,4,7,5,7,8,9};
    free(training_light.lamps);free(training_light.cones);training_light=(StageRoom){0};
    if(id>=ROOM_COUNT)return;
    memset(training_light.light,164,sizeof training_light.light);
    unsigned room=room_ids[id],count;char tag[4];
    const char *stage=id>=HOME?"part0_level1":"tutorial";char path[64];
    snprintf(path,sizeof path,"%s.surf",stage);
    FILE *f=campaign_file(path);
    if(f){
        uint8_t samples[16][3];
        if(fread(tag,4,1,f)==1 && (!memcmp(tag,"SRF1",4) || !memcmp(tag,"SRF2",4)) && fread(&count,4,1,f)==1 && room<count &&
           !fseek(f,64L*room,SEEK_CUR) && fread(training_light.grid,16,1,f)==1 && fread(samples,48,1,f)==1)
            memcpy(training_light.light,samples,sizeof samples);
        fclose(f);
    }
    snprintf(path,sizeof path,"%s.lights",stage);f=campaign_file(path);
    if(!f)return;
    if(fread(tag,4,1,f)==1 && !memcmp(tag,"MPL1",4) && fread(&count,4,1,f)==1 && room<count){
        for(unsigned i=0;i<=room;i++){
            unsigned n;if(fread(&n,4,1,f)!=1 || n>4096)break;
            if(i<room){if(fseek(f,(long)n*sizeof(MapLight),SEEK_CUR))break;}
            else if(n){
                training_light.lamps=malloc(n*sizeof(MapLight));
                if(training_light.lamps && fread(training_light.lamps,sizeof(MapLight),n,f)==n)training_light.lamp_count=n;
            }
        }
    }
    fclose(f);
    read_cones(stage,&training_light,128,(int)room);
}
static bool read_blast_occlusion(const char *stage){
    char path[64];snprintf(path,sizeof path,"%s.blast",stage);
    FILE *f=campaign_file(path);
    if(!f)return true; /* Older data used ordinary shot cover for explosions. */
    struct {char tag[4];uint32_t count;} header;
    size_t bytes=(world.h.props+7)/8;
    bool ok=fread(&header,sizeof header,1,f)==1 && !memcmp(header.tag,"BLS1",4) &&
        header.count==world.h.props && fread(world.blast_passable,1,bytes,f)==bytes && fgetc(f)==EOF;
    fclose(f);return ok;
}
bool campaign_open(const char *stage,bool actor_lights) {
    if(!stage || strspn(stage,"abcdefghijklmnopqrstuvwxyz0123456789_-")!=strlen(stage) || strlen(stage)>31) return false;
    campaign_close();
    world.enhanced=actor_lights;
    char path[96];
    snprintf(path,sizeof path,"%s.mpc",stage);
    world.file=campaign_file(path);
    if(!world.file) return false;
    if(fseek(world.file,0,SEEK_END)!=0) goto fail;
    long length=ftell(world.file);rewind(world.file);
    if(!read_data(&world.h,sizeof world.h,1) || memcmp(world.h.magic,"MPC1",4) ||
        !world.h.rooms || world.h.rooms>128 || world.h.start>=world.h.rooms ||
        world.h.textures<2 || world.h.textures>1024 || world.h.props>CAMPAIGN_PROPS) goto fail;
    unsigned n=world.h.rooms+world.h.textures+2;
    world.offset=malloc(n*sizeof(*world.offset));world.textures=calloc(world.h.textures,sizeof(*world.textures));
    world.loaded=calloc(world.h.textures,sizeof(*world.loaded));
    if(!world.offset || !world.textures || !world.loaded || !read_data(world.offset,4,n) ||
        length<0 || world.offset[n-1]!=(unsigned long)length || world.offset[0]!=sizeof(Header)+4*n) goto fail;
    for(unsigned i=1;i<n;i++) if(world.offset[i]<=world.offset[i-1]) goto fail;
    for(unsigned i=0;i<world.h.props;i++) campaign_props[i]=(CampaignProp){.solid=true};
    if(!read_blast_occlusion(stage) || !campaign_bounds_open(stage) || !prepare_stage() || !read_surfaces(stage) || (actor_lights && (!read_lamps(stage) || !read_cones(stage,world.rooms,world.h.rooms,-1))))goto fail;
    world.prepared=true;
    return true;
fail:campaign_close();return false;
}
unsigned campaign_start(Player *player) {
    *player=(Player){.position=world.h.position,.yaw=world.h.yaw};return world.h.start;
}
const char *campaign_room_name(void) {return world.info.name;}
unsigned campaign_room_id(void) {return world.current;}
unsigned campaign_exit_count(void) {return world.info.exits;}
const CampaignExit *campaign_room_exit(unsigned room,unsigned slot){
    if(room>=world.h.rooms || slot>=world.rooms[room].info.exits)return NULL;
    return &world.rooms[room].openings[slot].exit;
}
const CampaignExit *campaign_exit(unsigned slot) {return slot<world.info.exits?&world.openings[slot].exit:NULL;}

static bool bind_mesh(Mesh *m) {
    if(!in_vram(m->vertices))GSPGPU_FlushDataCache(m->vertices,m->total*sizeof(Vertex));
    BufInfo_Init(&m->binding);
    return BufInfo_Add(&m->binding,m->vertices,sizeof(Vertex),3,0x210)>=0;
}
static bool paired_glass_quad(const Vertex *vertices) {
    Point corners[4];
    unsigned count=0,edges[2]={0},reverse[2]={0},used[2]={0},faces[2]={0};
    C3D_FVec first_normal={0};
    for(unsigned t=0;t<4;t++){
        unsigned ids[3];
        C3D_FVec positions[3];
        for(unsigned j=0;j<3;j++){
            Point p=vertices[3*t+j].pos;
            unsigned i=0;
            while(i<count && (corners[i].x!=p.x || corners[i].y!=p.y || corners[i].z!=p.z))i++;
            if(i==count){
                if(count==4)return false;
                corners[count++]=p;
            }
            ids[j]=i;
            positions[j]=FVec3_New(p.x,p.y,p.z);
        }
        C3D_FVec normal=FVec3_Cross(FVec3_Subtract(positions[1],positions[0]),FVec3_Subtract(positions[2],positions[0]));
        if(!t)first_normal=normal;
        float facing=FVec3_Dot(first_normal,normal);
        if(!isfinite(facing) || facing==0)return false;
        unsigned side=facing<0;
        if(++faces[side]>2)return false;
        for(unsigned j=0;j<3;j++){
            unsigned a=ids[j],b=ids[(j+1)%3],edge=1u<<(4*a+b);
            if(a==b || (edges[side]&edge))return false;
            used[side]|=1u<<a;
            edges[side]|=edge;reverse[side]|=1u<<(4*b+a);
        }
    }
    unsigned inner0=edges[0]&reverse[0],inner1=edges[1]&reverse[1];
    if(used[0]!=15 || used[1]!=15 || __builtin_popcount(inner0)!=2 || __builtin_popcount(inner1)!=2 ||
       (edges[0]^inner0)!=(reverse[1]^inner1))return false;
    Point a=corners[0],b=corners[3];
    return fabsf(FVec3_Dot(first_normal,FVec3_New(b.x-a.x,b.y-a.y,b.z-a.z)))<=
           .00001f*FVec3_Magnitude(first_normal);
}
enum { INDEXED=0x80000000u };
// Neighbouring triangles share most corners. With an index list the GPU fetches
// and transforms each of them once, and the room takes about 40 % less memory.
// Blended surfaces keep plain vertices: their depth offset reads them, and the
// blend queue draws them as they are.
// The GPU reads video memory without competing with the CPU for main memory.
// The render targets come later: one of twice the width, one for the second
// eye. Lightmaps go before geometry. Every room pixel samples one, without mipmaps.
enum { VRAM_TARGETS=2304u<<10, VRAM_LIGHTMAPS=1152u<<10 };
static void move_to_vram(Mesh *m,size_t bytes){
    bytes=(bytes+15)&~15u;
    Vertex *fast=vramAlloc(bytes);if(!fast)return;
    // libctru knows the free space only once something was allocated.
    if(vramSpaceFree()<VRAM_TARGETS+VRAM_LIGHTMAPS){vramFree(fast);return;}
    GSPGPU_FlushDataCache(m->vertices,bytes);
    C3D_SyncTextureCopy((u32*)m->vertices,0,(u32*)fast,0,bytes,8);
    m->indices=(uint16_t*)((uint8_t*)fast+((uint8_t*)m->indices-(uint8_t*)m->vertices));
    linearFree(m->vertices);m->vertices=fast;
}
static bool index_mesh(Mesh *m){
    unsigned largest=0,indexed=0;
    for(unsigned i=0;i<m->count;i++){
        const Batch *b=m->batches+i;
        if((b->light>>14) || (b->base&BLEND_SOLID_CORE))continue;
        indexed+=b->count;if(b->count>largest)largest=b->count;
    }
    if(!indexed)return true;
    unsigned slots=64;while(slots<2*largest)slots*=2;
    uint16_t *table=slots<=65536?malloc(slots*sizeof *table):NULL,*list=malloc(indexed*sizeof *list);
    m->starts=malloc(m->count*sizeof *m->starts);
    if(!table || !list || !m->starts){free(table);free(list);free(m->starts);m->starts=NULL;return true;}
    unsigned read=0,used=0,listed=0;
    for(unsigned i=0;i<m->count;i++){
        const Batch *b=m->batches+i;const Vertex *from=m->vertices+read;read+=b->count;
        // Unique vertices are written over the ones already read.
        if((b->light>>14) || (b->base&BLEND_SOLID_CORE) || used+b->count>=UINT16_MAX){
            memmove(m->vertices+used,from,b->count*sizeof(Vertex));
            m->starts[i]=used;used+=b->count;continue;
        }
        m->starts[i]=INDEXED|listed;
        mesh_share(m->vertices,sizeof(Vertex),&used,from,b->count,list+listed,table,slots);
        listed+=b->count;
    }
    free(table);
    Vertex *fitted=native_asset_alloc(used*sizeof(Vertex)+listed*sizeof *list+15);
    bool ok=fitted!=NULL;
    if(ok){
        memcpy(fitted,m->vertices,used*sizeof(Vertex));
        m->indices=(uint16_t*)(fitted+used);memcpy(m->indices,list,listed*sizeof *list);
        linearFree(m->vertices);m->vertices=fitted;m->total=used;
        GSPGPU_FlushDataCache(m->indices,listed*sizeof *list);
    }
    free(list);
    if(ok)move_to_vram(m,used*sizeof(Vertex)+listed*sizeof *list);
    return ok && bind_mesh(m);
}
static void draw_mesh_batch(const Mesh *m,unsigned batch,unsigned at,unsigned count){
    if(m->starts && (m->starts[batch]&INDEXED))
        C3D_DrawElements(GPU_TRIANGLES,count,C3D_UNSIGNED_SHORT,m->indices+(m->starts[batch]&~INDEXED));
    else C3D_DrawArrays(GPU_TRIANGLES,at,count);
}
static void split_mesh(Mesh *m){
    MeshSplit s={0};unsigned largest=0;
    for(unsigned i=0;i<m->count;i++)if(m->batches[i].count>largest)largest=m->batches[i].count;
    if(largest<=3*SPLIT_TRIANGLES)return;
    s.scratch=malloc(largest*sizeof(Vertex));bool ok=s.scratch!=NULL;
    Vertex *v=m->vertices;
    for(unsigned i=0;ok && i<m->count;v+=m->batches[i++].count){
        const Batch b=m->batches[i];
        // Blended surfaces keep their order.
        bool solid=!(b.light>>14) && !(b.base&BLEND_SOLID_CORE);
        ok=solid?split_group(&s,b,v,b.count,0):split_add(&s,b,b.count);
    }
    free(s.scratch);
    if(ok){free(m->batches);m->batches=s.list;m->count=s.count;}
    else free(s.list);
}
static bool read_mesh(Mesh *m,unsigned count,unsigned expected) {
    if(count>4096) return false;
    if(!count) return expected==0 || expected==UINT32_MAX;
    m->count=count;m->batches=malloc(count*sizeof(Batch));
    if(!m->batches || !read_data(m->batches,sizeof(Batch),count)) return false;
    for(unsigned i=0;i<count;i++) {
        const Batch b=m->batches[i];
        if((b.base&TEXTURE_INDEX)>=world.h.textures || (b.light&TEXTURE_INDEX)>=world.h.textures || b.prop< -1 || b.prop>=(int)world.h.props ||
            !b.count || b.count%3 || b.count>240000-m->total) return false;
        if(b.base&BLEND_SOLID_CORE)m->modes|=1;
        m->modes|=1u<<(b.light>>14);m->total+=b.count;
    }
    if(expected!=UINT32_MAX && m->total!=expected) return false;
    m->vertices=native_asset_alloc(m->total*sizeof(Vertex));
    if(!m->vertices || !read_data(m->vertices,sizeof(Vertex),m->total) || !bind_mesh(m))return false;
    // The worldsphere follows the camera. Only room geometry needs bounds.
    if(expected==UINT32_MAX)return index_mesh(m);
    split_mesh(m);count=m->count;
    m->bounds=malloc(count*sizeof(*m->bounds));
    m->area=calloc(count,sizeof *m->area);
    if(!m->bounds || !m->area)return false;
    unsigned first=0;
    for(unsigned i=0;i<count;i++){
        Batch *batch=m->batches+i;
        unsigned end=first+batch->count;
        // KF2 panes have two opposed faces, sometimes with different diagonals.
        // Draw the facing side alone to avoid blending/writing depth twice.
        if(batch->count==12 && (batch->light>>14)==1 &&
           (batch->base&BLEND_SOLID_CORE) && !(batch->base&DEPTH_DECAL) && paired_glass_quad(m->vertices+first))
            batch->light|=CULL_BACK_FACES;
        RayBounds box={m->vertices[first].pos,m->vertices[first].pos};
        for(unsigned j=first+1;j<end;j++){
            Point p=m->vertices[j].pos;
            if(p.x<box.lo.x)box.lo.x=p.x;
            if(p.y<box.lo.y)box.lo.y=p.y;
            if(p.z<box.lo.z)box.lo.z=p.z;
            if(p.x>box.hi.x)box.hi.x=p.x;
            if(p.y>box.hi.y)box.hi.y=p.y;
            if(p.z>box.hi.z)box.hi.z=p.z;
        }
        for(unsigned j=first;j+2<end;j+=3){
            Point a=m->vertices[j].pos,b=m->vertices[j+1].pos,c=m->vertices[j+2].pos;
            C3D_FVec n=FVec3_Cross(FVec3_New(b.x-a.x,b.y-a.y,b.z-a.z),FVec3_New(c.x-a.x,c.y-a.y,c.z-a.z));
            m->area[i]+=.5f*FVec3_Magnitude(n);
        }
        m->bounds[i]=box;first=end;
    }
    return index_mesh(m);
}
static bool read_room_header(unsigned room,RoomInfo *info,Aperture *openings) {
    if(room>=world.h.rooms || !seek_to(1+room)) return false;
    if(!read_data(info,sizeof *info,1) || !memchr(info->name,0,sizeof info->name) || info->batches>4096 ||
        info->exits>CAMPAIGN_EXITS || info->solids>world.h.props+1 || info->vertices>240000) return false;
    for(unsigned i=0;i<info->exits;i++) {
        Aperture tmp={0};
        if(!read_data(&tmp.exit,sizeof tmp.exit,1) || tmp.exit.points<3 || tmp.exit.points>32 ||
            tmp.exit.id>=256 || tmp.exit.room>=world.h.rooms || !read_data(tmp.verts,sizeof(Point),tmp.exit.points)) return false;
        if(openings)openings[i]=tmp;
    }
    return true;
}
static bool index_solids(StageRoom *room) {
    RoomInfo info=room->info;
    room->solids=calloc(info.solids,sizeof(Solid));
    if(info.solids && !room->solids)return false;
    const uint8_t *src=room->solid_data;
    unsigned total=0,used=0;
    for(unsigned i=0;i<info.solids;i++){
        Solid *solid=room->solids+i;
        if(room->solid_bytes-used<8)return false;
        memcpy(&solid->prop,src+used,4);memcpy(&solid->count,src+used+4,4);used+=8;
        if(!solid->count || solid->count>room->faces-total || solid->prop< -1 || solid->prop>=(int)world.h.props ||
           solid->count>(room->solid_bytes-used)/sizeof(Triangle))return false;
        Triangle *live=(Triangle*)room->solid_data+total;
        solid->first=total;
        if(solid->prop>=0){
            solid->original=malloc(solid->count*sizeof(Triangle));
            if(!solid->original)return false;
            memcpy(solid->original,src+used,solid->count*sizeof(Triangle));
            scene_face_bounds(solid->original,solid->count,&solid->lo,&solid->hi);
        }else solid->original=live;
        memmove(live,src+used,solid->count*sizeof(Triangle));
        solid->mask=SCENE_BODY|SCENE_SHOT;
        total+=solid->count;used+=solid->count*sizeof(Triangle);
    }
    return total==room->faces && used==room->solid_bytes;
}
static Point apply(const float *m,Point p) {
    return (Point){m[9]+p.x*m[0]+p.y*m[3]+p.z*m[6],m[10]+p.x*m[1]+p.y*m[4]+p.z*m[7],
                   m[11]+p.x*m[2]+p.y*m[5]+p.z*m[8]};
}
static unsigned prop_channels(const CampaignProp *prop){
    if(!prop)return 15;
    if(prop->hidden || !prop->solid)return 0;
    unsigned cfg=prop->collision_mask?prop->collision_mask:SCENE_BODY|SCENE_SHOT;
    return (cfg&SCENE_BODY) | ((cfg&SCENE_SHOT)?SCENE_SHOT|SCENE_BIG_SHOT|SCENE_PIERCE:0);
}
// Some pits use a character-only collision sheet above the visible floor.
// Keep it for gameplay contacts, but never rest bodies or loose items on it.
static bool death_volume(int prop){
    return prop>=0 && !world.prop_bounds[prop].used && campaign_props[prop].collision_mask==SCENE_BODY &&
           director_lethal_contact(prop);
}
static void update_face_masks(StageRoom *room,const Solid *solid){
    unsigned flags=(solid->player_overlap?SCENE_PLAYER_OVERLAP:0) | (solid->moved?SCENE_MOVED:0) |
                   (solid->mask&SCENE_DEATH_VOLUME);
    for(unsigned j=solid->first;j<solid->first+solid->count;j++)
        room->masks_live[j]=((room->materials[j]>>4)&solid->mask) | flags;
}
typedef struct {unsigned first,end;bool masks;} FaceChange;
static bool join_guest_collision(FaceChange own);
bool campaign_collision(void) {
    FaceChange own={UINT32_MAX,0,false};
    StageRoom *room=world.rooms+world.current;
    // Refit the authored room cache first. Rendering visitors and collision
    // visitors must then use the same portal placement and current DO matrix.
    scene_bind(world.collision,room->faces,room->masks_live,room->live_blocks);
    for(unsigned i=0;i<world.info.solids;i++) {
        Solid *s=&world.solids[i];
        CampaignProp *p=s->prop<0?NULL:&campaign_props[s->prop];
        unsigned mask=prop_channels(p);
        if(mask==SCENE_BODY && death_volume(s->prop))mask|=SCENE_DEATH_VOLUME;
        bool moved=p && p->moved,changed=s->moved!=moved;
        if(s->mask!=mask || changed){
            s->moved=moved;
            s->mask=mask;update_face_masks(room,s);own.masks=true;
        }
        if(!changed && (!moved || !memcmp(s->matrix,p->matrix,sizeof s->matrix)))continue;
        if(!p->moved) memcpy(world.collision+s->first,s->original,s->count*sizeof(Triangle));
        else {
            const float *m=p->matrix;
            bool level=m[1]==0 && m[3]==0 && m[4]==1 && m[5]==0 && m[7]==0 &&
                       fabsf(m[0]*m[0]+m[2]*m[2]-1)<.0001f && fabsf(m[6]*m[6]+m[8]*m[8]-1)<.0001f &&
                       fabsf(m[0]*m[6]+m[2]*m[8])<.0001f;
            for(unsigned j=0;j<s->count;j++) {
                const Triangle *t=s->original+j;
                Point a=apply(m,t->a),b=apply(m,t->b),c=apply(m,t->c);
                float slope=t->normal_y;
                if(!level){
                    Point u={b.x-a.x,b.y-a.y,b.z-a.z},v={c.x-a.x,c.y-a.y,c.z-a.z};
                    float nx=u.y*v.z-u.z*v.y,ny=u.z*v.x-u.x*v.z,nz=u.x*v.y-u.y*v.x;
                    slope=fabsf(ny)/fmaxf(.000001f,sqrtf(nx*nx+ny*ny+nz*nz));
                }
                world.collision[s->first+j]=(Triangle){a,b,c,slope};
            }
        }
        s->displaced=true;world.rooms[world.current].check_player=true;
        if(s->moved)memcpy(s->matrix,p->matrix,sizeof s->matrix);
        scene_refit(s->first,s->count);
        if(s->first<own.first)own.first=s->first;
        if(s->first+s->count>own.end)own.end=s->first+s->count;
    }
    campaign_update_moving_rooms();
    return world.collision_ready && join_guest_collision(own);
}
// Measure the clearance to actual panel faces in both poses. A panel which
// is already touching the capsule may still move away from it.
bool campaign_contact_frame(unsigned from,unsigned to,Point center,Point *mapped){
    if(from>=world.h.rooms || to>=world.h.rooms)return false;
    const StageRoom *r=world.rooms+from;
    for(unsigned i=0;i<r->info.exits;i++){
        const Aperture *a=r->openings+i;
        if(a->exit.room!=to)continue;
        if(!portal_nearby(a->verts,a->indices,a->count,a->exit.normal,center))continue;
        // A closed portal is intentional: its sensor must be able to open it.
        *mapped=apply(a->exit.transform,center);return true;
    }
    // A moving train keeps its authored room and child sensors after crossing
    // a portal. Its cabin may now be far beyond that fixed aperture. Resolve
    // contacts in the same receiving-room frame as its visible collision mesh.
    for(const GuestMesh *g=r->guests;g;g=g->next){
        if(g->owner!=to || !g->props.count)continue;
        C3D_Mtx inverse=g->placement;Mtx_Inverse(&inverse);
        C3D_FVec q=Mtx_MultiplyFVecH(&inverse,FVec3_New(center.x,center.y,center.z));
        Point local={q.x,q.y,q.z};
        for(unsigned prop=0;prop<world.h.props;prop++)
            if((g->props.bits[prop/32]&(1u<<(prop%32))) && campaign_bounds_overlap(prop,local,.6f)){
                *mapped=local;return true;
            }
    }
    return false;
}
static bool moving_contact_frame(unsigned prop,unsigned from,unsigned to,const float *motion,Point *center);
bool campaign_panel_blocked(unsigned prop,unsigned room,const float *from,const float *to,bool damaging){
    if(room>=world.h.rooms || director.state[0].room>=world.h.rooms || prop>=world.h.props || director.state[0].dead || campaign_props[prop].hidden ||
       !(prop_channels(campaign_props+prop)&SCENE_BODY))return false;
    if(!memcmp(from,to,12*sizeof(float)))return false;
    const StageRoom *r=world.rooms+room;
    // Reserve standing headroom too: a drawer must not trap stationary kneeling
    // Max underneath it when the original skin has no crouch locomotion.
    Player body={.position=director.state[0].position};
    if(room!=director.state[0].room){
        Point center=body.position;center.y+=.9f;
        const StageRoom *receiving=world.rooms+director.state[0].room;
        const GuestMesh *guest=receiving->guests;
        while(guest && (guest->owner!=room || !(guest->props.bits[prop/32]&(1u<<(prop%32)))))guest=guest->next;
        if(guest){
            C3D_Mtx inverse=guest->placement;Mtx_Inverse(&inverse);
            C3D_FVec local=Mtx_MultiplyFVecH(&inverse,FVec3_New(center.x,center.y,center.z));
            center=(Point){local.x,local.y,local.z};
        }else if(!campaign_contact_frame(director.state[0].room,room,center,&center) &&
                 !moving_contact_frame(prop,room,director.state[0].room,to,&center))return false;
        body.position=center;body.position.y-=.9f;
    }
    const float radius=.225f;
    Point feet=body.position;
    float head=feet.y+1.7f;
    for(unsigned i=0;i<r->info.solids;i++){
        const Solid *s=r->solids+i;if(s->prop!=(int)prop)continue;
        Point mid={(s->lo.x+s->hi.x)*.5f,(s->lo.y+s->hi.y)*.5f,(s->lo.z+s->hi.z)*.5f};
        Point half={s->hi.x-mid.x,s->hi.y-mid.y,s->hi.z-mid.z};
        mid=apply(to,mid);
        if(fabsf(mid.x-feet.x)>radius+fabsf(to[0])*half.x+fabsf(to[3])*half.y+fabsf(to[6])*half.z ||
           fabsf(mid.z-feet.z)>radius+fabsf(to[2])*half.x+fabsf(to[5])*half.y+fabsf(to[8])*half.z)continue;
        float before=INFINITY,after=INFINITY;
        for(unsigned j=0;j<s->count;j++){
            if(!((r->materials[s->first+j]>>4)&SCENE_BODY))continue;
            const Triangle *t=s->original+j;
            Triangle next={apply(to,t->a),apply(to,t->b),apply(to,t->c),0};
            Triangle old={apply(from,t->a),apply(from,t->b),apply(from,t->c),0};
            // The ordinary panel test only uses walls. A hazard coming down
            // from above can instead hit the top of the player's body.
            bool overhead=damaging && old.a.y>head && old.b.y>head && old.c.y>head;
            after=fminf(after,overhead?scene_overhead_distance(&next,&body):scene_panel_distance(&next,&body));
            before=fminf(before,scene_panel_distance(&old,&body));
        }
        if(after<radius*radius && after+.000001f<before)return true;
    }
    return false;
}
// An animated panel may sweep into a stationary capsule. Let just that
// player walk clear of its sides; the floor, shots and camera stay solid.
void campaign_panel_contact(const Player *p,bool airborne){
    StageRoom *r=world.rooms+world.current;
    if(!r->check_player)return;
    r->check_player=false;
    for(unsigned i=0;i<r->info.solids;i++){
        Solid *s=r->solids+i;
        if(!s->displaced && !s->player_overlap)continue;
        s->displaced=false;
        bool touching=(s->mask&SCENE_BODY) && scene_wall_overlap(s->first,s->count,p,airborne);
        if(touching!=s->player_overlap){
            s->player_overlap=touching;
            update_face_masks(r,s);
        }
        if(touching)r->check_player=true;
    }
    if(world.guest_count)memcpy(world.joined_masks,r->masks_live,r->faces);
}
static void affine(float out[12],const C3D_Mtx *m);
static bool anchor_prop_mark(Impact *mark,unsigned prop,const float *placement){
    if(campaign_props[prop].hidden)return false;
    // Three points preserve the contact plane under rotation and scale.
    Point n=mark->normal,axis=fabsf(n.y)<.9f?(Point){0,1,0}:(Point){1,0,0};
    Point t={n.y*axis.z-n.z*axis.y,n.z*axis.x-n.x*axis.z,n.x*axis.y-n.y*axis.x};
    Point b={n.y*t.z-n.z*t.y,n.z*t.x-n.x*t.z,n.x*t.y-n.y*t.x};
    Point c=mark->point,ct={c.x+t.x,c.y+t.y,c.z+t.z},cb={c.x+b.x,c.y+b.y,c.z+b.z};
    PlatformContact a,u,v;
    if(placement){
        a=campaign_platform_placed(prop,c,placement);
        u=campaign_platform_placed(prop,ct,placement);
        v=campaign_platform_placed(prop,cb,placement);
    }else{
        a=campaign_platform_contact(prop,c);
        u=campaign_platform_contact(prop,ct);
        v=campaign_platform_contact(prop,cb);
    }
    if(a.prop<0 || u.prop<0 || v.prop<0)return false;
    mark->support=prop+1;mark->local=a.local;mark->tangent=u.local;mark->bitangent=v.local;
    return true;
}
bool campaign_anchor_mark(Impact *mark,unsigned face){
    if(mark->room>=world.h.rooms)return false;
    const StageRoom *r=world.rooms+mark->room;
    if(remote_guest_face(face)){
        unsigned prop=guest_face_prop(face);
        for(const GuestMesh *g=r->guests;g;g=g->next){
            if(g->owner!=world.prop_bounds[prop].room || !(g->props.bits[prop/32]&(1u<<(prop%32))))continue;
            float placement[12];affine(placement,&g->placement);
            return anchor_prop_mark(mark,prop,placement);
        }
        return false;
    }
    if(face>=r->faces){
        if(mark->room!=world.current)return false;
        for(unsigned i=0;i<world.guest_count;i++){
            const GuestSolid *g=world.guest_solids+i;const Solid *s=g->solid;
            if(face<g->first || face-g->first>=s->count)continue;
            return anchor_prop_mark(mark,s->prop,g->placement);
        }
        return false;
    }
    for(unsigned i=0;i<r->info.solids;i++){
        const Solid *s=r->solids+i;
        if(face<s->first || face-s->first>=s->count)continue;
        return s->prop<0 || anchor_prop_mark(mark,s->prop,NULL);
    }
    return false;
}
bool campaign_mark_pose(const Impact *mark,Point *center,Point *normal){
    *center=mark->point;*normal=mark->normal;
    if(!mark->support)return true;
    const CampaignProp *p=campaign_props+mark->support-1;
    if(p->hidden || !p->solid)return false;
    Point c=mark->local,u=mark->tangent,v=mark->bitangent;
    if(p->moved){c=apply(p->matrix,c);u=apply(p->matrix,u);v=apply(p->matrix,v);}
    unsigned home=world.prop_bounds[mark->support-1].room;
    if(home!=mark->room){
        bool found=false;
        if(mark->room>=world.h.rooms)return false;
        for(const GuestMesh *g=world.rooms[mark->room].guests;g;g=g->next){
            unsigned prop=mark->support-1;
            if(g->owner!=home || !((g->props.bits[prop/32]>>(prop%32))&1u))continue;
            C3D_FVec a=Mtx_MultiplyFVecH(&g->placement,FVec3_New(c.x,c.y,c.z));c=(Point){a.x,a.y,a.z};
            a=Mtx_MultiplyFVecH(&g->placement,FVec3_New(u.x,u.y,u.z));u=(Point){a.x,a.y,a.z};
            a=Mtx_MultiplyFVecH(&g->placement,FVec3_New(v.x,v.y,v.z));v=(Point){a.x,a.y,a.z};found=true;break;
        }
        if(!found)return false;
    }
    u=(Point){u.x-c.x,u.y-c.y,u.z-c.z};v=(Point){v.x-c.x,v.y-c.y,v.z-c.z};
    Point axis={u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
    float length=sqrtf(axis.x*axis.x+axis.y*axis.y+axis.z*axis.z);
    if(length<.0001f)return false;
    *normal=(Point){axis.x/length,axis.y/length,axis.z/length};*center=c;return true;
}
int campaign_hit_prop(unsigned face) {
    for(unsigned i=0;i<world.info.solids;i++) {
        const Solid *s=world.solids+i;
        if(s->first!=UINT32_MAX && face>=s->first && face-s->first<s->count) return s->prop;
    }
    for(unsigned i=0;i<world.guest_count;i++){
        const GuestSolid *g=world.guest_solids+i;
        if(face>=g->first && face-g->first<g->solid->count)return g->solid->prop;
    }
    return -1;
}
bool campaign_body_contact(unsigned prop){
    for(unsigned i=0;i<world.info.solids;i++){
        const Solid *s=world.solids+i;
        if(s->prop==(int)prop && scene_body_touched(s->first,s->count))return true;
    }
    for(unsigned i=0;i<world.guest_count;i++){
        const GuestSolid *g=world.guest_solids+i;
        if(g->solid->prop==(int)prop && scene_body_touched(g->first,g->solid->count))return true;
    }
    return false;
}
bool campaign_collision_relevant(unsigned prop){
    if(!world.prepared || prop>=world.h.props)return false;
    unsigned home=world.prop_bounds[prop].room;
    if(home==world.current)return true;
    const StageRoom *r=world.rooms+world.current;
    for(const GuestMesh *g=r->guests;g;g=g->next)
        if(g->props.bits[prop/32]&(1u<<(prop%32)))return true;
    for(unsigned i=0;i<r->info.exits;i++)if(r->openings[i].exit.room==home)return true;
    return false;
}
static bool bounds_overlap(Point lo,Point hi,const float *m,Point lower,Point upper);
static bool nearby_support(Point feet,float reach){
    // Standing on static ground can't carry the actor. Only skip the trace
    // when no carrier can intersect it. Use the same transforms as the live
    // collision buffer, including the frame just before a motion starts.
    if(world.guest_count)return true;
    Point lo={feet.x-.005f,feet.y-reach-.005f,feet.z-.005f};
    Point hi={feet.x+.005f,feet.y+reach+.005f,feet.z+.005f};
    for(unsigned i=0;i<world.info.solids;i++){
        const Solid *s=world.solids+i;
        if(s->prop<0 || !(s->mask&SCENE_BODY) || (s->mask&SCENE_DEATH_VOLUME))continue;
        if(bounds_overlap(s->lo,s->hi,s->moved?s->matrix:NULL,lo,hi))return true;
    }
    return false;
}
static PlatformContact standing_on(Point feet,float reach) {
    if(!nearby_support(feet,reach))return campaign_platform_contact(-1,feet);
    Hit floor;
    Point from=feet;from.y+=reach;
    int prop=scene_support_trace(from,2*reach,&floor)?campaign_hit_prop(floor.face):-1;
    if(prop>=0)for(unsigned i=0;i<world.guest_count;i++){
        const GuestSolid *g=world.guest_solids+i;
        if(floor.face>=g->first && floor.face-g->first<g->solid->count)
            return campaign_platform_placed(prop,feet,g->placement);
    }
    return campaign_platform_contact(prop,feet);
}
PlatformContact campaign_standing_on(Point feet){return standing_on(feet,.12f);}
static void affine(float out[12],const C3D_Mtx *m);
static bool set_contains(const PropSet *set,unsigned id);
static bool solid_overlaps(const Solid *s,Point lower,Point upper);
static void map_ray(const C3D_Mtx *matrix,Point *start,Point *dir);
// Whether a visitor of another room can be on a segment at all, by the same
// boxes as the full trace. Most characters stand nowhere near a passing train.
static bool guest_near(const StageRoom *r,Point start,Point dir,float length){
    for(const GuestMesh *g=r->guests;g;g=g->next){
        if(!g->props.count)continue;
        C3D_Mtx inverse=g->placement;Mtx_Inverse(&inverse);
        Point a=start,d=dir;map_ray(&inverse,&a,&d);
        Point b={a.x+length*d.x,a.y+length*d.y,a.z+length*d.z};
        Point lo={fminf(a.x,b.x),fminf(a.y,b.y),fminf(a.z,b.z)},hi={fmaxf(a.x,b.x),fmaxf(a.y,b.y),fmaxf(a.z,b.z)};
        const StageRoom *home=world.rooms+g->owner;
        for(unsigned i=0;i<home->info.solids;i++){
            const Solid *s=home->solids+i;
            if(s->prop>=0 && set_contains(&g->props,s->prop) && (prop_channels(campaign_props+s->prop)&SCENE_BODY) &&
               solid_overlaps(s,lo,hi))return true;
        }
    }
    return false;
}
PlatformContact campaign_actor_support(unsigned room,Point feet){
    // Authored actors can start 12.5 cm above a deck. Match the remote-room
    // contact tolerance; their death animation does not run locomotion's snap.
    if(room==world.current)return standing_on(feet,.15f);
    PlatformContact contact=campaign_remote_floor(room,feet);
    if(death_volume(contact.prop))contact.prop=-1;
    if(room>=world.h.rooms || !world.rooms[room].guests || contact.prop>=0)return contact;
    Hit hit;int prop;Point from=feet;from.y+=.15f;
    if(!guest_near(world.rooms+room,from,(Point){0,-1,0},.30f))return contact;
    if(!campaign_support_trace(room,from,.30f,&hit,&prop) ||
       prop<0 || hit.normal.y<=.62f || !remote_guest_face(hit.face))return contact;
    for(const GuestMesh *g=world.rooms[room].guests;g;g=g->next){
        if(g->owner!=world.prop_bounds[prop].room || !(g->props.bits[prop/32]&(1u<<(prop%32))))continue;
        float placement[12];affine(placement,&g->placement);
        return campaign_platform_placed(prop,feet,placement);
    }
    return contact;
}
static bool bounds_overlap(Point lo,Point hi,const float *m,Point lower,Point upper) {
    if(m) {
        Point half={(hi.x-lo.x)*.5f,(hi.y-lo.y)*.5f,(hi.z-lo.z)*.5f};
        Point mid=apply(m,(Point){lo.x+half.x,lo.y+half.y,lo.z+half.z});
        Point ext={fabsf(m[0])*half.x+fabsf(m[3])*half.y+fabsf(m[6])*half.z,
                   fabsf(m[1])*half.x+fabsf(m[4])*half.y+fabsf(m[7])*half.z,
                   fabsf(m[2])*half.x+fabsf(m[5])*half.y+fabsf(m[8])*half.z};
        lo=(Point){mid.x-ext.x,mid.y-ext.y,mid.z-ext.z};
        hi=(Point){mid.x+ext.x,mid.y+ext.y,mid.z+ext.z};
    }
    return upper.x>=lo.x && lower.x<=hi.x && upper.y>=lo.y && lower.y<=hi.y && upper.z>=lo.z && lower.z<=hi.z;
}
static bool solid_overlaps(const Solid *s,Point lower,Point upper) {
    if(s->prop<0)return false;
    const CampaignProp *p=campaign_props+s->prop;
    return !p->hidden && p->solid && bounds_overlap(s->lo,s->hi,p->moved?p->matrix:NULL,lower,upper);
}
static bool in_solid(const Solid *s,Point point,float radius){
    return solid_overlaps(s,(Point){point.x-radius,point.y-radius,point.z-radius},
                            (Point){point.x+radius,point.y+radius,point.z+radius});
}
int campaign_contact(Point point,float radius) {
    for(unsigned i=0;i<world.info.solids;i++) if(in_solid(world.solids+i,point,radius)) return world.solids[i].prop;
    return -1;
}
static bool optional_texture(unsigned id){
    return (world.optional[id/32]&(1u<<(id%32)))!=0;
}
static bool read_detail_index(void){
    long pos=ftell(world.file);
    if(pos==(long)world.offset[1])return true; // legacy MPC1
    char tag[4];uint32_t count;
    if(!read_data(tag,4,1) || memcmp(tag,"HQ01",4) ||
       !read_data(&count,4,1) || count>world.h.textures)return false;
    for(unsigned i=0;i<count;i++){
        uint16_t id;
        if(!read_data(&id,2,1) || id<2 || id>=world.h.textures || optional_texture(id))return false;
        world.optional[id/32]|=1u<<(id%32);
    }
    pos=ftell(world.file);
    if(pos<0 || pos+4>(long)world.offset[1])return false;
    world.detail_sky=pos;
    return true;
}
static bool load_textures(const Mesh *m,unsigned base_limit,unsigned world_limit) {
    for(unsigned i=0;i<m->count;i++) {
        unsigned ids[]={m->batches[i].base&TEXTURE_INDEX,m->batches[i].light&TEXTURE_INDEX};
        for(unsigned j=0;j<2;j++) {
            unsigned id=ids[j];
            if(world.loaded[id]) continue;
            unsigned index=1+world.h.rooms+id;
            unsigned limit=j?world_limit:base_limit;
            if(limit>256 && optional_texture(id))limit=256;
            bool relight=j && id>1 && world.enhanced && m!=&world.sky;
            if(!seek_to(index) || !native_texture_read_limit(world.file,&world.textures[id],limit,relight))return false;
            if(!j && m!=&world.sky && world.enhanced && world.textures[id].fmt==GPU_RGB565)
                C3D_TexSetLodBias(world.textures+id,-.25f);
            if(j && world.enhanced)native_texture_to_vram(world.textures+id,VRAM_TARGETS);
            world.loaded[id]=true;
            if(ftell(world.file)!=(long)world.offset[index+1]) return false;
        }
    }
    return true;
}
static bool upgrade_texture(unsigned id){
    unsigned index=1+world.h.rooms+id;
    C3D_Tex next;
    if(!seek_to(index) || !native_texture_upgrade(world.file,&next,world.offset[index+1]-world.offset[index]))return false;
    if(ftell(world.file)!=(long)world.offset[index+1]){
        native_world_texture_delete(&next);return false;
    }
    if(world.loaded[id])native_world_texture_delete(world.textures+id);
    world.textures[id]=next;world.loaded[id]=true;
    return true;
}
static void upgrade_sky(void){
    Mesh detail={0};
    uint32_t count;
    if(world.detail_sky && !fseek(world.file,world.detail_sky,SEEK_SET) &&
       read_data(&count,4,1) && count && count<=16 &&
       read_mesh(&detail,count,UINT32_MAX) && ftell(world.file)==(long)world.offset[1]){
        // Install all of a panorama or none of it. A failed strip allocation
        // must never leave a hole in the lower-resolution sphere.
        unsigned added[16],n=0;
        bool ok=true;
        for(unsigned i=0;i<count && ok;i++){
            Batch b=detail.batches[i];
            if(b.light!=1 || b.base>=world.h.textures || b.prop!=-1){ok=false;break;}
            if(world.loaded[b.base])continue;
            if(upgrade_texture(b.base))added[n++]=b.base;
            else ok=false;
        }
        if(ok){
            for(unsigned i=0;i<world.sky.count;i++){
                unsigned id=world.sky.batches[i].base&TEXTURE_INDEX;
                bool reused=false;
                for(unsigned j=0;j<count;j++)reused|=detail.batches[j].base==id;
                if(!reused && world.loaded[id]){
                    native_world_texture_delete(world.textures+id);world.loaded[id]=false;
                }
            }
            free_mesh(&world.sky);world.sky=detail;detail=(Mesh){0};
        }else while(n){
            unsigned id=added[--n];native_world_texture_delete(world.textures+id);world.loaded[id]=false;
        }
    }
    free_mesh(&detail);
    for(unsigned i=0;i<world.sky.count;i++){
        unsigned id=world.sky.batches[i].base&TEXTURE_INDEX;
        if(world.textures[id].width<1024)upgrade_texture(id);
    }
}
unsigned campaign_upgrade_graphics(void){
    if(!world.file || !world.enhanced)return 0;
    bool panorama=world.sky.count!=0;
    size_t bytes=0;
    for(unsigned id=2;id<world.h.textures;id++){
        // The base sphere uses consecutive IDs after white and neutral.
        // The extra strips are the only unreferenced textures on those maps.
        if(optional_texture(id) ||
           (panorama && (id<2+world.sky.count || !world.loaded[id]))){
            unsigned index=1+world.h.rooms+id;
            bytes+=world.offset[index+1]-world.offset[index]+127;
        }
    }
    native_detail_reserve(bytes);
    if(panorama)upgrade_sky();
    unsigned promoted=0;
    for(unsigned id=2;id<world.h.textures;id++){
        if(!optional_texture(id) || !world.loaded[id] || !upgrade_texture(id))continue;
        if(world.textures[id].fmt==GPU_RGB565)C3D_TexSetLodBias(world.textures+id,-.25f);
        promoted++;
    }
    return promoted;
}
static void matrix(C3D_Mtx *out,const float *m);
static void extend_box(RayBounds *box,Point p){
    box->lo=(Point){fminf(box->lo.x,p.x),fminf(box->lo.y,p.y),fminf(box->lo.z,p.z)};
    box->hi=(Point){fmaxf(box->hi.x,p.x),fmaxf(box->hi.y,p.y),fmaxf(box->hi.z,p.z)};
}
static bool prepare_stage(void) {
    // Load the complete base map before spending any spare memory on detail.
    unsigned sky_batches,world_limit=world.enhanced?512:128;
    unsigned sky_limit=world.enhanced?512:256;
    if(!seek_to(0) || !read_data(&sky_batches,4,1) || !read_mesh(&world.sky,sky_batches,UINT32_MAX) ||
       !read_detail_index() || !load_textures(&world.sky,sky_limit,world_limit))return false;
    world.rooms=calloc(world.h.rooms,sizeof(StageRoom));if(!world.rooms)return false;
    for(unsigned id=0;id<world.h.rooms;id++){
        ui_loading_progress(5+65*id/world.h.rooms);
        StageRoom *r=world.rooms+id;Aperture openings[CAMPAIGN_EXITS];
        if(!read_room_header(id,&r->info,openings) || !read_mesh(&r->geometry,r->info.batches,r->info.vertices))return false;
        world.draw_modes|=r->geometry.modes;
        for(unsigned i=0;i<r->geometry.count;i++){
            int prop=r->geometry.batches[i].prop;
            if(prop<0 || !r->geometry.bounds)continue;
            RayBounds b=r->geometry.bounds[i];
            if(!world.prop_bounds[prop].used){
                world.prop_bounds[prop].box=b;world.prop_bounds[prop].room=id;world.prop_bounds[prop].used=true;
            }else{extend_box(&world.prop_bounds[prop].box,b.lo);extend_box(&world.prop_bounds[prop].box,b.hi);}
        }
        long start=ftell(world.file);
        if(start<0 || (unsigned long)start>world.offset[id+2])return false;
        r->solid_bytes=world.offset[id+2]-start;
        if(r->solid_bytes<8*r->info.solids)return false;
        unsigned bytes=r->solid_bytes-8*r->info.solids;
        if(bytes%sizeof(Triangle) || bytes/sizeof(Triangle)>96000)return false;
        r->faces=bytes/sizeof(Triangle);
        r->masks_live=malloc(r->faces?r->faces:1);
        if(!r->masks_live)return false;
        memset(r->masks_live,SCENE_BODY|SCENE_SHOT,r->faces);
        r->solid_data=malloc(r->solid_bytes?r->solid_bytes:1);
        if(!r->solid_data || !read_data(r->solid_data,1,r->solid_bytes) || !index_solids(r) || !load_textures(&r->geometry,world_limit,world_limit))return false;
        if(r->faces)scene_face_bounds((Triangle*)r->solid_data,r->faces,&r->bounds.lo,&r->bounds.hi);
        else r->bounds=r->geometry.bounds?r->geometry.bounds[0]:(RayBounds){{0,0,0},{0,0,0}};
        for(unsigned i=0;r->geometry.bounds && i<r->geometry.count;i++){
            extend_box(&r->bounds,r->geometry.bounds[i].lo);extend_box(&r->bounds,r->geometry.bounds[i].hi);
        }
        for(unsigned i=0;i<r->info.exits;i++)
            for(unsigned k=0;k<openings[i].exit.points;k++)extend_box(&r->bounds,openings[i].verts[k]);
        unsigned count=r->info.exits;if(!count)continue;
        r->openings=malloc(count*sizeof(Aperture));if(!r->openings)return false;
        memcpy(r->openings,openings,count*sizeof(Aperture));
        Mesh *mask=&r->masks;
        for(unsigned j=0;j<count;j++){
            Aperture *a=r->openings+j;matrix(&a->inverse,a->exit.transform);
            Mtx_Inverse(&a->inverse);a->yaw=atan2f(a->inverse.r[0].z,a->inverse.r[2].z);
            a->box=(RayBounds){a->verts[0],a->verts[0]};
            for(unsigned k=1;k<a->exit.points;k++)extend_box(&a->box,a->verts[k]);
            a->start=mask->total;a->count=portal_triangles(a->verts,a->exit.points,a->exit.normal,a->indices);
            if(!a->count)return false;
            mask->total+=a->count;
        }
        mask->total+=3;
        mask->vertices=native_asset_alloc(mask->total*sizeof(Vertex));if(!mask->vertices)return false;
        Vertex *v=mask->vertices;
        for(unsigned j=0;j<count;j++){
            Aperture *a=r->openings+j;
            for(unsigned k=0;k<a->count;k++)*v++=(Vertex){.pos=a->verts[a->indices[k]]};
        }
        *v++=(Vertex){.pos={-1,-1,-.5f}};
        *v++=(Vertex){.pos={3,-1,-.5f}};
        *v=(Vertex){.pos={-1,3,-.5f}};
        if(!bind_mesh(mask))return false;
    }
    for(unsigned i=0;i<2;i++)if(!world.loaded[i]){
        if(!seek_to(1+world.h.rooms+i) || !native_texture_read(world.file,&world.textures[i]))return false;
        world.loaded[i]=true;
    }
    return true;
}
static const char *const surface_names[]={"default","carpet","cardboard","couch","gravel","metal","metal_hollow","metal_outside","metal_solid","paper","pipes","pipes_steam","snow","water_bottom","wood","wireframe"};
static bool read_surfaces(const char *stage){
    char path[72];snprintf(path,sizeof path,"%s.surf",stage);
    FILE *f=campaign_file(path);if(!f)return false;
    struct {char tag[4];unsigned rooms;} h;
    bool ok=fread(&h,sizeof h,1,f)==1 && (!memcmp(h.tag,"SRF1",4) || !memcmp(h.tag,"SRF2",4)) && h.rooms==world.h.rooms;
    for(unsigned i=0;ok && i<h.rooms;i++){
        StageRoom *r=world.rooms+i;
        ok=fread(r->grid,sizeof r->grid,1,f)==1 && fread(r->light,sizeof r->light,1,f)==1;
    }
    uint32_t offsets[129];
    ok=ok && fread(offsets,4,h.rooms+1,f)==h.rooms+1;
    for(unsigned i=0;ok && i<h.rooms;i++){
        StageRoom *r=world.rooms+i;unsigned n,blocks=(r->faces+15)/16;
        ok=ftell(f)==(long)offsets[i] && fread(&n,4,1,f)==1 && n==r->faces;
        if(!ok)break;
        r->materials=malloc(n?n:1);r->blocks=malloc((blocks?blocks:1)*sizeof(SceneBounds));
        r->live_blocks=malloc((blocks?blocks:1)*sizeof(SceneBounds));
        ok=r->live_blocks && r->materials && r->blocks && fread(r->materials,1,n,f)==n && fread(r->blocks,sizeof(SceneBounds),blocks,f)==blocks;
        if(ok){
            memcpy(r->live_blocks,r->blocks,blocks*sizeof(SceneBounds));
            for(unsigned j=0;j<n;j++){
                if(h.tag[3]=='1')r->materials[j]|=(SCENE_BODY|SCENE_SHOT|SCENE_BIG_SHOT)<<4;
                world.surface_mask|=1u<<(r->materials[j]&15);
            }
            for(unsigned j=0;j<r->info.solids;j++){
                Solid *solid=r->solids+j;solid->mask=prop_channels(solid->prop<0?NULL:campaign_props+solid->prop);
                update_face_masks(r,solid);
                if(solid->prop>=0)for(unsigned k=solid->first;k<solid->first+solid->count;k++)
                    if((r->materials[k]>>4)&SCENE_PIERCE){solid->pierceable=r->pierceable=true;break;}
            }
        }
    }
    ok=ok && ftell(f)==(long)offsets[h.rooms] && fgetc(f)==EOF;fclose(f);return ok;
}
static void build_views(const unsigned path[2]){
    unsigned room=world.current;PortalView *root=world.views;
    *root=(PortalView){0};Mtx_Identity(&root->inverse);
    memcpy(world.camera_path,path,sizeof world.camera_path);
    for(unsigned i=0;i<2 && path[i]!=UINT32_MAX;i++){
        const Aperture *a=world.rooms[room].openings+path[i];
        C3D_Mtx transform;Mtx_Multiply(&transform,&root->inverse,&a->inverse);
        root->inverse=transform;root->yaw+=a->yaw;room=a->exit.room;
    }
    root->room=room;world.view_count=1;
    StageRoom *r=world.rooms+room;
    for(unsigned i=0;i<r->info.exits;i++){
        Aperture *a=r->openings+i;
        PortalView *v=world.views+world.view_count++;
        *v=(PortalView){.room=a->exit.room,.tag=i+1,.first=i,.yaw=root->yaw+a->yaw};
        Mtx_Multiply(&v->inverse,&root->inverse,&a->inverse);
    }
    for(unsigned i=0;i<r->info.exits;i++){
        Aperture *a=r->openings+i;StageRoom *next=world.rooms+a->exit.room;
        for(unsigned j=0;j<next->info.exits;j++){
            Aperture *b=next->openings+j;if(b->exit.room==room || b->exit.room==a->exit.room)continue;
            PortalView *v=world.views+world.view_count++;
            *v=(PortalView){.room=b->exit.room,.tag=(i+1)|((j+1)<<4),.first=i,.second=j,.yaw=world.views[i+1].yaw+b->yaw};
            Mtx_Multiply(&v->inverse,&world.views[i+1].inverse,&b->inverse);
        }
    }
    memset(world.first_view,255,sizeof world.first_view);
    for(unsigned v=world.view_count;v--;){
        unsigned id=world.views[v].room;
        world.next_view[v]=world.first_view[id];world.first_view[id]=v;
    }
}

static bool upper_landing_wall(const Player *body,Point target,bool airborne);
bool campaign_enter(unsigned room) {
    if(!world.prepared || room>=world.h.rooms)return false;
    world.collision_ready=false;world.guest_count=0;world.joined_room=0;world.current=room;StageRoom *r=world.rooms+room;
    world.info=r->info;world.openings=r->openings;
    world.solids=r->solids;world.collision=(Triangle*)r->solid_data;world.collision_masks=r->masks_live;
    scene_bind(world.collision,r->faces,r->masks_live,r->live_blocks);
    scene_landing_walls(NULL);
    for(unsigned i=0;i<r->info.exits;i++)if(r->openings[i].exit.normal.y<-.999f){
        scene_landing_walls(upper_landing_wall);break;
    }
    world.collision_ready=true;
    if(!campaign_collision())return false;
    build_views((unsigned[2]){UINT32_MAX,UINT32_MAX});
    return true;
}

static const Aperture *ray_aperture(unsigned room,Point start,Point direction,float *limit,const bool *enabled);

// The feet determine room ownership. A shoulder (or a near-plane corner) can
// already be upstairs before the camera boom starts tracing horizontally.
static const Aperture *camera_pivot_exit(const Point *feet,Point pivot,const bool *enabled){
    if(!feet || !enabled)return NULL;
    Point d={pivot.x-feet->x,pivot.y-feet->y,pivot.z-feet->z};
    float end=1;
    return ray_aperture(world.current,*feet,d,&end,enabled);
}
void campaign_camera_room(const Point *feet,Point pivot,const Camera *cam,const bool *enabled){
    unsigned path[2]={UINT32_MAX,UINT32_MAX},room=world.current;Point eye=cam->eye;
    unsigned step=0;
    const Aperture *lift=camera_pivot_exit(feet,pivot,enabled);
    if(lift){
        path[step++]=(unsigned)(lift-world.rooms[room].openings);
        pivot=apply(lift->exit.transform,pivot);eye=apply(lift->exit.transform,eye);room=lift->exit.room;
    }
    for(;enabled && step<2;step++){
        Point d={eye.x-pivot.x,eye.y-pivot.y,eye.z-pivot.z};float end=1;
        const Aperture *a=ray_aperture(room,pivot,d,&end,enabled);
        if(!a)break;
        path[step]=(unsigned)(a-world.rooms[room].openings);
        // Continue from just beyond this opening, in the next room's coordinate system.
        end=fminf(1,end+.0001f);
        pivot=apply(a->exit.transform,(Point){pivot.x+d.x*end,pivot.y+d.y*end,pivot.z+d.z*end});
        eye=apply(a->exit.transform,eye);room=a->exit.room;
    }
    if(memcmp(path,world.camera_path,sizeof path))build_views(path);
}
unsigned campaign_view_count(void){return world.view_count;}
unsigned campaign_first_view(unsigned room){return room<world.h.rooms?world.first_view[room]:255;}
unsigned campaign_next_view(unsigned view){return world.next_view[view];}
bool campaign_view_enabled(unsigned view,const bool *enabled){
    if(view>=world.view_count)return false;
    if(!view || !enabled)return true;
    const PortalView *v=world.views+view;
    const Aperture *a=world.rooms[world.views[0].room].openings+v->first;
    return enabled[a->exit.id] && (v->tag<16 || enabled[world.rooms[a->exit.room].openings[v->second].exit.id]);
}
static bool cast_opening(const PortalView *parent,unsigned opening,const Camera *camera,CastWindow *clip){
    const Aperture *a=world.rooms[parent->room].openings+opening;
    CastWindow bounds={INFINITY,-INFINITY,INFINITY,-INFINITY};
    for(unsigned i=0;i<a->exit.points;i++){
        Point q=a->verts[i];
        C3D_FVec v=Mtx_MultiplyFVecH(&parent->inverse,FVec3_New(q.x,q.y,q.z));
        float x=v.x-camera->eye.x,y=v.y-camera->eye.y,z=v.z-camera->eye.z;
        if(!cast_project(&bounds,x*camera->forward.x+y*camera->forward.y+z*camera->forward.z,
                         x*camera->right.x+y*camera->right.y+z*camera->right.z,
                         x*camera->up.x+y*camera->up.y+z*camera->up.z))return true;
    }
    return cast_intersect(clip,bounds);
}
bool campaign_cast_view(unsigned view,const Camera *camera,float slope,CastWindow *clip){
    *clip=cast_window(slope);
    if(!view || view>=world.view_count)return true;
    const PortalView *v=world.views+view;
    return cast_opening(world.views,v->first,camera,clip) &&
           (v->tag<16 || cast_opening(world.views+v->first+1,v->second,camera,clip));
}
const char *campaign_surface(unsigned face){return campaign_room_surface(world.current,face);}
const char *campaign_room_surface(unsigned room,unsigned face){
    if(remote_guest_face(face)){
        room=world.prop_bounds[guest_face_prop(face)].room;face&=GUEST_FACE_MASK;
    }else if(room==world.current)for(unsigned i=0;i<world.guest_count;i++){
        const GuestSolid *g=world.guest_solids+i;
        if(face>=g->first && face-g->first<g->solid->count){room=g->owner;face=g->solid->first+face-g->first;break;}
    }
    if(room>=world.h.rooms)return "default";
    StageRoom *r=world.rooms+room;
    unsigned m=face<r->faces?(r->materials[face]&15):0;
    return surface_names[m<sizeof surface_names/sizeof *surface_names?m:0];
}
void campaign_visit_surfaces(void (*visit)(const char *material)){
    visit(surface_names[0]);
    for(unsigned i=1;i<sizeof surface_names/sizeof *surface_names;i++)
        if(world.surface_mask&(1u<<i))visit(surface_names[i]);
}
void campaign_add_light(IncidentLight *s,Point target,Point source,float radius,Point rgb){
    Point delta={source.x-target.x,source.y-target.y,source.z-target.z};
    float squared=delta.x*delta.x+delta.y*delta.y+delta.z*delta.z;
    if(squared>=radius*radius || radius<=0)return;
    float distance=sqrtf(squared),attenuation=1.f-distance/radius;
    attenuation*=attenuation;
    s->amount.x+=rgb.x*attenuation;s->amount.y+=rgb.y*attenuation;s->amount.z+=rgb.z*attenuation;
    float weight=(rgb.x*.299f+rgb.y*.587f+rgb.z*.114f)*attenuation;
    float scale=weight/fmaxf(.02f,distance);
    s->vector.x+=delta.x*scale;s->vector.y+=delta.y*scale;s->vector.z+=delta.z*scale;s->weight+=weight;
}
static void room_incident(const StageRoom *r,Point target,IncidentLight *out){
    IncidentLight result={0};
    for(unsigned i=0;i<r->lamp_count;i++){
        const MapLight *l=r->lamps+i;campaign_add_light(&result,target,l->position,l->radius,l->rgb);
    }
    for(unsigned i=0;i<r->cone_count;i++){
        const ConeLight *l=r->cones+i;
        Point d={target.x-l->position.x,target.y-l->position.y,target.z-l->position.z};
        float sq=d.x*d.x+d.y*d.y+d.z*d.z;
        if(sq>=l->radius*l->radius)continue;
        float cos_angle=(d.x*l->axis.x+d.y*l->axis.y+d.z*l->axis.z)/sqrtf(fmaxf(.000001f,sq));
        float gain=fminf(1,(cos_angle-l->outer_cos)/fmaxf(.001f,l->inner_cos-l->outer_cos));
        if(gain>0)campaign_add_light(&result,target,l->position,l->radius,(Point){gain*l->rgb.x,gain*l->rgb.y,gain*l->rgb.z});
    }
    *out=result;
}
static bool sound_opening(unsigned room,Aperture *a,uint64_t now);
IncidentLight campaign_incident(unsigned room,Point target){
    IncidentLight result={0};
    if(world.file && room>=world.h.rooms)return result;
    StageRoom *r=world.file?world.rooms+room:&training_light;
    room_incident(r,target,&result);
    if(!world.file)return result;
    for(unsigned i=0;i<r->info.exits;i++){
        Aperture *a=r->openings+i;
        if(!director.exits[a->exit.id])continue;
        StageRoom *other=world.rooms+a->exit.room;
        Point remote=apply(a->exit.transform,target);IncidentLight incoming={0};
        room_incident(other,remote,&incoming);
        if(incoming.weight<=0)continue;
        // Range-check before consulting the shared physical-door cache.
        if(!sound_opening(room,a,svcGetSystemTick()) || !a->sound_center_open)continue;
        for(unsigned kind=0;kind<2;kind++)for(unsigned j=0;j<(kind?other->cone_count:other->lamp_count);j++){
            Point source=kind?other->cones[j].position:other->lamps[j].position;
            C3D_FVec v=Mtx_MultiplyFVecH(&a->inverse,FVec3_New(source.x,source.y,source.z));
            Point local={v.x,v.y,v.z},delta={local.x-target.x,local.y-target.y,local.z-target.z};
            float distance=sqrtf(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z);
            float radius=kind?other->cones[j].radius:other->lamps[j].radius;
            if(distance>=radius || distance<.0001f)continue;
            Point dir={delta.x/distance,delta.y/distance,delta.z/distance};
            float boundary=distance;CampaignExit crossed;
            if(!campaign_ray_exit(room,target,dir,&boundary,director.exits,&crossed) || crossed.id!=a->exit.id)continue;
            Point rgb=kind?other->cones[j].rgb:other->lamps[j].rgb;
            if(kind){
                const ConeLight *l=other->cones+j;
                Point d={remote.x-source.x,remote.y-source.y,remote.z-source.z};
                float cosine=(d.x*l->axis.x+d.y*l->axis.y+d.z*l->axis.z)/distance;
                float gain=fminf(1,fmaxf(0,(cosine-l->outer_cos)/fmaxf(.001f,l->inner_cos-l->outer_cos)));
                rgb.x*=gain;rgb.y*=gain;rgb.z*=gain;
            }
            campaign_add_light(&result,target,local,radius,rgb);
        }
    }
    return result;
}
uint32_t campaign_light(unsigned room,Point pos){
    const StageRoom *r=world.file?world.rooms+room:&training_light;
    float x=fminf(3,fmaxf(0,(pos.x-r->grid[0])*r->grid[2])),z=fminf(3,fmaxf(0,(pos.z-r->grid[1])*r->grid[3]));
    unsigned ix=(unsigned)x,iz=(unsigned)z,jx=ix<3?ix+1:ix,jz=iz<3?iz+1:iz;
    const uint8_t *a=r->light[iz*4+ix],*b=r->light[iz*4+jx],*c=r->light[jz*4+ix],*d=r->light[jz*4+jx];
    x-=ix;z-=iz;uint32_t color=0xff000000;
    for(unsigned i=0;i<3;i++){
        float above=a[i]+(b[i]-a[i])*x,below=c[i]+(d[i]-c[i])*x;
        color|=(uint32_t)(above+(below-above)*z)<<(8*i);
    }
    return color;
}
static void matrix(C3D_Mtx *out,const float *m) {
    Mtx_Identity(out);
    for(unsigned i=0;i<3;i++) out->r[i]=FVec4_New(m[i],m[3+i],m[6+i],m[9+i]);
}
// Determine which neighbouring room also contains a moving mesh. Use the
// entrance in the receiving room so multiple exits to one room stay distinct.
static bool through_exit(const Aperture *a,const C3D_Mtx *from,RayBounds home,const float *motion){
    C3D_FVec center=FVec3_New((home.lo.x+home.hi.x)*.5f,(home.lo.y+home.hi.y)*.5f,(home.lo.z+home.hi.z)*.5f);
    C3D_Mtx moved,local;matrix(&local,motion);Mtx_Multiply(&moved,from,&local);
    C3D_FVec start=Mtx_MultiplyFVecH(from,center),end=Mtx_MultiplyFVecH(&moved,center);
    float half[3]={(home.hi.x-home.lo.x)*.5f,(home.hi.y-home.lo.y)*.5f,(home.hi.z-home.lo.z)*.5f};
    Point n=a->exit.normal,o=a->verts[0];
    float d0=(start.x-o.x)*n.x+(start.y-o.y)*n.y+(start.z-o.z)*n.z;
    float d1=(end.x-o.x)*n.x+(end.y-o.y)*n.y+(end.z-o.z)*n.z;
    float t=fabsf(d1-d0)>.0001f?fminf(1,fmaxf(0,-d0/(d1-d0))):1;
    C3D_FVec hit=FVec3_Add(start,FVec3_Scale(FVec3_Subtract(end,start),t));
    float extent[3];
    for(unsigned i=0;i<3;i++){
        C3D_FVec r=moved.r[i],h=from->r[i];
        extent[i]=fmaxf(fabsf(r.x)*half[0]+fabsf(r.y)*half[1]+fabsf(r.z)*half[2],
                        fabsf(h.x)*half[0]+fabsf(h.y)*half[1]+fabsf(h.z)*half[2]);
    }
    float radius=fabsf(n.x)*extent[0]+fabsf(n.y)*extent[1]+fabsf(n.z)*extent[2];
    // Portal normals point into the source room. Trace the swept hull out through it.
    return d0>=-radius && d1<=radius &&
        hit.x+extent[0]>=a->box.lo.x && hit.x-extent[0]<=a->box.hi.x &&
        hit.y+extent[1]>=a->box.lo.y && hit.y-extent[1]<=a->box.hi.y &&
        hit.z+extent[2]>=a->box.lo.z && hit.z-extent[2]<=a->box.hi.z;
}
typedef struct {unsigned room;C3D_Mtx from;} MovingRoom;
static MovingRoom moving_route[128];
static unsigned trace_moving_rooms(unsigned home,RayBounds box,const float *motion,unsigned target,bool visited[128]){
    unsigned tail=1;
    visited[home]=true;moving_route[0].room=home;Mtx_Identity(&moving_route[0].from);
    for(unsigned q=0;q<tail;q++){
        const MovingRoom *current=moving_route+q;
        const StageRoom *room=world.rooms+current->room;
        for(unsigned k=0;k<room->info.exits;k++){
            const Aperture *a=room->openings+k;unsigned dest=a->exit.room;
            if(visited[dest] || !through_exit(a,&current->from,box,motion))continue;
            C3D_Mtx next;matrix(&next,a->exit.transform);
            moving_route[tail].room=dest;Mtx_Multiply(&moving_route[tail].from,&next,&current->from);
            visited[dest]=true;tail++;
            if(dest==target)return tail;
        }
    }
    return tail;
}
static bool moving_contact_frame(unsigned prop,unsigned from,unsigned to,const float *motion,Point *center){
    if(!world.prop_bounds[prop].used || world.prop_bounds[prop].room!=from)return false;
    // The current pose has not necessarily registered this prop as a guest.
    // Check the same aperture path using the proposed pose.
    bool visited[128]={0};
    unsigned count=trace_moving_rooms(from,world.prop_bounds[prop].box,motion,to,visited);
    if(!visited[to])return false;
    C3D_Mtx inverse=moving_route[count-1].from;Mtx_Inverse(&inverse);
    C3D_FVec local=Mtx_MultiplyFVecH(&inverse,FVec3_New(center->x,center->y,center->z));
    *center=(Point){local.x,local.y,local.z};
    return true;
}
static bool set_contains(const PropSet *set,unsigned id){return (set->bits[id/32]>>(id%32))&1u;}
static void affine(float out[12],const C3D_Mtx *m){
    for(unsigned i=0;i<3;i++){
        out[i]=m->r[i].x;out[3+i]=m->r[i].y;out[6+i]=m->r[i].z;out[9+i]=m->r[i].w;
    }
}
static bool same_turn(const float *a,const float *b){
    for(unsigned i=0;i<9;i++)if(fabsf(a[i]-b[i])>1e-7f)return false;
    return true;
}
static void shift_faces(Triangle *t,unsigned count,Point d){
    for(;count--;t++){
        t->a.x+=d.x;t->a.y+=d.y;t->a.z+=d.z;
        t->b.x+=d.x;t->b.y+=d.y;t->b.z+=d.z;
        t->c.x+=d.x;t->c.y+=d.y;t->c.z+=d.z;
    }
}
// A train can pass for minutes. Copy and place again only what has changed since
// the last call: the room's own faces rarely do, and waiting carriages don't.
static bool join_guest_collision(FaceChange own){
    StageRoom *r=world.rooms+world.current;
    unsigned total=r->faces,before=world.guest_count;world.guest_count=0;
    for(const GuestMesh *g=r->guests;g;g=g->next){
        const StageRoom *home=world.rooms+g->owner;
        for(unsigned i=0;i<home->info.solids;i++){
            const Solid *s=home->solids+i;
            if(s->prop<0 || !set_contains(&g->inside,s->prop) || !prop_channels(campaign_props+s->prop))continue;
            if(world.guest_count>=CAMPAIGN_PROPS)return false;
            GuestSolid *to=world.guest_solids+world.guest_count++;
            if(to->solid!=s || to->first!=total)to->built=false;
            to->solid=s;to->owner=g->owner;to->first=total;affine(to->placement,&g->placement);
            total+=s->count;
        }
    }
    // Another guest may since have used the faces of those that left.
    for(unsigned i=world.guest_count;i<before;i++)world.guest_solids[i].built=false;
    if(!world.guest_count){world.joined_room=0;return true;}
    if(total>world.joined_capacity){
        // Leave the small normal heap to poses, scripts and cast models. The
        // linear arena has room for this contiguous CPU collision cache too.
        unsigned capacity=(total+1023u)&~1023u;
        Triangle *triangles=native_asset_alloc(capacity*sizeof *triangles);
        uint8_t *masks=native_asset_alloc(capacity);
        SceneBounds *blocks=native_asset_alloc(((capacity+15)/16)*sizeof *blocks);
        if(!triangles || !masks || !blocks){
            if(triangles)linearFree(triangles);
            if(masks)linearFree(masks);
            if(blocks)linearFree(blocks);
            return false;
        }
        if(world.joined)linearFree(world.joined);
        if(world.joined_masks)linearFree(world.joined_masks);
        if(world.joined_blocks)linearFree(world.joined_blocks);
        world.joined=triangles;world.joined_masks=masks;world.joined_blocks=blocks;
        world.joined_capacity=capacity;world.joined_room=0;
    }
    if(world.joined_room!=world.current+1){
        own=(FaceChange){0,r->faces,true};
        for(unsigned i=0;i<world.guest_count;i++)world.guest_solids[i].built=false;
        world.joined_room=world.current+1;
    }
    if(own.first<own.end)memcpy(world.joined+own.first,world.collision+own.first,(own.end-own.first)*sizeof(Triangle));
    if(own.masks)memcpy(world.joined_masks,r->masks_live,r->faces);
    unsigned full_blocks=r->faces/16,first=UINT32_MAX,end=0;
    enum {EDGES=2*CAMPAIGN_PROPS};static uint32_t edge[EDGES];unsigned edges=0;bool shifted=false;
    if(own.first<own.end){
        unsigned block=own.first/16;
        if(block<full_blocks)memcpy(world.joined_blocks+block,r->live_blocks+block,(full_blocks-block)*sizeof(SceneBounds));
        if(own.end>full_blocks*16){first=full_blocks*16;end=own.end;}
    }
    for(unsigned i=0;i<world.guest_count;i++){
        GuestSolid *g=world.guest_solids+i;const Solid *s=g->solid;
        const CampaignProp *p=campaign_props+s->prop;const StageRoom *home=world.rooms+g->owner;
        C3D_Mtx placed,local,combined;matrix(&placed,g->placement);
        if(p->moved){matrix(&local,p->matrix);Mtx_Multiply(&combined,&placed,&local);}else combined=placed;
        float m[12];affine(m,&combined);
        bool level=fabsf(m[1])+fabsf(m[3])+fabsf(m[5])+fabsf(m[7])+fabsf(m[4]-1)<.0001f;
        unsigned mask=prop_channels(p),state=mask|(p->moved?0x8000:0);
        if(g->built && g->mask==state && !memcmp(g->matrix,m,sizeof m))continue;
        // A train that only rolls on: move its placed faces and boxes along.
        // Now and then they are placed anew, so that rounding cannot add up.
        if(g->built && g->mask==state && g->shifts<64 && same_turn(g->matrix,m)){
            Point d={m[9]-g->matrix[9],m[10]-g->matrix[10],m[11]-g->matrix[11]};
            shift_faces(world.joined+g->first,s->count,d);
            unsigned last=g->first+s->count,from=(g->first+15)/16,to=last/16;
            for(unsigned k=from;k<to;k++){
                SceneBounds *b=world.joined_blocks+k;
                b->low.x+=d.x;b->low.y+=d.y;b->low.z+=d.z;b->high.x+=d.x;b->high.y+=d.y;b->high.z+=d.z;
            }
            // Blocks shared with a neighbour.
            if(g->first%16 && edges<EDGES)edge[edges++]=g->first;
            if(last%16 && edges<EDGES)edge[edges++]=last-1;
            g->shifts++;memcpy(g->matrix,m,sizeof m);shifted=true;continue;
        }
        g->built=true;g->shifts=0;g->mask=state;memcpy(g->matrix,m,sizeof m);
        if(g->first<first)first=g->first;
        if(g->first+s->count>end)end=g->first+s->count;
        for(unsigned j=0;j<s->count;j++){
            const Triangle *t=s->original+j;
            Point a=apply(m,t->a),b=apply(m,t->b),c=apply(m,t->c);float slope=t->normal_y;
            if(!level){
                Point u={b.x-a.x,b.y-a.y,b.z-a.z},v={c.x-a.x,c.y-a.y,c.z-a.z};
                float nx=u.y*v.z-u.z*v.y,ny=u.z*v.x-u.x*v.z,nz=u.x*v.y-u.y*v.x;
                slope=fabsf(ny)/fmaxf(.000001f,sqrtf(nx*nx+ny*ny+nz*nz));
            }
            world.joined[g->first+j]=(Triangle){a,b,c,slope};
            world.joined_masks[g->first+j]=((home->materials[s->first+j]>>4)&mask) |
                                            (p->moved?SCENE_MOVED:0);
        }
    }
    scene_bind(world.joined,total,world.joined_masks,world.joined_blocks);
    if(first<end)scene_refit(first,end-first);
    for(unsigned i=0;i<edges;i++)scene_refit(edge[i],1);
    if(shifted)scene_moved();
    return true;
}
static void set_membership(PropSet *set,unsigned id,bool present){
    if(set_contains(set,id)==present)return;
    set->bits[id/32]^=1u<<(id%32);
    if(present)set->count++;else set->count--;
}
void campaign_update_moving_rooms(void){
    for(unsigned id=0;id<world.h.props;id++){
        CampaignProp *p=campaign_props+id;
        if(!world.prop_bounds[id].used || (world.prop_bounds[id].placed && world.prop_bounds[id].moved==p->moved &&
           (!p->moved || !memcmp(world.prop_bounds[id].matrix,p->matrix,sizeof p->matrix))))continue;
        world.prop_bounds[id].placed=true;world.prop_bounds[id].moved=p->moved;memcpy(world.prop_bounds[id].matrix,p->matrix,sizeof p->matrix);
        unsigned home=world.prop_bounds[id].room;
        // Each portal maps between the coordinate frames of its two rooms. A train can
        // cross several before its authored mesh changes owner (or without changing owner).
        bool visited[128]={0};
        static const float identity[12]={1,0,0,0,1,0,0,0,1,0,0,0};
        const float *motion=p->moved?p->matrix:identity;
        unsigned count=trace_moving_rooms(home,world.prop_bounds[id].box,motion,UINT32_MAX,visited);
        for(unsigned q=1;q<count;q++){
            const MovingRoom *placed=moving_route+q;
            GuestMesh **ptr=&world.rooms[placed->room].guests;
            while(*ptr && (*ptr)->owner!=home)ptr=&(*ptr)->next;
            if(!*ptr){
                *ptr=calloc(1,sizeof(GuestMesh));if(!*ptr)continue;
                (*ptr)->owner=home;(*ptr)->placement=placed->from;
            }
            set_membership(&(*ptr)->props,id,true);
            // A long train stays a visitor of every room it came through. Once it
            // is beyond this one, only the rooms further on need to draw it.
            C3D_Mtx local,moved;float m[12];
            matrix(&local,motion);Mtx_Multiply(&moved,&(*ptr)->placement,&local);affine(m,&moved);
            const RayBounds *space=&world.rooms[placed->room].bounds,*box=&world.prop_bounds[id].box;
            const float margin=2;
            set_membership(&(*ptr)->inside,id,bounds_overlap(box->lo,box->hi,m,
                (Point){space->lo.x-margin,space->lo.y-margin,space->lo.z-margin},
                (Point){space->hi.x+margin,space->hi.y+margin,space->hi.z+margin}));
        }
        for(unsigned r=0;r<world.h.rooms;r++)if(!visited[r]){
            for(GuestMesh *g=world.rooms[r].guests;g;g=g->next)
                if(g->owner==home){set_membership(&g->props,id,false);set_membership(&g->inside,id,false);}
        }
    }
}
static bool outside_view(const RayBounds *bounds,const C3D_FVec planes[4]) {
    for(unsigned i=0;i<4;i++){
        C3D_FVec plane=planes[i];
        float x=plane.x>=0?bounds->hi.x:bounds->lo.x;
        float y=plane.y>=0?bounds->hi.y:bounds->lo.y;
        float z=plane.z>=0?bounds->hi.z:bounds->lo.z;
        if(plane.x*x+plane.y*y+plane.z*z+plane.w<-.01f)return true;
    }
    return false;
}
typedef struct {float l,r,b,t;} ScreenRect;
static ScreenRect eye_rects[256];
static bool eye_views[256];
const C3D_Mtx *campaign_visible_transform(unsigned view){
    const PortalView *v=world.views+view;
    return eye_views[v->tag]?&v->inverse:NULL;
}
// The black bars of a cutscene cover a quarter of the picture. Draw nothing there.
static ScreenRect open_view={-1,1,-1,1};
static float target_width=240;
void campaign_set_bars(float part,unsigned width){open_view.l=part*2-1;open_view.r=1-part*2;target_width=width;} // The target lies on its side.

static float decal_bias(float depth,float slope){
    const float rounding=fmaxf(8.f/16777215.f,depth*(4.f/65536.f));
    const float slope_limit=fmaxf(rounding,depth/1024.f);
    return rounding+fminf(.25f*slope,slope_limit);
}

static float decal_depth_offset(const C3D_Mtx *clip,const Vertex *verts,unsigned count){
    float bias=decal_bias(0,0);
    for(unsigned i=0;i<count;i+=3){
        C3D_FVec p[3];
        float depth=0;
        bool projectable=true;
        for(unsigned j=0;j<3;j++){
            Point v=verts[i+j].pos;
            p[j]=Mtx_MultiplyFVecH(clip,FVec3_New(v.x,v.y,v.z));
            if(p[j].w<=.001f){projectable=false;break;}
            float z=world_distance_depth(p[j].z,p[j].w);
            p[j]=FVec4_Scale(p[j],1/p[j].w);p[j].z=z;
            depth=fmaxf(depth,fminf(1,z));
        }
        if(!projectable){bias=fmaxf(bias,decal_bias(1,0));continue;}
        C3D_FVec a=FVec4_Subtract(p[1],p[0]),b=FVec4_Subtract(p[2],p[0]);
        float area=fabsf(a.x*b.y-a.y*b.x);
        float slope=0;
        if(area>1e-9f){
            // The PICA render target is rotated, 240 pixels along X, 400 along Y.
            float dx=fabsf(a.z*b.y-a.y*b.z)/(area*120.f);
            float dy=fabsf(a.x*b.z-a.z*b.x)/(area*200.f);
            slope=dx+dy;
        }
        bias=fmaxf(bias,decal_bias(depth,slope));
    }
    return bias;
}

static void view_planes(C3D_FVec planes[4],const C3D_Mtx *view,const ScreenRect *rect){
    planes[0]=FVec4_Subtract(view->r[0],FVec4_Scale(view->r[3],rect->l));
    planes[1]=FVec4_Subtract(FVec4_Scale(view->r[3],rect->r),view->r[0]);
    planes[2]=FVec4_Subtract(view->r[1],FVec4_Scale(view->r[3],rect->b));
    planes[3]=FVec4_Subtract(FVec4_Scale(view->r[3],rect->t),view->r[1]);
}
// Whether this eye can see any of a box through the openings of that view.
bool campaign_box_visible(unsigned view,const C3D_Mtx *clip,Point low,Point high){
    C3D_FVec planes[4];
    view_planes(planes,clip,&eye_rects[world.views[view].tag]);
    return !outside_view(&(RayBounds){low,high},planes);
}
// In 3D the GPU can lose the pixels of a small batch while they still wait in
// its framebuffer cache: a door was gone in one eye and the sky showed instead.
// Write that cache back before each batch. Only write it back: Citro3D also
// discards it when it sends the target again, as after C3D_GetFrameBuf, and
// that took a strip of road out of single frames.
static void keep_pixels(void){GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_FLUSH,1);}
static void draw_layer(const Mesh *mesh,int loc,const C3D_Mtx *view,unsigned mode,const ScreenRect *rect,const PropSet *visitors) {
    if(!(mesh->modes&(1u<<mode)))return;
    C3D_FVec planes[4],moved_planes[4];
    if(mesh->bounds)view_planes(planes,view,rect);
    // Bounds are in authored coordinates. For a prop that has moved, take the
    // view there. A train would otherwise be drawn whole through every opening.
    C3D_Mtx moved_view;int placed_prop=-1;
    C3D_SetBufInfo((C3D_BufInfo*)&mesh->binding);
    int last=-2,alpha=-1;unsigned start=0;bool cull_back=false;
    for(unsigned i=0;i<mesh->count;i++) {
        Batch b=mesh->batches[i];unsigned at=mesh->starts?mesh->starts[i]:start;start+=b.count;
        const unsigned first_part=i;
        bool solid_core=mode==0 && (b.base&BLEND_SOLID_CORE);
        if(((b.light>>14)!=mode && !solid_core) || (visitors && (b.prop<0 || !set_contains(visitors,b.prop))))continue;
        bool front_only=b.light&CULL_BACK_FACES;
        b.light&=TEXTURE_INDEX;
        CampaignProp *prop=b.prop<0?NULL:&campaign_props[b.prop];
        if(prop && (prop->hidden || director_camera_overlay(b.prop))) continue;
        int transform=prop && prop->moved?b.prop:-1;
        if(transform>=0 && transform!=placed_prop){
            C3D_Mtx m;matrix(&m,prop->matrix);Mtx_Multiply(&moved_view,view,&m);placed_prop=transform;
            if(mesh->bounds)view_planes(moved_planes,&moved_view,rect);
        }
        if(mesh->bounds && outside_view(mesh->bounds+i,transform<0?planes:moved_planes))continue;
        if(mode){
            const C3D_Mtx *matrix_ptr=transform<0?view:&moved_view;
            C3D_Tex *diffuse=world.textures+(b.base&TEXTURE_INDEX);
            C3D_Tex *light=world.textures+(b.light?b.light:1);
            // Projected light keeps decal ordering and the same surface bias.
            if((mode==1 || mode==2) && (b.base&DEPTH_DECAL)){
                float bias=decal_depth_offset(matrix_ptr,mesh->vertices+at,b.count);
                alpha_decal(matrix_ptr,world.blend_view,(C3D_BufInfo*)&mesh->binding,at,b.count,diffuse,light,bias,mode==2);
            }else{
                AlphaStyle style=mode==2?ALPHA_BEAM:mode==3?ALPHA_BEACON:ALPHA_WORLD;
                if(mode==1 && (b.base&BLEND_SOLID_CORE))style=front_only?ALPHA_WORLD_DEPTH_CULLED:ALPHA_WORLD_DEPTH;
                alpha_submit(style,matrix_ptr,world.blend_view,(C3D_BufInfo*)&mesh->binding,at,b.count,
                             diffuse,light,mode==3?world.beacon_color:0);
            }
            continue;
        }
        if(transform!=last) {
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,loc,transform<0?view:&moved_view);
            last=transform;
        }
        if(front_only!=cull_back){
            C3D_CullFace(front_only?GPU_CULL_FRONT_CCW:GPU_CULL_NONE);
            cull_back=front_only;
        }
        int cutoff=solid_core?254:(b.base&ALPHA_TEST_127)?127:15;
        if(cutoff!=alpha){C3D_AlphaTest(true,GPU_GREATER,cutoff);alpha=cutoff;}
        C3D_Tex *diffuse=world.textures+(b.base&TEXTURE_INDEX);
        if(mesh==&world.sky){
            // A solid backdrop covers the color buffer directly. Keep blending
            // for sky textures that include a transparent skyline.
            if(diffuse->fmt==GPU_RGB8 || diffuse->fmt==GPU_RGB565)C3D_ColorLogicOp(GPU_LOGICOP_COPY);
            else C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ONE,GPU_ZERO);
        }
        native_texture_bind(0,diffuse);native_texture_bind(1,&world.textures[b.light?b.light:1]);
        // Neighbouring parts of one group go out together.
        unsigned count=b.count;
        for(const Batch *own=mesh->batches+i,*next=own+1;mesh->bounds && !solid_core && i+1<mesh->count &&
            next->base==own->base && next->light==own->light && next->prop==own->prop &&
            (!mesh->starts || !((mesh->starts[i+1]^mesh->starts[i])&INDEXED)) &&
            !outside_view(mesh->bounds+i+1,transform<0?planes:moved_planes);next++){count+=next->count;start+=next->count;i++;}
        keep_pixels();draw_mesh_batch(mesh,first_part,at,count);
    }
    if(cull_back)C3D_CullFace(GPU_CULL_NONE);
    if(alpha!=-1)C3D_AlphaTest(true,GPU_GREATER,63);
}
void campaign_draw_camera_overlay(int loc,const C3D_Mtx *view){
    if(director.camera>=director.count)return;
    const Mesh *mesh=&world.rooms[world.current].geometry;
    C3D_Mtx root;Mtx_Multiply(&root,view,&world.views[0].inverse);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    C3D_StencilTest(false,GPU_ALWAYS,0,0xff,0);
    C3D_AlphaTest(true,GPU_GREATER,0);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ONE,GPU_ZERO);
    C3D_SetBufInfo((C3D_BufInfo*)&mesh->binding);
    unsigned start=0;
    for(unsigned i=0;i<mesh->count;i++){
        const Batch *b=mesh->batches+i;unsigned at=mesh->starts?mesh->starts[i]:start;start+=b->count;
        if(b->prop<0 || campaign_props[b->prop].hidden || !director_camera_overlay(b->prop))continue;
        const CampaignProp *prop=campaign_props+b->prop;
        C3D_Mtx placed=root;
        if(prop->moved){C3D_Mtx m;matrix(&m,prop->matrix);Mtx_Multiply(&placed,&root,&m);}
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,loc,&placed);
        unsigned light=b->light&TEXTURE_INDEX;
        native_texture_bind(0,world.textures+(b->base&TEXTURE_INDEX));native_texture_bind(1,world.textures+(light?light:1));
        draw_mesh_batch(mesh,i,at,b->count);
    }
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    C3D_AlphaTest(true,GPU_GREATER,63);
    C3D_DepthTest(true,world_compare(),GPU_WRITE_ALL);
    campaign_stencil(0);
}
static void draw_room(const StageRoom *room,int loc,const C3D_Mtx *view,unsigned mode,const ScreenRect *rect){
    draw_layer(&room->geometry,loc,view,mode,rect,NULL);
    for(const GuestMesh *g=room->guests;g;g=g->next){
        if(!g->inside.count)continue;
        C3D_Mtx placed;Mtx_Multiply(&placed,view,&g->placement);
        draw_layer(&world.rooms[g->owner].geometry,loc,&placed,mode,rect,&g->inside);
    }
}
void campaign_queue_translucent(int loc,const C3D_Mtx *view,const bool *enabled){
    for(unsigned mode=1;mode<=3;mode++){
        if(!(world.draw_modes&(1u<<mode)))continue;
        for(unsigned i=0;i<world.view_count;i++){
            const PortalView *v=world.views+i;const StageRoom *r=world.rooms+v->room;
            if(!eye_views[v->tag] || !campaign_view_enabled(i,enabled))continue;
            bool any=r->geometry.modes&(1u<<mode);
            for(GuestMesh *g=r->guests;!any && g;g=g->next)any=g->inside.count && (world.rooms[g->owner].geometry.modes&(1u<<mode));
            if(!any)continue;
            if(mode==3 && !(world.beacon_color=particles_police_color(v->room)))continue;
            world.blend_view=i;
            C3D_Mtx m;Mtx_Multiply(&m,view,&v->inverse);
            draw_room(r,loc,&m,mode,&eye_rects[v->tag]);
        }
    }
}
void draw_aperture(int uniform,const C3D_Mtx *view,unsigned first,unsigned count,bool crosses_near){
    C3D_DepthTest(true,world_compare(),0);
    C3D_DrawArrays(GPU_TRIANGLES,first,count);
    if(!crosses_near)return;
    // At Z = -W the old eye projection put the seam exactly at Z' = 0.
    // On PICA this can leave a wide unmarked stripe across the next room.
    // Overlap the normal pass by 0.2% of near depth, then cover the last
    // few millimetres up to the eye. Only stencil changes, never world depth.
    static const ApertureDepth ranges[]=APERTURE_DEPTH_RANGES;
    C3D_Mtx near=*view;
    C3D_DepthTest(true,GPU_ALWAYS,0);
    for(unsigned i=0;i<sizeof ranges/sizeof ranges[0];i++){
        near.r[2]=FVec4_Scale(FVec4_Add(view->r[2],FVec4_Scale(view->r[3],ranges[i].offset)),ranges[i].scale);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,uniform,&near);
        C3D_DrawArrays(GPU_TRIANGLES,first,count);
    }
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,uniform,view);
}
static bool portal_mask(const StageRoom *room,const Aperture *a,int loc,const C3D_Mtx *view,Point eye,unsigned tag,unsigned parent_mask,
                        const ScreenRect *parent,ScreenRect *clip){
    unsigned outside=31;bool crosses_eye=false;ScreenRect box={1,-1,1,-1};
    Point n=a->exit.normal,p0=a->verts[0];
    float distance=(eye.x-p0.x)*n.x+(eye.y-p0.y)*n.y+(eye.z-p0.z)*n.z;
    // On a stereo threshold one eye can already be inside the adjoining room.
    // Its portal is behind that eye. The parent stencil and opaque world depth
    // still apply while rendering the room occupied by that eye.
    bool inside=distance<=.0001f && distance>=-.07f &&
        portal_contains(a->verts,a->indices,a->count,n,
                        (Point){eye.x-distance*n.x,eye.y-distance*n.y,eye.z-distance*n.z});
    for(unsigned j=0;j<a->exit.points;j++){
        Point p=a->verts[j];C3D_FVec v=Mtx_MultiplyFVecH(view,FVec3_New(p.x,p.y,p.z));
        outside&=(v.x<parent->l*v.w)|((v.x>parent->r*v.w)<<1)|((v.y<parent->b*v.w)<<2)|((v.y>parent->t*v.w)<<3)|((v.w<=0)<<4);
        if(v.z<=-v.w || v.w<=0){crosses_eye=true;continue;}
        float inv=1/v.w,x=v.x*inv,y=v.y*inv;
        box.l=fminf(box.l,x);box.r=fmaxf(box.r,x);box.b=fminf(box.b,y);box.t=fmaxf(box.t,y);
    }
    if(outside && !inside)return false;
    // If the eye cuts the polygon, projection can be unbounded on either side.
    *clip=inside || crosses_eye?*parent:(ScreenRect){fmaxf(parent->l,box.l-.005f),fminf(parent->r,box.r+.005f),
                                          fmaxf(parent->b,box.b-.005f),fminf(parent->t,box.t+.005f)};
    if(clip->l>clip->r || clip->b>clip->t)return false;
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,loc,view);C3D_SetBufInfo((C3D_BufInfo*)&room->masks.binding);
    native_texture_bind(0,world.textures);native_texture_bind(1,world.textures);
    C3D_StencilTest(true,parent_mask?GPU_EQUAL:GPU_ALWAYS,tag,parent_mask,parent_mask?0xf0:0xff);
    C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
    // Keep the mask on the correct side of quantization for each eye.
    C3D_FVec center=Mtx_MultiplyFVecH(view,FVec3_New(a->verts[0].x,a->verts[0].y,a->verts[0].z));
    world_map(world_depth.linear_fog?depth_surface_bias(center.w,world_depth.far_clip):depth_surface_bias(center.z,center.w));
    if(inside){
        C3D_Mtx screen;Mtx_Identity(&screen);C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,loc,&screen);
        C3D_DepthTest(true,GPU_ALWAYS,0);
        C3D_DrawArrays(GPU_TRIANGLES,room->masks.total-3,3);
    }else draw_aperture(loc,view,a->start,a->count,crosses_eye);
    world_map(0);
    C3D_StencilTest(true,GPU_EQUAL,tag,0xff,0);C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
    C3D_DepthTest(true,world_compare(),GPU_WRITE_ALL);return true;
}
// The stencil rejects a pixel only after its textures were read. Cut to the
// rectangle around the opening first, which costs nothing.
static void scissor_to(const ScreenRect *r){
    const float width=target_width,height=400,w=width*.5f,h=height*.5f;
    float left=floorf((r->l+1)*w)-1,right=ceilf((r->r+1)*w)+1,low=floorf((r->b+1)*h)-1,high=ceilf((r->t+1)*h)+1;
    const float bar=roundf((open_view.l+1)*w);
    left=fminf(fmaxf(left,bar),width-bar-1);right=fmaxf(fminf(right,width-bar),left+1);
    low=fminf(fmaxf(low,0),height-1);high=fmaxf(fminf(high,height),low+1);
    C3D_SetScissor(GPU_SCISSOR_NORMAL,(u32)left,(u32)low,(u32)right,(u32)high);
}
static void scissor_open(void){
    if(open_view.l>-1)scissor_to(&open_view);else C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
}
void campaign_draw(int loc,const C3D_Mtx *view,const C3D_Mtx *sky,const bool *enabled) {
    scissor_open();
    C3D_StencilTest(false,GPU_ALWAYS,0,255,0);
    C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
    C3D_DepthMap(true,-1,0);
    C3D_CullFace(GPU_CULL_NONE);
    if(world.sky.count){
        // KF2 orders the opaque sky before its skyline silhouettes. Preserve their filtered edges.
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        draw_layer(&world.sky,loc,sky,0,&open_view,NULL);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    }
    // The worldsphere retains its original projection, fog and draw order.
    if(world_depth.linear_fog)C3D_FogLutBind(world_depth.linear_fog);
    world_map(0);
    memset(eye_views,0,sizeof eye_views);eye_views[0]=true;eye_rects[0]=open_view;
    StageRoom *current=world.rooms+world.views[0].room;
    C3D_Mtx root;Mtx_Multiply(&root,view,&world.views[0].inverse);view=&root;
    C3D_Mtx inverse=root;Mtx_Inverse(&inverse);
    C3D_FVec origin=Mtx_MultiplyFVec4(&inverse,FVec4_New(0,0,1,0));
    Point eye={origin.x/origin.w,origin.y/origin.w,origin.z/origin.w};
    C3D_DepthTest(true,world_compare(),GPU_WRITE_ALL);draw_room(current,loc,view,0,&open_view);
    for(unsigned i=0;i<current->info.exits;i++){
        const Aperture *a=current->openings+i;unsigned tag=i+1;ScreenRect first;
        if((enabled && !enabled[a->exit.id]) || !portal_mask(current,a,loc,view,eye,tag,0,&open_view,&first))continue;
        eye_views[tag]=true;eye_rects[tag]=first;
        C3D_Mtx parent;Mtx_Multiply(&parent,view,&a->inverse);
        Point next_eye=apply(a->exit.transform,eye);
        scissor_to(&first);
        StageRoom *next=world.rooms+a->exit.room;draw_room(next,loc,&parent,0,&first);
        for(unsigned j=0;j<next->info.exits;j++){
            const Aperture *b=next->openings+j;
            if(b->exit.room==world.views[0].room || b->exit.room==a->exit.room || (enabled && !enabled[b->exit.id]))continue;
            ScreenRect second;
            if(!portal_mask(next,b,loc,&parent,next_eye,tag|((j+1)<<4),15,&first,&second))continue;
            unsigned child_tag=tag|((j+1)<<4);eye_views[child_tag]=true;eye_rects[child_tag]=second;
            C3D_Mtx child;Mtx_Multiply(&child,&parent,&b->inverse);
            scissor_to(&second);
            draw_room(world.rooms+b->exit.room,loc,&child,0,&second);
            scissor_to(&first);
        }
        scissor_open();
    }
    keep_pixels();C3D_StencilTest(false,GPU_ALWAYS,0,0xff,0xff);
}
Point campaign_from_room_neighbour(unsigned room,unsigned slot,Point position){
    C3D_FVec p=Mtx_MultiplyFVecH(&world.rooms[room].openings[slot].inverse,FVec3_New(position.x,position.y,position.z));
    return (Point){p.x,p.y,p.z};
}
Point campaign_from_neighbour(unsigned slot,Point position){
    return campaign_from_room_neighbour(world.current,slot,position);
}
bool campaign_placement(unsigned room,unsigned portal,Player *body) {
    if(!portal && world.camera_path[0]==UINT32_MAX)return room==world.current;
    if(portal>=world.view_count || world.views[portal].room!=room)return false;
    const PortalView *v=world.views+portal;
    C3D_FVec p=Mtx_MultiplyFVecH(&v->inverse,FVec3_New(body->position.x,body->position.y,body->position.z));
    body->position=(Point){p.x,p.y,p.z};body->yaw+=v->yaw;return true;
}
static unsigned cinematic_rider_view(unsigned view,Point feet){
    unsigned room=world.views[view].room;
    PlatformContact support=campaign_remote_floor(room,feet);
    if(support.prop<0 || !campaign_props[support.prop].moved)return view;
    // Scripts keep riders in their authored room. Once the floor under a
    // rider has crossed an aperture, use the receiving room's stencil.
    Point start=support.local;start.y+=.65f;feet.y+=.65f;
    while(view){
        const PortalView *v=world.views+view;
        unsigned parent=v->tag<16?0:v->first+1;
        unsigned slot=parent?v->second:v->first;
        unsigned parent_room=world.views[parent].room;
        const Aperture *a=world.rooms[parent_room].openings+slot;
        Point from=campaign_from_room_neighbour(parent_room,slot,start);
        Point to=campaign_from_room_neighbour(parent_room,slot,feet);
        Point n=a->exit.normal,o=a->verts[0];
        float before=(from.x-o.x)*n.x+(from.y-o.y)*n.y+(from.z-o.z)*n.z;
        float after=(to.x-o.x)*n.x+(to.y-o.y)*n.y+(to.z-o.z)*n.z;
        if(before>=0 || after<=0)break;
        float t=before/(before-after);
        Point crossing={from.x+(to.x-from.x)*t,from.y+(to.y-from.y)*t,from.z+(to.z-from.z)*t};
        if(!portal_contains(a->verts,a->indices,a->count,n,crossing))break;
        view=parent;start=from;feet=to;
    }
    return view;
}
unsigned campaign_body_view(unsigned view,Point feet,bool crouched){
    if(!view || view>=world.view_count)return view;
    if(!director.controls){
        unsigned rider=cinematic_rider_view(view,feet);
        if(rider!=view)return rider;
    }
    const PortalView *v=world.views+view;
    unsigned parent=v->tag<16?0:v->first+1;
    const Aperture *a=world.rooms[world.views[parent].room].openings+(parent?v->second:v->first);
    C3D_FVec pos=Mtx_MultiplyFVecH(&a->inverse,FVec3_New(feet.x,feet.y,feet.z));
    Point n=a->exit.normal,o=a->verts[0];
    for(unsigned k=0;k<3;k++){
        Point sample={pos.x,pos.y+.2f+k*(crouched?.35f:.62f),pos.z};
        float d=(sample.x-o.x)*n.x+(sample.y-o.y)*n.y+(sample.z-o.z)*n.z;
        if(fabsf(d)<=.46f && portal_contains(a->verts,a->indices,a->count,n,
           (Point){sample.x-d*n.x,sample.y-d*n.y,sample.z-d*n.z}))return parent;
    }
    return view;
}
void campaign_stencil(unsigned portal) {
    unsigned tag=portal<world.view_count?world.views[portal].tag:0;
    C3D_StencilTest(tag!=0,GPU_EQUAL,tag,tag<16?15:255,0);
    C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
}
static bool inside_aperture(const Aperture *a,Point at) {
    return portal_contains(a->verts,a->indices,a->count,a->exit.normal,at);
}

// Feet own the room until they reach the landing. The torso may already
// be alongside a railing whose entire collision mesh belongs upstairs.
static bool over_landing(const Aperture *a,Point p){
    if(p.x+.22f<a->box.lo.x || p.x-.22f>a->box.hi.x ||
       p.z+.22f<a->box.lo.z || p.z-.22f>a->box.hi.z)return false;
    return inside_aperture(a,p) || portal_near_floor_edge(a->verts,a->exit.points,p.x,p.z);
}
// A post or railing may belong wholly to the receiving room. Sweep only
// the actual step against static walls there, with the same radius and
// retreat rules as the panels on this side of the opening.
static bool arrival_wall(unsigned room,const Player *body,Point to,bool airborne){
    Point from=body->position;
    float height=body->crouched?1.08f:1.70f;
    Point lo={fminf(to.x,from.x)-.22f,from.y,fminf(to.z,from.z)-.22f};
    Point hi={fmaxf(to.x,from.x)+.22f,from.y+height,fmaxf(to.z,from.z)+.22f};
    const StageRoom *r=world.rooms+room;
    for(unsigned j=0;j<r->info.solids;j++){
        const Solid *g=r->solids+j;
        if(g->prop>=0)continue;
        for(unsigned k=0;k<g->count;){
            unsigned face=g->first+k,n=16-face%16;
            if(n>g->count-k)n=g->count-k;
            const Triangle *t=g->original+k;k+=n;
            const SceneBounds *b=r->blocks+face/16;
            if(hi.x<b->low.x || lo.x>b->high.x || hi.y<b->low.y || lo.y>b->high.y ||
               hi.z<b->low.z || lo.z>b->high.z)continue;
            for(unsigned f=0;f<n;f++)
                if(((r->materials[face+f]>>4)&SCENE_BODY) && fabsf(t[f].normal_y)<.62f &&
                   scene_panel_blocks(t+f,body,to,airborne))return true;
        }
    }
    return false;
}
static bool upper_landing_wall(const Player *body,Point target,bool airborne){
    float height=body->crouched?1.08f:1.70f;
    for(unsigned i=0;i<world.info.exits;i++){
        const Aperture *a=world.openings+i;
        if(a->exit.normal.y>=-.999f || !director.exits[a->exit.id])continue;
        float plane=a->verts[0].y;
        if(target.y+height<plane || target.y>plane+.01f)continue;
        if(!over_landing(a,target) && !over_landing(a,body->position))continue;
        Player other=*body;other.position=apply(a->exit.transform,body->position);
        if(arrival_wall(a->exit.room,&other,apply(a->exit.transform,target),airborne))return true;
    }
    return false;
}

Point campaign_transform(const CampaignExit *exit,Point p,bool direction) {
    Point q=apply(exit->transform,p);
    if(direction){q.x-=exit->transform[9];q.y-=exit->transform[10];q.z-=exit->transform[11];}
    return q;
}
static const Aperture *ray_aperture(unsigned room,Point start,Point direction,float *limit,const bool *enabled){
    if(room>=world.h.rooms)return NULL;
    StageRoom *r=world.rooms+room;
    const Aperture *openings=r->openings;
    unsigned count=r->info.exits;const Aperture *found=NULL;
    for(unsigned i=0;i<count;i++){
        const Aperture *a=openings+i;Point n=a->exit.normal,o=a->verts[0];
        if(enabled && !enabled[a->exit.id])continue;
        float dot=n.x*direction.x+n.y*direction.y+n.z*direction.z;
        if(dot>=-.00001f)continue;
        float t=((o.x-start.x)*n.x+(o.y-start.y)*n.y+(o.z-start.z)*n.z)/dot;
        if(t<0 || t>=*limit)continue;
        Point at={start.x+t*direction.x,start.y+t*direction.y,start.z+t*direction.z};
        if(inside_aperture(a,at)){*limit=t;found=a;}
    }
    return found;
}
bool campaign_ray_exit(unsigned room,Point start,Point direction,float *limit,const bool *enabled,CampaignExit *out){
    const Aperture *a=ray_aperture(room,start,direction,limit,enabled);
    if(!a)return false;
    *out=a->exit;return true;
}
bool campaign_actor_exit(unsigned room,Point feet,Point next,CampaignExit *out){
    const StageRoom *r=world.rooms+room;bool found=false;float best=2;
    for(unsigned j=0;j<r->info.exits;j++){
        const Aperture *a=r->openings+j;Point n=a->exit.normal;
        if(!director.exits[a->exit.id])continue;
        Point from=feet,to=next,o=a->verts[0];float height=portal_body_height(n);
        from.y+=height;to.y+=height;
        if((to.x-o.x)*n.x+(to.y-o.y)*n.y+(to.z-o.z)*n.z>0)continue;
        float t;
        if((portal_departure(a->verts,a->indices,a->count,n,from,to,(Point){0},&t) ||
            portal_floor_rim(a->verts,a->exit.points,n,from,to,&t)) && t<best){
            *out=a->exit;best=t;found=true;
        }
    }
    return found;
}
// Only blast occlusion uses this query bit. Keep the underlying shot geometry
// for static walls and honour the authored flag on each dynamic mesh.
enum { RAY_BLAST = 1u<<8, RAY_SUPPORT=1u<<9 };
static bool ray_solids(const StageRoom *r,const PropSet *guests,Point start,Point dir,float limit,unsigned mask,Hit *hit,int *prop,unsigned emitter,bool floor_only){
    bool blast=mask==RAY_BLAST,support=mask==RAY_SUPPORT;
    if(support)mask=SCENE_BODY;
    if(blast)mask=SCENE_SHOT;
    bool found=false;Point normal={0};unsigned face_id=UINT32_MAX;
    Point end={start.x+limit*dir.x,start.y+limit*dir.y,start.z+limit*dir.z};
    Point lo={fminf(start.x,end.x),fminf(start.y,end.y),fminf(start.z,end.z)};
    Point hi={fmaxf(start.x,end.x),fmaxf(start.y,end.y),fmaxf(start.z,end.z)};
    for(unsigned i=0;i<r->info.solids;i++){
        const Solid *g=r->solids+i;
        if(guests && (g->prop<0 || !set_contains(guests,g->prop)))continue;
        if(support && death_volume(g->prop))continue;
        if(blast && g->prop>=0 && (world.blast_passable[g->prop/8]&(1u<<(g->prop%8))))continue;
        if(emitter!=DIRECTOR_NONE && g->prop>=0 && director_emitter_prop(emitter,g->prop))continue;
        const CampaignProp *p=g->prop<0?NULL:campaign_props+g->prop;
        if(p && (!(prop_channels(p)&mask) || !solid_overlaps(g,lo,hi)))continue;
        // For a moved prop, take the box of the ray to its authored place once,
        // slightly enlarged, instead of moving every face to the ray.
        Point low=lo,high=hi;
        if(p && p->moved){
            C3D_Mtx back;matrix(&back,p->matrix);
            if(fabsf(Mtx_Inverse(&back))<.0001f)continue; // Scaled away: nothing to hit.
            C3D_FVec middle=Mtx_MultiplyFVecH(&back,FVec3_New((lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f));
            float size[3];
            for(unsigned k=0;k<3;k++)size[k]=.002f+.5f*(fabsf(back.r[k].x)*(hi.x-lo.x)+fabsf(back.r[k].y)*(hi.y-lo.y)+fabsf(back.r[k].z)*(hi.z-lo.z));
            low=(Point){middle.x-size[0],middle.y-size[1],middle.z-size[2]};
            high=(Point){middle.x+size[0],middle.y+size[1],middle.z+size[2]};
        }
        for(unsigned first=0;first<g->count;){
            unsigned face=g->first+first,n=16-face%16;
            if(n>g->count-first)n=g->count-first;
            const Triangle *t=g->original+first;first+=n;
            const SceneBounds *b=r->blocks+face/16;
            // Remote actors on a moving train probe the floor every tick. The
            // first and last blocks may also contain neighbouring solids, which
            // only makes these bounds more conservative.
            if(high.x<b->low.x || low.x>b->high.x || high.y<b->low.y || low.y>b->high.y || high.z<b->low.z || low.z>b->high.z)continue;
            for(unsigned k=0;k<n;k++){
                if(!((r->materials[face+k]>>4)&mask))continue;
                const Triangle *u=t+k;
                if(p && p->moved &&
                   ((low.x>u->a.x && low.x>u->b.x && low.x>u->c.x) || (high.x<u->a.x && high.x<u->b.x && high.x<u->c.x) ||
                    (low.y>u->a.y && low.y>u->b.y && low.y>u->c.y) || (high.y<u->a.y && high.y<u->b.y && high.y<u->c.y) ||
                    (low.z>u->a.z && low.z>u->b.z && low.z>u->c.z) || (high.z<u->a.z && high.z<u->b.z && high.z<u->c.z)))continue;
                Triangle v=*u;
                if(p && p->moved){v.a=apply(p->matrix,v.a);v.b=apply(p->matrix,v.b);v.c=apply(p->matrix,v.c);}
                float distance=limit;Point candidate;
                if(!scene_triangle(&v,start,dir,&distance,&candidate))continue;
                if(floor_only){
                    float slope=v.normal_y;
                    if(p && p->moved && (fabsf(p->matrix[1])+fabsf(p->matrix[7])+fabsf(p->matrix[4]-1)>.0001f))
                        slope=fabsf(candidate.y)/fmaxf(.000001f,sqrtf(candidate.x*candidate.x+candidate.y*candidate.y+candidate.z*candidate.z));
                    if(slope<=.62f)continue;
                }
                limit=distance;normal=candidate;found=true;face_id=face+k;*prop=g->prop;
            }
        }
    }
    if(found){
        float scale=1.f/fmaxf(.000001f,hypotf(normal.x,hypotf(normal.y,normal.z)));
        if(normal.x*dir.x+normal.y*dir.y+normal.z*dir.z>0)scale=-scale;
        *hit=(Hit){{start.x+dir.x*limit,start.y+dir.y*limit,start.z+dir.z*limit},
                   {normal.x*scale,normal.y*scale,normal.z*scale},limit,face_id};
    }
    return found;
}
static void map_ray(const C3D_Mtx *matrix,Point *start,Point *dir){
    C3D_FVec a=Mtx_MultiplyFVecH(matrix,FVec3_New(start->x,start->y,start->z));
    C3D_FVec v=Mtx_MultiplyFVec4(matrix,FVec4_New(dir->x,dir->y,dir->z,0));
    *start=(Point){a.x,a.y,a.z};*dir=(Point){v.x,v.y,v.z};
}
static bool emitted_face(unsigned face,void *context){
    int prop=campaign_hit_prop(face);
    return prop<0 || !director_emitter_prop(*(unsigned*)context,(unsigned)prop);
}
static bool ray_geometry_emitter(unsigned room,Point start,Point dir,float limit,unsigned mask,Hit *hit,int *prop,unsigned emitter,bool floor_only) {
    *prop=-1;
    if(room==world.current && mask!=RAY_BLAST){
        bool found=mask==RAY_SUPPORT?scene_support_trace(start,limit,hit):
            floor_only?scene_floor_trace(start,limit,hit):emitter==DIRECTOR_NONE?scene_trace_mask(start,dir,limit,mask,hit):
            scene_trace_filtered(start,dir,limit,mask,hit,emitted_face,&emitter);
        if(!found)return false;
        *prop=campaign_hit_prop(hit->face);return true;
    }
    if(room>=world.h.rooms)return false;
    const StageRoom *r=world.rooms+room;
    bool found=ray_solids(r,NULL,start,dir,limit,mask,hit,prop,emitter,floor_only);
    if(found)limit=hit->distance;
    for(const GuestMesh *g=r->guests;g;g=g->next){
        if(!g->props.count)continue;
        C3D_Mtx inverse=g->placement;Mtx_Inverse(&inverse);
        Point local_start=start,local_dir=dir;
        map_ray(&inverse,&local_start,&local_dir);
        Hit local;int owner;
        if(!ray_solids(world.rooms+g->owner,&g->props,local_start,local_dir,limit,mask,&local,&owner,emitter,floor_only))continue;
        Point n=local.normal;
        Point normal={inverse.r[0].x*n.x+inverse.r[1].x*n.y+inverse.r[2].x*n.z,
                      inverse.r[0].y*n.x+inverse.r[1].y*n.y+inverse.r[2].y*n.z,
                      inverse.r[0].z*n.x+inverse.r[1].z*n.y+inverse.r[2].z*n.z};
        float length=sqrtf(normal.x*normal.x+normal.y*normal.y+normal.z*normal.z);
        if(length<=.000001f)continue;
        limit=local.distance;*prop=owner;found=true;
        *hit=(Hit){{start.x+dir.x*limit,start.y+dir.y*limit,start.z+dir.z*limit},
                   {normal.x/length,normal.y/length,normal.z/length},limit,
                   GUEST_FACE_TAG|((unsigned)owner<<GUEST_FACE_SHIFT)|local.face};
    }
    return found;
}
static bool ray_geometry(unsigned room,Point start,Point dir,float limit,unsigned mask,Hit *hit,int *prop){
    return ray_geometry_emitter(room,start,dir,limit,mask,hit,prop,DIRECTOR_NONE,false);
}
// A penetrable prop can receive its script event while the damaging round continues.
static void pierce_solids(const StageRoom *r,const PropSet *guests,Point start,Point dir,float limit,
                          uint32_t *seen,unsigned owner,float damage){
    if(!r->pierceable)return;
    Point end={start.x+dir.x*limit,start.y+dir.y*limit,start.z+dir.z*limit};
    Point lo={fminf(start.x,end.x),fminf(start.y,end.y),fminf(start.z,end.z)};
    Point hi={fmaxf(start.x,end.x),fmaxf(start.y,end.y),fmaxf(start.z,end.z)};
    for(unsigned i=0;i<r->info.solids;i++){
        const Solid *g=r->solids+i;
        if(!g->pierceable || (guests && !set_contains(guests,g->prop)))continue;
        unsigned id=g->prop,bit=1u<<(id%32);
        const CampaignProp *p=campaign_props+id;
        if((seen[id/32]&bit) || !(prop_channels(p)&SCENE_PIERCE) || !solid_overlaps(g,lo,hi))continue;
        for(unsigned j=0;j<g->count;j++){
            if(!((r->materials[g->first+j]>>4)&SCENE_PIERCE))continue;
            Triangle face=g->original[j];Point normal;float distance=limit;
            if(p->moved){face.a=apply(p->matrix,face.a);face.b=apply(p->matrix,face.b);face.c=apply(p->matrix,face.c);}
            if(scene_triangle(&face,start,dir,&distance,&normal)){
                seen[id/32]|=bit;director_pierce_prop(id,owner,damage);break;
            }
        }
    }
}
void campaign_pierced_props(unsigned room,Point start,Point dir,float limit,uint32_t *seen,unsigned owner,float damage){
    if(room>=world.h.rooms)return;
    const StageRoom *r=world.rooms+room;
    pierce_solids(r,NULL,start,dir,limit,seen,owner,damage);
    for(const GuestMesh *g=r->guests;g;g=g->next){
        const StageRoom *home=world.rooms+g->owner;
        if(!g->props.count || !home->pierceable)continue;
        C3D_Mtx inverse=g->placement;Mtx_Inverse(&inverse);
        Point local_start=start,local_dir=dir;
        map_ray(&inverse,&local_start,&local_dir);
        pierce_solids(home,&g->props,local_start,local_dir,limit,seen,owner,damage);
    }
}
bool campaign_ray_blast(unsigned room,Point start,Point dir,float limit,Hit *hit,int *prop){
    return ray_geometry(room,start,dir,limit,RAY_BLAST,hit,prop);
}
bool campaign_ray_projectile(unsigned room,Point start,Point dir,float limit,bool large,Hit *hit,int *prop){
    return ray_geometry(room,start,dir,limit,large?SCENE_BIG_SHOT:SCENE_SHOT,hit,prop);
}
bool campaign_sight_blocked(unsigned room,Point start,Point dir,float limit){
    if(room==world.current)return scene_trace_mask(start,dir,limit,SCENE_SHOT,NULL);
    Hit hit;int prop;
    return campaign_ray_projectile(room,start,dir,limit,false,&hit,&prop);
}
bool campaign_ray_emitted(unsigned emitter,unsigned room,Point start,Point dir,float limit,bool large,Hit *hit,int *prop){
    return ray_geometry_emitter(room,start,dir,limit,large?SCENE_BIG_SHOT:SCENE_SHOT,hit,prop,emitter,false);
}
bool campaign_floor_trace(unsigned room,Point from,float length,Hit *hit,int *prop){
    return ray_geometry_emitter(room,from,(Point){0,-1,0},length,SCENE_BODY,hit,prop,DIRECTOR_NONE,true);
}
void campaign_bind_items(void){
    // Test the authored rest pose, before starting scripts or restoring a save.
    // A name alone would also attach loot hidden INSIDE a breakable crate.
    for(unsigned i=1;i<director.count;i++){
        const EntityDef *d=director.def+i;
        if(!(d->flags&2))continue;
        Point from=d->position;from.y+=.10f;
        Hit floor;int prop;
        if(campaign_floor_trace(d->room,from,.20f,&floor,&prop) && prop>=0)
            director_support_item(i,(unsigned)prop);
    }
}
bool campaign_support_trace(unsigned room,Point from,float length,Hit *hit,int *prop){
    return ray_geometry_emitter(room,from,(Point){0,-1,0},length,RAY_SUPPORT,hit,prop,DIRECTOR_NONE,true);
}
bool campaign_ray_wall(unsigned room,Point start,Point dir,float limit,Hit *hit,int *prop){
    return ray_geometry(room,start,dir,limit,SCENE_BODY,hit,prop);
}
// Portals can remain enabled while an animated door still fills the opening.
// Probe a short segment on each side in that room's own coordinate system.
static bool door_panel(unsigned room,Point at,Point inward){
    const StageRoom *r=world.rooms+room;
    Point start={at.x-.45f*inward.x,at.y-.45f*inward.y,at.z-.45f*inward.z};
    for(unsigned i=0;i<r->info.solids;i++){
        const Solid *s=r->solids+i;
        if(!in_solid(s,at,.46f))continue;
        const CampaignProp *p=campaign_props+s->prop;
        if(p->collision_mask && !(p->collision_mask&SCENE_BODY))continue;
        for(unsigned j=0;j<s->count;j++){
            Triangle tri=s->original[j];
            if(p->moved){tri.a=apply(p->matrix,tri.a);tri.b=apply(p->matrix,tri.b);tri.c=apply(p->matrix,tri.c);}
            float length=.9f;Point normal;
            if(scene_triangle(&tri,start,inward,&length,&normal))return true;
        }
    }
    return false;
}
static bool sound_opening(unsigned room,Aperture *a,uint64_t now){
    uint32_t home=director.acoustic_revision[room],other_room=director.acoustic_revision[a->exit.room];
    if(a->sound_checked && (now-a->sound_checked<SYSCLOCK_ARM11/12 ||
       (a->sound_revision[0]==home && a->sound_revision[1]==other_room)))return a->sound_open;
    a->sound_revision[0]=home;a->sound_revision[1]=other_room;
    a->sound_checked=now;a->sound_center_open=a->sound_open=false;
    Point center={(a->box.lo.x+a->box.hi.x)*.5f,(a->box.lo.y+a->box.hi.y)*.5f,(a->box.lo.z+a->box.hi.z)*.5f};
    Point n=a->exit.normal,other=campaign_transform(&a->exit,n,true);
    // A partially opened or double door may leave only part of the aperture free.
    for(unsigned k=0;k<=a->count/3;k++){
        Point at=center;
        if(k){
            unsigned j=(k-1)*3;
            Point p=a->verts[a->indices[j]],q=a->verts[a->indices[j+1]],r=a->verts[a->indices[j+2]];
            at=(Point){(p.x+q.x+r.x)/3,(p.y+q.y+r.y)/3,(p.z+q.z+r.z)/3};
        }else if(!inside_aperture(a,at))continue;
        if(!door_panel(room,at,n) && !door_panel(a->exit.room,campaign_transform(&a->exit,at,false),other)){
            a->sound_opening=at;a->sound_center_open=k==0;a->sound_open=true;break;
        }
    }
    return a->sound_open;
}
static float sound_distance(Point a,Point b){
    float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return sqrtf(x*x+y*y+z*z);
}
bool campaign_sound_path(unsigned room,Point listener,unsigned source_room,Point source,const bool *enabled,Point *apparent,float *distance){
    if(room>=world.h.rooms || source_room>=world.h.rooms || !world.rooms)return false;
    if(room==source_room){*apparent=source;*distance=sound_distance(listener,source);return true;}
    StageRoom *r=world.rooms+room;
    float best=INFINITY;
    for(unsigned i=0;i<r->info.exits;i++){
        Aperture *a=r->openings+i;
        if(a->exit.room!=source_room || !enabled[a->exit.id] || !sound_opening(room,a,svcGetSystemTick()))continue;
        C3D_FVec v=Mtx_MultiplyFVecH(&a->inverse,FVec3_New(source.x,source.y,source.z));
        Point pos={v.x,v.y,v.z},via=a->sound_opening;
        Point delta={pos.x-listener.x,pos.y-listener.y,pos.z-listener.z},n=a->exit.normal;
        float dot=n.x*delta.x+n.y*delta.y+n.z*delta.z;
        float path=sound_distance(listener,via)+sound_distance(via,pos);
        if(a->sound_center_open && fabsf(dot)>.00001f){
            Point o=a->verts[0];
            float t=(n.x*(o.x-listener.x)+n.y*(o.y-listener.y)+n.z*(o.z-listener.z))/dot;
            Point hit={listener.x+t*delta.x,listener.y+t*delta.y,listener.z+t*delta.z};
            if(t>=0 && t<=1 && inside_aperture(a,hit)){via=pos;path=sound_distance(listener,pos);}
        }
        if(path<best){best=path;*apparent=via;}
    }
    if(!isfinite(best))return false;
    *distance=best;return true;
}
bool campaign_camera_trace(const Point *feet,Point start,Point direction,float length,const bool *enabled,Hit *hit){
    unsigned room=world.current;
    const Aperture *lift=camera_pivot_exit(feet,start,enabled);
    if(lift){
        start=apply(lift->exit.transform,start);
        direction=campaign_transform(&lift->exit,direction,true);room=lift->exit.room;
    }
    float travelled=0;
    for(unsigned depth=0;;depth++){
        float segment=length-travelled;
        CampaignExit exit;int prop;
        bool crossing=campaign_ray_exit(room,start,direction,&segment,NULL,&exit);
        if(ray_geometry(room,start,direction,segment,SCENE_BODY,hit,&prop)){
            hit->distance+=travelled;return true;
        }
        if(!crossing)return false;
        if(!enabled[exit.id] || depth==2){
            hit->distance=travelled+segment;return true;
        }
        segment=fminf(length-travelled,segment+.0002f);
        travelled+=segment;
        if(travelled>=length)return false;
        Point next={start.x+segment*direction.x,start.y+segment*direction.y,start.z+segment*direction.z};
        start=campaign_transform(&exit,next,false);
        direction=campaign_transform(&exit,direction,true);room=exit.room;
    }
}
static int panel_path_blocker(unsigned room,const Player *body,Point target){
    const StageRoom *r=world.rooms+room;
    Point from=body->position;
    Point lo={fminf(from.x,target.x)-.22f,fminf(from.y,target.y)+.03f,fminf(from.z,target.z)-.22f};
    Point hi={fmaxf(from.x,target.x)+.22f,fmaxf(from.y,target.y)+1.70f,fmaxf(from.z,target.z)+.22f};
    Player end=*body;end.position=target;
    for(unsigned i=0;i<r->info.solids;i++){
        const Solid *s=r->solids+i;
        if(s->prop<0 || !(prop_channels(campaign_props+s->prop)&SCENE_BODY) || !solid_overlaps(s,lo,hi))continue;
        const CampaignProp *p=campaign_props+s->prop;
        for(unsigned j=0;j<s->count;j++){
            if(!((r->materials[s->first+j]>>4)&SCENE_BODY))continue;
            Triangle t=s->original[j];
            if(p->moved){t.a=apply(p->matrix,t.a);t.b=apply(p->matrix,t.b);t.c=apply(p->matrix,t.c);}
            if(scene_panel_blocks(&t,body,target,false) || scene_panel_distance(&t,&end)<.22f*.22f-1.e-7f)return s->prop;
        }
    }
    return -1;
}
// A lowered drawbridge is tilted across its width. At its low edge the road
// can be more than one normal step above the deck. Looking for the nearest
// step from below then finds the underside of the bridge instead of the road.
static bool step_off_deck(unsigned room,Point feet,const CampaignExit *exit,Point *arrival,bool crouched){
    if(fabsf(exit->normal.y)>=.5f)return false;
    Point probe=feet;probe.y+=.12f;
    Hit deck,floor,ceiling;int prop;
    if(!campaign_floor_trace(room,probe,.24f,&deck,&prop) || prop<0 || !campaign_props[prop].moved ||
       deck.normal.y>=.9999f)return false;
    // Only settle a grounded crossing onto an actual static landing. Do not
    // raise the general step limit or interfere with jumps and open shafts.
    probe=*arrival;probe.y+=SCENE_STEP_DOWN+.002f;
    if(!campaign_floor_trace(exit->room,probe,SCENE_STEP_DOWN+.002f,&floor,&prop) || prop>=0)return false;
    float rise=floor.point.y-arrival->y;
    if(rise<=.32f || rise>SCENE_STEP_DOWN)return false;
    Point head=*arrival;head.y+=crouched?1.06f:1.68f;
    if(campaign_ray_wall(exit->room,head,(Point){0,1,0},rise+.022f,&ceiling,&prop))return false;
    arrival->y=floor.point.y;
    return true;
}

// An enabled BSP exit does not imply an open physical door. The AI graph
// can place its next node on the far side of a still-moving or closed panel.
bool campaign_npc_passage(uint16_t *id,Point *position,unsigned destination,Point target,
                          bool crouched,float stride,float *yaw,float *travel){
    unsigned room=*id;Point from=*position;
    if(room>=world.h.rooms || destination>=world.h.rooms)return false;
    const StageRoom *r=world.rooms+room;
    // Cinematics follow authored navigation edges, including gaps in the
    // collision mesh. Walk the edge in one coordinate frame during the cut.
    if(!director.controls){
        const Aperture *opening=NULL;
        Point delta={0};
        float nearest=INFINITY;
        for(unsigned i=0;i<r->info.exits;i++){
            const Aperture *a=r->openings+i;
            if(a->exit.room!=destination || !director.exits[a->exit.id])continue;
            Point goal=campaign_from_room_neighbour(room,i,target);
            Point d={goal.x-from.x,goal.y-from.y,goal.z-from.z};
            // Two rooms can share several exits with the same transform. Use
            // the doorway nearest this edge, independent of the exit order.
            Point center={(a->box.lo.x+a->box.hi.x)*.5f,(a->box.lo.y+a->box.hi.y)*.5f,
                          (a->box.lo.z+a->box.hi.z)*.5f};
            float x=center.x-from.x,y=center.y-(from.y+portal_body_height(a->exit.normal)),z=center.z-from.z;
            float len2=d.x*d.x+d.y*d.y+d.z*d.z;
            float t=len2>0?fminf(1,fmaxf(0,(x*d.x+y*d.y+z*d.z)/len2)):0;
            x-=t*d.x;y-=t*d.y;z-=t*d.z;
            float distance=x*x+y*y+z*z;
            if(distance<nearest){opening=a;nearest=distance;delta=d;}
        }
        if(!opening)return false;
        float length=sqrtf(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z);
        float fraction=length>stride?stride/length:1;
        Point next={from.x+delta.x*fraction,from.y+delta.y*fraction,from.z+delta.z*fraction};
        *travel=length*fraction;
        if(hypotf(delta.x,delta.z)>.0001f)*yaw=atan2f(delta.x,delta.z);
        Point n=opening->exit.normal,o=opening->verts[0];
        float side=(next.x-o.x)*n.x+(next.y+portal_body_height(n)-o.y)*n.y+(next.z-o.z)*n.z;
        if(fraction==1 || side<=0){
            next=campaign_transform(&opening->exit,next,false);
            *yaw+=atan2f(opening->exit.transform[6],opening->exit.transform[8]);
            *id=destination;
        }
        *position=next;return true;
    }
    for(unsigned i=0;i<r->info.exits;i++){
        const Aperture *a=r->openings+i;
        if(a->exit.room!=destination || !director.exits[a->exit.id])continue;
        Point goal=campaign_from_room_neighbour(room,i,target),n=a->exit.normal,o=a->verts[0];
        Point start=from;start.y+=portal_body_height(n);
        Point delta={goal.x-from.x,goal.y-from.y,goal.z-from.z};
        float dot=n.x*delta.x+n.y*delta.y+n.z*delta.z;
        float distance=(o.x-start.x)*n.x+(o.y-start.y)*n.y+(o.z-start.z)*n.z;
        float t=fabsf(dot)>.00001f?distance/dot:0;
        if((fabsf(dot)<=.00001f && fabsf(distance)>.05f) || t<-.001f || t>1.001f)continue;
        Point at={start.x+delta.x*t,start.y+delta.y*t,start.z+delta.z*t};
        if(!inside_aperture(a,at))continue;
        Player body={.position=from,.crouched=crouched};
        if(panel_path_blocker(room,&body,goal)>=0)continue;
        body.position=campaign_transform(&a->exit,from,false);
        if(panel_path_blocker(destination,&body,target)>=0)continue;
        float length=hypotf(delta.x,delta.z),step=fminf(1,stride/fmaxf(length,.001f));
        Point next={from.x+delta.x*step,from.y+delta.y*step,from.z+delta.z*step};
        *yaw=atan2f(delta.x,delta.z);
        *travel=length*step;
        bool blocked=false;
        if(step+1.e-5f<t && room==world.current){
            body.position=from;room_move(&body,next.x-from.x,next.z-from.z);
            *travel=hypotf(body.position.x-from.x,body.position.z-from.z);
            blocked=*travel<.0001f;
            next=body.position;
            if(blocked){
                // The capsule can touch the lip before its axis crosses.
                // Only let it through on a confirmed deck-to-road step.
                if(t*length>.32f)continue;
                next=(Point){at.x,from.y,at.z};
                *travel=t*length;
            }
        }
        if(blocked || step+1.e-5f>=t){
            next.x-=n.x*.008f;next.y-=n.y*.008f;next.z-=n.z*.008f;
            next=campaign_transform(&a->exit,next,false);
            if(!step_off_deck(room,from,&a->exit,&next,crouched) && blocked)continue;
            body.position=campaign_transform(&a->exit,from,false);
            if(fabsf(n.y)<.5f && arrival_wall(destination,&body,next,false))continue;
            *yaw+=atan2f(a->exit.transform[6],a->exit.transform[8]);
            *id=destination;
        }
        Point above=next;above.y+=.321f;
        Hit floor;int prop;
        if(campaign_floor_trace(*id,above,.921f,&floor,&prop))
            next.y=floor.point.y;
        *position=next;return true;
    }
    return false;
}
static bool doorway_clear(const Aperture *a,const Player *p,Point previous,float distance,CampaignContact *touch){
    Point n=a->exit.normal;
    // Fit the full capsule on the far side before moving between BSP rooms.
    Point target={p->position.x-(distance+.23f)*n.x,p->position.y-(distance+.23f)*n.y,
                  p->position.z-(distance+.23f)*n.z};
    Player body=*p;body.position=previous;
    // The clearance probe extends beyond the requested step. Only report an
    // actual touch along the player's motion, never a speculative trigger.
    if(panel_path_blocker(world.current,&body,target)>=0){
        if(touch)touch->panel=panel_path_blocker(world.current,&body,p->position);
        return false;
    }
    body.position=apply(a->exit.transform,previous);target=apply(a->exit.transform,target);
    if(panel_path_blocker(a->exit.room,&body,target)>=0){
        if(touch)touch->panel=panel_path_blocker(a->exit.room,&body,apply(a->exit.transform,p->position));
        return false;
    }
    if(fabsf(n.y)>=.5f)return true;
    float inset=fmaxf(0,distance+.008f);
    Point arrival={p->position.x-inset*n.x,p->position.y-inset*n.y,p->position.z-inset*n.z};
    if(!arrival_wall(a->exit.room,&body,apply(a->exit.transform,arrival),false))return true;
    // Keep the part of the attempted motion along the threshold. Throwing
    // away both axes here makes a glancing hit on a post stop the player.
    if(touch){
        float side=((p->position.z-previous.z)*n.x-(p->position.x-previous.x)*n.z)/(n.x*n.x+n.z*n.z);
        touch->slide=(Point){-n.z*side,0,n.x*side};
    }
    return false;
}
// Walking off a tread can exhaust the current room's floor on a frame with
// zero vertical motion. Look through the opening for the next reachable step
// before the player enters free fall. Deep shafts retain ordinary gravity.
int campaign_step_down(const Player *p,Point previous,const bool *enabled){
    const float margin=.005f;
    Point start=p->position;start.y+=margin;
    const Point down={0,-1,0};
    float reach=SCENE_STEP_DOWN+margin,plane=reach;
    const Aperture *a=ray_aperture(world.current,start,down,&plane,NULL);
    if(!a || a->exit.normal.y<.5f || !enabled[a->exit.id])return -1;
    Point lip=start;lip.y-=plane;
    Point probe=apply(a->exit.transform,lip);probe.y+=margin;
    Hit floor;int prop;
    if(!campaign_floor_trace(a->exit.room,probe,reach-plane+margin,&floor,&prop) ||
       !doorway_clear(a,p,previous,plane*a->exit.normal.y,NULL))return -1;
    return (int)(a-world.openings);
}
int campaign_crossing(Player *p,Point previous,Point wish,const bool *enabled,CampaignContact *touch) {
    if(touch)*touch=(CampaignContact){.panel=-1};
    int first=-1;float nearest=INFINITY;bool jamb=false;
    for(unsigned i=0;i<world.info.exits;i++) {
        const Aperture *a=world.openings+i;Point n=a->exit.normal;
        float pivot=portal_body_height(n);
        Point at=p->position,from=previous;at.y+=pivot;from.y+=pivot;
        float fraction;
        bool center=portal_departure(a->verts,a->indices,a->count,n,from,at,wish,&fraction);
        if(!center)center=portal_floor_rim(a->verts,a->exit.points,n,from,at,&fraction);
        bool clear=center;
        if(fabsf(n.y)<.5f && (center ||
           (at.x-a->verts[0].x)*n.x+(at.y-a->verts[0].y)*n.y+(at.z-a->verts[0].z)*n.z<-.025f)){
            float width=.20f/hypotf(n.x,n.z);
            Point side={-n.z*width,0,n.x*width};
            if(center){
                Point contact={from.x+(at.x-from.x)*fraction,from.y+(at.y-from.y)*fraction,from.z+(at.z-from.z)*fraction};
                clear=inside_aperture(a,(Point){contact.x+side.x,contact.y,contact.z+side.z}) &&
                      inside_aperture(a,(Point){contact.x-side.x,contact.y,contact.z-side.z});
            }else{
                // The centre can miss the opening while the side of the
                // capsule still slips past the last floor triangle.
                for(int sign=-1;sign<=1;sign+=2){
                    Point start={from.x+side.x*sign,from.y,from.z+side.z*sign};
                    Point end={at.x+side.x*sign,at.y,at.z+side.z*sign};
                    if(portal_departure(a->verts,a->indices,a->count,n,start,end,wish,&fraction)){
                        center=true;break;
                    }
                }
            }
        }
        if(!center || fraction>=nearest)continue;
        first=i;nearest=fraction;jamb=!clear;
    }
    if(first<0)return -1;
    const Aperture *a=world.openings+first;Point n=a->exit.normal,o=a->verts[0];
    Point at=p->position;at.y+=portal_body_height(n);
    float distance=(at.x-o.x)*n.x+(at.y-o.y)*n.y+(at.z-o.z)*n.z;
    // Disabled exits have no receiving BSP collision bound to the player. Treat
    // them as closed even during the gap between a panel and its scripted toggle.
    if(jamb || (enabled && !enabled[a->exit.id]) || !doorway_clear(a,p,previous,distance,touch)){
        p->position=previous;return CAMPAIGN_CROSS_BLOCKED;
    }
    return first;
}
void campaign_cross(Player *p,const CampaignExit *exit,const Point *ground) {
    // Place the feet just inside the adjoining BSP when a wall edge stopped the capsule.
    const Aperture *a=NULL;
    for(unsigned i=0;i<world.info.exits;i++)if(world.openings[i].exit.id==exit->id){a=world.openings+i;break;}
    if(a){
        float pivot=portal_body_height(exit->normal);
        Point delta={p->position.x-a->verts[0].x,p->position.y+pivot-a->verts[0].y,p->position.z-a->verts[0].z};
        Point n=exit->normal;float inset=fmaxf(0,delta.x*n.x+delta.y*n.y+delta.z*n.z+.008f);
        p->position.x-=inset*n.x;p->position.y-=inset*n.y;p->position.z-=inset*n.z;
    }
    p->position=apply(exit->transform,p->position);
    if(ground)step_off_deck(world.current,*ground,exit,&p->position,p->crouched);
    p->yaw+=atan2f(exit->transform[6],exit->transform[8]);
}
