#ifndef CADENCE_PULSE_AR_H
#define CADENCE_PULSE_AR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) || defined(__CYGWIN__)
  #ifdef CADENCE_AR_EXPORTS
    #define CADENCE_AR_API __declspec(dllexport)
  #else
    #define CADENCE_AR_API
  #endif
#elif defined(__GNUC__) && __GNUC__ >= 4
  #define CADENCE_AR_API __attribute__((visibility("default")))
#else
  #define CADENCE_AR_API
#endif

typedef struct CadenceArEngine CadenceArEngine;

/* Streaming PCM audio callback (16-bit signed mono @ 16 kHz). Return 0 to continue, non-zero to cancel. */
typedef int (*cadence_ar_audio_cb)(const int16_t *pcm, int num_samples, void *userdata);

CADENCE_AR_API CadenceArEngine *cadence_ar_create_from_memory(const uint8_t *model_data, size_t model_size);
CADENCE_AR_API CadenceArEngine *cadence_ar_create(const char *model_path);
CADENCE_AR_API void             cadence_ar_destroy(CadenceArEngine *eng);

CADENCE_AR_API void cadence_ar_reset(CadenceArEngine *eng);
CADENCE_AR_API void cadence_ar_cancel(CadenceArEngine *eng);

CADENCE_AR_API int         cadence_ar_get_voice_count(void);
CADENCE_AR_API const char *cadence_ar_get_voice_name(int voice_id);
CADENCE_AR_API const char *cadence_ar_get_voice_category(int voice_id);
CADENCE_AR_API int         cadence_ar_find_voice(const char *name);

CADENCE_AR_API int  cadence_ar_set_voice(CadenceArEngine *eng, int voice_id);
CADENCE_AR_API int  cadence_ar_set_voice_by_name(CadenceArEngine *eng, const char *name);
CADENCE_AR_API void cadence_ar_set_rate(CadenceArEngine *eng, float rate);
CADENCE_AR_API void cadence_ar_set_pitch(CadenceArEngine *eng, float pitch);
CADENCE_AR_API void cadence_ar_set_inflection(CadenceArEngine *eng, float inflection);
CADENCE_AR_API void cadence_ar_set_volume(CadenceArEngine *eng, float volume);
CADENCE_AR_API int  cadence_ar_get_sample_rate(const CadenceArEngine *eng);
CADENCE_AR_API const char *cadence_ar_get_version(void);

/* Pre-BARQ text enhancer: expands Western & Arabic-Indic numbers/years to Arabic words,
 * strips tatweel, normalizes variants so BARQ diacritizes everything in grammatical context. */
CADENCE_AR_API int cadence_ar_pre_barq(const char *utf8_in, char *utf8_out, int max_out);

/* Post-BARQ enhancer: restores any user-supplied diacritics from raw_in onto barq_out
 * and applies MSA pausal (al-waqf) rules at clause/sentence boundaries. */
CADENCE_AR_API int cadence_ar_post_barq(const char *raw_in, const char *barq_out, char *utf8_out, int max_out);

/* Synthesize diacritized Arabic UTF-8 with real-time 20 ms streaming PCM chunks. */
CADENCE_AR_API int cadence_ar_synthesize_stream(CadenceArEngine *eng, const char *utf8_text,
                                                cadence_ar_audio_cb cb, void *userdata);

#ifdef __cplusplus
}
#endif

#endif /* CADENCE_PULSE_AR_H */
