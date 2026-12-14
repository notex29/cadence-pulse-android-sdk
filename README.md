# Cadence Pulse Multi-Platform TTS SDK

Welcome to Cadence Pulse, the offline pure-C99 Harmonic plus Noise Model speech engine that refuses to ask for a GPU, a cloud bill, or a 400 MB neural runtime just to say hello. Whether you are shipping an Android app, wiring a speaker to a five-dollar ESP32 board on your desk, or building a Windows or Linux desktop tool with automatic Arabic diacritization via BARQ, everything now lives right here in one unified repository.

Fork it, drop the folder for your platform into your project, and let your hardware start talking without breaking a sweat.

## What Is Inside This Repository

Every platform shares the cleanest possible layout so you only grab what you actually need:

- `libs/` holds the ready-to-drop-in Android AAR packages for 64-bit (`cadence-pulse-android-64bit.aar`, 16 KB page-aligned for Android 15 and 16) and 32-bit (`cadence-pulse-android-32bit.aar`).
- `voices/` holds the shared full-size HNM voice models used by Android, Windows, and Linux (`en/cadence_hnm.bin`, `en/cadence_hnm_dict.bin`, `ar/cadence_hnm_ar.bin`, and `voices.json`). No duplicated voice files eating up your disk.
- `windows/` holds the prebuilt Windows x64 DLL (`cadence_pulse_x64.dll`), import library (`cadence_pulse_x64.lib`), prebuilt BARQ runtime (`barq.dll`, `barq.lib`), and a runnable Python example (`example_python.py`).
- `linux/` holds the prebuilt Linux x64 shared library (`libcadence_pulse.so`), compiled BARQ runtime (`libbarq.so`), and a runnable Python example (`example_python.py`).
- `barq/` holds the shared `barq.tash` neural Arabic diacritizer model (5.26 MB) used by both Windows and Linux.
- `esp32/` holds the standalone embedded ESP32 library ready for Arduino IDE, PlatformIO, and ESP-IDF, complete with modular Flash-resident voice headers, a hardcoded 8,693-word Arabic diacritizer, and an I2S speaker sketch.
- `include/` holds the shared C headers (`cadence_pulse.h` and `cadence_pulse_ar.h`) for C, C++, Android NDK, Windows, and Linux integration.

## Included Voices

### Android, Windows, and Linux (Shared Full HNM Voicebanks)

All three platforms read the exact same binary files from `voices/`:

- English (`voices/en/cadence_hnm.bin` and `voices/en/cadence_hnm_dict.bin`):
  - `en-daniel` or `Daniel`: Enhanced male voice
  - `en-claire` or `Claire`: Enhanced female voice
  - `en-daniel-legacy` or `Daniel (Legacy)`: Classic first-release male profile
  - `en-claire-legacy` or `Claire (Legacy)`: Classic first-release female profile
- Arabic (`voices/ar/cadence_hnm_ar.bin`):
  - `ar-tariq` or `Tariq Cadence Pulse`: Modern Standard Arabic male voice
  - `ar-layla` or `Layla Cadence Pulse`: Modern Standard Arabic female voice

### ESP32 Embedded (Tailored Flash-Resident Voices)

Microcontrollers do not have megabytes of spare RAM lying around, so `esp32/` ships its own compact pure-C99 diphone HNM engine with zero external files and only 552 bytes of context RAM:

- `CADENCE_VOICE_AR_TARIQ`: Studio Arabic MSA male voice (1,708 diphones plus an 8,693-word hardcoded Arabic diacritizer, 458 KB Flash total)
- `CADENCE_VOICE_EN_JMK`: Clear English male voice (1,247 diphones plus lightweight rules, 246 KB Flash total)
- Both enabled together: 700 KB Flash total, 0 bytes static BSS, 16 kHz mono PCM streamed in 10 ms chunks.

## Platform 1: ESP32 (Arduino IDE, PlatformIO, and ESP-IDF)

