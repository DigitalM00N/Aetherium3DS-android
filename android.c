#include "lang.h"
#include "3ds.h"
#include "audio.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int keys,prev;
touchPosition pos;
const unsigned char *assets;
extern u32 frame[];
void launch(void),suspend_game(void);
bool tick(void);
void player_init(void){}
const char* player_name(void){return "Android";}
static int music=75,volume=80,sound=-1;
bool audio_init(void){return true;}
void audio_play(Sfx s){sound=s;}
void audio_music_start(void){}
void audio_set_volumes(int m,int s){music=m;volume=s;}
#ifdef __ANDROID__
#include <jni.h>
#include <android/asset_manager_jni.h>
#include <android/bitmap.h>
#include <string.h>
static JNIEnv *env;
static jobject self;
static jmethodID input;
int swkbdInputText(SwkbdState *kb,char *out,size_t cap){
 JNIEnv *e=env;
 jstring h=(*e)->NewStringUTF(e,tr(kb->hint)),i=(*e)->NewStringUTF(e,kb->initial);
 jstring s=(*e)->CallObjectMethod(e,self,input,h,i,kb->limit,russian);
 (*e)->DeleteLocalRef(e,h);(*e)->DeleteLocalRef(e,i);
 if(!s)return 0;
 const char *p=(*e)->GetStringUTFChars(e,s,NULL);
 snprintf(out,cap,"%s",p);
 (*e)->ReleaseStringUTFChars(e,s,p);(*e)->DeleteLocalRef(e,s);
 return 2;
}
JNIEXPORT jboolean JNICALL Java_org_aetherium_Game_step(JNIEnv* e,jobject o,jobject bitmap,int k,int x,int y){
 env=e;self=o;prev=keys;keys=k;pos=(touchPosition){x,y};
 bool ok=tick();
 void *pixels;
 if(!AndroidBitmap_lockPixels(e,bitmap,&pixels)){
 memcpy(pixels,frame,96000*4);
 for(int j=0;j<240;j++) memcpy((u32*)pixels+96000+j*400,frame+96000+j*320,320*4);
 AndroidBitmap_unlockPixels(e,bitmap);
 }
 return ok;
}
JNIEXPORT jint JNICALL Java_org_aetherium_Game_audio(JNIEnv* e,jobject o){
 int v=(music<<16)|(volume<<8)|(sound+1);sound=-1;return v;
}
JNIEXPORT void JNICALL Java_org_aetherium_Game_save(JNIEnv* e,jobject o){suspend_game();}
JNIEXPORT void JNICALL Java_org_aetherium_Game_init(JNIEnv* e,jobject o,jobject am,jstring path){
 if(assets)return;
 const char *dir=(*e)->GetStringUTFChars(e,path,NULL);
 chdir(dir);(*e)->ReleaseStringUTFChars(e,path,dir);
 AAsset *file=AAssetManager_open(AAssetManager_fromJava(e,am),"sprites",AASSET_MODE_BUFFER);
 assets=AAsset_getBuffer(file);
 input=(*e)->GetMethodID(e,(*e)->GetObjectClass(e,o),"prompt","(Ljava/lang/String;Ljava/lang/String;II)Ljava/lang/String;");
 launch();
}
#else
int swkbdInputText(SwkbdState *kb,char*out,size_t cap){return 0;}
#include "menu.h"
#include "palette.h"
#include "game.h"
#include "info_text.h"
#include "gfx.h"
#include <assert.h>
#include <string.h>
static void verify_language(void){
 Settings s={0};
 assert(!russian && !strcmp(element_name(0),"Fire"));
 menu_open(&s);
 for(int i=0;i<3;i++)menu_input(KEY_DDOWN);
 assert(menu_input(KEY_A)==MENU_SETTINGS);
 language_init();
 menu_input(KEY_B);
 assert(russian && palette_name_matches(element_name(0),"гОН"));
 assert(!palette_name_matches(element_name(0),"гОТ"));
 char dst[41];game_clean_text(dst,20,"Ёж и Яблоко");assert(!strcmp(dst,"Ёж и Яблоко"));
 for(int i=0;i<500;i++)assert(strcmp(tr(g_elements[i].name),g_elements[i].name));
 for(int i=0;i<INFO_TABS;i++)
 for(int j=0;j<g_info_tabs[i].count;j++){
  const char *t=g_info_tabs[i].topics[j].text;
  assert(strcmp(t,tr(t)));
 }
 menu_open(&s);
 for(int i=0;i<3;i++)menu_input(KEY_DDOWN);
 menu_draw();
 fwrite(frame,4,172800,stdout);
 pos=(touchPosition){160,98};
 assert(menu_input(KEY_TOUCH)==MENU_SETTINGS);
 language_init();assert(!russian&&!strcmp(element_name(0),"Fire"));
 menu_draw();fwrite(frame,4,172800,stdout);
 menu_input(KEY_A);language_init();assert(russian);
 menu_input(KEY_B);
 screen(0,0xffeeeeee);
 gfx_text(200,40,24,0xff191919,TEXT_CENTER,"%s",tr("Pond"));
 gfx_text(200,78,16,0xff191919,TEXT_CENTER,"%s + %s",tr("Water"),tr("Puddle"));
 fwrite(frame,4,172800,stdout);
}
int main(void){
 FILE*f=fopen("sprites","rb");fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
 unsigned char*p=malloc(n);fread(p,1,n,f);assets=p;launch();
 for(int i=0;i<440;i++){
 prev=keys;keys=i==100?1:0;
 if(i>=240&&i<260){keys=KEY_TOUCH;pos=(touchPosition){36+(i-240)*5,216-(i-240)*6};}
 if(i>=300&&i<320){keys=KEY_TOUCH;pos=(touchPosition){86+(i-300)*2,216-(i-300)*6};}
 if(!tick())return 1;
 if(i==90||i==239||i==439)fwrite(frame,4,172800,stdout);
 }
 suspend_game();
 verify_language();
}
#endif
#include "share_qr.h"
bool choose_qr(u8 *buf,size_t cap,size_t *len){
#ifdef __ANDROID__
 JNIEnv *e=env;
 jclass cls=(*e)->GetObjectClass(e,self);
 jmethodID pick=(*e)->GetMethodID(e,cls,"pick","()Landroid/graphics/Bitmap;");
 (*e)->DeleteLocalRef(e,cls);
 suspend_game();
 jobject image=(*e)->CallObjectMethod(e,self,pick);
 if(!image)return false;
 AndroidBitmapInfo info;
 bool ok=false;
 void *pixels;
 if(!AndroidBitmap_getInfo(e,image,&info)&&info.format==ANDROID_BITMAP_FORMAT_RGBA_8888&&
    info.width>=32&&info.height>=32&&info.width<=2048&&info.height<=2048&&
    !AndroidBitmap_lockPixels(e,image,&pixels)){
  ShareReader *r=share_reader_new(info.width,info.height);
  if(r){
   u8 *dst=share_reader_image(r);
   for(int y=0;y<info.height;y++)for(int x=0;x<info.width;x++){
    u8 *p=(u8*)pixels+y*info.stride+4*x;
    *dst++=(p[0]+2*p[1]+p[2])/4;
   }
   ok=share_reader_decode(r,buf,cap,len);
   share_reader_free(r);
  }
  AndroidBitmap_unlockPixels(e,image);
 }
 (*e)->DeleteLocalRef(e,image);
 return ok;
#else
 return false;
#endif
}
