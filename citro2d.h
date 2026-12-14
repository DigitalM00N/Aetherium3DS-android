#pragma once
#include "3ds.h"
#define C2D_Color32(r,g,b,a) ((u32)(r)|((u32)(g)<<8)|((u32)(b)<<16)|((u32)(a)<<24))
enum {C2D_AlignCenter=1,C2D_AlignRight=2};
typedef struct {int width,height;float left,top,right,bottom;} Tex3DS_SubTexture;
typedef struct {int width,height;u32 *data;} C3D_Tex;
typedef struct {C3D_Tex *tex;Tex3DS_SubTexture *subtex;} C2D_Image;
typedef struct {u32 color;float mix;} C2D_ImageTint;
typedef struct {int n;C2D_Image *images;} *C2D_SpriteSheet;
#define C2D_SpriteSheetGetImage(s,i) ((s)->images[i])
#define C2D_SpriteSheetCount(s) ((s)->n)
#define C2D_PlainImageTint(t,c,m) (*(t)=(C2D_ImageTint){c,m})
#define C2D_AlphaImageTint(t,a) C2D_PlainImageTint(t,((u32)(255*(a))<<24),0)
void C2D_DrawImageAt(C2D_Image,int,int,float,C2D_ImageTint*,float,float);
void C2D_DrawEllipseSolid(float,float,float,float,float,u32);
void C2D_DrawLine(float,float,u32,float,float,u32,float,float);
void C2D_DrawTriangle(float,float,u32,float,float,u32,float,float,u32,float);
void screen(int,u32);
extern int dx,dy;
#define C2D_TargetClear(s,c) screen(s,c)
#define C2D_SceneBegin(s)
#define C2D_ViewReset()
#define C2D_ViewTranslate(x,y) (dx=(x),dy=(y))
