# Aetherium for Android

Combine fire, water, earth and air to discover 500 elements. Help visitors, trade at the market and cast spells on the battlefield. You can also draw your own elements and share them with friends.

This is an unofficial Android port of [Aetherium3DS by deathbygin](https://github.com/deathbygin/Aetherium3DS), based on [df38f21](https://github.com/deathbygin/Aetherium3DS/commit/df38f215f305b0ea81b311b2269f5dd0198f9ad5).

**Version 1.2.1** runs in portrait mode on Android 7.0 or later. The APK includes ARM64, ARMv7 and x86-64 builds.

## Screenshots

<p align="center">
  <img src="media/android-title.png" width="46%" alt="Aetherium title screen with the four starting elements and the Begin button">
  <img src="media/android-discovery.png" width="46%" alt="Steam discovered by combining Water and Fire, with a tutorial on earning Aether">
</p>

## Play

Tap **Begin**, then drag Fire from the bottom toolbar onto the green workspace. Drop Water on top of it to discover Steam. The upper screen shows the recipe and description.

| Control | Action |
| --- | --- |
| R | Open the palette and browse discoveries |
| SELECT in the palette | Search by name |
| Y on the workspace | Get a hint |
| X on the workspace | Open the map |
| START during play | Change settings, save or quit |

English is the default on a fresh install. Choose **START → Language** to switch between English and Russian. The game remembers your choice. Some descriptions were translated with machine assistance.

## Android features

- **Daily Play Coins.** You get 10 coins on your first launch and 10 per local calendar day after that, including days away. You can hold up to 300. After 10 discoveries, visit the Mystic's Shack to trade coins for Aether.
- **QR sharing.** At the Scrying Pool, take a screenshot of your code to send to a friend. To receive an element, select a saved QR image from your device.
- **Local saves.** Progress, coins and language preferences live in private app storage. Uninstalling clears them. To keep your progress, install updates signed with the same key over the existing app.

## Build on Linux

The Android build uses the scripts below. The Makefile and 3DS development notes come from the upstream project.

Install JDK 21, Python 3 with Pillow, zip, Android NDK r27c and Android Build Tools 35.0.0. Download [ECJ 3.39.0](https://repo.maven.apache.org/maven2/org/eclipse/jdt/ecj/3.39.0/ecj-3.39.0.jar) and the [Android API jar](https://repo.maven.apache.org/maven2/com/google/android/android/4.1.1.4/android-4.1.1.4.jar). Adjust these paths for your installation.

```sh
export NDK="$HOME/Android/Sdk/ndk/27.2.12479018"
export BT="$HOME/Android/Sdk/build-tools/35.0.0"
export ECJ="$HOME/Downloads/ecj-3.39.0.jar"
export ANDROID_JAR="$HOME/Downloads/android-4.1.1.4.jar"
export KEY="$HOME/aetherium-test.p12"
```

Generate a local test key once. The sample password is public. Use this key only for development and keep it outside the repository.

```sh
keytool -genkeypair -alias android -keystore "$KEY" -storepass android \
  -keypass android -dname CN=Aetherium -keyalg RSA -validity 10000
```

Run these commands from the repository root.

```sh
python3 prepare.py
bash native.sh
bash package.sh
```

The packaging script signs and verifies `../Aetherium-1.2.1.apk`. A self-signed build cannot update an installation signed with another key.

## Tests

After preparing the sprites, run the host tests with GCC and AddressSanitizer.

```sh
bash test.sh
mkdir -p build
gcc test_daily.c -o build/test_daily
build/test_daily
```

The smoke test writes six raw frames to `/tmp/frames` and checks English startup, Russian search, translation coverage and language persistence. The wallet test covers daily credits, spending and the balance cap. Touch input, audio and image selection also need testing on Android.

## Credits and licensing

Aetherium is copyright 2026 deathbygin and distributed under the [WTFPL v2](LICENSE). The QR libraries retain their own [MIT and ISC notices](THIRD_PARTY_NOTICES.txt). AI tools assisted development of the original project and this port.
