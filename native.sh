set -eu
bash compile.sh arm64-v8a aarch64 &
a=$!
bash compile.sh x86_64 x86_64 &
b=$!
bash compile.sh armeabi-v7a armv7a eabi
wait $a
wait $b
