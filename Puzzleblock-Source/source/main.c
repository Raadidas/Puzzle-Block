#include <3ds.h>
static unsigned sadMask;
static int bodiesCut; /* lifetime total, kept on the SD card */
#define CUTS_FILE "sdmc:/blockpuzzle.cuts" /* blocks that were picked up and put straight back */
#include <citro2d.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "puzzles.h"
#include "quickjs.h"
#include "gen_js.h"
#include "scream_bin.h"
#include "music_bin.h"
/* Original cut reaction, mono PCM16 at 22050 Hz. */
static ndspWaveBuf wave, musicWave;
static s16 *musicPcm, *stepPcm;
static ndspWaveBuf stepWave[2];
#define STEP_VARIANTS 3
#define STEP_SAMPLES 1536u
#define STEP_BYTES (STEP_SAMPLES*sizeof(s16))
static int stepSlot,stepLast=-100;
static int sound, dspReady, csndReady;
static s16 *pcm, *shortPcm, *tugPcm, *finalPcm;
#define SHORT_SAMPLES 5292u
#define SHORT_BYTES (SHORT_SAMPLES*sizeof(s16))
#define TUG_SAMPLES 13230u
#define TUG_BYTES (TUG_SAMPLES*sizeof(s16))
static u32 pcmBytes,finalBytes;
static u64 finalScreamUntil;
static int finalScreamPlaying(void){return finalScreamUntil && osGetTime()<finalScreamUntil;}
/* CSND has no wave-buffer pause API. Track PCM offsets so HOME can stop
   the owned channels and restore them at their previous positions. */
typedef struct {
    const s16 *data;
    u32 bytes,rate,offset;
    float volume;
    bool loop,active;
    u64 started;
} CsndTrack;
static CsndTrack csndTracks[7]; /* channels 8 through 11 */
static Result playTrackedCsnd(int ch,const s16 *data,u32 bytes,u32 rate,float volume,bool loop,u32 offset){
    if(ch<8||ch>14||!data||bytes<4)return -1;
    offset=(offset%bytes)&~3u;
    const s16 *start=(const s16*)((const u8*)data+offset);
    u32 flags=SOUND_FORMAT_16BIT|SOUND_LINEAR_INTERP|(loop?SOUND_REPEAT:SOUND_ONE_SHOT);
    Result r=csndPlaySound(ch,flags,rate,volume,0,(void*)start,loop?(void*)start:NULL,bytes-offset);
    if(r!=0)return r<0?r:-1;
    if(loop&&offset){
        /* The first block ends at the original end; subsequent loops use
           the complete original buffer. */
        CSND_SetBlock(ch,1,osConvertVirtToPhys(data),bytes);
        csndExecCmds(true);
    }
    csndTracks[ch-8]=(CsndTrack){data,bytes,rate,offset,volume,loop,true,osGetTime()};
    return 0;
}
static void stopTrackedCsnd(int ch){
    if(ch>=8&&ch<=14)csndTracks[ch-8].active=false;
    CSND_SetPlayStateR(ch,0);
}
static u32 trackOffset(const CsndTrack *t,u64 now){
    u64 elapsed=now>=t->started?now-t->started:0;
    u64 pos=t->offset+elapsed*t->rate*2/1000;
    if(t->loop)return (u32)(pos%t->bytes)&~3u;
    return pos>=t->bytes?t->bytes:((u32)pos&~3u);
}
#define RESET_HOLD_MS 3000u
#define RESET_NOTICE_MS 3000u
static u64 resetHoldStart,resetNoticeUntil;
static bool resetLatched;
static aptHookCookie lifecycleHook;
static bool suspended,ndspWasPaused[7];
static u32 savedOffsets[7];
static u64 finalRemaining;
static void handleLifecycle(APT_HookType hook,void *unused){
    (void)unused;
    if(hook==APTHOOK_ONSUSPEND||hook==APTHOOK_ONSLEEP){
        if(suspended)return;
        suspended=true;
        /* A hold must be started again after returning from HOME or sleep. */
        resetHoldStart=resetNoticeUntil=0;
        resetLatched=false;
        u64 now=osGetTime();
        finalRemaining=finalScreamUntil>now?finalScreamUntil-now:0;
        if(sound==1){
            for(int ch=0;ch<7;ch++){ndspWasPaused[ch]=ndspChnIsPaused(ch);ndspChnSetPaused(ch,true);}
        }else if(sound==2){
            for(int i=0;i<7;i++){
                CsndTrack *t=&csndTracks[i];
                if(!t->active)continue;
                savedOffsets[i]=trackOffset(t,now);
                if(savedOffsets[i]>=t->bytes)t->active=false;
                CSND_SetPlayStateR(i+8,0);
            }
            csndExecCmds(true);
        }
    }else if(hook==APTHOOK_ONRESTORE||hook==APTHOOK_ONWAKEUP){
        if(!suspended)return;
        if(sound==1){
            for(int ch=0;ch<7;ch++)ndspChnSetPaused(ch,ndspWasPaused[ch]);
        }else if(sound==2){
            for(int i=0;i<7;i++){
                CsndTrack t=csndTracks[i];
                if(t.active){
                    csndTracks[i].active=false;
                    playTrackedCsnd(i+8,t.data,t.bytes,t.rate,t.volume,t.loop,savedOffsets[i]);
                }
            }
        }
        finalScreamUntil=finalRemaining?osGetTime()+finalRemaining:0;
        suspended=false;
    }
}

/* The first sample above 1000 occurs at sample 170. Start at the preceding
   word boundary with a short lead-in. */
