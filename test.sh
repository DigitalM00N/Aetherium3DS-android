set -e
gcc -I. -Isource -O1 -fsanitize=address $(ls source/*.c|grep -vE '/(audio|player|playcoin_fs|hwtest_glue).c') source/third_party/*/*.c android.c -lm -o /tmp/testgame
trial=$(mktemp -d)
cp romfs/sprites "$trial"/
cd "$trial"
ASAN_OPTIONS=detect_leaks=0 /tmp/testgame >/tmp/frames
