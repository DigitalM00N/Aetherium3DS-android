#include "playcoin.h"
#include <errno.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#define DAILY 10
#define WALLET "coins.dat"

// Number days in the local calendar. DST can make a day 23 or 25 hours long.
static int day_number(struct tm date)
{
    int y = date.tm_year + 1899;
    return y * 365 + y / 4 - y / 100 + y / 400 + date.tm_yday + 1;
}

static bool store(int day, int balance)
{
    FILE *f = fopen(WALLET ".tmp", "w");
    if (!f)
        return false;
    bool ok = fprintf(f, "%d %d\n", day, balance) > 0 && !fflush(f) && !fsync(fileno(f));
    if (fclose(f) || !ok || rename(WALLET ".tmp", WALLET)) {
        remove(WALLET ".tmp");
        return false;
    }
    return true;
}

static bool wallet(time_t now, int spend, int *left)
{
    *left = -1;
    struct tm date;
    if (!localtime_r(&now, &date))
        return false;
    int today = day_number(date);
    int last = today - 1, balance = 0;
    FILE *f = fopen(WALLET, "r");
    if (f) {
        int count = fscanf(f, "%d %d", &last, &balance);
        fclose(f);
        if (count != 2 || last <= 0 || balance < 0 || balance > PLAYCOIN_MAX)
            return false;
    } else if (errno != ENOENT) {
        return false;
    }
    // Never move the credited date backwards, even when spending after travel.
    int days = today > last ? today - last : 0;
    if (days > PLAYCOIN_MAX / DAILY)
        days = PLAYCOIN_MAX / DAILY;
    balance += days * DAILY;
    if (balance > PLAYCOIN_MAX)
        balance = PLAYCOIN_MAX;
    bool allowed = spend >= 0 && spend <= balance;
    if (allowed)
        balance -= spend;
    if ((days || (allowed && spend)) && !store(today > last ? today : last, balance))
        return false;
    *left = balance;
    return allowed;
}

bool playcoin_read(int *coins)
{
    return wallet(time(NULL), 0, coins);
}

bool playcoin_spend(int n, int *left)
{
    return wallet(time(NULL), n, left) && n > 0;
}
