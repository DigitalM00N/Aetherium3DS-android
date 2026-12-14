set -eu
mkdir -p build/lib/$1
cc=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/$2-linux-android${3:-}24-clang
$cc -I. -Isource -O2 -fPIC -shared -Wl,-z,max-page-size=16384,--no-undefined $(ls source/*.c|grep -vE '/(audio|player|playcoin_fs|hwtest_glue).c') source/third_party/*/*.c android.c -lm -landroid -ljnigraphics -o build/lib/$1/libgame.so
