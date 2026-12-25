#define MW 20
#define MH 11
#define SOLID "#DHXVS"
enum { HAS_KEY = 1, HAS_FUSE = 2, HAS_WHEEL = 4 };
typedef struct { char map[MH][MW+1]; float px,pz,yaw,batt; int inv,cells,tapes,heard,finale; } State;
void gfx_init(void);
void gfx_frame(const State *g, float eye, float ex, float ez, float t, float power);
void gfx_end(void);
void audio_init(void);
void audio_set(float nearness, float pan, int hunting);
void audio_step(float loud);
/* Software transform + GU 2D submit: integer snap = PS1 wobble, no W = affine UVs */
#include <pspgu.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspkernel.h>
#include <math.h>
#include <string.h>

typedef struct { float u,v; unsigned c; float x,y,z; } Vtx;
typedef struct { float p[3],u,v,l; } CV;
static unsigned __attribute__((aligned(16))) list[262144], tex[4][64*64];
static void *draw = 0;
static float cx,cz,ce,sn,cs,pw,tr,tg,tb;

static int clamp(int v){ return v<0?0:v>255?255:v; }

void gfx_init(void){
    static const int base[3][3]={{150,80,70},{105,145,130},{140,95,50}};
    for(int t=0;t<3;t++) for(int y=0;y<64;y++) for(int x=0;x<64;x++){
        int m = t==0 ? (y%16<2 || (x+(y/16)*16)%32<2)
              : t==1 ? (x%21<1 || y%21<1)
              : (x%32<3 || (x%32-8)*(x%32-8)+(y%16-8)*(y%16-8)<6);
        int v = m ? -45 : (((x*37+y*91)^(x*y))&31)-16;
        if((x*x+y*7)%53 < (y>>3)) v-=28;
        tex[t][y*64+x]=0xff000000u|(clamp(base[t][2]+v)<<16)|(clamp(base[t][1]+v)<<8)|clamp(base[t][0]+v);
    }
    for(int y=0;y<64;y++) for(int x=0;x<64;x++){   /* veined, bruised hide */
        int n=(((x*53+y*29)^(x*y))&31)-16;
        int vn=(x+(int)(5*sinf(y*.4f)))%19==0 || (y+(int)(4*sinf(x*.5f)))%23==0;
        int br=(x-20)*(x-20)+(y-40)*(y-40)<90 || (x-50)*(x-50)+(y-12)*(y-12)<60;
        tex[3][y*64+x]=0xff000000u|(clamp(128+n-vn*70-br*40)<<16)|(clamp(148+n-vn*80-br*65)<<8)|clamp(170+n-vn*40-br*45);
    }
    sceKernelDcacheWritebackAll();
    ScePspIMatrix4 dm={{-4,0,-3,1},{2,-2,3,-1},{-3,1,-4,0},{3,-1,2,-2}};
    sceGuInit(); sceGuStart(GU_DIRECT,list);
    sceGuDrawBuffer(GU_PSM_5650,(void*)0,512);
    sceGuDispBuffer(480,272,(void*)0x44000,512);
    sceGuDepthBuffer((void*)0x88000,512);
    sceGuOffset(2048-240,2048-136); sceGuViewport(2048,2048,480,272);
    sceGuDepthRange(65535,0); sceGuScissor(0,0,480,272); sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL); sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_TEXTURE_2D); sceGuTexMode(GU_PSM_8888,0,0,0);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB); sceGuTexFilter(GU_NEAREST,GU_NEAREST);
    sceGuSetDither(&dm); sceGuEnable(GU_DITHER);
    sceGuFinish(); sceGuSync(0,0); sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);
    pspDebugScreenInitEx((void*)0x44000000,PSP_DISPLAY_PIXEL_FORMAT_565,0);
    pspDebugScreenEnableBackColor(0);
}

