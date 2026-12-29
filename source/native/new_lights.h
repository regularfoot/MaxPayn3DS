// New 3DS campaign only. One additive batch per eye, shared world-space vertices.
// One muzzle flash and two hot particles can each light a floor and a wall.
// Map point lights illuminate actors, but do not mark visible bulb positions.
enum { LIT_PATCH=120, LIGHT_VERTICES=12+6*LIT_PATCH };
static struct {
    ShadowVertex *vertices;
    C3D_BufInfo binding;
    C3D_Tex mask;
    unsigned count;
    VertexPages pages;
    // One muzzle flash and the hot particles of this frame.
    Point source[3],aim;float gain[3];unsigned sources;
} glow;
static void glow_open(void){
    if(!C3D_TexInit(&glow.mask,32,32,GPU_LA8))return;
    glow.vertices=linearAlloc(LIGHT_VERTICES*sizeof(ShadowVertex));
    BufInfo_Init(&glow.binding);
    if(!glow.vertices || BufInfo_Add(&glow.binding,glow.vertices,sizeof(ShadowVertex),3,0x210)<0){
        if(glow.vertices)linearFree(glow.vertices);
        glow.vertices=NULL;C3D_TexDelete(&glow.mask);return;
    }
    vertex_pages_open(&glow.pages,glow.vertices,&glow.binding,LIGHT_VERTICES*sizeof(ShadowVertex),sizeof(ShadowVertex),3,0x210);
    uint16_t *pixels=glow.mask.data;
    for(unsigned y=0;y<32;y++)for(unsigned x=0;x<32;x++){
        unsigned tile=(y/8*4+x/8)*64;
        unsigned offset=(x&1)+2*(y&1)+2*(x&2)+4*(y&2)+4*(x&4)+8*(y&4);
        float u=(x-15.5f)/15.5f,v=(y-15.5f)/15.5f;
        float r=u*u+v*v,edge=fmaxf(0,1-r);
        pixels[tile+offset]=0xff00u|(unsigned)(255*edge*edge/(1+5*r));
    }
    C3D_TexSetFilter(&glow.mask,GPU_LINEAR,GPU_LINEAR);
    C3D_TexSetWrap(&glow.mask,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    C3D_TexFlush(&glow.mask);
}
static void source_bloom(const Camera *c,Point p,float radius,unsigned strength,Point rgb){
    if(glow.count+6>LIGHT_VERTICES || strength<4)return;
    float x=p.x-c->eye.x,y=p.y-c->eye.y,z=p.z-c->eye.z;
    float depth=x*c->forward.x+y*c->forward.y+z*c->forward.z;
    if(depth<=.3f)return;
    radius=fminf(radius,depth*.17f);
    static const int corners[6]={0,1,2,2,1,3};
    for(unsigned j=0;j<6;j++){
        float u=corners[j]&1,v=corners[j]>>1,s=(2*u-1)*radius,t=(2*v-1)*radius;
        Point b={p.x+s*c->right.x+t*c->up.x,p.y+s*c->right.y+t*c->up.y,p.z+s*c->right.z+t*c->up.z};
        glow.vertices[glow.count++]=(ShadowVertex){b,{u,v},{255*rgb.x,255*rgb.y,255*rgb.z,strength}};
    }
}
// Before the second core starts: the particles may change while it works.
static void glow_begin(const Camera *c){
    glow.count=0;
    if(!glow.vertices)return;
    glow.vertices=vertex_pages_flip(&glow.pages,&glow.binding);
    glow.gain[0]=campaign_flash_source(glow.source,&glow.aim);
    glow.sources=particles_hotspots(campaign_room_id(),c->eye,glow.source+1,glow.gain+1);
}
static void find_glow(const Camera *c){
    if(!glow.vertices)return;
    Point aim=glow.aim;
    for(unsigned source=0;source<=glow.sources;source++){
        Point src=glow.source[source];float gain=glow.gain[source];
        if(source){
            source_bloom(c,src,.95f,92*gain,(Point){1,.55f,.21f});
            aim=(Point){-c->forward.x,0,-c->forward.z};
            float norm=hypotf(aim.x,aim.z);
            if(norm>.01f){aim.x/=norm;aim.z/=norm;}else aim=(Point){0,0,1};
            Hit closest;float reach=2.4f;
            static const Point rays[]={{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}};
            for(unsigned r=0;r<4;r++)if(scene_glow_trace(src,rays[r],reach,&closest)){
                reach=closest.distance;aim=rays[r];
            }
        }
        if(gain<=0)continue;
        Point patch[LIT_PATCH];Hit hit;
        for(unsigned pass=0;pass<2;pass++){
            Point dir=pass?aim:(Point){0,-1,0};
            if(!scene_glow_trace(src,dir,2.4f,&hit))continue;
            Point normal=hit.normal;
            if(pass?fabsf(normal.y)>.15f:normal.y<.8f)continue;
            float radius=1.05f+.22f*hit.distance;
            Point axis=pass?(Point){normal.z,0,-normal.x}:(Point){1,0,0};
            Point vertical=pass?(Point){0,1,0}:(Point){0,0,1};
            unsigned count=scene_glow_patch(&hit,radius,patch,LIT_PATCH,pass);
            if(glow.count+count>LIGHT_VERTICES)continue;
            float a=138*gain*(1-hit.distance/2.4f);
            for(unsigned k=0;k<count;k++){
                Point p=patch[k];
                float x=p.x-hit.point.x,y=p.y-hit.point.y,z=p.z-hit.point.z;
                float u=.5f+.5f*(x*axis.x+z*axis.z)/radius,v=.5f+.5f*(y*vertical.y+z*vertical.z)/radius;
                p.x+=normal.x*.005f;p.y+=normal.y*.005f;p.z+=normal.z*.005f;
                glow.vertices[glow.count++]=(ShadowVertex){p,{u,v},{255,162,70,a}};
            }
        }
    }
}
