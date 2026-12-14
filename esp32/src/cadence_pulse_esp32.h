/*
 * Cadence Pulse Multi-Platform HNM TTS Library (ESP32 / Windows / Linux)
 * Pure C99 Harmonic plus Noise Model (HNM) engine with modular voicebanks.
 *
 * ESP32 Voice Selection (override via compiler flags -DCADENCE_ENABLE_...=0):
 *   CADENCE_ENABLE_ARABIC  (default 1) — Tariq Arabic MSA (327 KB) + 8,693-word hardcoded diacritizer (115 KB)
 *   CADENCE_ENABLE_ENGLISH (default 1) — JMK English Male (238 KB) + lightweight English G2P
 *
 * Set either macro to 0 on 4 MB ESP32 boards to save Flash, or leave both at 1 on 8/16 MB ESP32-S3 boards.
 */
#ifndef CADENCE_PULSE_ESP32_H
#define CADENCE_PULSE_ESP32_H

#include <stdint.h>
#include <stddef.h>

#ifndef CADENCE_ENABLE_ARABIC
#define CADENCE_ENABLE_ARABIC 1
#endif

#ifndef CADENCE_ENABLE_ENGLISH
#define CADENCE_ENABLE_ENGLISH 1
#endif

#if defined(_WIN32) || defined(__CYGWIN__)
  #if defined(CADENCE_BUILD_DLL)
    #define CADENCE_EXPORT __declspec(dllexport)
  #elif defined(CADENCE_USE_DLL)
    #define CADENCE_EXPORT __declspec(dllimport)
  #else
    #define CADENCE_EXPORT
  #endif
#elif defined(__GNUC__) && defined(CADENCE_DESKTOP_LIB)
  #define CADENCE_EXPORT __attribute__((visibility("default")))
#else
  #define CADENCE_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define CADENCE_SR          16000
#define CADENCE_HOP_SAMPLES 160   /* 10 ms streaming frames */

typedef struct {
    const char *id;
    const char *name;
    const char *lang;
    float base_f0_hz;
    uint16_t num_phones;
    uint16_t num_diphones;
    uint8_t frame_bytes;
    uint8_t mono_frames;
    uint8_t diphone_frames;
    const uint8_t *mono_durs_ms;
    const uint8_t *mono_data;
    const uint16_t *diphone_keys;
    const uint8_t *diphone_data;
} CadenceHnmVoice;

typedef struct {
    const CadenceHnmVoice *voice;
    float rate;        /* 0.5 .. 3.5 (1.0 = natural speed) */
    float pitch_scale; /* 0.6 .. 1.6 (1.0 = speaker default) */
    float breathiness; /* 0.4 .. 1.5 (1.0 = warm natural air) */
    float inflection;  /* 0.0 .. 1.5 (1.0 = natural prosody) */
    volatile int cancel_flag;
    double phase;
    uint32_t rng;
    float ola_buf[128];
} CadenceEsp32Ctx;

/* Streaming PCM callback: receives 160-sample (10 ms) 16-bit mono 16 kHz PCM chunks */
typedef void (*CadencePcmCb)(const int16_t *samples, size_t n_samples, void *user_data);

CADENCE_EXPORT void cadence_esp32_init(CadenceEsp32Ctx *ctx, const CadenceHnmVoice *voice);
CADENCE_EXPORT void cadence_esp32_set_voice(CadenceEsp32Ctx *ctx, const CadenceHnmVoice *voice);
CADENCE_EXPORT void cadence_esp32_set_voice_by_id(CadenceEsp32Ctx *ctx, const char *voice_id);
CADENCE_EXPORT void cadence_esp32_cancel(CadenceEsp32Ctx *ctx);

/* Speak UTF-8 text using the currently selected voice (auto-routes Arabic or English) */
CADENCE_EXPORT int cadence_esp32_speak(CadenceEsp32Ctx *ctx, const char *utf8_text,
                                       CadencePcmCb cb, void *user_data);

#if CADENCE_ENABLE_ARABIC
CADENCE_EXPORT const CadenceHnmVoice *cadence_voice_ar_tariq(void);
CADENCE_EXPORT size_t cadence_ar_diacritize(const char *utf8_in, char *utf8_out, size_t out_cap);
CADENCE_EXPORT int cadence_esp32_speak_ar(CadenceEsp32Ctx *ctx, const char *utf8_text,
                                          CadencePcmCb cb, void *user_data);
#endif

#if CADENCE_ENABLE_ENGLISH
CADENCE_EXPORT const CadenceHnmVoice *cadence_voice_en_jmk(void);
CADENCE_EXPORT int cadence_esp32_speak_en(CadenceEsp32Ctx *ctx, const char *utf8_text,
                                          CadencePcmCb cb, void *user_data);
#endif

/* Desktop-only convenience API (Windows DLL / Linux SO): BARQ loader + WAV file export */
#ifdef CADENCE_DESKTOP_LIB
CADENCE_EXPORT CadenceEsp32Ctx *cadence_desktop_create(const char *voice_id);
CADENCE_EXPORT void cadence_desktop_destroy(CadenceEsp32Ctx *ctx);
CADENCE_EXPORT void cadence_desktop_set_params(CadenceEsp32Ctx *ctx, float rate, float pitch,
                                               float breathiness, float inflection);
CADENCE_EXPORT int cadence_desktop_load_barq(const char *barq_lib_path, const char *model_path);
CADENCE_EXPORT void cadence_desktop_unload_barq(void);
CADENCE_EXPORT int cadence_desktop_speak_to_wav(CadenceEsp32Ctx *ctx, const char *utf8_text,
                                                const char *wav_path);
#endif

#ifdef __cplusplus
}
#endif
#endif /* CADENCE_PULSE_ESP32_H */