/* frustum clip (near, left, right, top, bottom), project, draw */
static void poly(CV *a,int n){
    static const float pl[5][4]={{0,0,1,-.15f},{1,0,1,0},{-1,0,1,0},{0,1,.567f,0},{0,-1,.567f,0}};
    CV b[12];
    for(int k=0;k<5;k++){
        int m=0;
        for(int i=0;i<n;i++){
            CV *p=&a[i],*q=&a[(i+1)%n];
            float dp=pl[k][3],dq=pl[k][3];
            for(int j=0;j<3;j++){ dp+=pl[k][j]*p->p[j]; dq+=pl[k][j]*q->p[j]; }
            if(dp>=0) b[m++]=*p;
            if((dp>=0)!=(dq>=0)){
                float t=dp/(dp-dq), *A=(float*)p,*B=(float*)q,*O=(float*)&b[m++];
                for(int j=0;j<6;j++) O[j]=A[j]+(B[j]-A[j])*t;
            }
        }
        n=m; if(n<3) return;
        memcpy(a,b,n*sizeof(CV));
    }
    Vtx *v=sceGuGetMemory(n*sizeof(Vtx));
    for(int i=0;i<n;i++){
        float w=a[i].p[2], l=a[i].l*255;
        v[i].u=a[i].u; v[i].v=a[i].v;
        v[i].c=0xff000000u|((int)(l*tb)<<16)|((int)(l*tg)<<8)|(int)(l*tr);
        v[i].x=(int)(240+a[i].p[0]*240/w); v[i].y=(int)(136-a[i].p[1]*240/w);
        v[i].z=(int)(65535*.15f/w);
    }
    sceGuDrawArray(GU_TRIANGLE_FAN,GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,n,0,v);
}

static void vert(CV *o,float x,float y,float z,float u,float v){
    float dx=x-cx, dy=y-ce, dz=z-cz;
    o->p[0]=dx*cs-dz*sn; o->p[1]=dy; o->p[2]=dx*sn+dz*cs; o->u=u; o->v=v;
    float d2=dx*dx+dy*dy+dz*dz, f=o->p[2]>0?o->p[2]/sqrtf(d2+.001f):0;
    f*=f; f*=f;                                   /* torch cone */
    float l=(.1f+pw*1.6f*f/(1+.12f*d2))*(1-d2/60); /* fog */
    o->l=l<0?0:l>1?1:l;
}
/* origin o, edges a and b; split 2x2 to limit affine warping */
static void quad(float ox,float oy,float oz,float ax,float ay,float az,float bx,float by,float bz){
    static const int c[4][2]={{0,0},{1,0},{1,1},{0,1}};
    for(int i=0;i<2;i++) for(int j=0;j<2;j++){
        CV q[12];
        for(int k=0;k<4;k++){
            float s=(i+c[k][0])*.5f, t=(j+c[k][1])*.5f;
            vert(&q[k],ox+ax*s+bx*t,oy+ay*s+by*t,oz+az*s+bz*t,s*63,t*63);
        }
        poly(q,4);
    }
}
static void box(float x,float z,float y,float h,float r){
    float d=r*2;
    quad(x-r,y,z-r, d,0,0, 0,h,0); quad(x-r,y,z+r, d,0,0, 0,h,0);
    quad(x-r,y,z-r, 0,0,d, 0,h,0); quad(x+r,y,z-r, 0,0,d, 0,h,0);
    quad(x-r,y+h,z-r, d,0,0, 0,0,d);
}

static void tint(float r,float g,float b){ tr=r; tg=g; tb=b; }
static void bind(int t){ sceGuTexImage(0,64,64,64,tex[t]); }
static int open_(const State *g,int x,int z){ return x>=0&&z>=0&&x<MW&&z<MH&&!strchr(SOLID,g->map[z][x]); }

