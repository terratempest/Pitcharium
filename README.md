# Pitcharium

Android instrument tuner with live chromatic spectrogram and radial visualizations. Kotlin and Jetpack Compose provide the interface; a native C++ engine captures and analyses microphone audio on the device and draws the spectrogram with Vulkan. The analysis and spectrogram are a float port of the old PitchLab Pro app's, checked stage by stage against its original code.

<img width="200" alt="image" src="https://github.com/user-attachments/assets/5b2d820d-1acb-4625-acdb-05550014c3be" />
<img width="200" alt="image" src="https://github.com/user-attachments/assets/f8fd87a0-8b14-407e-ba04-9781a6343077" />
<img width="200" alt="image" src="https://github.com/user-attachments/assets/b663509b-ec17-4227-91d6-ca0978f913de" />


## Features

- Live pitch, note, octave, and cents deviation.
- Spectrogram, radial, and instrument tuning views.
- Adjustable window, sample rate, analysis rate, sensitivity, and calibration.
- On-device performance display.

Microphone permission is required. The app processes audio locally.

## Download

Download the signed APK from [GitHub Releases](https://github.com/terratempest/Pitcharium/releases). The current source requires Android 8.0 or newer and Vulkan. Allow installation from your browser or file manager when Android prompts you.

## Build

Requires JDK 17 or newer, Android SDK platform 37.2, NDK 30.0.16248370, and CMake 4.1.2. Gradle uses the included wrapper; install the SDK/NDK components requested by Android Studio or Gradle.

Open this directory in Android Studio and let it create `local.properties`, or set your local SDK path there. This file is ignored by Git.

```powershell
$env:JAVA_HOME = '<Android Studio JDK directory>'
.\gradlew.bat :app:assembleDebug
```

On macOS/Linux, use `./gradlew :app:assembleDebug` with `JAVA_HOME` set to your JDK.

Debug APK: `app/build/outputs/apk/debug/app-debug.apk`.

The application ID is `com.pitcharium`. Install on a selected device with:

```text
adb -s <device-serial> install -r app/build/outputs/apk/debug/app-debug.apk
adb -s <device-serial> shell am start -n com.pitcharium/.TunerActivity
```

## Release build

Add your signing details to `~/.gradle/gradle.properties`, outside this repository:

```properties
pitcharium.signing.storeFile=/path/to/release-key.p12
pitcharium.signing.storePassword=...
pitcharium.signing.keyAlias=...
pitcharium.signing.keyPassword=...
```

Then run `./gradlew :app:assembleRelease`. The APK is `app/build/outputs/apk/release/app-release.apk`. Without those properties the build produces an unsigned APK. Updates only install over an existing copy when signed with the same key.

## Tests (WSL / Linux)

The analysis core builds on the desktop:

```bash
cmake -S native-tests -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-host && (cd build-host && ./pitchcore_tests)
```

`oracle/` compares every analysis stage with the original app's native code; see [oracle/README.md](oracle/README.md). Project rules are in [CLAUDE.md](CLAUDE.md).
