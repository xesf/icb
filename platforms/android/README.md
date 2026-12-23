# Android

An app for both games: its first page shows which are there and starts them. It
needs Android 8 or later on an ARM64 or x86-64 device.

## Install

```
make android            platforms/android/build/icb.apk
make android-install    the same, then puts it on the connected device
```

The build needs a JDK, CMake, Ninja and `ANDROID_HOME`, the Android SDK with an
NDK, build-tools and the platform android-34 or later. It does not use Gradle.
Without a key of your own the APK is signed with a debug key made on the spot;
`build.sh` says how to name yours.

## The games

You need your own copies. Either press **Import folder** or **Import zip** for a
game in the app, or copy from a computer:

```
make android-data       copies data/icb and data/eldorado to the device
```

Start the app once first, so that Android makes its folder:
`/sdcard/Android/data/io.github.xesf.icb/files/`, with `icb` and `eldorado` in
it. In Cold Blood takes 1.7 GB and El Dorado 0.6 GB.

Android deletes that folder, the saved games too, when the app is uninstalled.

## Play

A gamepad works from the start ([the buttons](../../README.md#play)). Touch the
screen for a pad drawn on it; it goes away when a real button is pressed. Back is
Escape, and Exit Game in a game's menu returns to the first page.

What the engine says is in the log: `adb logcat -s icb`.