/* ---- The Listener: original low-poly creature, built in its own local space ---- */
typedef struct { float x,y,z; } P3;
static float mx_,mz_,fx_,fz_;
static P3 at(float s,float y,float f){ P3 p={mx_+s*fz_+f*fx_,y,mz_-s*fx_+f*fz_}; return p; }
static void face(P3 a,P3 b,P3 c,P3 d){
    P3 p[4]={a,b,c,d};
    float ux=b.x-a.x,uy=b.y-a.y,uz=b.z-a.z, vx=d.x-a.x,vy=d.y-a.y,vz=d.z-a.z;
    float i=uy*vz-uz*vy, j=uz*vx-ux*vz, k=ux*vy-uy*vx, wx=cx-a.x,wy=ce-a.y,wz=cz-a.z;
    float sh=.3f+.7f*fabsf(i*wx+j*wy+k*wz)/sqrtf((i*i+j*j+k*k)*(wx*wx+wy*wy+wz*wz)+1e-12f);
    CV q[12];
    for(int n=0;n<4;n++){ vert(&q[n],p[n].x,p[n].y,p[n].z,(n==1||n==2)*40,(n>1)*40); q[n].l*=sh; }
    poly(q,4);
}
/* tapered limb from (s,y,f) radius r to (S,Y,F) radius e */
static void bone(float s,float y,float f,float S,float Y,float F,float r,float e){
    P3 a=at(s,y,f), b=at(S,Y,F), A[4], B[4];
    float dx=b.x-a.x,dy=b.y-a.y,dz=b.z-a.z, l=sqrtf(dx*dx+dy*dy+dz*dz)+1e-6f;
    dx/=l; dy/=l; dz/=l;
    float ux=dy*fz_, uy=dz*fx_-dx*fz_, uz=-dy*fx_;
    if(fabsf(dx*fx_+dz*fz_)>.9f){ ux=-dz; uy=0; uz=dx; }
    float m=sqrtf(ux*ux+uy*uy+uz*uz)+1e-6f; ux/=m; uy/=m; uz/=m;
    float vx=dy*uz-dz*uy, vy=dz*ux-dx*uz, vz=dx*uy-dy*ux;
    for(int i=0;i<4;i++){
        float c=(i==0)-(i==2), n=(i==1)-(i==3);
        float X=ux*c+vx*n, W=uy*c+vy*n, Z=uz*c+vz*n;
        A[i]=(P3){a.x+X*r,a.y+W*r,a.z+Z*r}; B[i]=(P3){b.x+X*e,b.y+W*e,b.z+Z*e};
    }
    for(int i=0;i<4;i++) face(A[i],A[(i+1)&3],B[(i+1)&3],B[i]);
    if(e>.03f) face(B[0],B[1],B[2],B[3]);
}
static void listener(float x,float z,float t){
    float dx=cx-x, dz=cz-z, l=sqrtf(dx*dx+dz*dz)+1e-4f;
    mx_=x; mz_=z; fx_=dx/l; fz_=dz/l;
    float w=sinf(t*5)*.05f, br=sinf(t*2.2f)*.008f;
    float h=(sinf(t*1.3f)>.75f?sinf(t*31)*.025f:0)+.02f;          /* head twitch */
    float g=.028f+(l<3?(3-l)*.012f:0)+fabsf(sinf(t*9))*.006f;     /* jaw gape */
    bind(3); tint(.85f,.85f,.82f);
    for(int i=-1;i<=1;i+=2){
        bone(i*.07f,.40f,-.03f, i*.12f,.23f,.08f+i*w, .042f,.028f);
        bone(i*.12f,.23f,.08f+i*w, i*.09f,.08f,-.05f+i*w, .028f,.018f);
        bone(i*.09f,.08f,-.05f+i*w, i*.11f,.01f,.07f+i*w, .02f,.012f);
    }
    bone(0,.38f,-.03f, 0,.52f,0, .06f,.045f);            /* starved waist */
    bone(0,.50f,0, 0,.68f+br,.04f, .055f,.14f);          /* ribcage */
    bone(0,.67f+br,.02f, -.05f,.84f,-.07f, .12f,.025f);  /* hunch */
    bone(-.12f,.68f,.03f, -.26f,.45f,-.03f, .036f,.022f);
    bone(-.26f,.45f,-.03f, -.21f,.21f-w,.12f, .026f,.018f);
    bone(.12f,.66f,.03f, .29f,.36f,0, .055f,.03f);       /* swollen arm, drags */
    bone(.29f,.36f,0, .23f,.10f,.13f, .045f,.028f);
    tint(.55f,.45f,.35f);
    for(int k=-1;k<=1;k++){
        bone(-.21f,.21f-w,.12f, -.21f+k*.04f,.06f-w,.20f, .012f,.001f);
        bone(.23f,.10f,.13f, .23f+k*.05f,0,.26f, .018f,.001f);
    }
    tint(1,.95f,.8f);
    for(int k=0;k<3;k++){
        float y=.65f-k*.04f+br, o=.15f-k*.025f, r=.11f-k*.018f;
        bone(0,y,o, -r,y-.03f,o-.07f, .01f,.004f); bone(0,y,o, r,y-.03f,o-.07f, .01f,.004f);
    }
    tint(.95f,.85f,.8f);
    bone(0,.70f,.07f, h,.73f,.13f, .038f,.032f);
    bone(h,.71f,.13f, h+.03f,.89f,.12f, .075f,.045f);    /* eyeless skull */
    bone(h,.70f,.13f, h,.62f-g,.19f, .028f,.012f);       /* hanging jaw */
    face(at(h-.04f,.77f,.13f),at(h-.17f,.93f,.07f),at(h-.15f,.74f,.08f),at(h-.05f,.71f,.12f));
    tint(.3f,.03f,.03f);                                 /* split mouth */
    face(at(h+.02f,.85f,.21f),at(h-g,.75f,.215f),at(h,.63f-g,.21f),at(h+g,.75f,.215f));
    tint(1,1,.85f);
    for(int i=-1;i<=1;i+=2) for(int k=0;k<4;k++){
        float y=.80f-k*.038f, e=h+i*g*(k==0?.6f:k==3?.55f:.95f);
        P3 tip=at(h+i*.004f,y-.012f,.22f);
        face(at(e,y+.012f,.22f),at(e,y-.012f,.22f),tip,tip);
    }
    tint(.18f,.16f,.14f);                                /* wet strands */
    for(int k=0;k<5;k++){
        float q=-.07f+k*.035f;
        bone(h+q*.5f,.89f,.12f, h+q*1.9f,.66f+(k&1)*.07f,.15f-(k==2)*.2f, .007f,.001f);
    }
}