Your microcontroller can finally speak Arabic and English completely offline with zero SD card, zero Wi-Fi, and zero neural runtime.

### Installing on Arduino IDE

1. Fork or download this repository.
2. Copy the `esp32/` folder into your Arduino `libraries/` folder and rename it to `CadencePulseESP32`.
3. Open `File -> Examples -> CadencePulseESP32 -> BasicI2SSpeak`.
4. Wire up a MAX98357A or PCM5102A I2S DAC (default pins in the example are BCLK 26, LRC 25, DOUT 22) and hit Upload.

### Installing on PlatformIO

Point `lib_deps` at the `esp32` subfolder or copy `esp32/` into your project `lib/` folder.

### Installing on ESP-IDF

Drop the `esp32/` folder into your project `components/` directory. `esp32/CMakeLists.txt` registers everything automatically.

### Modular Voice Selection (Save Flash on 4 MB Boards)

Both voices are enabled by default, which fits comfortably on 8 MB or 16 MB ESP32-S3 boards and even on 4 MB boards using a Huge APP partition scheme. If you want maximum free Flash for your own firmware on a 4 MB ESP32, toggle voices off at compile time with build flags:

```ini
; PlatformIO example: Arabic only (~458 KB Flash)
build_flags =
    -DCADENCE_ENABLE_ARABIC=1
    -DCADENCE_ENABLE_ENGLISH=0
```

```ini
; PlatformIO example: English only (~246 KB Flash)
build_flags =
    -DCADENCE_ENABLE_ARABIC=0
    -DCADENCE_ENABLE_ENGLISH=1
```

### Quick ESP32 Usage

```c
#include "cadence_pulse_esp32.h"

static CadenceEsp32Ctx tts;

static int on_pcm(const int16_t *pcm, int num_samples, void *userdata) {
    /* Push 160-sample (10 ms) mono 16 kHz chunks straight to I2S DMA */
    return 0; /* return non-zero to cancel immediately */
}

void speak_demo(void) {
    cadence_esp32_init(&tts);
    cadence_esp32_set_rate(&tts, 1.0f);
    cadence_esp32_set_pitch(&tts, 1.0f);

    cadence_esp32_set_voice(&tts, CADENCE_VOICE_AR_TARIQ);
    cadence_esp32_speak(&tts, "مرحبا بكم في محرك كادنس بالس على شريحة إي إس بي.", on_pcm, NULL);

    cadence_esp32_set_voice(&tts, CADENCE_VOICE_EN_JMK);
    cadence_esp32_speak(&tts, "Hello from Cadence Pulse on ESP32!", on_pcm, NULL);
}
```

## Platform 2: Windows x64 (DLL plus BARQ)

The Windows build gives you `windows/cadence_pulse_x64.dll` (354 KB, statically linked against libgcc so there are no mystery MinGW runtime errors) alongside `windows/barq.dll` and `barq/barq.tash`. It uses the exact same `voices/` folder as Android.

### Instant Python Test on Windows

From the repository root:

```bash
python windows/example_python.py
```

That script loads `Daniel` for English and `Tariq Cadence Pulse` for Arabic, boots `barq.dll` with `barq/barq.tash` automatically, diacritizes raw Arabic text on the fly, and writes `cadence_en_demo.wav` and `cadence_ar_demo.wav`.

### Using From C or C++ on Windows

Link against `windows/cadence_pulse_x64.lib`, include `include/cadence_pulse.h` and `include/cadence_pulse_ar.h`, and keep `cadence_pulse_x64.dll` and `barq.dll` next to your executable:

```c
#include "cadence_pulse.h"
#include "cadence_pulse_ar.h"

CadenceArEngine *ar = cadence_ar_create("voices/ar/cadence_hnm_ar.bin");
cadence_ar_init_barq(ar, "windows/barq.dll", "barq/barq.tash");
cadence_ar_set_voice_by_name(ar, "Tariq Cadence Pulse");

int n_samples = 0;
int16_t *pcm = cadence_ar_synthesize_auto_buffer(ar, "مرحبا بكم في كادنس بالس", &n_samples);
/* Play or save 16 kHz mono int16 PCM, then free */
cadence_ar_free_buffer(pcm);
cadence_ar_destroy(ar);
```

