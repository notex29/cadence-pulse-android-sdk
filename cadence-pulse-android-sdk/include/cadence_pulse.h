/*
 * cadence_pulse.h — Cadence Pulse v7.2 Pure-C Real-Time Streaming TTS Engine
 *
 * Zero external dependencies (C99 + libm only). No ONNX Runtime. No WORLD.
 * Pitch-Synchronous Minimum-Phase Glottal + Dual-Band 1024-pt Aperiodic Vocoder.
 * 22 Sculpted English Studio Voices + 9-Rule Linguistic Inflection Engine.
 * Sub-clause ring-buffer streaming for ultra-low Time-To-First-Audio (TTFA).
 */
#ifndef CADENCE_PULSE_H
#define CADENCE_PULSE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) || defined(__CYGWIN__)
  #if defined(CADENCE_BUILD_DLL)
    #define CADENCE_API __declspec(dllexport)
  #elif defined(CADENCE_USE_DLL)
    #define CADENCE_API __declspec(dllimport)
  #else
    #define CADENCE_API
  #endif
#elif defined(__GNUC__) && __GNUC__ >= 4
  #define CADENCE_API __attribute__((visibility("default")))
#else
  #define CADENCE_API
#endif

/* Opaque engine handle (thread-safe across distinct handles; one active synth per handle) */
typedef struct CadenceEngine CadenceEngine;

/*
 * Streaming audio callback.
 * Receives 16-bit signed mono little-endian PCM at 16000 Hz in ~20-32 ms chunks.
 * Return 0 to continue synthesis, or non-zero to immediately cancel.
 */
typedef int (*cadence_audio_cb)(const int16_t *pcm, int num_samples, void *userdata);

/* Engine lifecycle */
CADENCE_API CadenceEngine *cadence_create(const char *model_path, const char *dict_path);
CADENCE_API CadenceEngine *cadence_create_from_memory(
    const uint8_t *model_data, size_t model_size,
    const uint8_t *dict_data,  size_t dict_size);
CADENCE_API void cadence_destroy(CadenceEngine *eng);

/* Reset streaming DSP state & clear any pending cancellation flag */
CADENCE_API void cadence_reset(CadenceEngine *eng);

/*
 * Immediately cancel an in-progress synthesis from another thread.
 * Checked every pitch period (~5 ms) inside the streaming vocoder loop.
 */
CADENCE_API void cadence_cancel(CadenceEngine *eng);

/* Voice discovery & selection (22 sculpted English voices, IDs 0..21) */
CADENCE_API int         cadence_get_voice_count(void);
CADENCE_API const char *cadence_get_voice_name(int voice_id);
CADENCE_API const char *cadence_get_voice_category(int voice_id);
CADENCE_API int         cadence_find_voice(const char *name);
CADENCE_API int         cadence_set_voice(CadenceEngine *eng, int voice_id);
CADENCE_API int         cadence_set_voice_by_name(CadenceEngine *eng, const char *name);

/* Speech parameters */
CADENCE_API void cadence_set_rate(CadenceEngine *eng, float rate);             /* 0.40 .. 4.00 (default 1.00) */
CADENCE_API void cadence_set_pitch(CadenceEngine *eng, float pitch);           /* 0.50 .. 2.00 (default 1.00) */
CADENCE_API void cadence_set_inflection(CadenceEngine *eng, float inflection); /* 0.00 .. 2.00 (default 1.00 = lively) */
CADENCE_API void cadence_set_volume(CadenceEngine *eng, float volume);         /* 0.00 .. 2.00 (default 1.00) */

/* Engine info */
CADENCE_API int         cadence_get_sample_rate(const CadenceEngine *eng);     /* 16000 Hz */
CADENCE_API const char *cadence_get_version(void);

/*
 * Real-time streaming synthesis (UTF-8 text).
 * Invokes `cb` every ~320 samples (20 ms) directly from inside the vocoder loop.
 * Returns:
 *   0  = completed normally
 *   1  = cancelled via cadence_cancel() or non-zero callback return
 *  <0  = invalid argument or internal error
 */
CADENCE_API int cadence_synthesize_stream(
    CadenceEngine *eng,
    const char *utf8_text,
    cadence_audio_cb cb,
    void *userdata);

/*
 * Convenience one-shot synthesis into a newly allocated int16_t PCM buffer.
 * Caller must free the returned buffer with cadence_free_buffer().
 * Returns NULL on error or empty output.
 */
CADENCE_API int16_t *cadence_synthesize_buffer(
    CadenceEngine *eng,
    const char *utf8_text,
    int *out_num_samples);

CADENCE_API void cadence_free_buffer(int16_t *buf);

#ifdef __cplusplus
}
#endif

#endif /* CADENCE_PULSE_H */