static int biglogo;
static void logo(void){
    static const unsigned char gl[7][7]={{16,16,16,16,16,16,31},{14,17,17,17,17,17,14},{17,17,17,21,21,27,17},
        {14,17,17,31,17,17,17},{31,4,4,4,4,4,4},{31,16,16,30,16,16,31},{30,17,17,30,20,18,17}};
    static const int wd[2][5]={{0,1,2},{2,3,4,5,6}}, len[2]={3,5};
    typedef struct { unsigned c; float x,y,z; } S;
    sceGuDisable(GU_TEXTURE_2D);
    for(int pass=0;pass<2;pass++) for(int l=0;l<2;l++) for(int i=0;i<len[l];i++)
    for(int r=0;r<7;r++) for(int k=0;k<5;k++) if(gl[wd[l][i]][r]&(16>>k)){
        float x=34+i*36+k*6+(pass?0:3), y=22+l*52+r*6+(pass?0:3);
        unsigned c=pass?(r<5?0xffbecdc8:0xff2838a0):0xff000000;
        S *v=sceGuGetMemory(2*sizeof(S));
        v[0]=(S){c,x,y,65535}; v[1]=(S){c,x+6,y+6,65535};
        sceGuDrawArray(GU_SPRITES,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,2,0,v);
    }
    sceGuEnable(GU_TEXTURE_2D);
}
void gfx_frame(const State *g,float eye,float ex,float ez,float t,float power){
    cx=g->px; cz=g->pz; ce=eye; sn=sinf(g->yaw); cs=cosf(g->yaw); pw=power;
    sceGuStart(GU_DIRECT,list);
    sceGuClearColor(0); sceGuClearDepth(0); sceGuClear(GU_COLOR_BUFFER_BIT|GU_DEPTH_BUFFER_BIT);
    for(int z=0;z<MH;z++) for(int x=0;x<MW;x++){
        if((x+.5f-cx)*(x+.5f-cx)+(z+.5f-cz)*(z+.5f-cz)>64) continue;
        char c=g->map[z][x];
        bind(x<7?0:x<14?1:2); tint(1,1,1);
        if(strchr(SOLID,c)){
            if(c=='D') tint(1,.7f,.35f);
            if(c=='H') tint(.45f,.55f,.9f);
            if(c=='X') tint(1,1,.2f);
            if(c=='V') tint(1,.2f,.2f);
            if(c=='S') tint(.3f,1,.4f);
            if(cz<z   && open_(g,x,z-1)) quad(x,0,z,   1,0,0, 0,1,0);
            if(cz>z+1 && open_(g,x,z+1)) quad(x,0,z+1, 1,0,0, 0,1,0);
            if(cx<x   && open_(g,x-1,z)) quad(x,0,z,   0,0,1, 0,1,0);
            if(cx>x+1 && open_(g,x+1,z)) quad(x+1,0,z, 0,0,1, 0,1,0);
        } else {
            tint(.55f,.55f,.55f);
            quad(x,0,z, 1,0,0, 0,0,1); quad(x,1,z, 1,0,0, 0,0,1);
            if(strchr("BKFWT",c)){
                bind(2); float p=1.3f+.5f*sinf(t*4);
                tint(c=='T'?.5f:1, c=='W'?.3f:.8f, c=='B'||c=='T'?.7f:.2f);
                float keep=pw; pw=p;
                box(x+.5f,z+.5f,.2f,.1f,.07f); pw=keep;
            }
        }
    }
    listener(ex,ez,t);
    if(biglogo) logo();
    sceGuFinish(); sceGuSync(0,0);
    pspDebugScreenSetOffset((int)draw);
}

