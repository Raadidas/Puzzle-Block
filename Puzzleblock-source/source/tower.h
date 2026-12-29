/* Level-change cinematic: the finished tray lands on the tower, the camera pulls back to the
   horizon, and the next blocks run out from there. A small pinhole camera of its own. */
#define TOWER_FRAMES 420
static float vx,vy,vz,vc,vs; /* camera position, and cos/sin of how far it looks down */
static Pt tp(float x,float y,float z){ /* world: x right, y up, z away */
    float dx=x-vx,dy=y-vy,dz=z-vz,d=dz*vc-dy*vs,u=dy*vc+dz*vs;
    if(d<20)d=20;
    Pt p={200+330*dx/d,120-330*u/d,330/d}; return p;
}
static void face4(float ax,float ay,float az,float bx,float by,float bz,float cx,float cy,float cz,float dx,float dy,float dz,u32 col){
    quad(tp(ax,ay,az),tp(bx,by,bz),tp(cx,cy,cz),tp(dx,dy,dz),col);
}
static void block3(float x0,float x1,float y0,float y1,float z0,float z1,u32 top,u32 front,u32 side){
    if(vx>x1)face4(x1,y1,z0,x1,y1,z1,x1,y0,z1,x1,y0,z0,side);
    if(vx<x0)face4(x0,y1,z0,x0,y1,z1,x0,y0,z1,x0,y0,z0,side);
    face4(x0,y1,z0,x1,y1,z0,x1,y0,z0,x0,y0,z0,front);
    face4(x0,y1,z1,x1,y1,z1,x1,y1,z0,x0,y1,z0,top);
}
static void line3(float x,float y,float z,float u,float v,float w,u32 c,float thickLine){
    Pt a=tp(x,y,z),b=tp(u,v,w); C2D_DrawLine(a.x,a.y,c,b.x,b.y,c,thickLine*a.k+0.6f,0);
}
static void dot3(float x,float y,float z,float r,u32 c){Pt a=tp(x,y,z);C2D_DrawEllipseSolid(a.x-r*a.k,a.y-r*a.k*0.75f,0,2*r*a.k,1.5f*r*a.k,c);}
/* one tray of the tower, its bottom at height y */
static void tray(const StackLayer*l,float y,int faces){
    block3(-80,80,y,y+7,-80,80,RGB(232,160,82),RGB(184,108,48),RGB(150,84,36));
    int m=l->size;float cs=144.0f/m,top=y+23;
    for(int v=0;v<m;v++)for(int i=0;i<m;i++){ /* back to front, outer columns first */
        int u=i<(m+1)/2?i:m-1-(i-(m+1)/2),c=l->cells[v*7+u];
        float x=-72+u*cs,z=72-(v+1)*cs;
        block3(x,x+cs,y+7,top,z,z+cs,blockColor(c,100),blockColor(c,66),blockColor(c,78));
    }
    u32 seam=C2D_Color32(50,20,10,120);
    for(int v=0;v<m;v++)for(int u=0;u<m;u++){
        int c=l->cells[v*7+u];float x=-72+u*cs,z=72-(v+1)*cs;
        if(u+1<m&&l->cells[v*7+u+1]!=c)line3(x+cs,top,z,x+cs,top,z+cs,seam,1.5f);
        if(v+1<m&&l->cells[(v+1)*7+u]!=c){line3(x,top,z,x+cs,top,z,seam,1.5f);}
    }
    if(!faces)return;
    u32 done=0,ink=RGB(45,28,24);
    for(int v=0;v<m;v++)for(int u=0;u<m;u++){ /* one sleepy, happy face and two knob arms per block */
        int c=l->cells[v*7+u];if(done&(1u<<c))continue;done|=1u<<c;
        float sx=0,sz=0;int num=0,bu=u,bv=v,best=999;
        for(int b=0;b<m;b++)for(int a=0;a<m;a++)if(l->cells[b*7+a]==c){sx+=a;sz+=b;num++;}
        for(int b=0;b<m;b++)for(int a=0;a<m;a++)if(l->cells[b*7+a]==c){int d=fabsf(a-sx/num)*10+fabsf(b-sz/num)*10;if(d<best){best=d;bu=a;bv=b;}}
        float x=-72+(bu+0.5f)*cs,z=72-(bv+0.5f)*cs,s=cs;
        for(int e=-1;e<=1;e+=2){
            line3(x+e*s*0.32f,top,z+s*0.08f,x+e*s*0.2f,top,z+s*0.2f,ink,1.4f);
            line3(x+e*s*0.2f,top,z+s*0.2f,x+e*s*0.08f,top,z+s*0.08f,ink,1.4f);
            line3(x+e*s*0.42f,top,z,x+e*s*0.55f,top+13,z,blockColor(c,66),3);
            dot3(x+e*s*0.55f,top+14,z,4.5f,blockColor(c,88));
        }
        line3(x-s*0.14f,top,z-s*0.12f,x,top,z-s*0.23f,ink,1.4f);line3(x,top,z-s*0.23f,x+s*0.14f,top,z-s*0.12f,ink,1.4f);
    }
}
static float ease01(float t){t=t<0?0:t>1?1:t;return t*t*(3-2*t);}
static void towerScene(int age){
    int layers=stackCount>24?24:(int)stackCount; if(!layers)return;
    float h=23,topY=10+(layers-1)*h;
    float back=ease01((age-170)/110.0f),down=ease01((age-340)/80.0f);
    /* close on the tower, then far back and higher, then tipping down towards the play area */
    vx=0; vy=topY+150+back*190-down*40; vz=-370-back*520+down*120;
    float pitch=0.40f-back*0.09f+down*0.42f; vc=cosf(pitch);vs=sinf(pitch);
    C2D_DrawRectangle(0,0,0,400,240,RGB(190,222,236),RGB(190,222,236),RGB(214,240,220),RGB(214,240,220));
    for(int r=26;r>=-9;r--)for(int i=0;i<22;i++){ /* tiled floor out to the horizon, far to near */
        int c=(i<11)?i:32-i; float x=(c-11)*110.0f,z=r*110.0f;
        if(z-vz<60)continue;
        float fog=ease01((z-900)/2000.0f);int g=(r+c)&1;
        u32 col=RGB((int)((g?207:192)+fog*(214-(g?207:192))),(int)((g?241:231)+fog*(238-(g?241:231))),(int)((g?218:206)+fog*(226-(g?218:206))));
        face4(x+2,0,z+108,x+108,0,z+108,x+108,0,z+2,x+2,0,z+2,col);
    }
    for(int i=0;i<4;i++)face4(-112-i*7,1,112+i*7,112+i*7,1,112+i*7,112+i*7,1,-112-i*7,-112-i*7,1,-112-i*7,C2D_Color32(20,70,45,18));
    block3(-100,100,0,10,-100,100,RGB(176,100,46),RGB(112,56,24),RGB(96,48,20));
    for(int j=0;j<layers-1;j++)tray(&stackLayers[stackCount-layers+j],10+j*h,0);
    float fly=ease01(age/70.0f),y=topY+(1-fly)*170+sinf(fly*3.14159f)*60;
    if(age>70&&age<100)y+=sinf((age-70)*3.14159f/30)*7;
    float camx=vx; vx-=(1-fly)*230; /* the new tray swoops in from the right */
    tray(&stackLayers[stackCount-1],y,1); vx=camx;
    if(age>=70&&age<125){ /* dust puff */
        float f=(age-70)/55.0f;
        for(int i=0;i<22;i++){float a=i*0.286f;dot3(cosf(a)*(85+f*80),topY+4+f*22*(i%3),sinf(a)*(85+f*60)-10,11*(1-f)+3,C2D_Color32(255,250,232,(int)(190*(1-f))));}
    }
    if(age<60)for(int i=0;i<14;i++){float a=i*2.4f,f=((age+i*7)%35)/35.0f;sparkle(200+cosf(a)*f*150,110+sinf(a)*f*80,(1-f)*7);}
    if(age>190)for(int i=0;i<7;i++){ /* the next blocks hurry out from beside the tower */
        float run=(age-190-i*9)/220.0f; if(run<0)continue;
        float x=170+(i%3)*80-run*130,z=520-run*(850+i*25),hop=fabsf(sinf(age*0.3f+i))*13;
        if(z-vz<80)continue;
        int c=(i*5+lv)%11; float wide=20+(i%3)*9;
        dot3(x,1,z,wide,C2D_Color32(20,70,45,45));
        for(int e=-1;e<=1;e+=2){line3(x+e*wide*0.5f,hop+9,z,x+e*(wide*0.6f),sinf(age*0.6f+e)*5+4,z,blockColor(c,55),4);}
        block3(x-wide,x+wide,hop+9,hop+22,z-18,z+18,blockColor(c,100),blockColor(c,66),blockColor(c,78));
        if(i&1)block3(x-wide,x-wide+18,hop+9,hop+22,z+18,z+36,blockColor(c,100),blockColor(c,66),blockColor(c,78));
        for(int e=-1;e<=1;e+=2){dot3(x+e*8,hop+23,z,7,RGB(255,255,255));dot3(x+e*8,hop+24,z-1,3.2f,RGB(40,25,20));
            line3(x+e*wide,hop+18,z,x+e*(wide+13),hop+24+sinf(age*0.5f+i)*7,z,blockColor(c,66),3);}
    }
    if(age>390)C2D_DrawRectSolid(0,0,0,400,240,C2D_Color32(214,240,222,(age-390)*8>255?255:(age-390)*8));
}
