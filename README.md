# Cadence Pulse TTS SDK

## Why This Exists

Most modern text to speech engines sound great, right up until you try to run them offline on an older phone, a modest PC, or a small microcontroller and watch your storage and battery vanish.

Cadence Pulse exists for the opposite goal. It is a small, offline, pure-C99 Harmonic plus Noise Model speech engine built for people who care more about speed, tiny file sizes, and zero cloud dependency than studio-grade realism. It is not trying to compete with massive neural voices, and it will happily admit that it sounds like a compact parametric synthesizer. The point is that it starts speaking almost immediately, runs on almost anything, and stays out of your way.

This repository collects the prebuilt libraries and voice files for Android, Windows, Linux, and ESP32 in one place so you can grab the folder for your platform and try it out without having to compile everything from scratch.

## Repository Layout

- `libs/` contains the prebuilt Android AAR archives (`cadence-pulse-android-64bit.aar` for arm64-v8a and x86_64 with 16 KB page alignment, and `cadence-pulse-android-32bit.aar` for armeabi-v7a and x86).
- `voices/` contains the shared English and Arabic HNM voice models (`en/cadence_hnm.bin`, `en/cadence_hnm_dict.bin`, `ar/cadence_hnm_ar.bin`, and `voices.json`) used by Android, Windows, and Linux.
- `windows/` contains the Windows x64 DLL (`cadence_pulse_x64.dll`), its import library (`cadence_pulse_x64.lib`), the BARQ runtime (`barq.dll` and `barq.lib`), and a Python example (`example_python.py`).
- `linux/` contains the Linux x64 shared library (`libcadence_pulse.so`), the BARQ runtime (`libbarq.so`), and a Python example (`example_python.py`).
- `barq/` contains the `barq.tash` Arabic diacritizer model (5.26 MB) used by Windows and Linux.
- `esp32/` contains a separate, scaled-down C99 library built specifically for ESP32 boards, ready for Arduino IDE, PlatformIO, or ESP-IDF.
- `include/` contains the C headers (`cadence_pulse.h` and `cadence_pulse_ar.h`) for C, C++, Android NDK, Windows, and Linux.

## Voices Included

### Android, Windows, and Linux

These three platforms load the same binary models from `voices/`:

- English (`voices/en/cadence_hnm.bin` and `voices/en/cadence_hnm_dict.bin`):
  - `en-daniel` or `Daniel`: male voice
  - `en-claire` or `Claire`: female voice
  - `en-daniel-legacy` or `Daniel (Legacy)`: earlier male tuning
  - `en-claire-legacy` or `Claire (Legacy)`: earlier female tuning
- Arabic (`voices/ar/cadence_hnm_ar.bin`):
  - `ar-tariq` or `Tariq Cadence Pulse`: Modern Standard Arabic male voice
  - `ar-layla` or `Layla Cadence Pulse`: Modern Standard Arabic female voice

### ESP32

Because an ESP32 has much tighter Flash and RAM limits than a phone or PC, the `esp32/` folder uses a smaller diphone-based version of the engine with Flash-resident voice tables and 552 bytes of context RAM. It does not need an SD card or external model files.

- `CADENCE_VOICE_AR_TARIQ`: Arabic MSA male voice with a hardcoded 8,693-word diacritizer (about 458 KB of Flash)
- `CADENCE_VOICE_EN_JMK`: English male voice (about 246 KB of Flash)
- Both enabled together: about 700 KB of Flash, outputting 16 kHz mono PCM in 10 ms chunks.

The hardcoded Arabic diacritizer on ESP32 is rule and lexicon based rather than neural, so it will occasionally miss rare words or tricky grammar, but it is a reasonable trade-off to fit inside a microcontroller.

## ESP32 Setup

### Arduino IDE

1. Clone or download this repository.
2. Copy the `esp32/` folder into your Arduino `libraries/` folder and rename it to `CadencePulseESP32`.
3. Open `File -> Examples -> CadencePulseESP32 -> BasicI2SSpeak`.
4. Connect an I2S DAC such as a MAX98357A or PCM5102A (the example defaults to BCLK 26, LRC 25, DOUT 22) and upload.

### PlatformIO and ESP-IDF

- For PlatformIO, copy `esp32/` into your project `lib/` directory or reference it in `lib_deps`.
- For ESP-IDF, copy `esp32/` into your project `components/` directory (`esp32/CMakeLists.txt` registers the source and include paths).

### Picking Voices to Save Flash

Both voices are enabled by default, which leaves plenty of room on 8 MB or 16 MB ESP32-S3 boards and fits on 4 MB boards with a Huge APP partition. If you only need one language on a 4 MB board, disable the other with build flags:

```ini
; Arabic only (~458 KB Flash)
build_flags =
    -DCADENCE_ENABLE_ARABIC=1
    -DCADENCE_ENABLE_ENGLISH=0
```

```ini
; English only (~246 KB Flash)
build_flags =
    -DCADENCE_ENABLE_ARABIC=0
    -DCADENCE_ENABLE_ENGLISH=1
```

### Basic ESP32 Example

```c
#include "cadence_pulse_esp32.h"

static CadenceEsp32Ctx tts;

static int on_pcm(const int16_t *pcm, int num_samples, void *userdata) {
    /* Write 160-sample (10 ms) 16 kHz mono chunks to I2S */
    return 0; /* return non-zero to stop early */
}

void speak_demo(void) {
    cadence_esp32_init(&tts);
    cadence_esp32_set_rate(&tts, 1.0f);
    cadence_esp32_set_pitch(&tts, 1.0f);

    cadence_esp32_set_voice(&tts, CADENCE_VOICE_AR_TARIQ);
    cadence_esp32_speak(&tts, "مرحبا بكم في محرك كادنس بالس على شريحة إي إس بي.", on_pcm, NULL);

    cadence_esp32_set_voice(&tts, CADENCE_VOICE_EN_JMK);
    cadence_esp32_speak(&tts, "Hello from Cadence Pulse on ESP32.", on_pcm, NULL);
}
```