void gfx_end(void){ sceDisplayWaitVblankStart(); draw=sceGuSwapBuffers(); }
/* All sound synthesised: drone, static, clicks, steps, heartbeat */
#include <pspaudiolib.h>
#include <math.h>
#include <stddef.h>
static volatile float nr,pn,stp;
static volatile int hunt;

static void cb(void *buf,unsigned int n,void *u){
    static float p1,p2,lp,click; static unsigned seed=1,t,ct;
    short *o=buf;
    for(unsigned i=0;i<n;i++,t++){
        seed=seed*1664525u+1013904223u;
        float w=(int)(seed>>16)/32768.f-1;
        lp+=(w-lp)*.07f;
        p1+=.00783f; if(p1>6.2832f) p1-=6.2832f;
        p2+=.00831f; if(p2>6.2832f) p2-=6.2832f;
        float quiet=1-nr*3; if(quiet<0) quiet=0;   /* silence = danger */
        float mid=(sinf(p1)+sinf(p2))*1500*quiet + lp*stp*14000;
        stp*=.9993f;
        if(hunt && t%22050<3500) mid+=sinf(p1*1.0f)*7000;
        if(nr>0 && ++ct>(unsigned)(16000*(1.1f-nr))){ ct=0; click=1; }
        click*=.985f;
        float src=w*(nr*nr*4000+click*9000*nr);
        o[i*2]  =(short)(mid+src*(1-pn)*.5f);
        o[i*2+1]=(short)(mid+src*(1+pn)*.5f);
    }
}
void audio_init(void){ pspAudioInit(); pspAudioSetChannelCallback(0,cb,NULL); }
void audio_set(float a,float p,int h){ nr=a; pn=p; hunt=h; }
void audio_step(float l){ stp=l; }
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdebug.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

PSP_MODULE_INFO("LowWater",0,1,0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER|THREAD_ATTR_VFPU);

static const char *MAP0[MH]={
 "####################",
 "#.....#T.....#.....#",
 "#.##..#.##.#.#.###.#",
 "#.#S..#..#.#.#.#W..#",
 "#.#####.##.#.#.#.###",
 "#.....D......H.....#",
 "####..#.####.#.###.#",
 "#T.#..#....#.#.#...#",
 "#..#.##.##.X.#.#.#V#",
 "#K...B#F.#..B#T...B#",
 "####################"};

enum { TITLE, PLAY, INV, DEAD, END, PAUSE };
static volatile int running=1;
static State g,ck;
static float ex,ez,msgt;
static int nx,nz,tx,tz,mode,screen=TITLE,unlocked;
static const char *msg="";

static int exit_cb(int a,int b,void *c){ running=0; return 0; }
static int cb_thread(SceSize s,void *a){
    sceKernelRegisterExitCallback(sceKernelCreateCallback("exit",exit_cb,NULL));
    sceKernelSleepThreadCB(); return 0;
}
static void say(const char *s){ msg=s; msgt=5; }
static int io(const char *f,void *p,size_t n,int wr){
    FILE *h=fopen(f,wr?"wb":"rb"); if(!h) return 0;
    int ok=(wr?fwrite(p,1,n,h):fread(p,1,n,h))==n;
    fclose(h); return ok;
}
static void spawn(int x,int z){ nx=tx=x; nz=tz=z; ex=x+.5f; ez=z+.5f; mode=0; }
static void respawn(void){ if(g.finale) spawn(14,1); else spawn(9,5); }
static void new_game(void){
    memset(&g,0,sizeof g);
    for(int i=0;i<MH;i++) strcpy(g.map[i],MAP0[i]);
    g.px=g.pz=1.5f; g.batt=100; ck=g; respawn();
    say("Eli's radio is still calling. Find a way down to the drain.");
}
static int wall(int x,int z){ return strchr(SOLID,g.map[z][x])!=NULL; }
static int hits(float x,float z){
    return wall(x-.2f,z-.2f)||wall(x+.2f,z-.2f)||wall(x-.2f,z+.2f)||wall(x+.2f,z+.2f);
}

