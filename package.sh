set -eu
mkdir -p build/classes
java -jar "$ECJ" -proc:none -1.8 -classpath "$ANDROID_JAR" -d build/classes Game.java
"$BT/d8" --min-api 24 --lib "$ANDROID_JAR" --output build build/classes/org/aetherium/*.class
"$BT/aapt" package -f -M AndroidManifest.xml -I "$ANDROID_JAR" -S res -A romfs -0 wav -F build/raw.apk
(cd build;zip -q raw.apk classes.dex lib/*/*.so)
"$BT/zipalign" -f 4 build/raw.apk build/aligned.apk
"$BT/apksigner" sign --ks "$KEY" --ks-pass pass:android --out ../Aetherium-1.2.1.apk build/aligned.apk
"$BT/apksigner" verify --verbose ../Aetherium-1.2.1.apk
