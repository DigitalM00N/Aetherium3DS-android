#include <assert.h>
#include <stdlib.h>
#include "source/daily_coins.c"
static time_t stamp(int m,int d,int hour){
    struct tm t={.tm_year=124,.tm_mon=m-1,.tm_mday=d,.tm_hour=hour,.tm_isdst=-1};
    return mktime(&t);
}
int main(void){
    char dir[]="/tmp/coins-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    setenv("TZ","America/New_York",1);
    tzset();
    int n;
    time_t start=stamp(2,28,23);
    assert(wallet(start,0,&n)&&n==10);
    assert(wallet(start,4,&n)&&n==6);
    assert(wallet(start,0,&n)&&n==6);
    assert(!wallet(start,7,&n)&&n==6);
    assert(!wallet(start,-3,&n)&&n==6);
    assert(wallet(stamp(2,29,0),0,&n)&&n==16);
    assert(wallet(stamp(3,10,0),0,&n)&&n==116);
    assert(wallet(stamp(3,11,0),0,&n)&&n==126);
    assert(wallet(start,6,&n)&&n==120);
    assert(wallet(stamp(3,11,0),0,&n)&&n==120);
    assert(wallet(stamp(12,31,23),0,&n)&&n==300);
    assert(wallet(stamp(12,31,23),300,&n)&&n==0);
    assert(wallet(stamp(12,32,0),0,&n)&&n==10);
    assert(!remove(WALLET)&&!chdir("/")&&!rmdir(dir));
    puts("Daily wallet tests passed");
}