## Platform 3: Linux x64 (Shared Library plus BARQ)

The Linux build ships `linux/libcadence_pulse.so` (119 KB) and `linux/libbarq.so` (compiled cleanly with no bleeding-edge glibc surprises), reading the same shared `voices/` and `barq/barq.tash` files.

### Instant Python Test on Linux

From the repository root:

```bash
python3 linux/example_python.py
```

### Using From C or C++ on Linux

```bash
gcc my_app.c -Iinclude -Llinux -lcadence_pulse -Wl,-rpath,'$ORIGIN/linux' -o my_app
```

Call `cadence_ar_init_barq` with `linux/libbarq.so` and `barq/barq.tash` to enable automatic Arabic diacritization, or pass pre-diacritized Arabic directly to `cadence_ar_synthesize_stream` and `cadence_ar_synthesize_buffer`.

## Platform 4: Android (Kotlin, Java, and NDK)

The Android SDK ships as two drop-in AAR archives supporting Android 7.0 (API 24) through Android 16 (API 36) with zero third-party dependencies.

### Step 1: Add the AAR to Your App

1. Pick `libs/cadence-pulse-android-64bit.aar` for modern 64-bit phones and tablets (`arm64-v8a` and `x86_64`) or `libs/cadence-pulse-android-32bit.aar` for legacy 32-bit devices (`armeabi-v7a` and `x86`).
2. Copy the chosen `.aar` into `app/libs/`.
3. Add it to `app/build.gradle.kts`:

```kotlin
dependencies {
    implementation(files("libs/cadence-pulse-android-64bit.aar"))
}
```

If you build separate 32-bit and 64-bit APKs from one project, place each AAR in its own Gradle product flavor instead of adding both to the same build variant.

### Step 2: Deploy the Shared voices Folder

Copy `voices/` into `app/src/main/assets/voices/` to bundle it inside your APK, or download it at runtime into `context.filesDir` and load it dynamically.

### Quick Start in Kotlin

Always run synthesis on a background thread so your UI stays silky smooth:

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
    player.speak(engine, "Hello! Cadence Pulse is running offline on Android.")
}.start()

// Cancel from any thread in roughly 5 ms
player.stop(engine)

// Release native memory when done
player.close()
engine.close()
```

### Bolting In BARQ on Android

Cadence Pulse gives you a one-line `ArabicDiacritizer` hook so you can bolt in BARQ (`com.planetblindtech.barq.barq`) or any other diacritizer at runtime:

```kotlin
import com.planetblindtech.barq.barq

val barqEngine = barq.fromAssets(context)
engine.setArabicDiacritizer { text -> barqEngine.diacritize(text) }

engine.setVoice("ar-tariq")
player.speak(engine, "مرحبا بكم في محرك كادنس بالس لعام 2026.")
```

By default, Cadence automatically wraps your diacritizer with `preArabicDiacritize` (number and year expansion plus tatweel stripping) and `postArabicDiacritize` (restoring user diacritics and applying MSA al-waqf pausal rules). Disable that wrapper anytime with `engine.setArabicPrePostProcessingEnabled(false)`.

### Custom Pronunciation Rules on Android

Register per-language (`en`, `ar`, or `*`) pronunciation overrides in code or load them dynamically from a UTF-8 TSV file:

```kotlin
engine.getCustomRules("en")
    .addWordRule("API", "A P I")
    .addWordRule("SQL", "sequel")

engine.getCustomRules("ar")
    .addWordRule("Android", "أندرويد")
```

## License

This repository is licensed under the GNU General Public License v3.0. See `LICENSE` for full terms.
