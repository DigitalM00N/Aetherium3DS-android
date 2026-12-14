#include <stdlib.h>
u32 frame[400*480];
static u32 *base;
int dx,dy;
static int width;
static C3D_Tex s_woven;
static Tex3DS_SubTexture s_woven_sub[WOVEN_MAX];
static bool s_woven_ok;
extern const unsigned char *assets;
static int readint(void){int n;memcpy(&n,assets,4);assets+=4;return n;}
static C2D_SpriteSheet sheet(void){
 C2D_SpriteSheet s=calloc(1,sizeof *s);
 s->n=readint();
 s->images=calloc(s->n,sizeof(C2D_Image));
 for(int i=0;i<s->n;i++){
  int w=readint(),h=readint();
  C2D_Image *p=s->images+i;
  p->tex=malloc(sizeof(C3D_Tex));
  p->subtex=malloc(sizeof(Tex3DS_SubTexture));
  *p->tex=(C3D_Tex){w,h,(u32*)assets};
  *p->subtex=(Tex3DS_SubTexture){w,h,0,1,1,0};
  assets+=w*h*4;
 }
 return s;
}
bool gfx_init(void){
 s_icons=sheet();s_art=sheet();s_logo=sheet();s_creatures=sheet();s_font=sheet();
 s_woven=(C3D_Tex){32,32*WOVEN_MAX,calloc(1024*WOVEN_MAX,4)};
 return s_woven_ok=true;
}
void gfx_woven_set(int i,const u32 *px){
 for(int j=0;j<1024;j++)s_woven.data[i*1024+j]=__builtin_bswap32(px[j]);
 s_woven_sub[i]=(Tex3DS_SubTexture){32,32,0,1-(float)i/WOVEN_MAX,1,0};
}
size_t gfx_icon_count(void){return s_icons->n;}
void gfx_set_icon_outline(bool white){s_icon_outline_white=white;}
void gfx_begin_frame(void){}
void screen(int bottom,u32 color){
 dx=dy=0;width=bottom?320:400;base=frame+bottom*96000;
 for(int i=0;i<240*width;i++)base[i]=color|0xff000000;
}
static inline u32 mixpixel(u32 a,u32 b,unsigned t){
 unsigned m=0xff00ff;
 return ((((a&m)*(256-t)+(b&m)*t)>>8)&m)|((((a&0xff00)*(256-t)+(b&0xff00)*t)>>8)&0xff00)|0xff000000;
}
static inline void dot(int x,int y,u32 c){
 x+=dx;y+=dy;
 if((unsigned)x>=width||(unsigned)y>=240)return;
 u32 *p=base+y*width+x;
 *p=c>>24==255?c:mixpixel(*p,c,c>>24);
}
void C2D_DrawImageAt(C2D_Image im,int x,int y,float z,C2D_ImageTint *t,float sx,float sy){
 C3D_Tex *b=im.tex; Tex3DS_SubTexture *s=im.subtex;
 int x0=lroundf(b->width*s->left),y0=lroundf(b->height*(1-s->top));
 int w=roundf(s->width*sx),h=roundf(s->height*sy);
 for(int j=0;j<h;j++){
  int v=y0+j*s->height/h;if((unsigned)v>=b->height)continue;
  for(int i=0;i<w;i++){
   int u=x0+i*s->width/w;if((unsigned)u>=b->width)continue;
   u32 c=b->data[v*b->width+u];
   if(!(c>>24))continue;
   if(s_icon_outline_white&&c==0xff221218&&b->width==32)c=0xfffdfdfd;
   if(t)c=(mixpixel(c,t->color,t->mix*256)&0xffffff)|(((c>>24)*(t->color>>24)/255)<<24);
   dot(x+i,y+j,c);
  }
 }
}
static void C2D_DrawRectSolid(int x,int y,float z,int w,int h,u32 c){
 for(int j=0;j<h;j++)for(int i=0;i<w;i++)dot(x+i,y+j,c);
}
static void C2D_DrawRectangle(int x,int y,float z,int w,int h,u32 a,u32 b,u32 c,u32 d){
 for(int j=0;j<h;j++)C2D_DrawRectSolid(x,y+j,z,w,1,mixpixel(a,c,256*j/h));
}
void C2D_DrawEllipseSolid(float x,float y,float z,float w,float h,u32 c){
 for(int j=0;j<h;j++){
  float k=(2*j+1)/h-1,r=w*.5f*sqrtf(fmaxf(0,1-k*k));
  C2D_DrawRectSolid(x+w/2-r,y+j,z,roundf(2*r),1,c);
 }
}
static void C2D_DrawCircleSolid(float x,float y,float z,float r,u32 c){
 C2D_DrawEllipseSolid(x-r,y-r,z,2*r,2*r,c);
}
void C2D_DrawLine(float x,float y,u32 a,float X,float Y,u32 b,float w,float z){
 int n=1+hypotf(X-x,Y-y);
 for(int i=0;i<=n;i++)C2D_DrawCircleSolid(x+(X-x)*i/n,y+(Y-y)*i/n,z,fmaxf(w/2,.6f),a);
}
void C2D_DrawTriangle(float x,float y,u32 a,float X,float Y,u32 b,float u,float v,u32 c,float z){
 float d=(X-x)*(v-y)-(Y-y)*(u-x);
 if(!d)return;
 for(int j=fminf(y,fminf(Y,v));j<=fmaxf(y,fmaxf(Y,v));j++)
 for(int i=fminf(x,fminf(X,u));i<=fmaxf(x,fmaxf(X,u));i++){
  float r=((i-x)*(v-y)-(j-y)*(u-x))/d,s=((X-x)*(j-y)-(Y-y)*(i-x))/d;
  if(r>=0&&s>=0&&r+s<=1)dot(i,j,a);
 }
}
