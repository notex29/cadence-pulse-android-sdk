# Cadence Pulse Android Library (English and Arabic)

Cadence Pulse is a lightweight, offline, pure-C neural text-to-speech library for Android with real-time 16 kHz mono PCM streaming (~20 ms chunk latency) and instant cancellation.

This SDK ships as two ready-to-drop-in Android Library archives (AAR), a separate dynamic `voices/` folder, and optional C headers for NDK projects:

- `libs/cadence-pulse-android-64bit.aar` — 64-bit native library (`arm64-v8a` and `x86_64`) with 16 KB page-size alignment for Android 15 and 16+.
- `libs/cadence-pulse-android-32bit.aar` — 32-bit native library (`armeabi-v7a` and `x86`) for legacy 32-bit Android devices and emulators.
- `voices/` — External voice models and `voices.json` manifest (English and Arabic).
- `include/` — Optional native C headers (`cadence_pulse.h` and `cadence_pulse_ar.h`) if you also link from C or C++.

Zero third-party dependencies are required. The library works in both Kotlin and Java Android apps on Android 7.0 (API 24) through Android 16 (API 36).

## Included Voices

English (`en`, model `voices/en/cadence_hnm.bin` + `voices/en/cadence_hnm_dict.bin`):

- `en-daniel` — Daniel (Enhanced, male)
- `en-claire` — Claire (Enhanced, female)
- `en-daniel-legacy` — Daniel (Legacy, male)
- `en-claire-legacy` — Claire (Legacy, female)

Arabic (`ar`, model `voices/ar/cadence_hnm_ar.bin`):

- `ar-tariq` — Tariq Cadence Pulse (Arabic, male)
- `ar-layla` — Layla Cadence Pulse (Arabic, female)

## Step 1: Add the Library to Your Android App

An AAR file is the standard Android library package. It already contains both the Java/Kotlin API classes (`com.cadence.pulse.*`) and the compiled native `libcadence_pulse.so` shared library.

1. Choose the archive you need:
   - Use `cadence-pulse-android-64bit.aar` for modern 64-bit Android phones and tablets (`arm64-v8a` / `x86_64`).
   - Use `cadence-pulse-android-32bit.aar` for 32-bit Android devices (`armeabi-v7a` / `x86`).
2. Copy the chosen `.aar` file into your Android app module's `app/libs/` folder (create the `libs` folder if it does not exist).
3. Register the `.aar` in your `app/build.gradle.kts` (Kotlin DSL):

```kotlin
dependencies {
    implementation(files("libs/cadence-pulse-android-64bit.aar"))
}
```

Or in `app/build.gradle` (Groovy DSL):

```groovy
dependencies {
    implementation files('libs/cadence-pulse-android-64bit.aar')
}
```

4. Sync Gradle in Android Studio. That is all you need to import `com.cadence.pulse.*`.

Note: If you want separate 32-bit and 64-bit APKs from one project, place both AARs in separate Gradle product flavors (for example `arm64Implementation` and `arm32Implementation`). Do not add both AARs to the same build variant at the same time because both provide the same `com.cadence.pulse` classes.

## Step 2: Add the Dynamic voices Folder

Models are never hardcoded inside the AAR. You can deploy the `voices/` folder in either of two ways:

Option A: Bundle inside APK assets. Copy the entire `voices/` folder into `app/src/main/assets/voices/`. Then load it with:

```kotlin
val engine = CadenceEngine.fromAssets(context)
```

Option B: Load dynamically from disk or downloaded storage. Place the `voices/` folder anywhere readable by your app (such as `context.filesDir` or an external folder downloaded at runtime). Then load it with:

```kotlin
val voicesDir = File(context.filesDir, "voices")
val engine = CadenceEngine.fromVoicesDirectory(voicesDir)
```

You can also load only English, only Arabic, or load models directly from raw `ByteArray` buffers at runtime:

```kotlin
val engine = CadenceEngine()
engine.loadEnglishFromFiles(
    File(voicesDir, "en/cadence_hnm.bin"),
    File(voicesDir, "en/cadence_hnm_dict.bin")
)
engine.loadArabicFromFile(File(voicesDir, "ar/cadence_hnm_ar.bin"))
```