#define SCREAM_START 160u
static int initDsp(void){
    if(dspReady)return 1;
    if(R_FAILED(ndspInit()))return 0;
    DSP_FlushDataCache(pcm,pcmBytes);
    if(musicPcm)DSP_FlushDataCache(musicPcm,music_bin_size);
    if(stepPcm)DSP_FlushDataCache(stepPcm,STEP_BYTES*STEP_VARIANTS);
    if(shortPcm)DSP_FlushDataCache(shortPcm,SHORT_BYTES);
    if(tugPcm)DSP_FlushDataCache(tugPcm,TUG_BYTES);
    if(finalPcm)DSP_FlushDataCache(finalPcm,finalBytes);
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetFormat(0,NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(0,22050);
    ndspChnSetInterp(0,NDSP_INTERP_LINEAR);
    float mix[12]={1.0f,1.0f,0,0,0,0,0,0,0,0,0,0};
    ndspChnSetMix(0,mix);
    dspReady=1;
    return 1;
}
static int initCsnd(void){
    if(csndReady)return 1;
    if(R_FAILED(csndInit()))return 0;
    GSPGPU_FlushDataCache(pcm,pcmBytes);
    if(musicPcm)GSPGPU_FlushDataCache(musicPcm,music_bin_size);
    if(stepPcm)GSPGPU_FlushDataCache(stepPcm,STEP_BYTES*STEP_VARIANTS);
    if(shortPcm)GSPGPU_FlushDataCache(shortPcm,SHORT_BYTES);
    if(tugPcm)GSPGPU_FlushDataCache(tugPcm,TUG_BYTES);
    if(finalPcm)GSPGPU_FlushDataCache(finalPcm,finalBytes);
    csndReady=1;
    return 1;
}
static void stopMusic(void){
    if(sound==1)ndspChnWaveBufClear(1);
    else if(sound==2){stopTrackedCsnd(9);csndExecCmds(true);}
}
static void startMusic(void){
    if(!musicPcm||!sound)return;
    if(sound==2){
        if(R_SUCCEEDED(playTrackedCsnd(9,musicPcm,music_bin_size,32000,0.45f,true,0)))return;
        if(!initDsp())return;
        sound=1;
    }
    ndspChnReset(1);
    ndspChnSetFormat(1,NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(1,32000);
    ndspChnSetInterp(1,NDSP_INTERP_LINEAR);
    float mix[12]={0.45f,0.45f,0,0,0,0,0,0,0,0,0,0};
    ndspChnSetMix(1,mix);
    memset(&musicWave,0,sizeof musicWave);
    musicWave.data_vaddr=musicPcm;
    musicWave.nsamples=music_bin_size/sizeof(s16);
    musicWave.looping=true;
    ndspChnWaveBufAdd(1,&musicWave);
}
/* Port of the browser game's step recipe: swept band-pass noise and
   a short descending sine. Three variations share the same envelope. */
static void prepareSteps(void){
    stepPcm=linearAlloc(STEP_BYTES*STEP_VARIANTS);
    if(!stepPcm)return;
    u32 seed=0x41a7u;
    const float sr=22050.0f,pi=3.14159265f;
    for(int variant=0;variant<STEP_VARIANTS;variant++){
        float f0=2300+variant*450,phase=0,x1=0,x2=0,y1=0,y2=0;
        for(unsigned i=0;i<STEP_SAMPLES;i++){
            float t=i/sr,f=f0*powf(0.8f,fminf(1,t/0.032f));
            float w=2*pi*f/sr,alpha=sinf(w)/(2*2.4f),a0=1+alpha;
            seed=seed*1664525u+1013904223u;
            float x=(float)((seed>>8)&0xffffff)/8388608.0f-1;
            float y=(alpha*x-alpha*x2+2*cosf(w)*y1-(1-alpha)*y2)/a0;
            x2=x1;x1=x;y2=y1;y1=y;
            float noiseEnv=t<0.002f?t/0.002f:powf(0.0001f/0.082f,(t-0.002f)/0.03f);
            float toneEnv=t<0.002f?t/0.002f:powf(0.0001f/0.044f,(t-0.002f)/0.04f);
            float freq=f0*0.28f*powf(0.2f/0.28f,fminf(1,t/0.042f));
            phase+=2*pi*freq/sr;
            float sample=0.082f*y*noiseEnv+0.044f*sinf(phase)*toneEnv;
            stepPcm[variant*STEP_SAMPLES+i]=(s16)(fmaxf(-1,fminf(1,sample))*32767);
        }
    }
}
/* Play a slice of the existing effect buffer on the two short-effect channels. */
static void playShortEffect(int variant,u32 samples,u32 rate,float volume){
    if(!sound||!stepPcm)return;
    int slot=stepSlot++&1;
    s16*data=stepPcm+(variant%STEP_VARIANTS)*STEP_SAMPLES;
    if(samples>STEP_SAMPLES)samples=STEP_SAMPLES;
    if(sound==2){
        stopTrackedCsnd(10+slot);csndExecCmds(true);
        playTrackedCsnd(10+slot,data,samples*sizeof(s16),rate,volume,false,0);
    }else{
        int ch=2+slot;
        ndspChnWaveBufClear(ch);
        ndspChnSetFormat(ch,NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(ch,rate);ndspChnSetInterp(ch,NDSP_INTERP_LINEAR);
        float mix[12]={volume,volume,0,0,0,0,0,0,0,0,0,0};
        ndspChnSetMix(ch,mix);
        memset(&stepWave[slot],0,sizeof(ndspWaveBuf));
        stepWave[slot].data_vaddr=data;stepWave[slot].nsamples=samples;
        ndspChnWaveBufAdd(ch,&stepWave[slot]);
    }
}
static void playStep(int variant){
    playShortEffect(variant,STEP_SAMPLES,22050,0.65f);
}
static void playScissorsCue(void){
    /* A short, higher-pitched slice of the existing effect sample. */
    playShortEffect(2,800,30000,0.8f);
}
/* Smooth amplitude ramps preserve the recorded voice and avoid hard stops. */
static float voiceFade(unsigned remaining,unsigned fadeSamples){
    float t=fminf(1,(float)remaining/fadeSamples);
    return t*t*(3-2*t);
}
#include "voices.h"
static s16*voicePcm[VO_COUNT]; static ndspWaveBuf voiceWave;
static void playVoice(int v,float pitch){
    if(!sound||!voicePcm[v])return;
    u32 rate=(u32)(32000*pitch),bytes=VOICES[v].bytes;
    if(sound==2){stopTrackedCsnd(12);csndExecCmds(true);playTrackedCsnd(12,voicePcm[v],bytes,rate,0.9f,false,0);return;}
    float mix[12]={0.9f,0.9f,0};
    ndspChnWaveBufClear(4);ndspChnSetFormat(4,NDSP_FORMAT_MONO_PCM16);ndspChnSetRate(4,rate);ndspChnSetInterp(4,NDSP_INTERP_LINEAR);ndspChnSetMix(4,mix);
    memset(&voiceWave,0,sizeof voiceWave);voiceWave.data_vaddr=voicePcm[v];voiceWave.nsamples=bytes/2;ndspChnWaveBufAdd(4,&voiceWave);
}
static ndspWaveBuf snipWave;
static void playSnip(void){
    if(!sound||!voicePcm[VO_SNIP])return;
    u32 bytes=VOICES[VO_SNIP].bytes;
    if(sound==2){stopTrackedCsnd(13);csndExecCmds(true);playTrackedCsnd(13,voicePcm[VO_SNIP],bytes,32000,1.0f,false,0);return;}
    float mix[12]={1,1,0};
    ndspChnWaveBufClear(5);ndspChnSetFormat(5,NDSP_FORMAT_MONO_PCM16);ndspChnSetRate(5,32000);ndspChnSetMix(5,mix);
    memset(&snipWave,0,sizeof snipWave);snipWave.data_vaddr=voicePcm[VO_SNIP];snipWave.nsamples=bytes/2;ndspChnWaveBufAdd(5,&snipWave);
}
static ndspWaveBuf longWave;
static void stopLong(void){
    if(sound==2){stopTrackedCsnd(14);csndExecCmds(true);}else if(sound)ndspChnWaveBufClear(6);
}
static void playLong(int v){
    if(!sound||!voicePcm[v])return;
    stopLong();
    u32 bytes=VOICES[v].bytes;
    if(sound==2){playTrackedCsnd(14,voicePcm[v],bytes,32000,1.0f,false,0);return;}
    float mix[12]={1,1,0};
    ndspChnSetFormat(6,NDSP_FORMAT_MONO_PCM16);ndspChnSetRate(6,32000);ndspChnSetMix(6,mix);
    memset(&longWave,0,sizeof longWave);longWave.data_vaddr=voicePcm[v];longWave.nsamples=bytes/2;ndspChnWaveBufAdd(6,&longWave);
}
/* the dotted line the player is drawing */
static float trX[96],trY[96];static int trN;
/* who the player has hold of, and whether the scissors are out */
static int gagPiece=-1,gagT=0; /* gagT: 0..100 while the hand is at work */
static int emoHeld=-1,emoCut=0;
static struct{int at,v;float pitch;}voiceQ[8];
static void speak(int delay,int v,float pitch){
    for(int i=0;i<8;i++)if(!voiceQ[i].at){voiceQ[i].at=delay+1;voiceQ[i].v=v;voiceQ[i].pitch=pitch;return;}
}
/* one sound per pickup, never the same one twice in a row */
static void pickupSound(void){
    static const struct{int v;float pitch;}P_[8]={{VO_HOP,0.8f},{VO_HOP,1.0f},{VO_HOP,1.2f},{VO_HOP,1.45f},
        {VO_LIFT,0.8f},{VO_LIFT,1.0f},{VO_LIFT,1.25f},{VO_LIFT,1.5f}};
    static int last=0; static u32 r=0;
    r=(r^(u32)svcGetSystemTick())*1664525u+1013904223u;
    last=(last+1+(r>>16)%7)%8; speak(0,P_[last].v,P_[last].pitch);
}
static void emotions(int held,int cutting,int anim,int frame){
    static int wasHeld=-1,wasCut=0,wasAnim=0;
    if(anim&&!wasAnim)playLong(VO_CRIES);          /* crying for as long as the cut lasts */
    if(!anim&&wasAnim)stopLong();
    wasAnim=anim;
    if(held>=0&&wasHeld<0){pickupSound();sadMask&=~(1u<<held);}
    if(held<0&&wasHeld>=0&&!cutting){
        speak(0,VO_PLACE,1);
        if(sadMask&(1u<<wasHeld))speak(12,VO_WHIMPER,0.95f);
    }
    if(cutting&&!wasCut)speak(0,VO_GASP,1);
    /* while anyone is scared or sad: one short chirp every 4 to 6 seconds, at a random moment */
    static int next=0; static u32 r=1;
    if(anim||(!cutting&&!sadMask))next=0;
    else if(!next)next=frame+240+(int)((r=(r^(u32)svcGetSystemTick())*1664525u+1013904223u)>>16)%121;
    else if(frame>=next){speak(0,VO_WHIMPER,(gagPiece>=0?0.55f:0.95f+((r>>8)%5)*0.12f));next=0;}
    wasHeld=held;wasCut=cutting;emoHeld=held;emoCut=cutting!=0;
    for(int i=0;i<8;i++)if(voiceQ[i].at&&!--voiceQ[i].at)playVoice(voiceQ[i].v,voiceQ[i].pitch);
}
static void soundInit(void){
    pcmBytes=(scream_bin_size+3u)&~3u;
    pcm=linearAlloc(pcmBytes); if(!pcm)return;
    memset(pcm,0,pcmBytes); memcpy(pcm,scream_bin,scream_bin_size);
    prepareSteps();
    for(int v=0;v<VO_COUNT;v++){
        voicePcm[v]=linearAlloc(VOICES[v].bytes);
        if(voicePcm[v]){memcpy(voicePcm[v],VOICES[v].d,VOICES[v].bytes);DSP_FlushDataCache(voicePcm[v],VOICES[v].bytes);GSPGPU_FlushDataCache(voicePcm[v],VOICES[v].bytes);}
    }
    musicPcm=linearAlloc(music_bin_size);
    if(musicPcm)memcpy(musicPcm,music_bin,music_bin_size);
    /* Two short cries and the complete final recording each fade to silence. */
    finalBytes=pcmBytes-SCREAM_START*sizeof(s16);
    finalPcm=linearAlloc(finalBytes);
    if(finalPcm){
        unsigned samples=finalBytes/sizeof(s16);
        for(unsigned i=0;i<samples;i++){
            float attack=fminf(1,i/66.0f);
            finalPcm[i]=(s16)(pcm[SCREAM_START+i]*attack*voiceFade(samples-1-i,14333));
        }
    }
    shortPcm=linearAlloc(SHORT_BYTES);
    tugPcm=linearAlloc(TUG_BYTES);
    if(shortPcm)for(unsigned i=0;i<SHORT_SAMPLES;i++){
        float attack=fminf(1,i/66.0f),fade=voiceFade(SHORT_SAMPLES-1-i,3087);
        shortPcm[i]=(s16)(pcm[SCREAM_START+i]*attack*fade);
    }
    if(tugPcm)for(unsigned i=0;i<TUG_SAMPLES;i++){
        float attack=fminf(1,i/66.0f),fade=voiceFade(TUG_SAMPLES-1-i,8379);
        tugPcm[i]=(s16)(pcm[SCREAM_START+i]*attack*fade);
    }
    /* Recent Azahar versions support CSND without a DSP firmware file. */
    if(initCsnd())sound=2;
    else if(initDsp())sound=1;
    startMusic();
}
static void stopScream(void){
    if(sound==1)ndspChnWaveBufClear(0);
    else if(sound==2){stopTrackedCsnd(8);csndExecCmds(true);}
}
static int scream(int kind){
    if(!sound||finalScreamPlaying())return 0;
    stopScream();
    const s16 *data=pcm+SCREAM_START;
    u32 bytes=pcmBytes-SCREAM_START*sizeof(s16);
    float volume=1.0f;
    if(kind==1&&finalPcm){data=finalPcm;bytes=finalBytes;}
    if(kind==0&&shortPcm){data=shortPcm;bytes=SHORT_BYTES;volume=0.65f;}
    if(kind==2&&tugPcm){data=tugPcm;bytes=TUG_BYTES;volume=0.85f;}
    if(sound==2){
        Result r=playTrackedCsnd(8,data,bytes,22050,volume,false,0);
        if(R_SUCCEEDED(r))return 1;
        if(!initDsp())return 0;
        stopMusic();sound=1;startMusic();
    }
    ndspChnSetRate(0,22050);
    memset(&wave,0,sizeof wave);
    float mix[12]={volume,volume,0,0,0,0,0,0,0,0,0,0};
    ndspChnSetMix(0,mix);
    wave.data_vaddr=data;
    wave.nsamples=bytes/sizeof(s16);
    ndspChnWaveBufAdd(0,&wave);
    return 1;
}
/* Keep the full recording alive across animation completion and level changes. */
static void finalScream(void){
    if(scream(1)){
        u32 samples=(pcmBytes-SCREAM_START*sizeof(s16))/sizeof(s16);
        finalScreamUntil=osGetTime()+((u64)samples*1000+22049)/22050+250;
    }
}
static void switchAudio(void){
    if(finalScreamPlaying())return;
    stopScream();
    if(sound==2&&initDsp()){stopMusic();sound=1;startMusic();}
    else if(sound!=2&&initCsnd()){stopMusic();sound=2;startMusic();}
    scream(1);
}
u32 __stacksize__ = 512*1024;
#define NLEV ((int)(sizeof LEVELS/sizeof LEVELS[0]))
#define BX 22
#define BY 46
#define BS 144
#define ZT 16
#define BINX 366.0f
#define BINY 150.0f

typedef struct { int w,h,placed,x,y,part,col,bin; char c[8][8],hurt[8][8]; } Piece;
#define MAXP 40
#define SAVE "sdmc:/blockpuzzle.sav"
static Piece P[MAXP];
static int lv,n,count,cuts;

/* Construct a tiling first. Joining regions across a straight boundary gives
   the player a known solution after exactly the advertised number of cuts. */
static u32 levelRand(u32 *state){
    u32 x=*state; x^=x<<13; x^=x>>17; x^=x<<5; return *state=x;
}
static int encodeRegion(int grid[8][8],int size,int id,char dst[128]){
    int x0=8,y0=8,x1=-1,y1=-1;
    for(int y=0;y<size;y++)for(int x=0;x<size;x++)if(grid[y][x]==id){
        if(x<x0)x0=x;
        if(x>x1)x1=x;
        if(y<y0)y0=y;
        if(y>y1)y1=y;
    }
    if(x1<0)return 0;
    int pos=0;
    for(int y=y0;y<=y1;y++){
        for(int x=x0;x<=x1;x++)dst[pos++]=grid[y][x]==id?'1':'0';
        if(y<y1)dst[pos++]='/';
    }
    dst[pos]=0; return 1;
}
/* Add one cell beyond the rightmost column. A straight cut at the
   original bounding box separates this surplus cell from the solution. */
static int addTab(char form[128]){
    int cells[8][8]={{0}},x=0,y=0,w=0,h=1,rightY=0;
    for(const char *p=form;*p;p++){
        if(*p=='/'){y++;x=0;h=y+1;continue;}
        cells[y][x]=*p=='1';
        if(cells[y][x]&&x>=w){w=x+1;rightY=y;}
        x++;
    }
    if(w>=8)return 0;
    cells[rightY][w++]=1;
    int pos=0;
    for(y=0;y<h;y++){
        for(x=0;x<w;x++)form[pos++]=cells[y][x]?'1':'0';
        if(y+1<h)form[pos++]='/';
    }
    form[pos]=0;return 1;
}
static void load(int i){
    sadMask=0;
    static u32 serial; static char forms[16][128];
    if(i<0)i=0;
    /* Level 1 has no cuts. Each subsequent group of five adds one. */
    int need=i==0?0:1+i/5;
    if(need>16)need=16; /* The 7x7 board holds up to 16 connected regions. */
    int size=i<5?4:i<12?5:i<20?6:7;
    while(size<7&&size*size<need*3)size++;
    u64 tick=svcGetSystemTick();
    u32 rng=(u32)tick^(u32)(tick>>32)^(++serial*0x9e3779b9u);
    if(!rng)rng=1;
    int grid[8][8],total=0,ok=0;
    int regions=(size*size+3)/5;
    if(regions<5)regions=5;
    if(regions<need)regions=need;
    if(regions>16)regions=16;
    for(int attempt=0;attempt<24&&!ok;attempt++){
        for(int y=0;y<8;y++)for(int x=0;x<8;x++)grid[y][x]=-1;
        for(int id=0;id<regions;id++){
            int x,y;
            do{x=levelRand(&rng)%size;y=levelRand(&rng)%size;}while(grid[y][x]!=-1);
            grid[y][x]=id;
        }
        int remaining=size*size-regions;
        while(remaining){
            int xs[196],ys[196],owners[196],num=0;
            const int dx[4]={1,-1,0,0},dy[4]={0,0,1,-1};
            for(int y=0;y<size;y++)for(int x=0;x<size;x++)if(grid[y][x]>=0)
                for(int d=0;d<4;d++){int xx=x+dx[d],yy=y+dy[d];
                    if(xx>=0&&yy>=0&&xx<size&&yy<size&&grid[yy][xx]<0){
                        xs[num]=xx;ys[num]=yy;owners[num++]=grid[y][x];}}
            if(!num)break;
            int j=levelRand(&rng)%num;grid[ys[j]][xs[j]]=owners[j];remaining--;
        }
        int areas[16]={0};
        for(int y=0;y<size;y++)for(int x=0;x<size;x++)if(grid[y][x]>=0)areas[grid[y][x]]++;
        ok=!remaining;
        /* Every whole piece is larger than the surplus, so a level with
           cuts cannot be completed by simply discarding whole pieces. */
        for(int id=0;id<regions;id++)if(areas[id]<3)ok=0;
    }
    if(!ok){
        /* Divide a connected snake path into balanced connected regions. */
        int transform=levelRand(&rng)&7, temp[8][8];
        for(int y=0;y<size;y++)for(int x=0;x<size;x++){
            int step=y*size+((y&1)?size-1-x:x);
            int xx=(transform&1)?y:x,yy=(transform&1)?x:y;
            if(transform&2)xx=size-1-xx;
            if(transform&4)yy=size-1-yy;
            temp[yy][xx]=step*regions/(size*size);
        }
        for(int y=0;y<size;y++)for(int x=0;x<size;x++)grid[y][x]=temp[y][x];
    }
    total=0;
    for(int id=0;id<regions;id++)
        if(encodeRegion(grid,size,id,forms[total]))total++;
    int chosen[16];for(int k=0;k<total;k++)chosen[k]=k;
    for(int k=total-1;k>0;k--){
        int j=levelRand(&rng)%(k+1),tmp=chosen[k];chosen[k]=chosen[j];chosen[j]=tmp;
    }
    for(int k=0;k<need;k++)addTab(forms[chosen[k]]);
    for(int k=total-1;k>0;k--){int j=levelRand(&rng)%(k+1);
        char tmp[128];memcpy(tmp,forms[k],128);memcpy(forms[k],forms[j],128);memcpy(forms[j],tmp,128);}
    lv=i;n=size;count=total;cuts=need;
    FILE*f=fopen(SAVE,"w");if(f){fprintf(f,"%d",lv);fclose(f);}
    memset(P,0,sizeof P);
    for(int k=0;k<count;k++){
        int x=0,y=0;
        for(const char*s=forms[k];*s;s++){
            if(*s=='/'){y++;x=0;continue;}
            P[k].c[y][x]=*s=='1';x++;if(x>P[k].w)P[k].w=x;
        }
        P[k].h=y+1;P[k].col=k;
    }
}
/* index of the placed piece covering board cell, or -1 */
static int at(int x,int y){
    for(int k=0;k<count;k++){
        int u=x-P[k].x,v=y-P[k].y;
        if(P[k].placed&&u>=0&&v>=0&&u<P[k].w&&v<P[k].h&&P[k].c[v][u])return k;
    }
    return -1;
}
static int fits(int k,int x,int y){
    for(int v=0;v<P[k].h;v++)for(int u=0;u<P[k].w;u++)
        if(P[k].c[v][u]&&(x+u<0||y+v<0||x+u>=n||y+v>=n||at(x+u,y+v)>=0))return 0;
    return 1;
}
/* one straight seam; each connected chunk on either side becomes a part */
static void flood(const Piece*p,Piece*o,char seen[8][8],int u,int v,int vert,int k,int side){
    if(u<0||v<0||u>=p->w||v>=p->h||seen[v][u]||!p->c[v][u]||((vert?u:v)>=k)!=side)return;
    seen[v][u]=1; o->c[v][u]=1; o->hurt[v][u]=p->hurt[v][u];
    flood(p,o,seen,u+1,v,vert,k,side); flood(p,o,seen,u-1,v,vert,k,side);
    flood(p,o,seen,u,v+1,vert,k,side); flood(p,o,seen,u,v-1,vert,k,side);
}
static void trim(Piece*o){
    int mx=8,my=8; Piece t={0};
    for(int v=0;v<8;v++)for(int u=0;u<8;u++)if(o->c[v][u]){if(u<mx)mx=u;if(v<my)my=v;}
    for(int v=my;v<8;v++)for(int u=mx;u<8;u++)if(o->c[v][u]){
        t.c[v-my][u-mx]=1; t.hurt[v-my][u-mx]=o->hurt[v][u]; if(u-mx+1>t.w)t.w=u-mx+1; if(v-my+1>t.h)t.h=v-my+1;}
    t.part=1; *o=t;
}
/* seams 0..w-2 are vertical, the rest horizontal */
/* Shared edges in the direction the split travels. */
static int seamEdge(const Piece*p,int s,int j){
    int vert=s<p->w-1, a=vert?s+1:s-(p->w-1)+1;
    int u=vert?a:j,v=vert?p->h-1-j:a;
    return u>=0&&v>=0&&u<p->w&&v<p->h&&u-vert>=0&&v-!vert>=0
        &&p->c[v][u]&&p->c[v-!vert][u-vert];
}
static int seamSpan(const Piece*p,int s){return s<p->w-1?p->h:p->w;}
static int seamEdgeCount(const Piece*p,int s){
    int n=0;for(int j=0;j<seamSpan(p,s);j++)if(seamEdge(p,s,j))n++;
    return n;
}
static float seamDistance(const Piece*p,int s,float progress){
    int edges=seamEdgeCount(p,s),seen=0;
    if(!edges)return 0;
    float q=fminf(1,fmaxf(0,progress))*edges;
    for(int j=0;j<seamSpan(p,s);j++)if(seamEdge(p,s,j)){
        if(q<=seen+1||seen==edges-1)return j+fminf(1,fmaxf(0,q-seen));
        seen++;
    }
    return 0;
}
/* Choose a straight shared edge parallel to the player's stroke. */
static int drawnSeam(const Piece*p,float x0,float y0,float x1,float y1,float ox,float oy,float size){
    float dx=x1-x0,dy=y1-y0;
    if(hypotf(dx,dy)<size*0.65f)return -1;
    int vert=fabsf(dy)>fabsf(dx),best=-1;
    float mid=vert?(x0+x1)*0.5f:(y0+y1)*0.5f,dist=size*0.7f;
    float lo=vert?fminf(y0,y1):fminf(x0,x1);
    float hi=vert?fmaxf(y0,y1):fmaxf(x0,x1);
    for(int seam=0;seam<p->w+p->h-2;seam++){
        if((seam<p->w-1)!=vert)continue;
        int a=vert?seam+1:seam-(p->w-1)+1;
        float d=fabsf(mid-((vert?ox:oy)+a*size));
        if(d>dist)continue;
        for(int j=0;j<seamSpan(p,seam);j++)if(seamEdge(p,seam,j)){
            int cell=vert?p->h-1-j:j;
            float edgeLo=(vert?oy:ox)+cell*size;
            if(hi>edgeLo&&lo<edgeLo+size){best=seam;dist=d;break;}
        }
    }
    return best;
}
static int nearestSeam(const Piece*p,float x,float y,float ox,float oy,float size,int previous){
    float best=1e30f;int chosen=previous;
    for(int s=0;s<p->w+p->h-2;s++){
        int vert=s<p->w-1,a=vert?s+1:s-(p->w-1)+1;
        for(int j=0;j<seamSpan(p,s);j++)if(seamEdge(p,s,j)){
            int cell=vert?p->h-1-j:j;
            float lo=(vert?oy:ox)+cell*size;
            float pos=vert?y:x,nearest=fminf(lo+size,fmaxf(lo,pos));
            float dx=vert?x-(ox+a*size):pos-nearest;
            float dy=vert?pos-nearest:y-(oy+a*size);
            float d=dx*dx+dy*dy;
            if(d<best){best=d;chosen=s;}
        }
    }
    return chosen;
}
static int cut(int i,int s){
    Piece src=P[i],out[16]; char seen[8][8]={{0}}; int m=0;
    int vert=s<src.w-1,k=vert?s+1:s-(src.w-1)+1;
    for(int v=0;v<src.h;v++)for(int u=0;u<src.w;u++)if(src.c[v][u]&&!seen[v][u]&&m<16){
        memset(&out[m],0,sizeof(Piece));
        flood(&src,&out[m],seen,u,v,vert,k,(vert?u:v)>=k); trim(&out[m]); m++;
    }
    if(m<2||count+m-1>MAXP)return 0;
    for(int j=0;j<m;j++)out[j].col=src.col;
    P[i]=out[0]; for(int j=1;j<m;j++)P[count++]=out[j];
    return 1;
}
static int solved(void){
    for(int y=0;y<n;y++)for(int x=0;x<n;x++)if(at(x,y)<0)return 0;
    return 1;
}
#define RGB(r,g,b) C2D_Color32(r,g,b,255)
static u32 blockColor(int index,int pct){
    static const u8 c[12][3]={{137,101,240},{255,160,35},{35,175,235},{232,45,82},{58,200,92},{200,102,232},
        {255,208,48},{75,128,255},{255,96,72},{36,200,170},{255,102,172},{150,200,60}};
    int k=index%12;
#define SH(i) (c[k][i]*pct/100>255?255:c[k][i]*pct/100)
    return RGB(SH(0),SH(1),SH(2));
}
static u32 color(int k,int pct){return blockColor(P[k].col,pct);}
/* animation state: frame clock, landing timers, crumbs */
static int T; static u8 land[MAXP];
static struct{float x,y,z,vx,vy,vz;int life,k;}Q[48];
static void burst(int k,float x,float y){
    for(int i=0;i<48;i++){float a=i*2.4f,v=1+(i%5)*0.6f;
        Q[i].x=x;Q[i].y=y;Q[i].z=10;Q[i].vx=cosf(a)*v;Q[i].vy=sinf(a)*v;Q[i].vz=2+(i%7)*0.5f;Q[i].life=30+i%20;Q[i].k=k;}
}
static struct{float x,y,z,r;u32 c;}St[160]; static int ns;
static struct{float x,y,z,v;int on;u32 c;}D[24];
static void stain(float x,float y,float z,float r,u32 c){
    for(int i=0;i<(ns<160?ns:160);i++)if(St[i].z==z&&fabsf(St[i].x-x)+fabsf(St[i].y-y)<6){if(St[i].r<9)St[i].r+=0.35f;return;}
    St[ns%160].x=x;St[ns%160].y=y;St[ns%160].z=z;St[ns%160].r=r;St[ns%160].c=c;ns++;
}
/* height of a placed block: a fall with one small bounce, or a victory hop */
static float lift(int k,int won){
    if(land[k]>8)return (land[k]-8)*3.0f;
    if(land[k])return sinf(land[k]*3.14159f/8)*4;
    if(won&&!P[k].part){float h=sinf(T*0.15f+k*1.3f);return h>0?h*9:0;}
    return 0;
}
/* tilted camera: table point (x,y) at height z -> screen */
typedef struct{float x,y,k;}Pt;
static const float HM[9]={6.641286920e-01f,-1.305963340e-01f,2.544094150e+01f,1.136975390e-17f,4.608793270e-01f,2.137922580e+01f,-2.061071620e-19f,-6.538205320e-04f,1.000000000e+00f},HI[9]={1.551400170e+00f,3.723253340e-01f,-4.742910830e+01f,-5.154208470e-17f,2.169765360e+00f,-4.638790360e+01f,2.860554130e-19f,1.418637140e-03f,1.000000000e+00f};
static struct{int on,vert,half;float start,done,cell,gap,full,rise,pivot[2],angle,mid,yaw,ca,sa,cy,sy,seamPos,coreH,cellSize,flare;}Wp;
static float creep(float x,float y){ /* 0 = still whole, 1 = fully open */
    float f=(Wp.done-(Wp.vert?Wp.start-y:x-Wp.start))/Wp.cell; f=f<0?0:f>1?1:f;
    return f>Wp.full?f:Wp.full;
}
/* Keep the halves flat. Only their separation changes while cutting. */
static void peelPoint(float*x,float*y,float*z,int half){
    float d=(half?1:-1)*Wp.gap;
    if(Wp.vert)*x+=d; else *y+=d;
}
static float projectionLift;
static Pt pj(float x,float y,float z){
    z+=projectionLift;
    if(Wp.on)peelPoint(&x,&y,&z,Wp.half);
    float w=HM[6]*x+HM[7]*y+HM[8],sx=(HM[0]*x+HM[1]*y+HM[2])/w,sy=(HM[3]*x+HM[4]*y+HM[5])/w;
    Pt p={sx,sy-z*0.4f,(HM[0]-HM[6]*sx)/w}; return p;
}
static void quad(Pt a,Pt b,Pt c,Pt d,u32 col){
    C2D_DrawTriangle(a.x,a.y,col,b.x,b.y,col,c.x,c.y,col,0);
    C2D_DrawTriangle(a.x,a.y,col,c.x,c.y,col,d.x,d.y,col,0);
}
static void flat(float x,float y,float w,float h,float z,u32 c){quad(pj(x,y,z),pj(x+w,y,z),pj(x+w,y+h,z),pj(x,y+h,z),c);}
static void slab(float x,float y,float w,float h,float z0,float z1,u32 top,u32 front,u32 side){
    if(x+w<200)quad(pj(x+w,y,z1),pj(x+w,y+h,z1),pj(x+w,y+h,z0),pj(x+w,y,z0),side);
    if(x>200)quad(pj(x,y,z1),pj(x,y+h,z1),pj(x,y+h,z0),pj(x,y,z0),side);
    quad(pj(x,y+h,z1),pj(x+w,y+h,z1),pj(x+w,y+h,z0),pj(x,y+h,z0),front);
    flat(x,y,w,h,z1,top);
}
static void oval(float x,float y,float z,float r,u32 c){
    Pt p=pj(x,y,z); float a=r*p.k; if(a<0.8f)a=0.8f;
    C2D_DrawEllipseSolid(p.x-a,p.y-a*0.86f,0,a*2,a*1.72f,c);
}
static void stroke(float x,float y,float u,float v,float z,u32 c){
    Pt a=pj(x,y,z),b=pj(u,v,z); C2D_DrawLine(a.x,a.y,c,b.x,b.y,c,1.6f,0);
}
/* a cut wall from (ax,ay) to (bx,by), between heights z and z+h */
static void band(float ax,float ay,float bx,float by,float z0,float z1,u32 c){quad(pj(ax,ay,z1),pj(bx,by,z1),pj(bx,by,z0),pj(ax,ay,z0),c);}
/* A small patch on a vertical cut face, in edge/height coordinates. */
static Pt wallPoint(float ax,float ay,float bx,float by,float t,float z){
    return pj(ax+(bx-ax)*t,ay+(by-ay)*t,z);
}
static void inside(int k,float ax,float ay,float bx,float by,float z,float h,int seed){
    /* The colored shell surrounds a pink core on every exposed face. */
    band(ax,ay,bx,by,z,z+h*0.12f,color(k,58));
    band(ax,ay,bx,by,z+h*0.12f,z+h*0.20f,RGB(170,72,76));
    band(ax,ay,bx,by,z+h*0.20f,z+h*0.48f,RGB(207,91,91));
    band(ax,ay,bx,by,z+h*0.48f,z+h*0.78f,RGB(231,124,111));
    band(ax,ay,bx,by,z+h*0.78f,z+h*0.88f,RGB(246,168,140));
    band(ax,ay,bx,by,z+h*0.88f,z+h,color(k,88));
    for(int i=0;i<10;i++){
        float t=(i+0.5f)/10.0f,ht=0.29f+0.41f*((i*17+seed*7)%19)/19.0f;
        float rt=0.025f+0.009f*(i%3),rh=0.045f+0.015f*(i%3);
        u32 c=i%3==0?RGB(255,191,153):i%3==1?RGB(151,54,63):RGB(239,143,123);
        Pt o=wallPoint(ax,ay,bx,by,t,z+h*ht);
        for(int j=0;j<6;j++){
            float a=j*1.04719755f,b=(j+1)*1.04719755f;
            Pt m=wallPoint(ax,ay,bx,by,t+cosf(a)*rt,z+h*(ht+sinf(a)*rh));
            Pt n=wallPoint(ax,ay,bx,by,t+cosf(b)*rt,z+h*(ht+sinf(b)*rh));
            C2D_DrawTriangle(o.x,o.y,c,m.x,m.y,c,n.x,n.y,c,0);
        }
    }
}
static float thick=1;
static void cell(int k,int u,int v,float x,float y,float s,float z){
    float X=x+u*s,Y=y+v*s,h=s*0.22f*thick; const Piece*p=&P[k];
    int w=p->hurt[v][u]; float open_=1;
    if(Wp.on){ open_=creep(X+s/2,Y+s/2); if(open_<0.02f)w=0; }
    int L=!u||!p->c[v][u-1]||(w&1),R=u+1==p->w||!p->c[v][u+1]||(w&2),T=!v||!p->c[v-1][u]||(w&4),B=v+1==p->h||!p->c[v+1][u]||(w&8);
    int ol=!u||!p->c[v][u-1],orr=u+1==p->w||!p->c[v][u+1];
    int ot=!v||!p->c[v-1][u],ob=v+1==p->h||!p->c[v+1][u];
    float radius=s*0.10f;
    float tr=ot&&orr?radius:0,br=ob&&orr?radius:0;
    float bl=ob&&ol?radius:0,tl=ot&&ol?radius:0;
    u32 side=color(k,75);
    if(R&&X+s<200)quad(pj(X+s,Y+tr,z+h),pj(X+s,Y+s-br,z+h),
                       pj(X+s,Y+s-br,z),pj(X+s,Y+tr,z),(w&2)?RGB(176,92,60):side);
    if(L&&X>200)quad(pj(X,Y+tl,z+h),pj(X,Y+s-bl,z+h),
                     pj(X,Y+s-bl,z),pj(X,Y+tl,z),(w&1)?RGB(176,92,60):side);
    if(B)quad(pj(X+bl,Y+s,z+h),pj(X+s-br,Y+s,z+h),
              pj(X+s-br,Y+s,z),pj(X+bl,Y+s,z),(w&8)?RGB(160,78,52):color(k,62));
    /* Rounded exterior corners, with a short shaded rim. */
    static const float ux[4][5]={{0,0.3827f,0.7071f,0.9239f,1},
        {1,0.9239f,0.7071f,0.3827f,0},{0,-0.3827f,-0.7071f,-0.9239f,-1},
        {-1,-0.9239f,-0.7071f,-0.3827f,0}};
    static const float uy[4][5]={{-1,-0.9239f,-0.7071f,-0.3827f,0},
        {0,0.3827f,0.7071f,0.9239f,1},{1,0.9239f,0.7071f,0.3827f,0},
        {0,-0.3827f,-0.7071f,-0.9239f,-1}};
    float radii[4]={tr,br,bl,tl};
    float cx[4]={X+s-tr,X+s-br,X+bl,X+tl};
    float cy[4]={Y+tr,Y+s-br,Y+s-bl,Y+tl};
    Pt rim[20];int nr=0;
    for(int c=0;c<4;c++){
        float r=radii[c];
        if(!r){
            float xx=(c<2)?X+s:X,yy=(c==1||c==2)?Y+s:Y;
            rim[nr++]=pj(xx,yy,z+h);continue;
        }
        for(int j=0;j<5;j++){
            float xx=cx[c]+r*ux[c][j],yy=cy[c]+r*uy[c][j];
            rim[nr++]=pj(xx,yy,z+h);
            if(j){
                float ax=cx[c]+r*ux[c][j-1],ay=cy[c]+r*uy[c][j-1];
                quad(pj(ax,ay,z+h),pj(xx,yy,z+h),pj(xx,yy,z),pj(ax,ay,z),color(k,c==1||c==2?64:78));
            }
        }
    }
    Pt center=pj(X+s*0.5f,Y+s*0.5f,z+h);
    for(int i=0;i<nr;i++){
        Pt a=rim[i],b=rim[(i+1)%nr];
        C2D_DrawTriangle(center.x,center.y,color(k,102),a.x,a.y,color(k,98),b.x,b.y,color(k,98),0);
    }
    float iz=z+h+0.08f;
    /* Fine horizontal grain and shallow tile joins. */
    for(int line=0;line<8;line++){
        float yy=Y+s*(0.13f+line*0.105f);
        float xx=X+s*(0.10f+((u*7+v*11+line*3)%5)*0.025f);
        float len=s*(0.52f+((k+line*7)%5)*0.055f);
        flat(xx,yy,len,s*0.012f,iz,color(k,(line&1)?105:95));
    }
    if(R&&!orr)flat(X+s*0.975f,Y+s*0.10f,s*0.015f,s*0.80f,iz,color(k,88));
    if(u+1<p->w&&p->c[v][u+1])
        flat(X+s*0.985f,Y+s*0.08f,s*0.015f,s*0.84f,iz,color(k,88));
    if(v+1<p->h&&p->c[v+1][u])
        flat(X+s*0.08f,Y+s*0.985f,s*0.84f,s*0.015f,iz,color(k,90));
    float e=s*0.22f*open_; u32 meat=RGB(214,102,99),pink=RGB(250,177,145);
    for(int i=0;i<4;i++)if(w&(1<<i)){
        float ex=i==1?X+s-e:X,ey=i==3?Y+s-e:Y,ew=i<2?e:s,eh=i<2?s:e;
        flat(ex,ey,ew,eh,z+h,meat);
        for(int j=0;j<3;j++){
            float qx=ex+(i<2?e/2:s*(0.2f+0.3f*j)),qy=ey+(i<2?s*(0.2f+0.3f*j):e/2),beat=1+0.25f*sinf(T*0.3f+j*2);
            oval(qx,qy,z+h,s*0.085f,pink);oval(qx,qy,z+h,s*0.035f*beat,RGB(192,74,79));
            oval(qx+s*0.12f,qy+s*0.03f,z+h,s*0.03f,RGB(147,52,63));
        }
    }
    if(w&8)inside(k,X,Y+s,X+s,Y+s,z,h,k+u*5+v);
    if((w&1)&&X>200)inside(k,X,Y,X,Y+s,z,h,k+u+v*3);
    if((w&2)&&X+s<200)inside(k,X+s,Y,X+s,Y+s,z,h,k+u*3+v);
}
static void faceCell(int k,int*bu,int*bv){
    int best=999;
    for(int v=0;v<P[k].h;v++)for(int u=0;u<P[k].w;u++){
        int d=abs(2*u+1-P[k].w)+abs(2*v+1-P[k].h);
        if(P[k].c[v][u]&&d<best){best=d;*bu=u;*bv=v;}
    }
}
static float fearLookX=200.0f,fearLookY=120.0f;
static void limb(float ax,float ay,float bx,float by,float z,float r,u32 c){
    Pt a=pj(ax,ay,z),b=pj(bx,by,z);
    C2D_DrawLine(a.x,a.y,c,b.x,b.y,c,r*1.3f,0);
    u32 shine=C2D_Color32(255,255,255,65);
    C2D_DrawLine(a.x,a.y-r*0.22f,shine,b.x,b.y-r*0.22f,shine,r*0.32f,0);
    oval(bx,by,z,r,c);
    oval(bx-r*0.22f,by-r*0.22f,z,r*0.55f,C2D_Color32(255,255,255,52));
}
static void limbs(int k,int bu,int bv,float x,float y,float s,float z,int mood){
    int l=bu,r=bu,b=bv;
    while(l>0&&P[k].c[bv][l-1])l--;
    while(r+1<P[k].w&&P[k].c[bv][r+1])r++;
    while(b+1<P[k].h&&P[k].c[b+1][bu])b++;
    u32 c=color(k,mood==4?45:68); float Z=z+s*0.15f,cy=y+(bv+0.6f)*s,fy=y+(b+1)*s;
    for(int i=-1;i<=1;i+=2){
        float sx=i<0?x+l*s:x+(r+1)*s,w=mood==10?0:sinf(T*(mood==1||mood==3?0.9f:0.12f)+i+k)*s*0.18f;
        float hx=sx+i*s*0.34f,hy=cy-s*0.18f+w;
        if(mood==10){hx=sx+i*s*0.10f;hy=cy+s*0.46f;}
        if(mood==3){
            float wave=sinf(T*0.8f+i*2+k);
            hx=sx+i*s*(0.43f+0.23f*wave);hy=cy+s*(0.15f+0.6f*wave);
        }
        if(mood==4){hx=sx+i*s*0.14f;hy=cy+s*0.45f;}
        if(mood==5){hx=sx-i*s*0.12f+sinf(T*2.3f)*s*0.03f;hy=cy-s*0.45f;}
        limb(sx,cy,hx,hy,Z,s*0.11f,c);
        float lx=x+(bu+0.5f)*s+i*s*0.24f,step=mood==1?w*i:0;
        limb(lx,fy-s*0.05f,lx+i*s*(mood==4?0.22f:0.04f)+step,fy+s*(mood==4?0.2f:0.3f),z,s*0.12f,c);
    }
}
/* 0 waiting, 1 frightened, 2 overjoyed, 3 agony, 4 empty (any cut piece), 5 startled */
static void drawSock(float X,float Y,float s,float z){
    float t=gagT?fminf(1,gagT/70.0f):1,q=t*t*(3-2*t),away=gagT>70?(gagT-70)/30.0f:0;
    float x=X-(1-q)*s*2.6f,y=Y+s*0.3f-sinf(q*3.14159f)*s*0.9f,h=z+(1-q)*s*0.8f+1;
    u32 wool=RGB(246,244,236),red=RGB(225,55,60),shade=RGB(190,186,176);
    float cx=x+s*0.3f,cy=y+s*0.22f,beat=1+0.08f*sinf(T*0.18f);
    for(int i=4;i>0;i--)oval(cx,cy,h-0.5f,s*(0.18f+0.13f*i)*beat,C2D_Color32(90,230,70,34));
    for(int i=0;i<6;i++){float f=((T+i*19)%60)/60.0f;
        oval(cx+sinf(i*2.1f+T*0.08f)*s*0.38f,cy-f*s*0.8f,h+1,s*0.075f*(1-f)+0.4f,C2D_Color32(120,245,80,(int)(190*(1-f))));}
    limb(x,y,x+s*0.34f,y+s*0.14f,h,s*0.17f,shade);
    limb(x,y-s*0.02f,x+s*0.32f,y+s*0.11f,h+0.3f,s*0.15f,wool);          /* toe, in the mouth */
    limb(x+s*0.32f,y+s*0.11f,x+s*0.44f,y+s*0.52f,h+0.4f,s*0.13f,wool);  /* leg hanging out */
    for(int i=0;i<2;i++){float a=0.45f+i*0.3f;
        limb(x+s*(0.32f+0.12f*a),y+s*(0.11f+0.41f*a),x+s*(0.32f+0.12f*(a+0.1f)),y+s*(0.11f+0.41f*(a+0.1f)),h+0.6f,s*0.125f,red);}
    if(gagT){ /* the player's gloved hand pushes it in, then pulls away */
        float hx=x+s*0.56f+away*s*2,hy=y+s*0.68f+away*s*1.3f,hz=h+2;u32 glove=RGB(255,224,196),edge=RGB(190,140,110);
        limb(hx+s*0.2f,hy+s*0.2f,hx+s*1.4f,hy+s*1.2f,hz,s*0.19f,edge);
        oval(hx,hy,hz+0.3f,s*0.25f,edge); oval(hx,hy,hz+0.5f,s*0.22f,glove);
        for(int i=0;i<3;i++)limb(hx,hy,hx-s*(0.3f-i*0.1f),hy-s*(0.04f+i*0.11f),hz+0.8f,s*0.07f,glove);
    }
}
static void drawFace(int k,float x,float y,float s,int mood,float z){
    int bu=0,bv=0; faceCell(k,&bu,&bv);
    if(mood==9||mood==10){ if(emoCut)mood=5; else if(k==emoHeld)mood=2; else if(sadMask&(1u<<k))mood=11; }
    if(P[k].part&&!emoCut)mood=11;
    if(mood==5)x+=sinf(T*2.6f+k*1.9f)*s*0.07f; /* shaking */
    if(!P[k].placed)limbs(k,bu,bv,x,y,s,z,mood);
    float X=x+bu*s+s/2,Y=y+bv*s+s/2,Z=z+s*0.28f; u32 ink=RGB(45,28,24),white=RGB(255,255,255),tear=RGB(110,195,255);
    float j=(mood==1||mood==3||mood==5)?sinf(T*1.9f)*s*(mood==5?0.04f:0.025f):0; X+=j;
    for(int i=-1;i<=1;i+=2){
        float ex=X+i*s*0.25f,ey=Y-s*0.1f;
        if(mood==3){
            float bulge=1+0.18f*sinf(T*1.3f+i); float px_=ex+i*s*0.06f,py_=ey-s*0.08f;
            oval(px_,py_,Z+4,s*0.36f*bulge,white);
            for(int v=0;v<6;v++){float an=v*1.05f+i;stroke(px_+cosf(an)*s*0.34f,py_+sinf(an)*s*0.3f,px_+cosf(an+0.3f)*s*0.12f,py_+sinf(an+0.3f)*s*0.1f,Z+4,RGB(220,30,50));}
            oval(px_+j*2,py_-j,Z+4,s*0.05f,ink);
            stroke(px_-s*0.2f,py_-s*(0.42f+i*0.15f),px_+s*0.2f,py_-s*(0.42f-i*0.15f),Z+4,ink);
            for(int d=0;d<14;d++){float f=((T*3+d*5)%70)/70.0f;oval(ex+i*s*(0.3f+0.9f*f),ey+s*(0.1f-0.9f*f+1.6f*f*f),Z,s*0.09f*(1-f*0.5f),tear);}
            continue;
        }
        if(mood==8){
            float q=sinf(T*0.5f+i)*s*0.012f;
            oval(ex,ey,Z,s*0.26f,white); oval(ex,ey-s*0.04f+q,Z,s*0.17f,ink);
            oval(ex-s*0.07f,ey-s*0.1f+q,Z,s*0.065f,white); oval(ex+s*0.06f,ey+q,Z,s*0.03f,white);
            flat(ex-s*0.22f,ey+s*0.12f,s*0.44f,s*0.09f+q,Z,C2D_Color32(120,200,255,200));
            stroke(ex-s*0.2f,ey-s*(0.34f-i*0.13f),ex+s*0.2f,ey-s*(0.34f+i*0.13f),Z,ink);
            for(int d=0;d<5;d++){float f=((T+d*14)%70)/70.0f;oval(ex+i*s*0.08f,ey+s*(0.2f+0.8f*f),Z,s*(0.09f-0.04f*f),tear);}
            continue;
        }
        if(mood==7){
            for(int d=0;d<7;d++){float f=((T*2+d*9)%63)/63.0f;oval(ex+i*s*(0.15f+0.3f*f),ey+s*(0.1f+0.8f*f),Z,s*0.08f,tear);}
            stroke(ex+i*s*0.25f,ey-s*0.5f,ex+i*s*0.4f,ey-s*0.35f,Z,RGB(150,20,60));stroke(ex+i*s*0.4f,ey-s*0.5f,ex+i*s*0.25f,ey-s*0.35f,Z,RGB(150,20,60));
            stroke(ex+i*s*0.17f,ey-s*0.14f,ex-i*s*0.12f,ey,Z,ink); stroke(ex-i*s*0.12f,ey,ex+i*s*0.17f,ey+s*0.14f,Z,ink);
            stroke(ex-s*0.15f,ey-s*(0.3f+i*0.09f),ex+s*0.15f,ey-s*(0.3f-i*0.09f),Z,ink);
            oval(ex+i*s*0.14f,ey+s*(0.2f+(T%20)*0.012f),Z,s*0.06f,tear); continue;
        }
        if(mood==6){oval(ex,ey,Z,s*0.27f,white);oval(ex,ey,Z,s*0.09f,ink);stroke(ex-s*0.14f,ey-s*0.38f,ex+s*0.14f,ey-s*0.38f,Z,ink);continue;}
        if(mood==4){ /* blank, unfocused, heavy lids */
            oval(ex,ey,Z,s*0.19f,RGB(244,226,214));
            for(int v=0;v<4;v++)stroke(ex+cosf(v*1.6f+i)*s*0.18f,ey+sinf(v*1.6f+i)*s*0.15f,ex+cosf(v*1.6f+i)*s*0.07f,ey+sinf(v*1.6f+i)*s*0.05f,Z,RGB(214,90,90));
            oval(ex,ey-s*0.06f,Z,s*0.035f,ink); stroke(ex-s*0.2f,ey-s*0.2f,ex+s*0.2f,ey-s*0.16f,Z,ink);
            continue;
        }
        if(mood==2){
            stroke(ex-s*0.17f,ey+s*0.06f,ex,ey-s*0.12f,Z,ink); stroke(ex,ey-s*0.12f,ex+s*0.17f,ey+s*0.06f,Z,ink);
        }else if(mood==0&&(T+k*47)%170<8)stroke(ex-s*0.15f,ey,ex+s*0.15f,ey,Z,ink);
        else{
            float r=mood==3||mood==5?s*0.29f:mood==1?s*0.25f:mood==10?s*0.21f:s*0.19f;
            float gx=0,gy=0;
            if(mood==1||mood==10){float dx=fearLookX-X,dy=fearLookY-Y,d=hypotf(dx,dy);if(d>0.01f){gx=dx/d*s*0.055f;gy=dy/d*s*0.055f;}}
            if(mood==0||mood==9)oval(ex,ey,Z,r*1.15f,ink);
            oval(ex,ey,Z,r,white);
            float px=ex+j+gx,py=ey+s*0.01f-j+gy;
            oval(px,py,Z,(mood==0||mood==9)?s*0.11f:mood==10?s*0.09f:mood==5?s*0.04f:s*0.06f,ink);
            if(mood==0||mood==9){
                oval(px-s*0.035f,py-s*0.045f,Z,s*0.035f,white);
                oval(px+s*0.045f,py+s*0.04f,Z,s*0.018f,white);
            }
        }
        float lift_=mood==3||mood==5?0.5f:(mood==1||mood==10)?0.44f:0.34f,tilt=mood==11?-0.13f:mood==10?0.07f:(mood==1||mood==3||mood==5)?0.15f:0;
        stroke(ex-s*0.15f,Y-s*(lift_-i*tilt),ex+s*0.15f,Y-s*(lift_+i*tilt),Z,ink);
        if(mood!=3)oval(X+i*s*0.4f,Y+s*0.16f,Z,s*0.09f,RGB(255,140,140));
        if(mood==3)for(int d=0;d<5;d++){float f=((T*2+d*9)%45)/45.0f;oval(ex+i*s*(0.15f+0.5f*f),ey+s*(0.1f-0.5f*f+f*f),Z,s*0.07f,tear);}
    }
    if(k==gagPiece&&(!gagT||gagT>62)){
        stroke(X-s*0.2f,Y+s*0.3f,X,Y+s*0.27f,Z,ink);stroke(X,Y+s*0.27f,X+s*0.2f,Y+s*0.3f,Z,ink);
    }
    else if(mood==4)stroke(X-s*0.12f,Y+s*0.26f,X+s*0.12f,Y+s*0.28f,Z,ink);
    else if(mood==11){stroke(X-s*0.16f,Y+s*0.32f,X,Y+s*0.22f,Z,ink);stroke(X,Y+s*0.22f,X+s*0.16f,Y+s*0.32f,Z,ink);
        oval(X-s*0.3f,Y+s*(0.08f+((T+k*17)%50)*0.006f),Z,s*0.07f,tear);}
    else if(mood==6)oval(X,Y+s*0.3f,Z,s*0.11f,ink);
    else if(mood==8){
        for(int i=0;i<6;i++){float a=X-s*0.21f+i*s*0.07f,w0=sinf(i*1.7f+T*0.8f)*s*0.035f,w1=sinf((i+1)*1.7f+T*0.8f)*s*0.035f;
            float c0=(i-3)*(i-3)*s*0.012f,c1=(i-2)*(i-2)*s*0.012f;stroke(a,Y+s*0.28f+c0+w0,a+s*0.07f,Y+s*0.28f+c1+w1,Z,ink);}
    }
    else if(mood==7){
        flat(X-s*0.3f,Y+s*0.18f,s*0.6f,s*0.3f,Z,ink); flat(X-s*0.26f,Y+s*0.22f,s*0.52f,s*0.22f,Z,white);
        stroke(X-s*0.26f,Y+s*0.33f,X+s*0.26f,Y+s*0.33f,Z,ink);
        for(int i=-1;i<=1;i++)stroke(X+i*s*0.13f,Y+s*0.22f,X+i*s*0.13f,Y+s*0.44f,Z,ink);
    }
    else if(mood==5){
        for(int i=0;i<6;i++){float a=X-s*0.24f+i*s*0.08f;stroke(a,Y+s*(0.28f+((i+T/3)&1)*0.09f),a+s*0.08f,Y+s*(0.28f+((i+T/3+1)&1)*0.09f),Z,ink);}
        oval(X+s*0.48f,Y-s*0.3f+(T%24)*s*0.008f,Z,s*0.09f,tear);oval(X-s*0.48f,Y-s*0.2f+((T+12)%24)*s*0.008f,Z,s*0.07f,tear);
    }
    else if(mood==3){
        float o=0.36f+0.05f*sinf(T*2.1f);
        oval(X,Y+s*0.45f,Z,s*o,ink); oval(X,Y+s*0.66f,Z,s*0.19f,RGB(235,80,95)); stroke(X,Y+s*0.55f,X,Y+s*0.76f,Z,RGB(170,40,60));
        for(int i=-2;i<=2;i++){oval(X+i*s*0.11f,Y+s*(0.19f+0.02f*i*i),Z,s*0.05f,white);}
        oval(X,Y+s*0.3f,Z,s*0.05f,RGB(235,80,95));
        for(int i=-1;i<=1;i+=2)stroke(X+i*s*0.07f,Y+s*0.08f,X+i*s*0.1f+j*3,Y+s*(0.3f+((T%30)*0.008f)),Z,RGB(200,240,210));
    }
    else if(mood==99){oval(X,Y+s*0.34f,Z,s*0.27f,ink);oval(X,Y+s*0.45f,Z,s*0.14f,RGB(230,80,90));oval(X,Y+s*0.17f,Z,s*0.09f,white);}
    else if(mood==10){
        stroke(X-s*0.13f,Y+s*0.29f,X,Y+s*0.24f,Z,ink);
        stroke(X,Y+s*0.24f,X+s*0.13f,Y+s*0.29f,Z,ink);
    }
    else if(mood==1){oval(X,Y+s*0.27f,Z,s*0.16f,ink);
        oval(X+s*0.46f,Y-s*0.28f+(T%30)*s*0.006f,Z,s*0.08f,tear);}
    else if(mood==2){oval(X,Y+s*0.2f,Z,s*0.19f,ink);flat(X-s*0.2f,Y,s*0.4f,s*0.18f,Z,color(k,100));}
    else{stroke(X-s*0.17f,Y+s*0.16f,X,Y+s*0.29f,Z,ink);stroke(X,Y+s*0.29f,X+s*0.17f,Y+s*0.16f,Z,ink);}
    if(k==gagPiece)drawSock(X,Y,s,Z);
}
static void drawPiece(int k,float x,float y,float s,float z){
    for(int v=0;v<P[k].h;v++){ /* back to front, outer columns first */
        for(int u=0;u<P[k].w;u++)if(P[k].c[v][u]&&x+(u+0.5f)*s<200)cell(k,u,v,x,y,s,z);
        for(int u=P[k].w-1;u>=0;u--)if(P[k].c[v][u]&&x+(u+0.5f)*s>=200)cell(k,u,v,x,y,s,z);
    }
}
static void bleed(int k,float x,float y,float t,float z){
    if(!P[k].part||(T+k*11)%22)return;
    int m=0,ex[64],ey[64],ed[64];
    for(int v=0;v<P[k].h;v++)for(int u=0;u<P[k].w;u++)for(int e=0;e<4;e++)if((P[k].hurt[v][u]&(1<<e))&&m<64){ex[m]=u;ey[m]=v;ed[m++]=e;}
    if(!m)return;
    int i=(T/22+k)%m;
    float dx=ed[i]==0?-0.08f:ed[i]==1?1.08f:0.2f+0.3f*(T%3),dy=ed[i]==2?-0.08f:ed[i]==3?1.08f:0.2f+0.3f*((T/3)%3);
    for(int d=0;d<24;d++)if(!D[d].on){D[d].on=1;D[d].c=color(k,80);D[d].x=x+(ex[i]+dx)*t;D[d].y=y+(ey[i]+dy)*t;D[d].z=z+t*0.2f;D[d].v=0;break;}
}
static void drips(void){
    for(int d=0;d<24;d++)if(D[d].on){
        D[d].v+=0.12f; D[d].z-=D[d].v;
        float floor_=(D[d].x>BX&&D[d].x<BX+BS&&D[d].y>BY&&D[d].y<BY+BS)?0.6f:0.2f;
        if(D[d].z<=floor_){D[d].on=0;stain(D[d].x,D[d].y,floor_,3,D[d].c);}
        else{oval(D[d].x,D[d].y,D[d].z,2.2f,D[d].c);oval(D[d].x,D[d].y,D[d].z+3,1.2f,D[d].c);}
    }
}
static C3D_Tex bgTex;
static const Tex3DS_SubTexture bgSub={800,440,0.0f,1.0f,800.0f/1024,1.0f-440.0f/512};
static void floorAbove(void){
    for(int r=0;r<9;r++)for(int k=-9;k<10;k++){
        float y0=-145-r*92.0f,y1=r?y0+92:-51,f0=1+0.28f*(y0-6)/460,f1=1+0.28f*(y1-6)/460;
        float x0=530+(497+114*k-530)*f0,x1=530+(497+114*(k+1)-530)*f0,x2=530+(497+114*(k+1)-530)*f1,x3=530+(497+114*k-530)*f1;
        #define SX(v) ((v)*0.4213f-23)
        #define SY(v) ((v)*0.4213f+22)
        u32 c=((k-r)&1)?RGB(195,233,208):RGB(208,241,219),ln=RGB(178,220,194);
        C2D_DrawTriangle(SX(x0),SY(y0),c,SX(x1),SY(y0),c,SX(x2),SY(y1)+1,c,0);
        C2D_DrawTriangle(SX(x0),SY(y0),c,SX(x2),SY(y1)+1,c,SX(x3),SY(y1)+1,c,0);
        C2D_DrawLine(SX(x0),SY(y0),ln,SX(x1),SY(y0),ln,1,0); C2D_DrawLine(SX(x0),SY(y0),ln,SX(x3),SY(y1),ln,1,0);
    }
}
static void drawTable(int n){
    float cs=(float)BS/n;
    /* A soft outer shadow and two warm rim bands separate the board from the table. */
    flat(BX-5,BY-4,BS+10,BS+10,-1.2f,C2D_Color32(57,42,39,82));
    flat(BX-3.5f,BY-3.5f,BS+7,BS+7,-0.8f,RGB(127,83,52));
    flat(BX-1.5f,BY-1.5f,BS+3,BS+3,-0.4f,RGB(255,224,169));
    for(int y=0;y<n;y++)for(int x=0;x<n;x++){
        flat(BX+x*cs,BY+y*cs,cs,cs,0,RGB(243,208,150));
        flat(BX+x*cs+0.7f,BY+y*cs+0.7f,cs-1.4f,cs-1.4f,0,RGB(253,237,196));
        flat(BX+x*cs+cs*0.14f,BY+y*cs+cs*0.14f,cs*0.72f,cs*0.72f,0,RGB(255,246,216));
    }
}
/* blender: rises when the board is full and blocks are left over; screen coordinates */
static int blenderShake;
static struct{int spin,n,drink,drunk;float fill,pop,drank;struct{float a,r,h,s;u32 c;}ch[80];}Bl;
static int born; /* frame the level started, for the run-in */
#define RUN_HOLD 40
#define RUN_STEP 5
#define RUN_TIME 180
#define RUN_DROP 260.0f
static int runElapsed(int k){return T-born-RUN_HOLD-(count-1-k)*RUN_STEP;}
static int runLength(void){return RUN_HOLD+RUN_TIME+count*RUN_STEP;}
static float runLeft(int k){float e=runElapsed(k)/(float)RUN_TIME;return e<0?1:e>1?0:1-e;}
/* the camera sits level with the middle of the pack, so it travels down with them */
static float runCamera(void){
    float sum=0;int m=0;
    for(int k=0;k<count;k++)if(!P[k].placed&&!P[k].bin&&!P[k].part){float r=runLeft(k);sum+=r*r*RUN_DROP;m++;}
    return m&&T-born<runLength()?0.92f*sum/m:0;
}
static void box(float x,float y,float w,float h,u32 c){C2D_DrawRectSolid(x,y,0,w,h,c);}
static void trap(float cx,float y0,float w0,float y1,float w1,u32 c){
    C2D_DrawTriangle(cx-w0,y0,c,cx+w0,y0,c,cx+w1,y1,c,0); C2D_DrawTriangle(cx-w0,y0,c,cx+w1,y1,c,cx-w1,y1,c,0);
}
static void blend_in(u32 col){
    Bl.drunk=0; playLong(VO_BLEND); Bl.spin=170; Bl.fill+=0.16f; if(Bl.fill>0.8f)Bl.fill=0.8f;
    for(int i=0;i<24;i++,Bl.n++){
        int q=Bl.n%80; Bl.ch[q].a=i*2.39f; Bl.ch[q].r=0.2f+((i*37)%80)/100.0f; Bl.ch[q].h=((i*53)%100)/100.0f; Bl.ch[q].s=2+(i*7)%5;
        Bl.ch[q].c=(i%4==0)?col:(i%4==1)?C2D_Color32(176,30,40,255):(i%4==2)?C2D_Color32(230,110,120,255):C2D_Color32(248,226,206,255);
    }
}
static void text(const char*str,float x,float y,float sc,u32 c);
static void drawDrink(int age){
    float in=age<45?age/45.0f:1,out=age>145?(age-145)/25.0f:0; in=in*in*(3-2*in);
    float x=361+(200-361)*in+(361-200)*out*in,y=100+(132-100)*in+(100-132)*out;
    float sc=1+1.1f*in-1.1f*out,tip=(age<35?0:age<60?(age-35)/25.0f:1)*(1-out);
    float left=Bl.drank*(1-(age<50?0:age>135?1:(age-50)/85.0f));
    C2D_DrawRectSolid(0,0,0,400,240,C2D_Color32(30,20,30,(int)(90*in*(1-out))));
    C2D_ViewTranslate(x,y); C2D_ViewRotate(-tip*1.9f+((age>50&&age<135&&(age/11)%2)?0.06f:0)); C2D_ViewScale(sc,sc);
    u32 glass=C2D_Color32(215,240,250,150),juice=C2D_Color32(188,18,36,255),metal=C2D_Color32(170,178,190,255),
        glove=C2D_Color32(255,224,196,255),edge=C2D_Color32(190,140,110,255);
    trap(0,-40,32,46,23,glass);
    if(left>0.01f){float top_=46-86*left,w=23+9*(46-top_)/86;trap(0,top_,w-2,44,21,juice);
        for(int i=0;i<7;i++)C2D_DrawCircleSolid(-w*0.7f+i*w*0.23f,top_+6+(i*13)%20,0,2+i%3,C2D_Color32(248,226,206,255));}
    C2D_DrawLine(-32,-40,metal,-23,46,metal,3,0); C2D_DrawLine(32,-40,metal,23,46,metal,3,0); C2D_DrawLine(-32,-40,metal,32,-40,metal,3,0);
    C2D_DrawLine(31,-26,metal,44,-8,metal,6,0); C2D_DrawLine(44,-8,metal,27,16,metal,6,0);
    C2D_DrawLine(52,44,edge,38,-2,edge,20,0); C2D_DrawCircleSolid(39,-4,0,14,edge); C2D_DrawCircleSolid(39,-4,0,12,glove);
    for(int i=0;i<4;i++){C2D_DrawLine(38,-14+i*8,edge,20,-12+i*8,edge,8,0);C2D_DrawLine(38,-14+i*8,glove,21,-12+i*8,glove,6,0);}
    C2D_ViewReset(); C2D_ViewScale(2,2);
    if(age>50&&age<135&&(age-50)%27<16)text("gulp!",250,70+(age/27)%3*14,0.7f,C2D_Color32(255,255,255,255));
    if(age>135&&age<168)text("Ahhh...",240,60,0.85f,C2D_Color32(255,255,255,255));
}
static void drawBlender(int want,u32 col){
    float previous=Bl.pop;
    Bl.pop+=(want-Bl.pop)*0.12f;
    if(want&&previous<0.02f)playLong(VO_DROP);
    if(want&&previous<0.95f&&Bl.pop>=0.95f)blenderShake=15;
    if(Bl.spin==110)blenderShake=12;
    if(Bl.pop<0.02f)return;
    /* Drop the appliance from above, with a small landing bounce. */
    float drop=1-Bl.pop;
    float bounce=Bl.pop>0.9f? -8*sinf((Bl.pop-0.9f)*31.4159f):0;
    float sh=Bl.spin?sinf(T*2.7f)*2:0,cx=361+sh,by=168-drop*300+bounce,top=by-122,bot=by-36;
    u32 dark=RGB(58,62,72),metal=RGB(180,188,200),red=RGB(150,8,24),juice=RGB(188,18,36);
    C2D_DrawEllipseSolid(cx-34,by-7,0,68,16,C2D_Color32(20,70,45,60));
    trap(cx,bot,24,by,31,dark); trap(cx,bot+4,19,bot+9,20,metal);
    C2D_DrawCircleSolid(cx,by-12,0,6,Bl.spin?RGB(255,70,60):metal);
    trap(cx,top,32,bot,23,C2D_Color32(215,240,250,120));                 /* glass */
    if(Bl.fill>0&&!Bl.drink){
        float lv_=bot-(bot-top)*Bl.fill,wl=23+9*(bot-lv_)/(bot-top);
        trap(cx,lv_,wl-2,bot-2,21,juice);
        for(int i=-3;i<=3;i++)C2D_DrawCircleSolid(cx+i*wl*0.26f,lv_+sinf(T*(Bl.spin?0.9f:0.08f)+i*1.6f)*(Bl.spin?6:1.5f),0,wl*0.15f,juice);
        for(int i=0;i<(Bl.n<80?Bl.n:80);i++){
            float a=Bl.ch[i].a+(Bl.spin?T*0.32f:T*0.006f),h=Bl.ch[i].h*(bot-lv_-6),x=cx+cosf(a)*Bl.ch[i].r*(17+6*h/(bot-top)),y=bot-5-h;
            if(Bl.spin)y-=fabsf(sinf(a*1.7f+i))*9;
            C2D_DrawCircleSolid(x,y,0,Bl.ch[i].s,Bl.ch[i].c);
            C2D_DrawTriangle(x-Bl.ch[i].s,y,Bl.ch[i].c,x+Bl.ch[i].s*1.4f,y-Bl.ch[i].s,Bl.ch[i].c,x+1,y+Bl.ch[i].s*1.3f,Bl.ch[i].c,0);
        }
        if(Bl.spin)for(int i=0;i<16;i++){float f=((T*3+i*17)%48)/48.0f,x=cx+((i*29)%48)-24,y=lv_-sinf(f*3.14159f)*(10+(i*11)%34);
            if(y<top+4)y=top+4; C2D_DrawCircleSolid(x,y,0,1.5f+i%3,red); C2D_DrawLine(x,y,red,x,y+f*9,red,1.5f,0);}
    }
    for(int i=0;i<4;i++){float a=(Bl.spin?T*1.3f:0.4f)+i*1.571f; C2D_DrawLine(cx,bot-6,metal,cx+cosf(a)*15,bot-6+sinf(a)*5,metal,3,0);}
    if(Bl.spin>110){ /* the block dropping in, eyes crossed */
        float f=(170-Bl.spin)/60.0f,y=top-30+f*f*(bot-top),r=13*(1-f*0.5f),x=cx+sinf(T*1.4f)*3;
        box(x-r,y-r,r*2,r*2,col);
        for(int i=-1;i<=1;i+=2){float ex=x+i*r*0.45f;u32 k=RGB(30,15,15);
            C2D_DrawLine(ex-3,y-6,k,ex+3,y,k,1.5f,0);C2D_DrawLine(ex+3,y-6,k,ex-3,y,k,1.5f,0);}
        C2D_DrawCircleSolid(x,y+r*0.45f,0,r*0.3f,RGB(30,15,15));
    }
    box(cx-30,top+4,3,(bot-top)-10,C2D_Color32(255,255,255,110));         /* shine and rim */
    C2D_DrawLine(cx-32,top,metal,cx-23,bot,metal,2,0); C2D_DrawLine(cx+32,top,metal,cx+23,bot,metal,2,0);
    C2D_DrawLine(cx+31,top+14,dark,cx+43,top+30,dark,5,0); C2D_DrawLine(cx+43,top+30,dark,cx+27,top+54,dark,5,0);
    if(Bl.spin&&Bl.spin<=110){ trap(cx,top-10,27,top,34,dark); box(cx-9,top-17,18,7,dark);
        for(int i=0;i<9;i++)C2D_DrawCircleSolid(cx+((i*23)%52)-26,top+6+((i*31+T)%50),0,2+i%3,juice); }
    if(Bl.spin)Bl.spin--;
}
/* all placed blocks share one back-to-front pass */
static int lastOpenSpace(void){
    int empty=0;
    for(int y=0;y<n;y++)for(int x=0;x<n;x++)if(at(x,y)<0&&++empty>1)return 0;
    return empty==1;
}
/* Each completed level contributes one colored board to the tower. */
typedef struct {u32 level;u8 size,cells[49];} StackLayer;
static StackLayer *stackLayers;
static size_t stackCount,stackCapacity;
#define STACK_SAVE "sdmc:/blockpuzzle.stack"
#define STACK_HEIGHT 18.0f
#define STACK_X (BX-260.0f)
#define STACK_Y (BY-30.0f)
static int reserveStack(void){
    if(stackCount<stackCapacity)return 1;
    size_t cap=stackCapacity?stackCapacity*2:32;
    StackLayer *p=realloc(stackLayers,cap*sizeof(*p));
    if(!p)return 0;
    stackLayers=p;stackCapacity=cap;return 1;
}
static void readStack(void){
    FILE *f=fopen(STACK_SAVE,"rb");if(!f)return;
    StackLayer layer;
    while(fread(&layer,sizeof layer,1,f)==1){
        if(layer.size<4||layer.size>7||!reserveStack())break;
        stackLayers[stackCount++]=layer;
    }
    fclose(f);
}
static int recordStack(void){
    /* A restart during the transition can revisit the same level. */
    if(stackCount&&stackLayers[stackCount-1].level==(u32)lv)return 1;
    StackLayer layer={0};layer.level=lv;layer.size=n;
    for(int y=0;y<n;y++)for(int x=0;x<n;x++){
        int k=at(x,y);if(k<0)return 0;
        layer.cells[y*7+x]=P[k].col%12;
    }
    if(!reserveStack())return 0;
    stackLayers[stackCount++]=layer;
    FILE *f=fopen(STACK_SAVE,"ab");
    if(f){fwrite(&layer,sizeof layer,1,f);fclose(f);}
    return 1;
}
/* Reject layers outside the top screen after the camera translation. */
static int stackLayerVisible(float x,float y,float z,float cameraX,float cameraY){
    float lowX=1e30f,highX=-1e30f,lowY=1e30f,highY=-1e30f;
    for(int v=0;v<2;v++)for(int u=0;u<2;u++)for(int h=0;h<2;h++){
        Pt p=pj(x+u*BS,y+v*BS,z+h*STACK_HEIGHT);
        float sx=p.x+cameraX,sy=p.y+cameraY;
        if(sx<lowX)lowX=sx;if(sx>highX)highX=sx;
        if(sy<lowY)lowY=sy;if(sy>highY)highY=sy;
    }
    return highX>=-3&&lowX<=403&&highY>=-3&&lowY<=243;
}
static void drawStackLayer(const StackLayer *layer,float x,float y,float z){
    float cellSize=(float)BS/layer->size;
    /* Draw from the back of the board toward its front edge. */
    for(int v=0;v<layer->size;v++)for(int u=0;u<layer->size;u++){
        int col=layer->cells[v*7+u];
        slab(x+u*cellSize,y+v*cellSize,cellSize,cellSize,z,z+STACK_HEIGHT,
             blockColor(col,100),blockColor(col,66),blockColor(col,78));
    }
}
static float stackEase(float t){
    t=fminf(1,fmaxf(0,t));return t*t*(3-2*t);
}
static int transferPiece=-1;
static void drawBoard(int n,int won,int lastOpen){
    float cs=(float)BS/n;
    for(int y=0;y<n;y++){
        for(int x=0;x<n;x++){
            int c=(x<n/2)?x:n-1-(x-n/2), k=at(c,y);
            if(k>=0&&k!=transferPiece)cell(k,c-P[k].x,y-P[k].y,BX+P[k].x*cs,BY+P[k].y*cs,cs,3+lift(k,won));
        }
    }
    for(int k=0;k<count;k++)if(P[k].placed&&k!=transferPiece)drawFace(k,BX+P[k].x*cs,BY+P[k].y*cs,cs,lastOpen?10:9,3+lift(k,won));
}
/* bigger slots when there are fewer blocks */
static int cols(void){return count<=12?3:4;}
static int rows(void){int r=(count+cols()-1)/cols();return r<2?2:r;}
static int slotW(void){return 156/cols();}
static int slotH(void){return 168/rows();}
static int slotX(int k){return 180+(k%cols())*slotW();}
static int slotY(int k){return 36+(k/cols())*slotH();}
/* where screen point (sx,sy) lands on the plane at height z */
static void unpj(float sx,float sy,float z,float*x,float*y){
    sy+=z*0.4f; float w=HI[6]*sx+HI[7]*sy+HI[8];
    *x=(HI[0]*sx+HI[1]*sy+HI[2])/w; *y=(HI[3]*sx+HI[4]*sy+HI[5])/w;
}
static void looseAt(int k,float*x,float*y,float*t){
    int c=count<=12?3:4,r=(count+c-1)/c; if(r<2)r=2;
    float sw=138.0f/c,sh=172.0f/r,a=13.0f;
    for(int i=0;i<count;i++){float q=(sw-9)/P[i].w,p=(sh-9)/(P[i].h*0.82f); if(q<a)a=q; if(p<a)a=p;}
    int row=k/c,in=(row==count/c)?count%c:c;
    float cx=180+sw*(k%c+0.5f+(c-in)*0.5f),cy=38+sh*(row+0.5f),wx,wy; unpj(cx,cy,0,&wx,&wy);
    *t=a/0.7f; *x=wx-P[k].w**t/2; *y=wy-P[k].h**t/2;
}
static int filled(int k,float wx,float wy,float x,float y,float t,int*u,int*v){
    *u=(int)floorf((wx-x)/t); *v=(int)floorf((wy-y)/t);
    return *u>=0&&*v>=0&&*u<P[k].w&&*v<P[k].h&&P[k].c[*v][*u];
}
static void tri(float ax,float ay,float bx,float by,float cx,float cy,u32 c){C2D_DrawTriangle(ax,ay,c,bx,by,c,cx,cy,c,0);}
static void pointer(float x,float y){
    u32 k=RGB(40,25,20),w=RGB(255,255,255);
    tri(x-1,y-2,x-1,y+19,x+15,y+13,k); tri(x+3,y+10,x+9,y+23,x+13,y+20,k);
    tri(x+1,y+2,x+1,y+15,x+11,y+11,w);
}
static float rust; /* 0 = clean, 1 = fully rusted */
static u32 blend(int r,int g,int b,int R,int G,int B){return RGB(r+(int)((R-r)*rust),g+(int)((G-g)*rust),b+(int)((B-b)*rust));}
/* Each tug stretches the seam, then relaxes before the next pull. */
static float easePull(float t){
    t=fminf(1,fmaxf(0,t)); return t*t*(3-2*t);
}
typedef struct {float gap,exposed,strain;} PullState;
static float acceleratePull(float t){
    t=fminf(1,fmaxf(0,t)); return t*t*(0.4f+0.6f*t);
}
static float tugPeak(int n,int tugs){
    return 0.42f*n*(n+1)/(tugs*(tugs+1));
}
static PullState pullState(int frame,int tugs){
    PullState q={0,0,0};
    if(frame<=90)return q;
    if(frame<300){
        float phase=(frame-90)*(float)tugs/210;
        int i=(int)phase; if(i>=tugs)i=tugs-1;
        float f=phase-i,peak=tugPeak(i+1,tugs);
        float start=i?tugPeak(i,tugs)-0.35f*(tugPeak(i,tugs)-tugPeak(i-1,tugs)):0;
        float recoil=0.35f*(peak-tugPeak(i,tugs));
        q.gap=f<0.7f?start+(peak-start)*acceleratePull(f/0.7f):
                     peak-recoil*easePull((f-0.7f)/0.3f);
        q.exposed=fmaxf(tugPeak(i,tugs),f<0.7f?q.gap:peak);
        q.strain=f<0.7f?sinf(1.5707963f*f/0.7f):
                       1-easePull((f-0.7f)/0.3f);
    }else{
        float f=acceleratePull((frame-300)/120.0f);
        float last=tugPeak(tugs,tugs)-0.35f*(tugPeak(tugs,tugs)-tugPeak(tugs-1,tugs));
        q.gap=last+(1-last)*f;
        q.exposed=fmaxf(0.42f,q.gap);
        q.strain=frame>=420?0:sinf(3.14159265f*f);
    }
    q.exposed=fminf(1,q.exposed);
    return q;
}
static int tugCueFrame(int index,int tugs){
    return 90+(int)ceilf((index+0.7f)*210/tugs);
}
/* The tip follows the projected seam. Both blades pivot behind it. */
#define SCIS 1.6f
static void scissorsIcon(Pt tip,Pt ahead,float phase){
    float dx=ahead.x-tip.x,dy=ahead.y-tip.y,m=hypotf(dx,dy);
    if(m<0.001f)return;
    dx/=m;dy/=m;
    float nx=-dy,ny=dx;
    float open=0.035f+0.36f*(1+cosf(phase*3.14159265f))*0.5f;
    float px=tip.x-dx*37*SCIS,py=tip.y-dy*37*SCIS;
    u32 edge=RGB(66,79,97),steel=RGB(202,219,233),shine=RGB(244,250,255);
    u32 handle=RGB(242,91,42),inside=RGB(42,48,59);
    for(int side=-1;side<=1;side+=2){
        float tx=tip.x+nx*side*open*24*SCIS,ty=tip.y+ny*side*open*24*SCIS;
        float ax=px+nx*side*3*SCIS,ay=py+ny*side*3*SCIS;
        tri(tx,ty,ax+nx*side*4*SCIS,ay+ny*side*4*SCIS,px-dx*4*SCIS,py-dy*4*SCIS,edge);
        tri(tx,ty,ax,ay,px-dx*2*SCIS,py-dy*2*SCIS,steel);
        C2D_DrawLine(tx,ty,shine,ax,ay,shine,1.4f*SCIS,0);
        float hx=px+(-dx*23+nx*side*(11+open*20))*SCIS;
        float hy=py+(-dy*23+ny*side*(11+open*20))*SCIS;
        C2D_DrawLine(px,py,edge,hx,hy,edge,6*SCIS,0);
        C2D_DrawLine(px,py,handle,hx,hy,handle,3.5f*SCIS,0);
        C2D_DrawCircleSolid(hx,hy,0,10*SCIS,edge);
        C2D_DrawCircleSolid(hx,hy,0,8.5f*SCIS,handle);
        C2D_DrawCircleSolid(hx,hy,0,5.3f*SCIS,inside);
    }
    C2D_DrawCircleSolid(px,py,0,4.4f*SCIS,edge);
    C2D_DrawCircleSolid(px,py,0,2.4f*SCIS,shine);
}
static int tool=0; /* 0 scissors, 1 cleaver, 2 saw, 3 pull apart */
static const char*toolName[4]={"Scissors","Butcher knife","Saw","Pull apart"};
static void tri2(float ax,float ay,float bx,float by,float cx,float cy,u32 c){C2D_DrawTriangle(ax,ay,c,bx,by,c,cx,cy,c,0);}
/* draw along the cut direction (ux,uy); "u" runs along it, "v" points up off the blade */
static void bar(Pt o,float ux,float uy,float u0,float u1,float v0,float v1,u32 c){
    float nx=uy,ny=-ux; if(ny>0){nx=-nx;ny=-ny;}
    #define BX_(u,v) o.x+ux*(u)+nx*(v), o.y+uy*(u)+ny*(v)
    tri2(BX_(u0,v0),BX_(u1,v0),BX_(u1,v1),c); tri2(BX_(u0,v0),BX_(u1,v1),BX_(u0,v1),c);
}
static void cleaver(Pt tip,float ux,float uy,float down){ /* down: 1 = buried */
    float lift=(1-down)*42; Pt o={tip.x,tip.y-lift,tip.k};
    bar(o,ux,uy,-22,44,-3,36,RGB(70,74,86)); bar(o,ux,uy,-20,42,3,34,RGB(198,204,214));
    bar(o,ux,uy,-20,42,-1,3,RGB(245,248,252)); bar(o,ux,uy,30,36,25,30,RGB(70,74,86));
    bar(o,ux,uy,-62,-22,16,29,RGB(96,52,26)); bar(o,ux,uy,-60,-24,19,26,RGB(150,90,46));
    if(down>0.85f)for(int i=0;i<7;i++)C2D_DrawCircleSolid(tip.x+(i-3)*9,tip.y+((i*7)%11)-5,0,2+i%3,RGB(190,24,40));
}
static void saw(Pt tip,float ux,float uy,float slide){
    Pt o={tip.x+ux*slide,tip.y+uy*slide,tip.k};
    bar(o,ux,uy,-48,58,0,20,RGB(186,192,202)); bar(o,ux,uy,-48,58,15,20,RGB(96,102,116));
    for(int i=-48;i<58;i+=9){float nx=uy,ny=-ux;if(ny>0){nx=-nx;ny=-ny;}
        tri2(o.x+ux*i,o.y+uy*i,o.x+ux*(i+9),o.y+uy*(i+9),o.x+ux*(i+4)-nx*8,o.y+uy*(i+4)-ny*8,RGB(96,102,116));}
    bar(o,ux,uy,-84,-48,-2,30,RGB(120,40,30)); bar(o,ux,uy,-76,-57,6,22,RGB(56,24,20));
}
static void chainsaw(Pt tip,float ux,float uy,float run){
    float j=sinf(run*90)*1.6f; Pt o={tip.x+j,tip.y-j*0.5f,tip.k};
    bar(o,ux,uy,-20,56,0,18,RGB(70,74,84)); C2D_DrawCircleSolid(o.x+ux*56,o.y+uy*56-9,0,9,RGB(70,74,84));
    bar(o,ux,uy,-20,54,4,14,RGB(188,194,204));
    float nx=uy,ny=-ux;if(ny>0){nx=-nx;ny=-ny;}
    for(int i=0;i<11;i++){float u=-18+fmodf(i*7+run*140,76);
        for(int e=0;e<2;e++){float v=e?18:0,d=e?6:-6,uu=e?56-u:u;
            tri2(o.x+ux*uu+nx*v,o.y+uy*uu+ny*v,o.x+ux*(uu+5)+nx*v,o.y+uy*(uu+5)+ny*v,o.x+ux*(uu+3)+nx*(v+d),o.y+uy*(uu+3)+ny*(v+d),RGB(40,42,50));}}
    bar(o,ux,uy,-62,-18,-4,30,RGB(235,122,30)); bar(o,ux,uy,-56,-26,30,38,RGB(40,42,50)); bar(o,ux,uy,-52,-30,6,18,RGB(150,70,20));
    for(int i=0;i<4;i++)C2D_DrawCircleSolid(o.x-ux*(68+i*9),o.y-uy*(68+i*9)-10-i*7,0,4+i*2,C2D_Color32(120,120,130,110-i*22));
}
static void laser(Pt tip,float run){
    float x=tip.x+34,y=tip.y-70,w=5+sinf(run*40)*1.5f;
    C2D_DrawLine(x,y,C2D_Color32(255,40,40,90),tip.x,tip.y,C2D_Color32(255,40,40,90),w*2.2f,0);
    C2D_DrawLine(x,y,RGB(255,60,50),tip.x,tip.y,RGB(255,60,50),w,0); C2D_DrawLine(x,y,RGB(255,230,220),tip.x,tip.y,RGB(255,230,220),1.5f,0);
    C2D_DrawCircleSolid(tip.x,tip.y,0,w+3,C2D_Color32(255,180,60,190)); C2D_DrawCircleSolid(tip.x,tip.y,0,3,RGB(255,255,230));
    for(int i=0;i<8;i++){float a=i*0.8f+run*13,r=8+fmodf(run*90+i*11,22);
        C2D_DrawLine(tip.x+cosf(a)*r,tip.y+sinf(a)*r,RGB(255,220,80),tip.x+cosf(a)*(r+5),tip.y+sinf(a)*(r+5),RGB(255,220,80),1.5f,0);}
    for(int i=0;i<3;i++)C2D_DrawCircleSolid(tip.x-6+i*7,tip.y-14-fmodf(run*50+i*9,26),0,4,C2D_Color32(90,90,100,100));
    C2D_DrawCircleSolid(x,y,0,13,RGB(70,74,86)); C2D_DrawCircleSolid(x,y,0,8,RGB(190,196,208)); C2D_DrawCircleSolid(x-4,y+7,0,4,RGB(255,60,50));
    C2D_DrawLine(x,y,RGB(70,74,86),x+26,y-22,RGB(70,74,86),7,0);
}
static void pizzaCutter(Pt tip,float ux,float uy,float run){
    float x=tip.x,y=tip.y-15;
    C2D_DrawCircleSolid(x,y,0,23,RGB(96,102,116)); C2D_DrawCircleSolid(x,y,0,20,RGB(204,210,220));
    for(int i=0;i<3;i++){float a=run*9+i*2.094f;C2D_DrawLine(x,y,RGB(160,168,182),x+cosf(a)*17,y+sinf(a)*17,RGB(160,168,182),2,0);}
    C2D_DrawLine(x,y,RGB(70,74,86),x-ux*30,y-uy*30-26,RGB(70,74,86),6,0);
    C2D_DrawLine(x-ux*30,y-uy*30-26,RGB(200,45,50),x-ux*56,y-uy*56-44,RGB(200,45,50),13,0);
    C2D_DrawCircleSolid(x,y,0,5,RGB(70,74,86));
}
static void pullArrow(Pt p,float dx,float dy,u32 col){
    float m=hypotf(dx,dy); if(m<0.01f)return;
    dx/=m; dy/=m;
    float tx=p.x+dx*18,ty=p.y+dy*18;
    C2D_DrawLine(p.x,p.y,col,tx-dx*5,ty-dy*5,col,2.5f,0);
    tri(tx,ty,tx-dx*8-dy*5,ty-dy*8+dx*5,
        tx-dx*8+dy*5,ty-dy*8-dx*5,col);
}
static void pullGuide(const Piece*p,int seam,float x,float y,float size,
                      float progress,float gap){
    int vert=seam<p->w-1,a=vert?seam+1:seam-(p->w-1)+1;
    float dist=seamDistance(p,seam,progress)*size;
    float cx=vert?x+a*size:x+dist,cy=vert?y+p->h*size-dist:y+a*size;
    float off=size*0.25f+gap;
    Pt l=pj(cx-(vert?off:0),cy-(vert?0:off),ZT+size*0.45f);
    Pt r=pj(cx+(vert?off:0),cy+(vert?0:off),ZT+size*0.45f);
    Pt mid=pj(cx,cy,ZT+size*0.45f);
    pullArrow(l,l.x-mid.x,l.y-mid.y,RGB(255,230,100));
    pullArrow(r,r.x-mid.x,r.y-mid.y,RGB(255,230,100));
}
static void glow(int a){ /* red vignette */
    u32 r=C2D_Color32(170,10,30,a),z=C2D_Color32(170,10,30,0);
    C2D_DrawRectangle(0,0,0,110,240,r,z,r,z); C2D_DrawRectangle(290,0,0,110,240,z,r,z,r);
    C2D_DrawRectangle(0,0,0,400,70,r,r,z,z); C2D_DrawRectangle(0,170,0,400,70,z,z,r,r);
}
static void sparkle(float x,float y,float r){
    u32 w=RGB(255,250,220); tri(x-r,y,x,y-r/4,x+r,y,w);tri(x-r,y,x,y+r/4,x+r,y,w);tri(x,y-r,x-r/4,y,x,y+r,w);tri(x,y-r,x+r/4,y,x,y+r,w);
}
static struct{float x,y,vx,vy,r;int life;}G[70]; static int ng;
static struct{float x,y,r;int life;}Lz[14]; static int nl;
static void gush(float x,float y,int m){
    for(int i=0;i<m;i++,ng++){float a=ng*2.39f,v=1.5f+(ng%7)*0.7f;
        G[ng%70].x=x;G[ng%70].y=y;G[ng%70].vx=cosf(a)*v;G[ng%70].vy=sinf(a)*v-3;G[ng%70].r=2+ng%5;G[ng%70].life=55+ng%25;}
    for(int i=0;i<0;i++,nl++){Lz[nl%14].x=(nl*137)%390+5;Lz[nl%14].y=(nl*89)%170+10;Lz[nl%14].r=8+nl%11;Lz[nl%14].life=90;}
}
static void gore(u32 c){
    for(int i=0;i<70;i++)if(G[i].life){
        if(G[i].life>18){G[i].x+=G[i].vx;G[i].y+=G[i].vy;G[i].vy+=0.3f;if(G[i].y>225){G[i].y=225;G[i].vy*=-0.3f;G[i].vx*=0.6f;}}
        G[i].life--; C2D_DrawCircleSolid(G[i].x,G[i].y,0,G[i].r,c);
        C2D_DrawCircleSolid(G[i].x-G[i].r*0.3f,G[i].y-G[i].r*0.3f,0,G[i].r*0.3f,C2D_Color32(255,255,255,190));
    }
    for(int i=0;i<14;i++)if(Lz[i].life){
        float run=(90-Lz[i].life)*0.6f,r=Lz[i].r; Lz[i].life--;
        C2D_DrawCircleSolid(Lz[i].x,Lz[i].y,0,r,c);
        for(int j=0;j<6;j++)C2D_DrawCircleSolid(Lz[i].x+cosf(j*1.1f+i)*r*1.3f,Lz[i].y+sinf(j*1.1f+i)*r*1.3f,0,r*0.25f,c);
        C2D_DrawLine(Lz[i].x,Lz[i].y,c,Lz[i].x,Lz[i].y+r+run,c,r*0.45f,0); C2D_DrawCircleSolid(Lz[i].x,Lz[i].y+r+run,0,r*0.3f,c);
    }
}
/* The block is pulled apart with strands stretching across the seam. */
static int offSide(Piece*p,int vert,int at_){
    int a=0,b=0; for(int v=0;v<p->h;v++)for(int u=0;u<p->w;u++)if(p->c[v][u]){if((vert?u:v)>=at_)b++;else a++;}
    return b<=a;
}
static float wound; /* 0..1 of the seam already cut */
static void openWound(int k,int vert,int a,float x,float y,float s){
    Piece*p=&P[k]; int cells=vert?p->h:p->w; float len=cells*s,done=len*wound,z=ZT+s*0.29f;
    static const float wid[5]={0.27f,0.22f,0.18f,0.045f,0.02f};
    u32 col[5]={color(k,55),RGB(248,232,200),RGB(150,66,44),RGB(118,42,30),RGB(90,26,22)};
    for(int l=0;l<5;l++)for(int i=0;i<24;i++){
        float q0=done*i/24,q1=done*(i+1)/24,t=(done-q0)/(s*0.8f); if(t>1)t=1;
        int c=(int)(((q0+q1)/2)/s); if(vert)c=cells-1-c; if(c<0||c>=cells)continue;
        int u=vert?a:c,v=vert?c:a; if(!p->c[v][u]||!p->c[v-!vert][u-vert])continue;
        float w=s*wid[l]*(0.25f+0.75f*t);
        if(vert)flat(x+a*s-w,y+len-q1,2*w,q1-q0+0.5f,z,col[l]); else flat(x+q0,y+a*s-w,q1-q0+0.5f,2*w,z,col[l]);
    }
    for(int i=0;i<cells*9;i++){ /* crumbs, seeds and the white rings */
        float q=(i+0.5f)*s/9; if(q>done-s*0.2f)break;
        int c=i/9; if(vert)c=cells-1-c; int u=vert?a:c,v=vert?c:a; if(!p->c[v][u]||!p->c[v-!vert][u-vert])continue;
        float off=(((i*37)%21)-10)*s*0.014f,X=vert?x+a*s+off:x+q,Y=vert?y+len-q:y+a*s+off;
        if(i%4==1){oval(X,Y,z,s*0.075f,RGB(250,238,214));oval(X,Y,z,s*0.033f,RGB(175,60,50));}
        else oval(X,Y,z,s*(0.018f+(i%3)*0.012f),(i&1)?RGB(218,128,92):RGB(244,208,130));
    }
}
/* Join the two moving cut edges in world space. */
static Pt bridgePoint(float x,float y,float z,float d){
    float ax=x,ay=y,az=z,bx=x,by=y,bz=z;
    peelPoint(&ax,&ay,&az,0);peelPoint(&bx,&by,&bz,1);
    float t=Wp.gap>0?fminf(1,fmaxf(0,0.5f+d/(2*Wp.gap))):0.5f;
    return pj(ax+(bx-ax)*t,ay+(by-ay)*t,az+(bz-az)*t);
}
static Pt interiorPoint(int vert,float x,float y,float s,int at_,float q,float d,float z){
    return bridgePoint(vert?x+at_*s:x+q,vert?y+q:y+at_*s,z,d);
}
static void exposedInterior(Piece*p,int seam,int vert,int at_,float x,float y,float s,float gap){
    if(gap<0.2f||wound<=0)return;
    int span=seamSpan(p,seam);
    float done=wound*span*s,z=ZT+s*0.22f*thick+0.15f;
    const u32 shades[4]={RGB(126,43,43),RGB(194,83,76),RGB(231,136,112),RGB(246,182,145)};
    for(int j=0;j<span;j++){
        if(!seamEdge(p,seam,j))continue;
        float end=fminf(s,done-j*s);
        if(end<=0)continue;
        for(int i=0;i<12;i++){
            float q0=j*s+end*i/12,q1=j*s+end*(i+1)/12;
            /* The middle opens gradually as the fibres stretch. */
            float split=fminf(0.62f,fmaxf(0,(gap/s-0.22f)*0.55f));
            float h0=split*(0.72f+0.25f*sinf(q0/s*15.0f));
            float h1=split*(0.72f+0.25f*sinf(q1/s*15.0f));
            if(vert){q0=p->h*s-q0;q1=p->h*s-q1;}
            for(int side=-1;side<=1;side+=2){
                for(int band=0;band<4;band++){
                    float a=band/4.0f,b=(band+1)/4.0f;
                    float d00=side*gap*(1-a*(1-h0)),d01=side*gap*(1-b*(1-h0));
                    float d10=side*gap*(1-a*(1-h1)),d11=side*gap*(1-b*(1-h1));
                    quad(interiorPoint(vert,x,y,s,at_,q0,d00,z),
                         interiorPoint(vert,x,y,s,at_,q1,d10,z),
                         interiorPoint(vert,x,y,s,at_,q1,d11,z),
                         interiorPoint(vert,x,y,s,at_,q0,d01,z),shades[band]);
                }
            }
        }
    }
}
/* Reveal the core on both moving halves, including a narrow top bevel
   that stays visible when the camera cannot see the vertical wall. */
static void splitFaces(int k,int seam,int vert,int at_,float x,float y,float s,float gap){
    if(wound<=0||gap<=0)return;
    Piece*p=&P[k];
    int span=seamSpan(p,seam);
    float done=wound*span*s,h=s*0.22f*thick;
    for(int j=0;j<span;j++){
        if(!seamEdge(p,seam,j))continue;
        float len=fminf(s,done-j*s);
        if(len<=0)continue;
        float q0=vert?p->h*s-j*s:j*s;
        float q1=vert?q0-len:q0+len;
        for(int side=-1;side<=1;side+=2){
            float ax=vert?x+at_*s:x+q0,ay=vert?y+q0:y+at_*s;
            float bx=vert?ax:x+q1,by=vert?y+q1:ay;
            Wp.on=1;Wp.half=side>0;
            inside(k,ax,ay,bx,by,ZT,h,k+j);
            /* A broad inset makes the core readable from the overhead
               camera. The thin outer border preserves the colored shell. */
            float z=ZT+h+0.35f;
            const float widths[4]={0.035f,0.10f,0.26f,0.35f};
            const u32 cols[4]={RGB(138,54,69),RGB(236,124,113),
                               RGB(255,194,155),RGB(245,155,130)};
            for(int layer=0;layer<4;layer++){
                float inner=layer?widths[layer-1]*s:0,outer=widths[layer]*s;
                float offset=side<0?-outer:inner,extent=outer-inner;
                if(vert){
                    float lo=fminf(ay,by);
                    flat(ax+offset,lo,extent,len,z,cols[layer]);
                }else flat(ax,ay+offset,len,extent,z,cols[layer]);
            }
            /* Fine fibres are drawn on the exposed surface itself. */
            for(int f=0;f<5;f++){
                float along=(f+0.5f)*len/5.0f;
                float inset=side*(0.12f+0.035f*((f*7+j*3)%5))*s;
                float size=fminf(len*0.12f,s*0.055f);
                if(vert){
                    float yy=fminf(ay,by)+along;
                    flat(ax+inset-size*0.5f,yy,size,size*0.7f,z+0.12f,RGB(255,224,184));
                }else{
                    float xx=ax+along;
                    flat(xx,ay+inset-size*0.5f,size*0.7f,size,z+0.12f,RGB(255,224,184));
                }
            }
            Wp.on=0;
        }
    }
}
/* The unopened part of the seam retains its outer shell. */
static void intactSeam(int k,int seam,int vert,int at_,float x,float y,float s,float gap){
    if(gap<=0)return;
    Piece*p=&P[k]; int span=seamSpan(p,seam);
    float done=wound*span*s,z=ZT+s*0.22f*thick+0.1f;
    for(int j=0;j<span;j++){
        if(!seamEdge(p,seam,j))continue;
        float begin=fminf(s,fmaxf(0,done-j*s));
        if(begin>=s)continue;
        float q0=j*s+begin,q1=(j+1)*s;
        if(vert){q0=p->h*s-q0;q1=p->h*s-q1;}
        quad(interiorPoint(vert,x,y,s,at_,q0,-gap,z),
             interiorPoint(vert,x,y,s,at_,q1,-gap,z),
             interiorPoint(vert,x,y,s,at_,q1,gap,z),
             interiorPoint(vert,x,y,s,at_,q0,gap,z),color(k,100));
    }
}
static void onBoard(int k,int seam,float x,float y,float s,float g,int mood,int showStains){
    Piece*p=&P[k]; int vert=seam<p->w-1,at_=vert?seam+1:seam-(p->w-1)+1;
    Wp.vert=vert; Wp.cell=s; Wp.start=vert?y+p->h*s:x; Wp.done=wound*(vert?p->h:p->w)*s;
    Wp.gap=g; Wp.rise=0; Wp.full=wound>=0.999f?fminf(1,g/8):0;
    for(int half=0;half<2;half++){
        Wp.half=half; Wp.on=1;
        for(int v=0;v<p->h;v++)for(int u=0;u<p->w;u++)
            if(p->c[v][u]&&((vert?u:v)>=at_)==half)cell(k,u,v,x,y,s,ZT);
        Wp.on=0;
    }
    intactSeam(k,seam,vert,at_,x,y,s,g);
    splitFaces(k,seam,vert,at_,x,y,s,g);
    if(wound>0)for(int i=0;i<(vert?p->h:p->w)*11;i++){
        int c=i/11,u=vert?at_:c,v=vert?c:at_;
        if(!p->c[v][u]||!p->c[v-!vert][u-vert])continue;
        float q=(i+0.5f)*s/11;
        float travel=vert?p->h*s-q:q;
        float f=fminf(1,fmaxf(0,(wound*(vert?p->h:p->w)*s-travel)/s));
        if(f<0.02f)continue;
        float a=vert?x+at_*s:x+q,b=vert?y+q:y+at_*s,op=Wp.gap;
        float slant=(((i*29)%13)-6)*s*0.03f,sag=(((i*17)%9)-4)*s*0.035f*f,w=(0.7f+(i*7)%3*0.35f)*(1.15f-f*0.35f);
        u32 col=(i%3==0)?RGB(255,218,177):(i%3==1)?RGB(238,145,122):RGB(178,72,81);
        float z=ZT+s*(0.12f+((i*11)%7)*0.04f),za=z;
        int snapped=op*2>s*(0.45f+((i*13)%8)*0.09f);
        Pt last=bridgePoint(a,b,za,-op);
        for(int j=1;j<=8;j++){
            float t=j/8.0f,bend=4*t*(1-t),sh=(slant*(2*t-1))+sag*bend;
            Pt n=bridgePoint(a+(vert?0:sh),b+(vert?sh:0),z-bend*s*0.12f*f,(2*t-1)*op);
            float wj=w*(1-0.6f*bend);
            if(!snapped||j<=2||j>=7)C2D_DrawLine(last.x,last.y,col,n.x,n.y,col,wj<0.5f?0.5f:wj,0);
            last=n;
        }
    }
    if(g>0&&showStains)for(int i=0;i<10;i++){ /* drips pooling under the gap */
        float a=x+(vert?at_*s:i*p->w*s/10),b=y+(vert?i*p->h*s/10:at_*s);
        oval(a+((i*37)%11-5),b+((i*53)%9-4),1,(1+i%3)*(g<14?g/14:1)*2.5f,color(k,80));
    }

    int bu=0,bv=0; faceCell(k,&bu,&bv);
    Wp.half=(vert?bu:bv)>=at_; Wp.on=1;
    drawFace(k,x,y,s,mood,ZT+s*0.28f*(thick-1));
    Wp.on=0;
}
static C2D_TextBuf tb;
static void text(const char*str,float x,float y,float sc,u32 c){
    C2D_Text t; C2D_TextBufClear(tb); C2D_TextParse(&t,tb,str); C2D_TextOptimize(&t);
    C2D_DrawText(&t,C2D_WithColor,x,y,0,sc,sc,c);
}
static int menuSel=3; /* 3 = next level, 2 = restart */
static void pill(float x,float y,float w,float h,float r,u32 c){
    C2D_DrawRectSolid(x+r,y,0,w-2*r,h,c);C2D_DrawRectSolid(x,y+r,0,w,h-2*r,c);
    C2D_DrawCircleSolid(x+r,y+r,0,r,c);C2D_DrawCircleSolid(x+w-r,y+r,0,r,c);
    C2D_DrawCircleSolid(x+r,y+h-r,0,r,c);C2D_DrawCircleSolid(x+w-r,y+h-r,0,r,c);
}
static void centred(const char*str,float cx,float y,float sc,u32 c){
    C2D_Text t;float w=0,h=0;C2D_TextBufClear(tb);C2D_TextParse(&t,tb,str);C2D_TextOptimize(&t);
    C2D_TextGetDimensions(&t,sc,sc,&w,&h);C2D_DrawText(&t,C2D_WithColor,cx-w/2,y,0,sc,sc,c);
}
static void clearedCard(float cx,int level){
    char b[24];
    pill(cx-108,41,216,156,14,C2D_Color32(40,30,20,45));
    pill(cx-110,36,220,158,14,RGB(232,208,170)); pill(cx-108,37,216,153,13,RGB(255,249,240));
    snprintf(b,sizeof b,"Level %d",level); centred(b,cx,47,0.45f,RGB(182,124,80));
    centred("Level cleared",cx,62,0.75f,RGB(56,42,34));
    if(menuSel==3)pill(cx-101,105,202,40,11,RGB(150,60,40)); else pill(cx-98,108,196,34,9,RGB(190,80,55));
    pill(cx-98,108,196,30,9,RGB(240,125,92));
    centred("Next level",cx,115,0.55f,RGB(255,255,255));
    if(menuSel==2)pill(cx-101,145,202,40,11,RGB(170,120,75)); else pill(cx-98,148,196,34,9,RGB(228,208,176));
    pill(cx-97,149,194,29,8,RGB(255,255,255));
    centred("Restart",cx,155,0.55f,RGB(134,92,62));
}
static int choiceAt(int x,int y){
    if(x<62||x>258)return 0;
    if(y>=105&&y<145)return 3;
    if(y>=146&&y<186)return 2;
    return 0;
}
static void hud(int left){
    u32 bar=RGB(253,243,226),ink=RGB(62,40,30),brown=RGB(150,80,40); char b[48];
    C2D_DrawRectSolid(0,220,0,400,20,bar);
    snprintf(b,sizeof b,"Level %d",lv+1); text(b,7,223,0.42f,brown);
    snprintf(b,sizeof b,"Score: %d",bodiesCut); text(b,62,223,0.42f,RGB(170,40,40));
    text(!left?"Pulling apart...  B: skip":left==2?"Draw a line. A: Cut  B: cancel.":solved()?(Bl.pop>0.5f?"Blend the leftovers.":"Level complete!"):left<0?"Drag blocks to fill the board.":"Point at a block, press X: Cut.",134,223,0.36f,ink);
    if(left&&cuts>0){snprintf(b,sizeof b,cuts==1?"1 cut left":"%d cuts left",cuts);text(b,330,223,0.42f,RGB(200,60,40));}
}
#include "bg_bin.h"
static int startupFailure(const char *message){
    consoleInit(GFX_TOP,NULL);
    printf("Puzzle Blocks\n\nGraphics startup failed.\n%s\n\nPress START to exit.\n",message);
    while(aptMainLoop()){
        hidScanInput();if(hidKeysDown()&KEY_START)break;
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    gfxExit();return 1;
}
#include "tower.h"
/* ---- title menu: a simulated player really plays a level, out of focus, behind the title ---- */
static const signed char DEMO_C[5][5][2]={{{0,0},{1,0},{2,0},{0,1},{-1,0}},{{3,0},{3,1},{3,2},{2,1},{-1,0}},
    {{0,2},{1,2},{1,1},{-1,0},{-1,0}},{{2,2},{0,3},{1,3},{2,3},{3,3}},{{0,0},{1,0},{1,1},{-1,0},{-1,0}}};
static int demoX[5],demoY[5];
static void demoLoad(void){ /* the pieces of one solvable 4x4 level, plus a spare */
    memset(P,0,sizeof(Piece)*5); n=4; count=5;
    for(int i=0;i<5;i++){
        int mx=9,my=9;
        for(int j=0;j<5&&DEMO_C[i][j][0]>=0;j++){if(DEMO_C[i][j][0]<mx)mx=DEMO_C[i][j][0];if(DEMO_C[i][j][1]<my)my=DEMO_C[i][j][1];}
        for(int j=0;j<5&&DEMO_C[i][j][0]>=0;j++){
            int x=DEMO_C[i][j][0]-mx,y=DEMO_C[i][j][1]-my;P[i].c[y][x]=1;
            if(x+1>P[i].w)P[i].w=x+1;if(y+1>P[i].h)P[i].h=y+1;
        }
        demoX[i]=mx;demoY[i]=my;P[i].col=i*2+(i>2);
    }
}
static void demoScene(int t,int leaving){
    float cs=(float)BS/4;int cyc=t%560,carried=-1;float cx=250,cy=200;
    T=t; drawTable(4);
    for(int i=0;i<5;i++){ /* pick up, carry, drop: one block after another, then start over */
        float lx,ly,ls;looseAt(i,&lx,&ly,&ls);
        float e=i<4?(cyc-40-i*100)/70.0f:0; e=e<0?0:e>1?1:e;
        if(cyc>500)e*=fmaxf(0,1-(cyc-500)/50.0f);
        float q=e*e*(3-2*e),bx=BX+demoX[i]*cs,by=BY+demoY[i]*cs;
        float x=lx+(bx-lx)*q,y=ly+(by-ly)*q,sz=ls+(cs-ls)*q,z=3+sinf(q*3.14159f)*30;
        if(leaving){float f=leaving/50.0f,an=i*1.26f+0.4f;x+=cosf(an)*f*f*520;y+=sinf(an)*f*f*520;z+=sinf(f*3.14159f)*40;}
        int moving=!leaving&&e>0&&e<1&&cyc<=500;
        if(moving){carried=i;Pt h=pj(x+sz*P[i].w*0.5f,y+sz*P[i].h*0.5f,z+8);cx=h.x;cy=h.y;}
        emoHeld=carried;
        int landed=!leaving&&e>=1;
        P[i].placed=landed;P[i].x=demoX[i];P[i].y=demoY[i];
        drawPiece(i,x,y,sz,z);drawFace(i,x,y,sz,landed?2:9,z);
        P[i].placed=0;
    }
    if(!leaving)pointer(cx,cy);
    emoHeld=-1;
}
/* returns 0 if the player leaves */
static int titleMenu(C3D_RenderTarget*top,C3D_RenderTarget*low){
    int t=0,leaving=0,started=0,keepT=T;
    static C3D_Tex soft; static const Tex3DS_SubTexture sub={200,120,0.0f,1.0f,200.0f/256,1.0f-120.0f/128};
    C3D_RenderTarget*small=NULL;
    if(C3D_TexInitVRAM(&soft,256,128,GPU_RGBA8)){
        C3D_TexSetFilter(&soft,GPU_LINEAR,GPU_LINEAR);
        small=C3D_RenderTargetCreateFromTex(&soft,GPU_TEXFACE_2D,0,-1);
    }
    demoLoad();
    int result=0;
    while(aptMainLoop()){
        hidScanInput();u32 down=hidKeysDown();
        if(down&KEY_START)break;
        int play=(down&KEY_A)!=0;
        if(down&KEY_TOUCH){touchPosition tp;hidTouchRead(&tp);if(tp.px>=80&&tp.px<=240&&tp.py>=70&&tp.py<=130)play=1;}
        if(play&&!leaving&&t>10){leaving=1;speak(0,VO_GASP,1);}
        if(leaving&&++leaving>50){result=1;break;}
        t++;
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        if(small){ /* draw the game small, then stretch it back up: that is the blur */
            C2D_TargetClear(small,RGB(196,232,206));C2D_SceneBegin(small);C2D_ViewReset();C2D_ViewScale(0.5f,0.5f);
            demoScene(t,leaving);
        }
        C2D_TargetClear(top,RGB(196,232,206));C2D_SceneBegin(top);C2D_ViewReset();C2D_ViewScale(2,2);
        if(small){
            C2D_Image im={&soft,&sub};C2D_DrawImageAt(im,0,0,0,NULL,2,2);
            static const int o[4][2]={{-2,0},{2,0},{0,-2},{0,2}};
            for(int i=0;i<4;i++){C2D_ImageTint tint;C2D_AlphaImageTint(&tint,1.0f/(i+2));C2D_DrawImageAt(im,o[i][0],o[i][1],0,&tint,2,2);}
        }else demoScene(t,leaving);
        if(!leaving){centred("PuzzleBlock",202,22,1.3f,C2D_Color32(70,35,20,170));centred("PuzzleBlock",200,20,1.3f,RGB(255,250,240));}
        char b[40];snprintf(b,sizeof b,"Score: %d",bodiesCut);
        C2D_DrawRectSolid(0,220,0,400,20,RGB(253,243,226));centred(b,200,223,0.45f,RGB(170,40,40));
        C2D_TargetClear(low,RGB(196,232,206));C2D_SceneBegin(low);C2D_ViewReset();C2D_ViewScale(2,2);
        pill(80,73,160,56,14,RGB(190,80,55));pill(80,70,160,52,14,RGB(240,125,92));
        centred("Play",160,80,1.0f,RGB(255,255,255));
        C3D_FrameEnd(0);
        if(!started&&t>=2){started=1;soundInit();}
        emotions(-1,0,0,t);
    }
    if(small){C3D_RenderTargetDelete(small);C3D_TexDelete(&soft);}
    T=keepT;
    return result;
}
int main(void){
    gfxInitDefault();
    if(!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE))return startupFailure("3D initialization failed.");
    if(!C2D_Init(2*C2D_DEFAULT_MAX_OBJECTS)){
        C3D_Fini();return startupFailure("2D initialization failed.");
    }
    C2D_Prepare();
    /* Restore the supersampled render targets and display transfer scaling. */
    C3D_RenderTarget*bot=C3D_RenderTargetCreate(480,800,GPU_RB_RGBA8,GPU_RB_DEPTH16);
    C3D_RenderTarget*bottom=C3D_RenderTargetCreate(480,640,GPU_RB_RGBA8,GPU_RB_DEPTH16);
    if(!bot||!bottom){
        if(bot)C3D_RenderTargetDelete(bot);
        if(bottom)C3D_RenderTargetDelete(bottom);
        C2D_Fini();C3D_Fini();return startupFailure("Screen allocation failed.");
    }
    C3D_RenderTargetSetOutput(bot,GFX_TOP,GFX_LEFT,GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8)|GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_XY));
    C3D_RenderTargetSetOutput(bottom,GFX_BOTTOM,GFX_LEFT,GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8)|GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_XY));
    int tugCount=2, nextTugCue=0, skipPull=0,cutStyle=0,snipsPlayed=0;
    int held=-1,gu=0,gv=0,dirty=1,cutting=0,seam=0,anim=0,first=0,lx=0,ly=0,nextLevelAt=-1;
    float px=200,py=120;
    int lineDrawing=0,lineReady=0,lineCandidate=-1;
    bool spinTouch=false;
    float previewAngle=0; u64 spinClock=0;
    float lineX=0,lineY=0;
    aptHook(&lifecycleHook,handleLifecycle,NULL); tb=C2D_TextBufNew(256);
    if(!tb){
        aptUnhook(&lifecycleHook);C3D_RenderTargetDelete(bot);C3D_RenderTargetDelete(bottom);
        C2D_Fini();C3D_Fini();return startupFailure("Text allocation failed.");
    }
    bool bgReady=C3D_TexInit(&bgTex,1024,512,GPU_RGB565);
    if(bgReady){
        C3D_TexUpload(&bgTex,bg_bin);C3D_TexSetFilter(&bgTex,GPU_LINEAR,GPU_LINEAR);C3D_TexFlush(&bgTex);
    }
    u32 lastCol=0;
    FILE*f=fopen(SAVE,"r"); if(f){if(fscanf(f,"%d",&first)!=1)first=0;fclose(f);}
    load(first);readStack();
    {FILE*cf=fopen(CUTS_FILE,"r");if(cf){if(fscanf(cf,"%d",&bodiesCut)!=1)bodiesCut=0;fclose(cf);}}
    int stackStart=-1,stackRecorded=0;
    /* 0 playing, 1 choosing, 2 restarting, 3 clearing for proceed, 4 stacking. */
    int completion=0,feedCursor=0,feedFrame=0,menuTouch=0,menuInside=0,audioStarted=0;
    int playing=titleMenu(bot,bottom);
    if(playing){load(first);born=T;audioStarted=1;} /* the demo used the board: deal the real level */
    while(playing&&aptMainLoop()){
        hidScanInput(); u32 down=hidKeysDown(),keys=hidKeysHeld();
        if(gagT)down=0;
        u32 menuDown=down;
        if(completion==1){
            int choice=0;
            if(menuDown&(KEY_DUP|KEY_DDOWN|KEY_CPAD_UP|KEY_CPAD_DOWN))menuSel=5-menuSel;
            if(menuDown&KEY_A)choice=menuSel;
            else if(menuDown&KEY_B)choice=2;
            if(keys&KEY_TOUCH){
                touchPosition tap;hidTouchRead(&tap);
                int target=choiceAt(tap.px,tap.py);
                if(menuDown&KEY_TOUCH)menuTouch=target;
                menuInside=menuTouch&&target==menuTouch;
            }else{
                /* Activate only when the finger is released over the same button. */
                if(menuTouch&&menuInside&&!choice)choice=menuTouch;
                menuTouch=menuInside=0;
            }
            if(choice){
                completion=choice==2?5:6;menuSel=3;feedCursor=0;feedFrame=0;transferPiece=-1;
                menuTouch=menuInside=0;
            }
        }else menuTouch=menuInside=0;
        if(stackStart>=0||(completion&&completion<5)){down=0;keys=0;}
        if(completion>=5)down&=~(KEY_X|KEY_Y|KEY_SELECT);
        if(!cutting&&!anim&&(down&KEY_X)&&(keys&KEY_R)){
            if(keys&KEY_L)switchAudio();
            else scream(1);
            down&=~KEY_X;
            dirty=1;
        }
        /* mouse: circle pad, D-pad, or the touch screen used as a trackpad */
        circlePosition c; hidCircleRead(&c);
        if(abs(c.dx)>15)px+=c.dx/32.0f;
        if(abs(c.dy)>15)py-=c.dy/32.0f;
        px+=((keys&KEY_DRIGHT)?2:0)-((keys&KEY_DLEFT)?2:0);
        py+=((keys&KEY_DDOWN)?2:0)-((keys&KEY_DUP)?2:0);
        if(keys&KEY_TOUCH){touchPosition t;hidTouchRead(&t);
            if(!cutting&&!(down&KEY_TOUCH)){px+=(t.px-lx)*1.5f;py+=(t.py-ly)*1.5f;}
            lx=t.px;ly=t.py;}
        px=px<0?0:px>398?398:px; py=py<0?0:py>236?236:py;
        u64 resetNow=osGetTime();
        bool resetLevel=false;
        bool noticeVisible=resetNoticeUntil>resetNow;
        if(down&&noticeVisible)resetNoticeUntil=0;
        if(down&KEY_Y){
            resetHoldStart=resetNow;
            if(!noticeVisible)resetNoticeUntil=resetNow+RESET_NOTICE_MS;
            resetLatched=false;
        }
        if(!(keys&KEY_Y)){
            if(resetHoldStart&&!resetLatched&&resetNoticeUntil)resetNoticeUntil=resetNow+RESET_NOTICE_MS;
            resetHoldStart=0;
            resetLatched=false;
        }else if(resetHoldStart&&!resetLatched&&resetNow-resetHoldStart>=RESET_HOLD_MS){
            resetLevel=true;
            resetLatched=true;
            resetHoldStart=resetNoticeUntil=0;
        }
        if(resetLevel){ /* no instant reset: every block goes to the blender by hand, then the level restarts */
            if(!finalScreamPlaying())stopScream();
            held=-1;cutting=anim=0;gagT=0;lineDrawing=lineReady=0;lineCandidate=-1;nextLevelAt=-1;transferPiece=-1;
            completion=5;born=T-9999;dirty=1;
        }
        if(T-born<runLength()){if(down&KEY_A)born=T-999;down&=~(KEY_A|KEY_X);}
        float cs=(float)BS/n,wx,wy;
        /* what is under the mouse */
        int hover=-1,hu=0,hv=0;
        if(held<0&&!cutting){
            unpj(px,py,3+cs*0.28f,&wx,&wy);
            int bx=(int)floorf((wx-BX)/cs),by=(int)floorf((wy-BY)/cs);
            if(bx>=0&&by>=0&&bx<n&&by<n&&(hover=at(bx,by))>=0){hu=bx-P[hover].x;hv=by-P[hover].y;}
            unpj(px,py,3,&wx,&wy);
            for(int k=0;k<count&&hover<0;k++)if(!P[k].placed&&!P[k].bin){
                float x,y,t;looseAt(k,&x,&y,&t);
                if(filled(k,wx,wy,x,y,t,&hu,&hv))hover=k;
            }
        }
        int tx=0,ty=0;
        if(held>=0){unpj(px,py,18,&wx,&wy);tx=(int)floorf((wx-BX)/cs)-gu;ty=(int)floorf((wy-BY)/cs)-gv;}
        /* Spin only the bottom-screen view. The puzzle and its cut coordinates
           stay in their original orientation on the top screen. */
        if(!(keys&KEY_TOUCH))spinTouch=false;
        if(cutting&&(down&KEY_TOUCH)&&ly>=200&&(lx<80||lx>=240))
            spinTouch=true;
        u64 spinNow=osGetTime();
        float spinDt=spinClock&&spinNow>=spinClock?fminf(0.05f,(spinNow-spinClock)*0.001f):0;
        spinClock=spinNow;
        int spinDir=0;
        if(cutting){
            if((keys&KEY_L)||(spinTouch&&lx<80))spinDir--;
            if((keys&KEY_R)||(spinTouch&&lx>=240))spinDir++;
            if(spinDir){
                previewAngle=fmodf(previewAngle+spinDir*spinDt*3.0f,6.2831853f);
                if(lineDrawing){lineDrawing=0;lineCandidate=-1;}
            }
        }else{previewAngle=0;spinTouch=false;}
        static bool dial=false; static float dialLast=0;
        if(!(keys&KEY_TOUCH)||!cutting||anim)dial=false;
        if(dial){
            float a_=atan2f(ly-120.0f,lx-160.0f),da=a_-dialLast;
            if(da>3.14159f)da-=6.2831853f; if(da<-3.14159f)da+=6.2831853f;
            previewAngle=fmodf(previewAngle+da,6.2831853f); dialLast=a_;
        }
        /* Lift the selected piece above the centre of the puzzle board. */
        float bs=0,ox=0,oy=0;
        if(cutting){
            Piece*p=&P[cutting-1]; bs=(BS-16.0f)/(p->w>p->h?p->w:p->h);
            ox=BX+(BS-p->w*bs)*0.5f; oy=BY+(BS-p->h*bs)*0.5f;
            if(!anim){
                if(((keys&KEY_TOUCH)&&!spinTouch&&!dial)||lineDrawing==1){
                    /* Undo the preview rotation when mapping a touch to the
                       original block cut grid. */
                    Pt center=pj(ox+p->w*bs*0.5f,oy+p->h*bs*0.5f,ZT+bs*0.28f);
                    float dx=(lx*1.25f-200)/1.65f;
                    float dy=((ly-24.0f)/0.8f-120)/1.65f;
                    float c=cosf(previewAngle),sn=sinf(previewAngle);
                    unpj(center.x+c*dx+sn*dy,center.y-sn*dx+c*dy,ZT+bs*0.28f,&wx,&wy);
                }else unpj(px,py,ZT+bs*0.28f,&wx,&wy);
                if((down&KEY_TOUCH)&&!spinTouch){
                    int onBlock=0;float m_=bs*0.25f;
                    for(int v=0;v<p->h;v++)for(int u=0;u<p->w;u++)if(p->c[v][u]&&wx>=ox+u*bs-m_&&wx<=ox+(u+1)*bs+m_&&wy>=oy+v*bs-m_&&wy<=oy+(v+1)*bs+m_)onBlock=1;
                    if(!onBlock){dial=true;dialLast=atan2f(ly-120.0f,lx-160.0f);}
                }
                int touchStart=(down&KEY_TOUCH)!=0&&!spinTouch&&!dial;
                int padStart=(down&KEY_A)&&!lineReady;
                if(!lineDrawing&&(touchStart||padStart)&&
                   wx>=ox-bs*0.25f&&wx<=ox+p->w*bs+bs*0.25f&&
                   wy>=oy-bs*0.25f&&wy<=oy+p->h*bs+bs*0.25f){
                    lineDrawing=touchStart?1:2; lineX=wx;lineY=wy;lineCandidate=-1;trN=0;lineReady=0;
                }
                if(lineDrawing){
                    lineCandidate=drawnSeam(p,lineX,lineY,wx,wy,ox,oy,bs);
                    if(trN<96&&(!trN||hypotf(wx-trX[trN-1],wy-trY[trN-1])>5)){trX[trN]=wx;trY[trN]=wy;trN++;}
                    int heldDraw=lineDrawing==1?(keys&KEY_TOUCH):(keys&KEY_A);
                    if(!heldDraw){
                        if(lineCandidate>=0){seam=lineCandidate;lineReady=1;speak(0,VO_PLACE,1.6f);}
                        lineDrawing=0;lineCandidate=-1;
                    }
                }
            }
        }
        if(gagT){
            if(!cutting)gagT=0;
            else if(++gagT>100){gagT=0;anim=1;}
            if(gagT==68)speak(0,VO_GASP,0.6f);
        }
        gagPiece=cutting&&(gagT||anim)?cutting-1:-1;
        if(anim){
            if((down&KEY_B)&&anim<420)skipPull=1;
            if(skipPull&&anim>=90+(420+tugCount-1)/tugCount&&anim<420)anim=420;
            /* The scissors close twice, once at the end of each pass. */
            if(cutStyle&&!skipPull){
                float stroke_=fminf(2,fmaxf(0,(anim-90)/165.0f))*5;
                while(snipsPlayed<10&&stroke_>=snipsPlayed+0.7f){
                    if(cutStyle==1)playSnip(); else if(cutStyle==2)speak(0,VO_PLACE,0.55f); else speak(0,VO_SNIP,cutStyle==4?0.35f:cutStyle==5?2.0f:cutStyle==6?0.75f:0.45f);
                    snipsPlayed++;}
            }
            /* Cue each tug when the block reaches maximum tension. */
            if(!cutStyle&&nextTugCue<tugCount&&anim>=tugCueFrame(nextTugCue,tugCount)&&anim<300){
                speak(0,nextTugCue?VO_MOAN:VO_GASP,0.8f); nextTugCue++;
            }
            
            if(anim>80&&anim<470&&anim%14==0)
                for(int i=0;i<(anim>420?5:1);i++)stain(BX+20+((anim*37+i*61)%104),BY+BS/2+((anim*17+i*43)%70),3.3f,3+(anim+i)%5,color(cutting-1,80));
            
            if(anim==422){Pt m=pj(BX+BS/2,BY+BS/2,ZT);gush(m.x,m.y,56);}
            if(!cutStyle&&anim>=200&&anim<420&&anim%22==0){Pt m=pj(BX+BS/2,BY+BS/2,ZT);gush(m.x,m.y,5+(anim-200)/30);}
            if(++anim>540){
                int k=cutting-1;
                int before=count;
                if(cut(k,seam)){if(cuts>0)cuts--;bodiesCut++;{FILE*cf=fopen(CUTS_FILE,"w");if(cf){fprintf(cf,"%d",bodiesCut);fclose(cf);}}sadMask|=1u<<k;for(int i=before;i<count;i++)sadMask|=1u<<i;for(int i=0;i<count;i++)if(!P[i].placed&&P[i].part)land[i]=14;}
                anim=cutting=0;dirty=1;
            }
        }else if(cutting){
            if(down&(KEY_B|KEY_X)){cutting=0;lineDrawing=lineReady=0;lineCandidate=-1;}
            else if((down&KEY_A)&&lineReady&&!lineDrawing&&seamEdgeCount(&P[cutting-1],seam)>0){ /* mark shared edges */
                Piece*p=&P[cutting-1]; int vert=seam<p->w-1,a=vert?seam+1:seam-(p->w-1)+1;
                for(int i=0;i<(vert?p->h:p->w);i++){
                    int u=vert?a:i,v=vert?i:a,u0=u-vert,v0=v-!vert;
                    if(p->c[v][u]&&p->c[v0][u0]){p->hurt[v][u]|=vert?1:4;p->hurt[v0][u0]|=vert?2:8;}
                }
                tugCount=2;
                {static u32 rr=7; rr=(rr^(u32)svcGetSystemTick())*1664525u+1013904223u;
                    tool=(tool+1+(rr>>16)%6)%7; cutStyle=tool==3?0:tool<3?tool+1:tool;}
                nextTugCue=0; skipPull=0; snipsPlayed=0; gagT=1;
            }
        }else{
            if(completion==6&&hover>=0&&P[hover].placed)hover=-1;
            if(down&KEY_A){
                if(held>=0&&Bl.pop>0.8f&&hypotf(px-361,py-100)<46){
                    if(Bl.spin<=(completion>=5?90:0)){P[held].bin=1;blend_in(color(held,100));held=-1;dirty=1;}
                }
                else if(held>=0){
                    if(fits(held,tx,ty)){P[held].placed=1;P[held].x=tx;P[held].y=ty;land[held]=16;held=-1;dirty=1;}
                    else if(tx+gu<0||ty+gv<0||tx+gu>=n||ty+gv>=n){sadMask|=1u<<held;held=-1;dirty=1;}
                }else if(hover>=0){held=hover;gu=hu;gv=hv;P[held].placed=0;dirty=1;}
            }
            if((down&KEY_B)&&held>=0){sadMask|=1u<<held;held=-1;dirty=1;}
            if((down&KEY_X)&&hover>=0&&!P[hover].placed&&P[hover].w+P[hover].h>2){cutting=hover+1;seam=0;lineDrawing=lineReady=0;lineCandidate=-1;}
        }
        dirty=0;
        T++;
        /* The entrance jog lasts 150 frames per block. Limit overlapping
           steps when several blocks are on screen together. */
        if(!cutting&&T-stepLast>=5){
            for(int k=0;k<count;k++){
                int elapsed=runElapsed(k);
                if(!P[k].placed&&!P[k].bin&&!P[k].part&&elapsed>0&&elapsed<RUN_TIME&&
                   (elapsed+3*k)%12==0){
                    playStep((T/12+k)%STEP_VARIANTS);stepLast=T;break;
                }
            }
        }
        /* Prompt as soon as the board is solved. Feed blocks into the blender
           automatically after either choice. Restart feeds the board too. */
        if(!completion&&stackStart<0&&solved()&&!cutting&&Bl.spin==0){
            if(nextLevelAt<0)nextLevelAt=T+24;
            else if(T>=nextLevelAt){completion=1;nextLevelAt=-1;}
        }else if(!completion&&stackStart<0)nextLevelAt=-1;
        if(completion>=4&&held<0&&Bl.spin==0&&Bl.fill>0&&!Bl.drunk){
            int left=0; for(int k=0;k<count;k++)if(!P[k].bin&&!P[k].placed)left++;
            if(completion==5)for(int k=0;k<count;k++)if(P[k].placed)left++;
            if(!left||completion==4){
                if(!Bl.drink){playLong(VO_DRINK);Bl.drank=Bl.fill;}
                if(++Bl.drink==172)playLong(VO_YUM);
                if(Bl.drink>320){Bl.drink=0;Bl.drunk=1;Bl.fill=0;}
            }
        }
        if(completion==5&&held<0&&Bl.spin==0&&!(Bl.fill>0&&!Bl.drunk)){
            int left=0; for(int k=0;k<count;k++)if(!P[k].bin)left++;
            if(!left){
                load(lv);held=-1;cutting=anim=0;lineDrawing=lineReady=0;lineCandidate=-1;completion=0;nextLevelAt=-1;
                memset(land,0,sizeof land);memset(Q,0,sizeof Q);memset(D,0,sizeof D);
                memset(G,0,sizeof G);memset(Lz,0,sizeof Lz);memset(&Bl,0,sizeof Bl);born=T;ns=0;dirty=1;
            }
        }
        if(completion==6&&held<0&&Bl.spin==0&&!(Bl.fill>0&&!Bl.drunk)){
            int left=0; for(int k=0;k<count;k++)if(!P[k].bin&&!P[k].placed)left++;
            if(!left)completion=4;
        }
        if(completion==2||completion==3){
            if(transferPiece<0){
                while(feedCursor<count&&(P[feedCursor].bin||
                      (completion==3&&P[feedCursor].placed)))feedCursor++;
                if(feedCursor<count){transferPiece=feedCursor;feedFrame=0;}
                else if(Bl.spin==0){
                    if(completion==2){
                        load(lv);held=-1;cutting=anim=0;lineDrawing=lineReady=0;
                        lineCandidate=-1;completion=0;nextLevelAt=-1;
                        memset(land,0,sizeof land);memset(Q,0,sizeof Q);memset(D,0,sizeof D);
                        memset(G,0,sizeof G);memset(Lz,0,sizeof Lz);memset(&Bl,0,sizeof Bl);
                        born=T;ns=0;dirty=1;
                    }else completion=4;
                }
            }else if(++feedFrame>=34){
                int k=transferPiece;
                blend_in(color(k,100));P[k].bin=1;P[k].placed=0;
                transferPiece=-1;feedCursor=k+1;feedFrame=0;
            }
        }
        if(completion==4&&Bl.spin==0&&stackStart<0&&!(Bl.fill>0&&!Bl.drunk)){
            stackRecorded=recordStack();stackStart=T;completion=0;
        }
        if(stackStart>=0&&T-stackStart>30&&T-stackStart<TOWER_FRAMES&&(hidKeysDown()&KEY_A))stackStart=T-TOWER_FRAMES;
        if(stackStart>=0&&T-stackStart>=TOWER_FRAMES){
            load(lv+1);held=-1;cutting=anim=0;lineDrawing=lineReady=0;lineCandidate=-1;
            stackStart=-1;stackRecorded=0;
            memset(land,0,sizeof land);memset(Q,0,sizeof Q);memset(D,0,sizeof D);
            memset(G,0,sizeof G);memset(Lz,0,sizeof Lz);memset(&Bl,0,sizeof Bl);
            born=T;ns=0;dirty=1;
        }
        float stackTravel=0,stackFollow=0,stackZ=0,stackX=BX,stackY=BY;
        if(stackStart>=0){
            int age=T-stackStart;
            stackTravel=stackEase(age/110.0f);
            stackFollow=age<145?1:1-stackEase((age-145)/60.0f);
            size_t height=stackRecorded?stackCount:1;
            stackZ=STACK_HEIGHT*height*stackTravel;
            stackX=BX+(STACK_X-BX)*stackTravel;
            stackY=BY+(STACK_Y-BY)*stackTravel;
        }
        rust=ns/55.0f>1?1:ns/55.0f;
        float shakeX=blenderShake?sinf(T*2.7f)*blenderShake*0.34f:0;
        float shakeY=blenderShake?cosf(T*3.1f)*blenderShake*0.26f:0;
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        /* The bottom display is a dedicated view of the selected block. */
        for(int screen=0;screen<2;screen++){
        C3D_RenderTarget*target=screen?bottom:bot;
        C2D_TargetClear(target,screen?RGB(201,230,207):RGB(196,230,240));
        C2D_SceneBegin(target); C2D_ViewReset();
        if(screen&&resetNoticeUntil>resetNow){
            /* This notice takes priority over the cut preview while Y is held
               or its reminder is flashing. */
            C2D_ViewScale(2,2);
            C2D_DrawRectSolid(0,0,0,320,240,RGB(145,24,24));
            text("Restart level",85,65,0.9f,RGB(255,242,220));
            text("Hold Y for 3 seconds",65,108,0.75f,RGB(255,255,255));
            float progress=resetHoldStart?fminf(1,(float)(resetNow-resetHoldStart)/RESET_HOLD_MS):0;
            C2D_DrawRectSolid(40,155,0,240,10,RGB(60,45,48));
            if(progress>0)C2D_DrawRectSolid(40,155,0,240*progress,10,RGB(255,210,80));
            continue;
        }
        if(screen&&completion==1){
            C2D_ViewScale(2,2);
            box(0,0,320,240,RGB(176,196,172));
            clearedCard(160,lv+1);
            continue;
        }
        if(screen&&!cutting){
            /* Mark this target as drawn so the black frame is transferred
               to GFX_BOTTOM even when the preview has just closed. */
            C2D_ViewScale(2,2);
            C2D_DrawRectSolid(0,0,0,320,240,RGB(201,230,207)); /* same green as the menu */
            continue;
        }
        if(screen){C2D_ViewScale(1.6f,1.6f);C2D_ViewTranslate(0,30);}
        else {C2D_ViewScale(2,2);C2D_ViewTranslate(shakeX,shakeY);
            if(cutting&&(gagT||anim)){
                float z_=gagT?fminf(1,gagT/60.0f):anim>490?fmaxf(0,(540-anim)/50.0f):1; z_=z_*z_*(3-2*z_);
                Piece*f_=&P[cutting-1]; Pt c_=pj(ox+f_->w*bs*0.5f,oy+f_->h*bs*0.5f,ZT+bs*0.3f);
                float sc_=1+0.75f*z_,hw=200/sc_,hh=120/sc_;
                float cx_=200+(c_.x-200)*z_,cy_=120+(c_.y-20*z_-120)*z_;
                cx_=fminf(400-hw,fmaxf(hw,cx_)); cy_=fminf(240-hh,fmaxf(hh,cy_));
                C2D_ViewTranslate(200,120); C2D_ViewScale(sc_,sc_); C2D_ViewTranslate(-cx_,-cy_);
            }
        }
        if(!screen&&stackStart>=0&&stackRecorded){towerScene(T-stackStart);continue;}
        if(screen&&cutting){
            Piece*focus=&P[cutting-1];
            Pt center=pj(ox+focus->w*bs*0.5f,oy+focus->h*bs*0.5f,ZT+bs*0.28f);
            C2D_ViewTranslate(200,120);
            C2D_ViewScale(1.65f,1.65f);
            C2D_ViewRotate(previewAngle);
            C2D_ViewTranslate(-center.x,-center.y);
        }
        int won=solved(),lastOpen=lastOpenSpace();
        if(!screen){
        float cam=runCamera();
        if(cam>0.5f){C2D_ViewTranslate(0,cam);floorAbove();}
        C2D_Image background={&bgTex,&bgSub};
        if(bgReady)C2D_DrawImageAt(background,0,0,0,NULL,0.5f,0.5f);
        /* The board frame is part of the background artwork. Keep the map
           aligned with it while blocks enter or a cut is in progress. */
        float stackCameraX=0,stackCameraY=0;
        if(stackStart>=0){
            Pt focus=pj(stackX+BS*0.5f,stackY+BS*0.5f,stackZ+STACK_HEIGHT);
            stackCameraX=(200-focus.x)*stackTravel*stackFollow;
            stackCameraY=(105-focus.y)*stackTravel*stackFollow;
        }
        drawTable(n);
        if(stackStart>=0){
            /* Follow the tower independently of the fixed map and board. */
            C3D_Mtx stackView;C2D_ViewSave(&stackView);
            C2D_ViewTranslate(stackCameraX,stackCameraY);
            /* Only draw layers near the followed height, even for tall towers. */
            int near=(int)(stackZ/STACK_HEIGHT);
            int lo=near>55?near-55:0, hi=near+55;
            if(hi>(int)stackCount-1)hi=(int)stackCount-1;
            for(int j=lo;j<hi;j++){
                float z=(j+1)*STACK_HEIGHT;
                if(stackLayerVisible(STACK_X,STACK_Y,z,stackCameraX,stackCameraY))
                    drawStackLayer(&stackLayers[j],STACK_X,STACK_Y,z);
            }
            if(stackRecorded&&stackCount)
                drawStackLayer(&stackLayers[stackCount-1],stackX,stackY,stackZ);
            C2D_ViewRestore(&stackView);
        }
        for(int i=0;i<(ns<160?ns:160);i++){
            oval(St[i].x,St[i].y,St[i].z,St[i].r,St[i].c);
            oval(St[i].x+St[i].r*0.8f,St[i].y+St[i].r*0.3f,St[i].z,St[i].r*0.35f,St[i].c);
        }
        int extra=0; for(int k=0;k<count;k++)if(!P[k].placed&&!P[k].bin)extra=1;
        if(!cutting&&stackStart<0)drawBlender((completion==5||completion==6||completion==2||completion==3||completion==4)||(won&&(extra||Bl.spin>0)),held>=0?color(held,100):lastCol);
        if(held>=0)lastCol=color(held,100);
        if(cutting){Piece *focus=&P[cutting-1];Pt look=pj(ox+focus->w*bs*0.5f,oy+focus->h*bs*0.5f,ZT);fearLookX=look.x;fearLookY=look.y;}
        if(stackStart<0)drawBoard(n,won,lastOpen);
        for(int k=0;k<count;k++){
            if((cutting&&anim)||k==held||k==transferPiece||P[k].placed||P[k].bin||k==cutting-1)continue;
            float x,y,t;looseAt(k,&x,&y,&t);
            float z=(P[k].part?0:(sinf(T*0.08f+k*1.7f)+1)*0.6f)+land[k]+(k==hover?7:0);
            float e=1-runLeft(k);
            if(e<1&&!P[k].part){
                /* Run down from above, in the block's own column. */
                Pt center=pj(x+P[k].w*t*0.5f,y+P[k].h*t*0.5f,0);
                float wx,wy,remaining=1-e;
                unpj(center.x,center.y-remaining*remaining*RUN_DROP,0,&wx,&wy);
                x=wx-P[k].w*t*0.5f;y=wy-P[k].h*t*0.5f;
                z+=e>0?fabsf(sinf(T*0.22f+k))*9:0;
            }
            for(int v=0;v<P[k].h;v++)for(int u=0;u<P[k].w;u++)if(P[k].c[v][u]){
                flat(x+u*t-1,y+v*t+4,t+5,t+4,-0.7f,C2D_Color32(20,60,40,14));
                flat(x+u*t+1,y+v*t+5,t+2,t+2,-0.6f,C2D_Color32(20,60,40,20));
                flat(x+u*t+3,y+v*t+4,t,t,-0.5f,C2D_Color32(20,60,40,28));
                if(k==hover)flat(x+u*t-2.5f,y+v*t-2.5f,t+5,t+5,z,RGB(255,255,255)); /* outline */
            }
            drawPiece(k,x,y,t,z); drawFace(k,x,y,t,lastOpen?10:9,z); bleed(k,x,y,t,z);
        }
        if(hover>=0&&P[hover].placed){ /* outline the block on the board */
            for(int v=0;v<P[hover].h;v++)for(int u=0;u<P[hover].w;u++)if(P[hover].c[v][u])
                flat(BX+(P[hover].x+u)*cs,BY+(P[hover].y+v)*cs,cs,cs,3+cs*0.3f,C2D_Color32(255,255,255,70));
        }
        if(transferPiece>=0){
            int k=transferPiece;float x,y,t;
            if(P[k].placed){x=BX+P[k].x*cs;y=BY+P[k].y*cs;t=cs;}
            else looseAt(k,&x,&y,&t);
            float f=stackEase(feedFrame/34.0f);
            Pt start=pj(x+P[k].w*t*0.5f,y+P[k].h*t*0.5f,3);
            float sx=start.x+(361-start.x)*f;
            float sy=start.y+(18-start.y)*f-45*4*f*(1-f);
            float scale=t*(1-0.78f*f),cx,cy;
            unpj(sx,sy,3,&cx,&cy);
            cx-=P[k].w*scale*0.5f;cy-=P[k].h*scale*0.5f;
            drawPiece(k,cx,cy,scale,3);drawFace(k,cx,cy,scale,10,3);
        }
        if(held>=0){
            unpj(px,py,18,&wx,&wy); float x=wx-(gu+0.5f)*cs,y=wy-(gv+0.5f)*cs;
            u32 sh=fits(held,tx,ty)?C2D_Color32(60,30,20,70):C2D_Color32(220,30,30,70);
            for(int v=0;v<P[held].h;v++)for(int u=0;u<P[held].w;u++)if(P[held].c[v][u]&&tx+u>=0&&ty+v>=0&&tx+u<n&&ty+v<n)flat(BX+(tx+u)*cs,BY+(ty+v)*cs,cs,cs,3.5f,sh);
            float hz=18+sinf(T*0.18f)*3; drawPiece(held,x,y,cs,hz); drawFace(held,x,y,cs,lastOpen?10:9,hz); bleed(held,x,y,cs,hz);
        }
        if(!cutting)for(int k=0;k<count;k++)if(P[k].placed&&k!=transferPiece)bleed(k,BX+P[k].x*cs,BY+P[k].y*cs,cs,3);
        drips();
        }
        if(cutting){
            Piece*p=&P[cutting-1]; int vert=seam<p->w-1,a=vert?seam+1:seam-(p->w-1)+1;
            float t=fminf(1,fmaxf(0,(anim-90)/330.0f));
            PullState pull=pullState(anim,tugCount);
            if(cutStyle&&anim){
                float pass=fminf(2,fmaxf(0,(anim-90)/165.0f));
                float stroke_=pass*5,whole=floorf(stroke_),part=fminf(1,(stroke_-whole)/0.7f);
                float eased=part*part*(3-2*part);
                float f=fminf(1,(whole+eased)*0.1f);
                pull.exposed=f;pull.gap=pass>=2?1:0;pull.strain=0;
            }
            float progress=pull.gap, strain=pull.strain;
            float g=anim>=420?fminf(30,24+(anim-420)*0.22f):
                    t>0?fminf(24,24*progress+4*strain):0;
            int mood=anim>=90?3:10;
            /* Recoil can relax the gap, but exposed edges stay exposed. */
            float exposed=pull.exposed;
            wound=exposed<=0?0:exposed>=1?1:seamDistance(p,seam,exposed)/seamSpan(p,seam);
            thick=anim?1.9f:1;
            /* Only the selected block rises. The table and board stay put. */
            if(!screen){
                float csLift=anim?fminf(1,anim/70.0f):1;
                projectionLift=32*csLift*csLift*(3-2*csLift);
            }
            if(!screen&&(tool==1)&&(anim||gagT)){
                float x0=ox-18,y0=oy-18,w_=p->w*bs+36,h_=p->h*bs+36;
                flat(x0+4,y0+7,w_,h_,3.6f,C2D_Color32(40,20,10,80));
                flat(x0,y0,w_,h_,3.8f,RGB(150,96,50)); flat(x0+4,y0+4,w_-8,h_-8,3.9f,RGB(206,152,92));
                for(int i=1;i<9;i++)flat(x0+6,y0+i*h_/9,w_-12,1.5f,4,RGB(182,128,72));
                oval(x0+w_-11,y0+11,4.1f,4,RGB(96,58,30));
            }
            onBoard(cutting-1,seam,ox,oy,bs,g,mood,!screen);
            if(cutStyle&&anim>=90&&anim<=420){
                float dist=seamDistance(p,seam,pull.exposed)*bs;
                float sx=vert?ox+a*bs:ox+dist;
                float sy=vert?oy+p->h*bs-dist:oy+a*bs;
                float z=ZT+bs*0.418f+1;
                Pt tip=pj(sx,sy,z);
                Pt ahead=pj(sx+(vert?0:1),sy+(vert?-1:0),z);
                float stroke_=fminf(10,(anim-90)/33.0f),fr=stroke_-floorf(stroke_);
                float phase=stroke_>=10?1:fr<0.7f?fr/0.7f:1-(fr-0.7f)/0.3f; /* 1 = shut */
                /* the cut point sits just ahead of the pivot, where real blades meet */
                float dx=ahead.x-tip.x,dy=ahead.y-tip.y,m=hypotf(dx,dy);
                if(m>0.001f){float push=0.55f*37*SCIS/m;tip.x+=dx*push;tip.y+=dy*push;ahead.x+=dx*push;ahead.y+=dy*push;}
                {
                    static int lastStroke=-1; Pt at_=pj(sx,sy,z); u32 juice=color(cutting-1,82);
                    if(!screen){
                        if((int)stroke_!=lastStroke){lastStroke=(int)stroke_;
                            gush(at_.x,at_.y,cutStyle==2?16:cutStyle==1?9:4);
                            for(int i=0;i<(cutStyle==2?7:3);i++)stain(sx+((anim*31+i*47)%61)-30,sy+((anim*19+i*29)%61)-30,3.4f,3+(i*5+anim)%5,juice);}
                        if((cutStyle==3||cutStyle==4)&&anim%(cutStyle==4?3:5)==0)gush(at_.x,at_.y,cutStyle==4?4:3);          /* the saw sprays all the time */
                        for(int i=0;i<14;i++){float f=((anim*3+i*9)%42)/42.0f,an=i*0.45f-3.14159f;  /* spurts */
                            float reach=cutStyle==2?62:44;
                            C2D_DrawCircleSolid(at_.x+cosf(an)*reach*f,at_.y+sinf(an)*reach*f+46*f*f,0,3.2f*(1-f)+0.6f,juice);}
                    }
                }
                if(cutStyle==1)scissorsIcon(tip,ahead,phase);
                else{
                    float ux=ahead.x-tip.x,uy=ahead.y-tip.y,len_=hypotf(ux,uy);if(len_<0.001f){ux=1;uy=0;len_=1;}
                    ux/=len_;uy/=len_; Pt cutAt=pj(sx,sy,z);
                    if(cutStyle==2)cleaver(cutAt,ux,uy,stroke_>=10?1:phase);
                    else if(cutStyle==3)saw(cutAt,ux,uy,sinf(stroke_*6.2831853f)*20);
                    else if(cutStyle==4)chainsaw(cutAt,ux,uy,anim/60.0f);
                    else if(cutStyle==5)laser(cutAt,anim/60.0f);
                    else pizzaCutter(cutAt,ux,uy,anim/60.0f);
                }

            }
            if(screen&&!anim){
                /* Outline only the exposed perimeter of the preview block. */
                u32 outline=RGB(95,226,255);
                float z=ZT+bs*0.22f+0.6f;
                for(int v=0;v<p->h;v++)for(int u=0;u<p->w;u++)if(p->c[v][u]){
                    float x=ox+u*bs,y=oy+v*bs;
                    if(!v||!p->c[v-1][u])stroke(x,y,x+bs,y,z,outline);
                    if(v+1==p->h||!p->c[v+1][u])stroke(x,y+bs,x+bs,y+bs,z,outline);
                    if(!u||!p->c[v][u-1])stroke(x,y,x,y+bs,z,outline);
                    if(u+1==p->w||!p->c[v][u+1])stroke(x+bs,y,x+bs,y+bs,z,outline);
                }
            }
            thick=1;
            float zz=ZT+bs*(anim?0.418f:0.22f)+0.8f,len=(vert?p->h:p->w)*bs;
            /* dots follow the stroke; once let go, it settles into the yellow line */
            if(!anim&&lineDrawing)for(int i=0;i<trN;i++){oval(trX[i],trY[i],zz,3.2f,RGB(60,30,20));oval(trX[i],trY[i],zz+0.2f,2.1f,RGB(255,255,255));}
            if(!anim&&!lineDrawing&&lineReady){
                int shown=lineDrawing?lineCandidate:seam;
                if(shown>=0){
                    int vertical=shown<p->w-1;
                    int at_=vertical?shown+1:shown-(p->w-1)+1;
                    for(int j=0;j<seamSpan(p,shown);j++)if(seamEdge(p,shown,j)){
                        int cell_=vertical?p->h-1-j:j;
                        float q0=cell_*bs,q1=(cell_+1)*bs;
                        if(vertical)stroke(ox+at_*bs,oy+q0,ox+at_*bs,oy+q1,zz,RGB(255,229,65));
                        else stroke(ox+q0,oy+at_*bs,ox+q1,oy+at_*bs,zz,RGB(255,229,65));
                    }
                }
            }
            if(screen&&anim>100&&anim<500){
                /* Airborne droplets only. Each expires before reaching a
                   surface, so the preview never accumulates stains. */
                for(int i=0;i<18;i++){
                    float age=fmodf((anim-100)+i*7,42.0f)/42.0f;
                    if(age>0.8f)continue;
                    float q=(i+0.5f)*len/18.0f;
                    Pt origin=pj(vert?ox+a*bs:ox+q,vert?oy+q:oy+a*bs,zz);
                    float dx=cosf(i*2.4f)*age*13,dy=-age*8+age*age*34;
                    C2D_DrawCircleSolid(origin.x+dx,origin.y+dy,0,
                        (1-age)*2.1f+0.5f,color(cutting-1,80));
                }
            }
            if(!screen&&anim>420)for(int i=0;i<44;i++){ /* splash */
                float t=(anim-420)*0.07f,an=i*2.4f; Pt m=pj(vert?ox+a*bs:ox+len*(i%7)/7,vert?oy+len*(i%7)/7:oy+a*bs,zz);
                C2D_DrawCircleSolid(m.x+cosf(an)*t*14*(1+i%3),m.y+sinf(an)*t*10*(1+i%3)+t*t*5,0,2+i%4,color(cutting-1,85));
            }
            if(!screen)gore(color(cutting-1,82));
            projectionLift=0;
        }
        if(won&&!cutting)for(int i=0;i<16;i++){
            float f=((T+i*13)%70)/70.0f,a=i*2.4f;
            sparkle(76+cosf(a)*f*90,84+sinf(a)*f*70,(1-f)*9);
        }
        C2D_ViewReset();
        if(screen){
            C2D_ViewScale(1.6f,1.6f);
            text(anim?"Split preview":"Cut preview",10,4,0.55f,RGB(62,40,30));
            if(!anim){
                C2D_DrawRectSolid(8,250,0,90,42,RGB(38,77,105));
                C2D_DrawRectSolid(302,250,0,90,42,RGB(38,77,105));
                text("Spin L",25,259,0.65f,RGB(255,255,255));
                text("Spin R",319,259,0.65f,RGB(255,255,255));
                text("Draw on it. Drag around it to spin.",108,267,0.42f,RGB(62,40,30));
            }
            if(anim){int a=anim*4;if(a>60)a=60;if(anim>500)a=(540-anim)*3/2;if(a<0)a=0;
                C2D_ViewReset();C2D_ViewScale(2,2);C2D_DrawRectSolid(0,0,0,320,240,C2D_Color32(200,0,20,a));}
        }else{
            C2D_ViewScale(2,2);
            C2D_ViewTranslate(shakeX,shakeY);
            if(completion==1){
            }else if(completion==6){
                char b[64];int left=0; for(int k=0;k<count;k++)if(!P[k].bin&&!P[k].placed)left++;
                box(0,220,400,20,RGB(253,243,226));
                snprintf(b,sizeof b,"Put the leftover blocks in the blender: %d left",left);
                text(b,8,223,0.42f,RGB(62,40,30));
            }else if(completion==5){
                char b[64];int left=0; for(int k=0;k<count;k++)if(!P[k].bin)left++;
                box(0,220,400,20,RGB(253,243,226));
                snprintf(b,sizeof b,"Put every block in the blender to restart: %d left",left);
                text(b,8,223,0.42f,RGB(62,40,30));
            }else if(completion==2||completion==3||completion==4){
                box(0,220,400,20,RGB(253,243,226));
                text(completion==2?"Restarting level...":"Preparing next level...",10,223,0.48f,RGB(62,40,30));
            }else hud(anim?0:cutting?2:1);
            if(Bl.drink&&Bl.drink<=170)drawDrink(Bl.drink);
            else if(Bl.drink){pill(128,26,144,34,10,RGB(255,249,240));centred(Bl.drink<214?"Hmm...":"Hmm... Yum.",200,33,0.7f,RGB(62,40,30));}
            if(!anim&&(!completion||completion>=5)&&stackStart<0)pointer(px,py);
        }
        }
        for(int k=0;k<MAXP;k++)if(land[k])land[k]--;
        C3D_FrameEnd(0);
        /* Present the first frames before initializing audio. */
        if(!audioStarted&&T>=2){audioStarted=1;soundInit();}
        emotions(held,cutting,anim,T);
        if(blenderShake)blenderShake--;
    }
    free(stackLayers);
    aptUnhook(&lifecycleHook);
    stopScream();
    stopMusic();
    if(sound==2){stopTrackedCsnd(10);stopTrackedCsnd(11);csndExecCmds(true);}
    if(dspReady)ndspExit();
    if(csndReady)csndExit();
    if(shortPcm)linearFree(shortPcm);
    if(tugPcm)linearFree(tugPcm);
    if(finalPcm)linearFree(finalPcm);
    if(pcm)linearFree(pcm);
    if(musicPcm)linearFree(musicPcm);
    if(stepPcm)linearFree(stepPcm);
    if(bgReady)C3D_TexDelete(&bgTex);
    C2D_TextBufDelete(tb);
    C2D_Fini(); C3D_Fini(); gfxExit();
    return 0;
}
