#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
typedef int32_t s32;
typedef int16_t s16;
typedef struct {int px,py;} touchPosition;
enum {KEY_A=1,KEY_B=2,KEY_X=4,KEY_Y=8,KEY_L=16,KEY_R=32,KEY_START=64,KEY_SELECT=128,KEY_DUP=256,KEY_DDOWN=512,KEY_DLEFT=1024,KEY_DRIGHT=2048,KEY_TOUCH=4096,KEY_CPAD_UP=256,KEY_CPAD_DOWN=512,KEY_CPAD_LEFT=1024,KEY_CPAD_RIGHT=2048};
static inline uint64_t osGetTime(void){return ((uint64_t)time(NULL)+2208988800ULL)*1000;}
extern int keys,prev;
extern touchPosition pos;
#define hidKeysHeld() keys
#define hidKeysDown() (keys & ~prev)
#define hidKeysUp() (prev & ~keys)
#define hidTouchRead(t) (*(t)=pos)
typedef struct {const char *hint,*initial;int limit;} SwkbdState;
typedef int SwkbdButton;
#define swkbdInit(k,t,b,n) (*(k)=(SwkbdState){"","",n})
#define swkbdSetHintText(k,h) (k)->hint=h
#define swkbdSetInitialText(k,h) (k)->initial=h
#define swkbdSetButton(...)
#define swkbdSetValidation(...)
enum {SWKBD_BUTTON_LEFT,SWKBD_BUTTON_MIDDLE,SWKBD_BUTTON_RIGHT,SWKBD_BUTTON_CONFIRM=2};
int swkbdInputText(SwkbdState*,char*,size_t);