You can call `engine.unloadLanguage("en")` or `engine.unloadLanguage("ar")` at any time to free native memory.

## Quick Start (Kotlin)

Always run synthesis on a background thread so the UI stays responsive.

```kotlin
import com.cadence.pulse.CadenceAudioPlayer
import com.cadence.pulse.CadenceEngine

val engine = CadenceEngine.fromAssets(context)
val player = CadenceAudioPlayer()

// Optional speech settings
engine.rate = 1.0f        // 0.40 .. 4.00
engine.pitch = 1.0f       // 0.50 .. 2.00
engine.inflection = 1.0f  // 0.00 .. 2.00
engine.volume = 1.0f      // 0.00 .. 2.00

// Speak in English on a background thread
Thread {
    engine.setVoice("en-daniel")
    player.speak(engine, "Hello! Cadence Pulse is running offline on Android.")
}.start()

// Interrupt immediately from any thread (~5 ms stop latency)
player.stop(engine)

// Clean up when your Activity or Service is destroyed
player.close()
engine.close()
```

## Quick Start (Java)

```java
import com.cadence.pulse.CadenceAudioPlayer;
import com.cadence.pulse.CadenceEngine;

CadenceEngine engine = CadenceEngine.fromAssets(context);
CadenceAudioPlayer player = new CadenceAudioPlayer();

engine.setVoice("en-claire");
engine.setRate(1.05f);

new Thread(() -> {
    player.speak(engine, "Welcome to Cadence Pulse.");
}).start();
```

## Low-Level Streaming or Saving WAV Files

If you want raw PCM audio chunks for your own `AudioTrack`, Android `TextToSpeechService`, or audio mixer:

```kotlin
engine.setVoice("en-daniel")
engine.synthesizeStream("Streaming twenty millisecond chunks.") { pcm16, sampleCount ->
    // pcm16 is 16-bit signed mono PCM at 16000 Hz
    // Return true to continue, or false to cancel immediately
    true
}
```

Or generate a complete PCM array or WAV file in one call:

```kotlin
val pcmSamples: ShortArray = engine.synthesizeToPcm("Hello world", "en-daniel")
val wavBytes: ByteArray = engine.synthesizeToWav("Hello world", "en-claire")
File(context.cacheDir, "speech.wav").writeBytes(wavBytes)
```

## Bolting In BARQ or Any Other Arabic Diacritizer

Arabic synthesis sounds best when text is diacritized (vocalized with tashkeel). Cadence Pulse does not lock you into any single diacritizer. Instead, it provides a one-line `ArabicDiacritizer` hook so you can bolt in BARQ, swap in another engine, or disable diacritization at runtime.

### Bolting In BARQ

If your app includes BARQ (`com.planetblindtech.barq.barq`):

```kotlin
import com.planetblindtech.barq.barq

val barqEngine = barq.fromAssets(context)
engine.setArabicDiacritizer { text -> barqEngine.diacritize(text) }

engine.setVoice("ar-tariq")
player.speak(engine, "مرحبا بكم في محرك كادينس بولس لعام 2026.")
```

In Java:

```java
barq barqEngine = barq.fromAssets(context);
engine.setArabicDiacritizer(barqEngine::diacritize);
```

By default (`engine.setArabicPrePostProcessingEnabled(true)`), Cadence automatically runs two native Arabic helpers around whatever diacritizer you bolt in:

1. Before your diacritizer runs: `preArabicDiacritize` expands Western and Arabic-Indic numbers and years into Arabic words, strips tatweel, and normalizes letter variants so your diacritizer sees full grammatical context.
2. After your diacritizer runs: `postArabicDiacritize` restores any diacritics the user explicitly typed and applies Modern Standard Arabic pausal (al-waqf) rules at clause boundaries.

If your diacritizer already handles numbers and pausal rules on its own, disable the automatic wrapper:

```kotlin
engine.setArabicPrePostProcessingEnabled(false)
```