## Windows x64 Setup

The `windows/` folder includes `cadence_pulse_x64.dll`, `cadence_pulse_x64.lib`, `barq.dll`, and `barq.lib`. Both English and Arabic are exported from the same DLL and read the files in `voices/` and `barq/`.

### Trying It in Python

From the repository root:

```bash
python windows/example_python.py
```

This generates `cadence_en_demo.wav` using `Daniel` and `cadence_ar_demo.wav` using `Tariq Cadence Pulse` with BARQ handling Arabic diacritization automatically.

### Using It From C or C++

Link against `windows/cadence_pulse_x64.lib`, include `include/cadence_pulse.h` and `include/cadence_pulse_ar.h`, and keep `cadence_pulse_x64.dll` and `barq.dll` alongside your executable:

```c
#include "cadence_pulse.h"
#include "cadence_pulse_ar.h"

CadenceArEngine *ar = cadence_ar_create("voices/ar/cadence_hnm_ar.bin");
cadence_ar_init_barq(ar, "windows/barq.dll", "barq/barq.tash");
cadence_ar_set_voice_by_name(ar, "Tariq Cadence Pulse");

int n_samples = 0;
int16_t *pcm = cadence_ar_synthesize_auto_buffer(ar, "مرحبا بكم في كادنس بالس", &n_samples);
/* Use 16 kHz mono int16 PCM, then free */
cadence_ar_free_buffer(pcm);
cadence_ar_destroy(ar);
```

## Linux x64 Setup

The `linux/` folder includes `libcadence_pulse.so` and `libbarq.so`, using the same `voices/` and `barq/barq.tash` files.

### Trying It in Python

From the repository root:

```bash
python3 linux/example_python.py
```

### Using It From C or C++

```bash
gcc my_app.c -Iinclude -Llinux -lcadence_pulse -Wl,-rpath,'$ORIGIN/linux' -o my_app
```

Call `cadence_ar_init_barq` with `linux/libbarq.so` and `barq/barq.tash` if you want automatic Arabic diacritization, or pass already-diacritized text straight to `cadence_ar_synthesize_stream` or `cadence_ar_synthesize_buffer`.

## Android Setup

The Android AAR files support Android 7.0 (API 24) through Android 16 (API 36) with no external dependencies.

### Step 1: Add the AAR

1. Choose `libs/cadence-pulse-android-64bit.aar` for 64-bit devices (`arm64-v8a`, `x86_64`) or `libs/cadence-pulse-android-32bit.aar` for 32-bit devices (`armeabi-v7a`, `x86`).
2. Copy the chosen `.aar` file into `app/libs/`.
3. Add it to `app/build.gradle.kts`:

```kotlin
dependencies {
    implementation(files("libs/cadence-pulse-android-64bit.aar"))
}
```

If you need both 32-bit and 64-bit builds in one project, put each AAR in its own Gradle product flavor so the class names do not collide.

### Step 2: Place the voices Folder

Copy `voices/` into `app/src/main/assets/voices/` to bundle it with the app, or download it at runtime into `context.filesDir` and load it with `CadenceEngine.fromVoicesDirectory(...)`.

### Basic Kotlin Example

Run synthesis on a background thread so it does not block the UI:

```kotlin
import com.cadence.pulse.CadenceAudioPlayer
import com.cadence.pulse.CadenceEngine

val engine = CadenceEngine.fromAssets(context)
val player = CadenceAudioPlayer()

engine.rate = 1.0f        // 0.40 .. 4.00
engine.pitch = 1.0f       // 0.50 .. 2.00
engine.inflection = 1.0f  // 0.00 .. 2.00
engine.volume = 1.0f      // 0.00 .. 2.00

Thread {
    engine.setVoice("en-daniel")
    player.speak(engine, "Hello, Cadence Pulse is running offline on Android.")
}.start()

// Stop early from any thread (~5 ms latency)
player.stop(engine)

// Clean up when done
player.close()
engine.close()
```

### Connecting BARQ on Android

Arabic sounds much clearer when the text has diacritics. You can hook up BARQ (`com.planetblindtech.barq.barq`) or any other diacritizer at runtime:

```kotlin
import com.planetblindtech.barq.barq

val barqEngine = barq.fromAssets(context)
engine.setArabicDiacritizer { text -> barqEngine.diacritize(text) }

engine.setVoice("ar-tariq")
player.speak(engine, "مرحبا بكم في محرك كادنس بالس لعام 2026.")
```

By default, Cadence runs `preArabicDiacritize` (number expansion and tatweel cleanup) before your diacritizer and `postArabicDiacritize` (restoring user-typed diacritics and applying MSA pausal rules) afterward. If your diacritizer handles those steps itself, turn the wrapper off with `engine.setArabicPrePostProcessingEnabled(false)`.

### Custom Pronunciation Rules on Android

You can override specific words per language (`en`, `ar`, or `*`) in code or from a UTF-8 TSV file:

```kotlin
engine.getCustomRules("en")
    .addWordRule("API", "A P I")
    .addWordRule("SQL", "sequel")

engine.getCustomRules("ar")
    .addWordRule("Android", "أندرويد")
```

## License

Licensed under the GNU General Public License v3.0. See `LICENSE` for details.