/* BFS from target back to the enemy; sets next tile */
static int path(void){
    int sx=(int)ex, sz=(int)ez, q[MW*MH], h=0, n=0;
    char seen[MH][MW]={{0}};
    static const int d[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
    if(sx==tx&&sz==tz) return 0;
    q[n++]=tz*MW+tx; seen[tz][tx]=1;
    while(h<n){
        int x=q[h]%MW, z=q[h]/MW; h++;
        for(int i=0;i<4;i++){
            int a=x+d[i][0], b=z+d[i][1];
            if(a==sx&&b==sz){ nx=x; nz=z; return 1; }
            if(a<7||a>=MW||b<0||b>=MH||seen[b][a]||wall(a,b)) continue; /* gatehouse is safe */
            seen[b][a]=1; q[n++]=b*MW+a;
        }
    }
    return 0;
}
static void enemy(float dt,float noise){
    float dx=g.px-ex, dz=g.pz-ez, dist=sqrtf(dx*dx+dz*dz);
    if(g.px>=7 && (g.finale||dist<noise)){
        tx=g.px; tz=g.pz; mode=(g.finale||dist<3.5f)?2:1;
        if(mode==2) g.heard=1;
    }
    float s=(g.finale?2.2f:mode==2?1.9f:mode==1?1.2f:.7f)*dt;
    float gx=nx+.5f-ex, gz=nz+.5f-ez, l=sqrtf(gx*gx+gz*gz);
    if(l<=s){
        ex=nx+.5f; ez=nz+.5f;
        if(!path()){
            mode=0;
            int w=wall(13,5)?6:12;
            do{ tx=7+rand()%w; tz=1+rand()%9; }while(wall(tx,tz));
        }
    } else { ex+=gx/l*s; ez+=gz/l*s; }
    if(dist<.45f && g.px>=7) screen=DEAD;
    float near_=g.px>=7?1-dist/7:0; if(near_<0) near_=0;
    audio_set(near_,(dx*-cosf(g.yaw)+dz*sinf(g.yaw))/(dist+.01f),mode==2);
}

static void interact(void){
    static const char *tape[3]={
        "TAPE 1, Eli: 'Nadia, the pipes are knocking back.'",
        "TAPE 2, Eli: 'It can't see. Whatever you do, don't answer.'",
        "TAPE 3, Eli: 'You asked me to finish the shift. Not your fault.'"};
    int x=g.px+sinf(g.yaw)*.7f, z=g.pz+cosf(g.yaw)*.7f;
    if(!strchr("BKFWTDHXVS",g.map[z][x])){ x=g.px; z=g.pz; }
    char *c=&g.map[z][x];
    switch(*c){
    case 'B': g.cells++; *c='.'; say("Battery. TRIANGLE loads it."); break;
    case 'K': g.inv|=HAS_KEY; *c='.'; say("Brass key, tagged PUMP HALL. It fits the orange door."); break;
    case 'F': g.inv|=HAS_FUSE; *c='.'; say("Fuse. The yellow box in the Pump Hall needs one."); break;
    case 'W': g.inv|=HAS_WHEEL; *c='.'; say("Valve wheel. The red drain valve is at the south-east."); break;
    case 'T': say(tape[g.tapes++]); *c='.'; break;
    case 'D': if(g.inv&HAS_KEY){ *c='.'; g.inv&=~HAS_KEY; ck=g; say("Unlocked. Something clicks, far off. Walk softly."); }
              else say("Locked. PUMP HALL. The key hangs somewhere south."); break;
    case 'H': say("No power. Find a fuse for the yellow box, south."); break;
    case 'X': if(g.inv&HAS_FUSE){ *c='#'; g.map[5][13]='.'; g.inv&=~HAS_FUSE; ck=g; say("Power. The blue shutter grinds open."); }
              else say("Empty fuse socket. Spares are stored south-west."); break;
    case 'V': if(g.inv&HAS_WHEEL){ g.finale=1; g.inv&=~HAS_WHEEL; ck=g; respawn(); say("The water drains. IT HEARS. Run back to the gatehouse!"); }
              else say("No wheel on the valve. Check the north rooms."); break;
    case 'S': say(io("lowwater.sav",&g,sizeof g,1)?"Recorded. (Game saved)":"Save failed. Check the Memory Stick."); break;
    }
}
static void text(int x,int y,const char *s){ pspDebugScreenSetXY(x,y); pspDebugScreenPrintf("%s",s); }

static const char *TM[4]={"NEW GAME","CONTINUE","CONTROLS","QUIT"};
static const char *PM[3]={"RESUME","LOAD LAST SAVE","QUIT TO MENU"};
static void menu(const char **it,int n,int sel,int x,int y){
    for(int i=0;i<n;i++){
        pspDebugScreenSetTextColor(i==sel?0xFF40E0FF:0xFF909898);
        text(x,y+i*2,i==sel?">":" "); text(x+2,y+i*2,it[i]);
    }
    pspDebugScreenSetTextColor(0xFFB0C0C0);
}
static int load_game(void){
    State s; if(!io("lowwater.sav",&s,sizeof s,0)) return 0;
    g=ck=s; respawn(); screen=PLAY; say("Tape rewound."); return 1;
}
static void to_title(void){   /* menu backdrop: the creature waiting in the hall */
    new_game(); g.px=7.4f; g.pz=5.5f; g.yaw=1.26f; ex=9.3f; ez=5.5f; msgt=0; screen=TITLE;
}
int main(void){
    int sel=0,help=0,oldstick=0;
    sceKernelStartThread(sceKernelCreateThread("cb",cb_thread,0x11,0xFA0,0,0),0,0);
    sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    gfx_init(); audio_init();
    unlocked=io("unlock.bin",&unlocked,sizeof unlocked,0);
    to_title();
    SceCtrlData p; unsigned old=0; float t=0,stepT=0; int torch=1; char hud[80];
    const float dt=1.f/60;
    while(running){
        sceCtrlReadBufferPositive(&p,1);
        unsigned b=p.Buttons, hit=b&~old; old=b; t+=dt;
        float eye=.6f, power=0;
        int stick=p.Ly<60?-1:p.Ly>196?1:0;
        int dir=(hit&PSP_CTRL_UP)?-1:(hit&PSP_CTRL_DOWN)?1:(stick!=oldstick?stick:0);
        oldstick=stick;
        if(screen==PLAY){
            float ax=(p.Lx-128)/128.f, ay=(128-p.Ly)/128.f;
            if(fabsf(ax)<.25f) ax=0;
            if(fabsf(ay)<.25f) ay=0;
            if(b&PSP_CTRL_LEFT) ax=-1;
            if(b&PSP_CTRL_RIGHT) ax=1;
            if(b&PSP_CTRL_UP) ay=1;
            if(b&PSP_CTRL_DOWN) ay=-1;
            int crouch=b&PSP_CTRL_LTRIGGER, run=!crouch&&(b&PSP_CTRL_RTRIGGER);
            float sp=(crouch?.8f:run?2.8f:1.6f)*ay*dt, noise=0;
            if(crouch) eye=.4f;
            g.yaw+=ax*2.4f*dt;
            float mx=g.px+sinf(g.yaw)*sp, mz=g.pz+cosf(g.yaw)*sp;
            if(!hits(mx,g.pz)) g.px=mx;
            if(!hits(g.px,mz)) g.pz=mz;
            if(ay){
                noise=crouch?.8f:run?9:4;
                eye+=sinf(t*(run?14:9))*.015f;
                if((stepT-=dt)<=0){ stepT=run?.3f:crouch?.7f:.48f; audio_step(crouch?.15f:run?1:.5f); }
            }
            if(hit&PSP_CTRL_CROSS) interact();
            if(hit&PSP_CTRL_SQUARE) torch=!torch;
            if((hit&PSP_CTRL_TRIANGLE)&&g.cells){ g.cells--; g.batt=100; say("Fresh battery."); }
            if(hit&PSP_CTRL_SELECT) screen=INV;
            if(hit&PSP_CTRL_START){ screen=PAUSE; sel=0; }
            if(torch&&!unlocked&&g.batt>0) g.batt-=.5f*dt;
            enemy(dt,noise);
            if(g.finale&&g.px<6){ screen=END; unlocked=1; io("unlock.bin",&unlocked,sizeof unlocked,1); }
        } else {
            audio_set(0,0,0);
            if(msgt>0) msgt-=dt;
            if(screen==TITLE){
                if(help){ if(hit&(PSP_CTRL_CROSS|PSP_CTRL_CIRCLE)) help=0; }
                else {
                    if(dir){ sel=(sel+dir+4)%4; audio_step(.6f); }
                    if(hit&PSP_CTRL_CROSS){
                        if(sel==0){ new_game(); torch=1; screen=PLAY; }
                        else if(sel==1){ if(load_game()) torch=1; else say("No saved game yet."); }
                        else if(sel==2) help=1;
                        else running=0;
                    }
                }
            } else if(screen==PAUSE){
                if(dir){ sel=(sel+dir+3)%3; audio_step(.6f); }
                if((hit&(PSP_CTRL_START|PSP_CTRL_CIRCLE))||((hit&PSP_CTRL_CROSS)&&sel==0)) screen=PLAY;
                else if((hit&PSP_CTRL_CROSS)&&sel==1){ if(!load_game()) say("No saved game yet."); }
                else if(hit&PSP_CTRL_CROSS){ sel=0; to_title(); }
            } else if(screen==INV){ if(hit&(PSP_CTRL_SELECT|PSP_CTRL_CIRCLE)) screen=PLAY; }
            else if(screen==DEAD){ if(hit&PSP_CTRL_CROSS){ g=ck; respawn(); screen=PLAY; } }
            else if(hit&PSP_CTRL_START){ sel=0; to_title(); }
        }
        if(torch&&(g.batt>0||unlocked)) power=(!unlocked&&g.batt<15&&rand()%9==0)?.2f:1;
        if(help||screen==INV) power=0;
        biglogo=screen==TITLE&&!help;
        gfx_frame(&g,eye,ex,ez,t,power);
        pspDebugScreenSetTextColor(0xFFB0C0C0);
        if((screen==TITLE||screen==PAUSE)&&msgt>0) text(2,31,msg);
        if(screen==TITLE){
            if(help){
                text(8,8,"CONTROLS");
                text(8,11,"Analog / D-pad    walk and turn");
                text(8,13,"R run (loud)      L crouch (quiet)");
                text(8,15,"X use             SQUARE torch");
                text(8,17,"TRIANGLE battery  SELECT satchel");
                text(8,19,"START pause");
                text(8,23,"Save at the green wall.     X: back");
            } else {
                menu(TM,4,sel,5,18);
                if(unlocked) text(5,28,"UNLOCKED: the endless torch");
            }
        } else if(screen==PAUSE){
            text(28,10,"- PAUSED -"); menu(PM,3,sel,26,14);
        } else if(screen==PLAY){
            snprintf(hud,sizeof hud,"TORCH %3d%%  CELLS %d  TAPES %d/3",unlocked?100:(int)(g.batt>0?g.batt:0),g.cells,g.tapes);
            text(1,1,hud);
            if(msgt>0){ msgt-=dt; text(2,31,msg); }
        } else if(screen==INV){
            text(28,6,"- SATCHEL -");
            if(g.inv&HAS_KEY) text(10,10,"Brass key: orange door to the Pump Hall");
            if(g.inv&HAS_FUSE) text(10,12,"Fuse: yellow box in the Pump Hall");
            if(g.inv&HAS_WHEEL) text(10,14,"Valve wheel: red drain valve, south-east");
            snprintf(hud,sizeof hud,"Batteries: %d    Tapes: %d/3",g.cells,g.tapes);
            text(10,17,hud); text(10,26,"R run (loud)  L crouch (quiet)  SQUARE torch");
        } else if(screen==DEAD){
            text(27,15,"It heard you."); text(22,20,"X: return to checkpoint");
        } else {
            if(g.tapes<3){ text(24,12,"ENDING: SURFACE"); text(10,15,"You climb out alone. The radio keeps calling."); }
            else if(g.heard){ text(24,12,"ENDING: LOW WATER"); text(8,15,"In the drained cistern you find Eli, and bring him up."); }
            else { text(24,12,"ENDING: STILL WATER"); text(6,15,"You never answered it. Eli walks out beside you at dawn."); }
            text(27,22,"START: title");
        }
        gfx_end();
    }
    sceKernelExitGame(); return 0;
}