### Bolting In Any Other Diacritizer

Swap BARQ for any other local library, custom engine, or network diacritizer at any time:

```kotlin
engine.setArabicDiacritizer { arabicText ->
    myCustomDiacritizer.vocalize(arabicText)
}
```

To detach the diacritizer completely (for example, when passing already-diacritized Arabic text):

```kotlin
engine.setArabicDiacritizer(null)
```

## Custom Pronunciation Rules and Dynamic Preprocessors

Cadence Pulse includes a built-in dynamic `CustomRuleSet` per language (`"en"`, `"ar"`, or `"*"` for all languages) plus a priority-ordered `TextPreprocessor` pipeline.

### Adding Custom Rules in Code

```kotlin
// English custom rules
engine.getCustomRules("en")
    .addWordRule("API", "A P I")
    .addWordRule("SQL", "sequel")
    .addLiteralRule("v3.1", "version three point one")
    .addRegexRule("(\\d+)%", "$1 percent")

// Arabic custom rules (applied before the diacritizer)
engine.getCustomRules("ar")
    .addWordRule("PDF", "بي دي إف")
    .addWordRule("Android", "أندرويد")

// Global rules (applied to every language)
engine.getCustomRules("*")
    .addLiteralRule("...", ", ")
```

### Loading Rules Dynamically From a TSV File

You can ship or download plain UTF-8 `.tsv` rule files and load them at runtime without rebuilding your app:

```text
# Lines starting with # are comments
word	API	A P I
word	NVDA	N V D A
literal	C++	C plus plus
regex	(\d+)\s*km	$1 kilometers
```

Load it with one line:

```kotlin
engine.getCustomRules("en").loadFromFile(File(voicesDir, "rules_en.tsv"))
```

### Adding Custom Preprocessor Plugins

For full programmatic control, register any `TextPreprocessor` lambda or class with a language scope (`"en"`, `"ar"`, or `"*"`) and a priority number. Lower priority numbers run first. The Arabic diacritizer stage runs at priority `500`, so:

- Priority below `500` runs before BARQ or your Arabic diacritizer.
- Priority `500` or higher runs after BARQ or your Arabic diacritizer.

```kotlin
// Runs before the Arabic diacritizer (priority 200)
engine.addPreprocessor("ar", 200, "strip-urls") { text, _ ->
    text.replace(Regex("https?://\\S+"), "رابط")
}

// Runs after the Arabic diacritizer (priority 600)
engine.addPreprocessor("ar", 600, "brand-fix") { text, _ ->
    text.replace("كادينس", "كادِينْس")
}

// Remove a plugin at runtime by its tag
engine.removePreprocessor("strip-urls")
```

### Debugging Your Pipeline

Call `previewProcessedText` to see the exact string produced by your custom rules, preprocessors, and diacritizer before audio is synthesized:

```kotlin
val finalArabic = engine.previewProcessedText("عام 2026 مع Android", "ar")
```

## Discovering Voices Dynamically

Query whatever voices were actually loaded from your `voices/` folder:

```kotlin
for (voice in engine.voices) {
    println("${voice.id} | ${voice.name} | ${voice.language} | ${voice.category}")
}
```

## Using Inside an Android TextToSpeechService

In `onSynthesizeText(SynthesisRequest request, SynthesisCallback callback)`:

```kotlin
callback.start(16000, AudioFormat.ENCODING_PCM_16BIT, 1)
val byteBuf = ByteArray(4096)

engine.synthesizeStream(request.charSequenceText.toString()) { pcm16, count ->
    val byteCount = count * 2
    val out = if (byteCount <= byteBuf.size) byteBuf else ByteArray(byteCount)
    for (i in 0 until count) {
        val s = pcm16[i].toInt()
        out[i * 2] = (s and 0xFF).toByte()
        out[i * 2 + 1] = ((s ushr 8) and 0xFF).toByte()
    }
    callback.audioAvailable(out, 0, byteCount) == TextToSpeech.SUCCESS
}
callback.done()
```

And in `onStop()`, simply call `engine.cancel()`.
