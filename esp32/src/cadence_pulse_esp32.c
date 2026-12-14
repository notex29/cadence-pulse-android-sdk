/*
 * Cadence Pulse Multi-Platform HNM TTS Engine (ESP32 / Windows x64 DLL / Linux x64 SO)
 * Pure C99 Harmonic plus Noise Model (HNM) vocoder + modular voicebanks.
 * Zero neural networks, zero external dependencies, zero heap malloc on ESP32.
 */
#include "cadence_pulse_esp32.h"

#if CADENCE_ENABLE_ARABIC
#include "ar_diac_lex.h"
#include "voice_ar_tariq.h"
#endif

#if CADENCE_ENABLE_ENGLISH
#include "voice_en_jmk.h"
#endif

#include <ctype.h>
#include <math.h>
#include <string.h>

#ifdef CADENCE_DESKTOP_LIB
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ══════════════════════════════════════════════════════════════════════
 * 1. Optional Desktop BARQ Dynamic Bridge (Windows barq.dll / Linux libbarq.so)
 * ══════════════════════════════════════════════════════════════════════ */
#ifdef CADENCE_DESKTOP_LIB
typedef void *(*barq_create_fn)(const char *);
typedef void  (*barq_destroy_fn)(void *);
typedef int   (*barq_diac_into_fn)(void *, const char *, size_t, char *, size_t, size_t *);

static struct {
#ifdef _WIN32
    HMODULE lib;
#else
    void *lib;
#endif
    void *handle;
    barq_create_fn create_fn;
    barq_destroy_fn destroy_fn;
    barq_diac_into_fn diac_into_fn;
} g_barq = {0};

CADENCE_EXPORT int cadence_desktop_load_barq(const char *barq_lib_path, const char *model_path) {
    cadence_desktop_unload_barq();
    if (!barq_lib_path || !model_path) return 0;
#ifdef _WIN32
    g_barq.lib = LoadLibraryA(barq_lib_path);
    if (!g_barq.lib) return 0;
    g_barq.create_fn    = (barq_create_fn)GetProcAddress(g_barq.lib, "barq_create");
    g_barq.destroy_fn   = (barq_destroy_fn)GetProcAddress(g_barq.lib, "barq_destroy");
    g_barq.diac_into_fn = (barq_diac_into_fn)GetProcAddress(g_barq.lib, "barq_diacritize_into");
#else
    g_barq.lib = dlopen(barq_lib_path, RTLD_NOW);
    if (!g_barq.lib) return 0;
    g_barq.create_fn    = (barq_create_fn)dlsym(g_barq.lib, "barq_create");
    g_barq.destroy_fn   = (barq_destroy_fn)dlsym(g_barq.lib, "barq_destroy");
    g_barq.diac_into_fn = (barq_diac_into_fn)dlsym(g_barq.lib, "barq_diacritize_into");
#endif
    if (!g_barq.create_fn || !g_barq.destroy_fn || !g_barq.diac_into_fn) {
        cadence_desktop_unload_barq();
        return 0;
    }
    g_barq.handle = g_barq.create_fn(model_path);
    if (!g_barq.handle) {
        cadence_desktop_unload_barq();
        return 0;
    }
    return 1;
}

CADENCE_EXPORT void cadence_desktop_unload_barq(void) {
    if (g_barq.handle && g_barq.destroy_fn) g_barq.destroy_fn(g_barq.handle);
    if (g_barq.lib) {
#ifdef _WIN32
        FreeLibrary(g_barq.lib);
#else
        dlclose(g_barq.lib);
#endif
    }
    memset(&g_barq, 0, sizeof(g_barq));
}
#endif

/* ══════════════════════════════════════════════════════════════════════
 * 2. Core Pure-C99 HNM Vocoder (128-pt IFFT Overlap-Add + Dispersed Harmonics)
 * ══════════════════════════════════════════════════════════════════════ */
static void fft128_ifft(float *re, float *im) {
    int j = 0;
    for (int i = 1; i < 128; i++) {
        int bit = 64;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float tr = re[i]; re[i] = re[j]; re[j] = tr;
            float ti = im[i]; im[i] = im[j]; im[j] = ti;
        }
    }
    for (int len = 2; len <= 128; len <<= 1) {
        float ang = (float)(2.0 * M_PI / (double)len);
        float wlen_r = cosf(ang), wlen_i = sinf(ang);
        int half = len >> 1;
        for (int i = 0; i < 128; i += len) {
            float wr = 1.0f, wi = 0.0f;
            for (int k = 0; k < half; k++) {
                float ur = re[i + k], ui = im[i + k];
                float vr = re[i + k + half] * wr - im[i + k + half] * wi;
                float vi = re[i + k + half] * wi + im[i + k + half] * wr;
                re[i + k] = ur + vr; im[i + k] = ui + vi;
                re[i + k + half] = ur - vr; im[i + k + half] = ui - vi;
                float nwr = wr * wlen_r - wi * wlen_i;
                wi = wr * wlen_i + wi * wlen_r;
                wr = nwr;
            }
        }
    }
    for (int i = 0; i < 128; i++) re[i] *= (1.0f / 128.0f);
}

static inline float xorshift_f32(uint32_t *st) {
    uint32_t x = *st;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *st = x;
    return ((float)(x & 0xFFFF) * (2.0f / 65535.0f)) - 1.0f;
}

static const uint8_t *find_diphone(const CadenceHnmVoice *v, uint8_t p1, uint8_t p2) {
    uint16_t key = (uint16_t)(((uint16_t)p1 << 8) | p2);
    int lo = 0, hi = (int)v->num_diphones - 1;
    while (lo <= hi) {
        int mid = lo + ((hi - lo) >> 1);
        uint16_t k = v->diphone_keys[mid];
        if (k == key) return &v->diphone_data[(size_t)mid * v->diphone_frames * v->frame_bytes];
        if (k < key) lo = mid + 1;
        else hi = mid - 1;
    }
    return NULL;
}

typedef struct {
    float h_db[24];
    float n_db[12];
    float mvf_hz;
    float gain;
} HnmFrame;

static void unpack_frame(const uint8_t *raw, HnmFrame *f) {
    for (int b = 0; b < 24; b++) f->h_db[b] = ((float)raw[b] * (75.0f / 255.0f)) - 75.0f;
    for (int b = 0; b < 12; b++) f->n_db[b] = ((float)raw[24 + b] * (75.0f / 255.0f)) - 75.0f;
    f->mvf_hz = (float)raw[36] * 30.0f;
    float rms_db = ((float)raw[37] * (48.0f / 255.0f)) - 48.0f;
    f->gain = powf(10.0f, rms_db / 20.0f);
}

static void interp_frame(const HnmFrame *a, const HnmFrame *b, float t, HnmFrame *out) {
    float it = 1.0f - t;
    for (int i = 0; i < 24; i++) out->h_db[i] = it * a->h_db[i] + t * b->h_db[i];
    for (int i = 0; i < 12; i++) out->n_db[i] = it * a->n_db[i] + t * b->n_db[i];
    out->mvf_hz = (a->mvf_hz > 10.0f && b->mvf_hz > 10.0f) ? (it * a->mvf_hz + t * b->mvf_hz)
                                                            : (t < 0.5f ? a->mvf_hz : b->mvf_hz);
    out->gain = it * a->gain + t * b->gain;
}

static void synth_hnm_hop(CadenceEsp32Ctx *ctx, const HnmFrame *fr, float f0_hz,
                          CadencePcmCb cb, void *user_data) {
    float y[CADENCE_HOP_SAMPLES];
    memset(y, 0, sizeof(y));

    if (fr->mvf_hz > 100.0f && f0_hz > 55.0f) {
        int max_h = (int)(fr->mvf_hz / f0_hz);
        if (max_h > 42) max_h = 42;
        float h_amp[43], h_disp[43];
        for (int k = 1; k <= max_h; k++) {
            float fk = f0_hz * (float)k;
            float fb = fk / 200.0f;
            int bi = (int)fb;
            float frac = fb - (float)bi;
            if (bi >= 23) { bi = 23; frac = 0.0f; }
            float db = (1.0f - frac) * fr->h_db[bi] + frac * fr->h_db[bi < 23 ? bi + 1 : 23];
            float edge = (fk > fr->mvf_hz * 0.80f) ? (1.0f - (fk - fr->mvf_hz * 0.80f) / (fr->mvf_hz * 0.22f)) : 1.0f;
            if (edge < 0.0f) edge = 0.0f;
            h_amp[k] = powf(10.0f, db / 20.0f) * edge * 0.24f;
            h_disp[k] = -0.055f * (float)(k * (k - 1));
        }

        double dphi = 2.0 * M_PI * (double)f0_hz / (double)CADENCE_SR;
        for (int n = 0; n < CADENCE_HOP_SAMPLES; n++) {
            ctx->phase += dphi;
            if (ctx->phase >= 2.0 * M_PI) ctx->phase -= 2.0 * M_PI;
            float s = 0.0f, phi = (float)ctx->phase;
            for (int k = 1; k <= max_h; k++) s += h_amp[k] * cosf((float)k * phi + h_disp[k]);
            y[n] = s;
        }
    }

    float noise_out[192];
    memset(noise_out, 0, sizeof(noise_out));
    for (int blk = 0; blk < 3; blk++) {
        float re[128], im[128];
        memset(re, 0, sizeof(re));
        memset(im, 0, sizeof(im));
        for (int k = 1; k < 64; k++) {
            float fk = (float)k * ((float)CADENCE_SR / 128.0f);
            int bi = (int)(fk / (8000.0f / 12.0f));
            if (bi > 11) bi = 11;
            float amp = powf(10.0f, fr->n_db[bi] / 20.0f);
            if (fr->mvf_hz > 100.0f) {
                float w_br = (fk < 1800.0f) ? 0.05f : (fk < fr->mvf_hz ? 0.18f : 0.65f);
                amp *= w_br * ctx->breathiness * 2.2f;
            } else {
                amp *= 3.8f;
            }
            float ang = xorshift_f32(&ctx->rng) * (float)M_PI;
            re[k] = amp * cosf(ang);
            im[k] = amp * sinf(ang);
            re[128 - k] = re[k];
            im[128 - k] = -im[k];
        }
        fft128_ifft(re, im);
        int base = blk * 64;
        for (int i = 0; i < 64; i++) {
            float w1 = 0.5f - 0.5f * cosf((float)(2.0 * M_PI * i / 128.0));
            float w2 = 0.5f - 0.5f * cosf((float)(2.0 * M_PI * (i + 64) / 128.0));
            if (base + i < 192) noise_out[base + i] += ctx->ola_buf[i] + re[i] * w1;
            ctx->ola_buf[i] = re[i + 64] * w2;
        }
    }

    int16_t pcm[CADENCE_HOP_SAMPLES];
    for (int n = 0; n < CADENCE_HOP_SAMPLES; n++) {
        float v = (y[n] + noise_out[n]) * 4.2f;
        if (v > 0.78f) v = 0.78f + 0.16f * tanhf((v - 0.78f) / 0.16f);
        else if (v < -0.78f) v = -0.78f + 0.16f * tanhf((v + 0.78f) / 0.16f);
        int32_t iv = (int32_t)(v * 32767.0f);
        if (iv > 32767) iv = 32767;
        if (iv < -32768) iv = -32768;
        pcm[n] = (int16_t)iv;
    }
    if (cb) cb(pcm, CADENCE_HOP_SAMPLES, user_data);
}

typedef struct {
    uint8_t ph;
    uint8_t stress;
    uint8_t pause_type;
} PhoneItem;

static void render_phone_stream(CadenceEsp32Ctx *ctx, const PhoneItem *seq, int n_seq,
                                int (*is_v_fn)(uint8_t), int (*dur_fn)(const CadenceHnmVoice *, PhoneItem, float),
                                CadencePcmCb cb, void *user_data) {
    const CadenceHnmVoice *v = ctx->voice;
    float base_f0 = v->base_f0_hz * ctx->pitch_scale;
    int c_start = 0;
    while (c_start < n_seq - 1 && !ctx->cancel_flag) {
        int c_end = c_start + 1;
        uint8_t ctype = 2;
        while (c_end < n_seq) {
            if (seq[c_end].ph == 0 && seq[c_end].pause_type > 0) {
                ctype = seq[c_end].pause_type;
                break;
            }
            c_end++;
        }
        if (c_end >= n_seq) c_end = n_seq - 1;

        int clause_hops = 0;
        for (int i = c_start; i < c_end; i++) clause_hops += dur_fn(v, seq[i], ctx->rate);
        if (clause_hops < 1) clause_hops = 1;

        int cur_hop = 0;
        for (int i = c_start; i < c_end && !ctx->cancel_flag; i++) {
            uint8_t p1 = seq[i].ph, p2 = seq[i + 1].ph;
            int n_hops = dur_fn(v, seq[i], ctx->rate);

            const uint8_t *dp = find_diphone(v, p1, p2);
            HnmFrame df[5];
            if (dp) {
                for (int k = 0; k < 5; k++) unpack_frame(dp + k * v->frame_bytes, &df[k]);
            } else {
                const uint8_t *m1 = &v->mono_data[(size_t)p1 * v->mono_frames * v->frame_bytes];
                const uint8_t *m2 = &v->mono_data[(size_t)p2 * v->mono_frames * v->frame_bytes];
                unpack_frame(m1 + 1 * v->frame_bytes, &df[0]);
                unpack_frame(m1 + 2 * v->frame_bytes, &df[1]);
                interp_frame(&df[1], &df[0], 0.5f, &df[2]);
                unpack_frame(m2 + 0 * v->frame_bytes, &df[3]);
                unpack_frame(m2 + 1 * v->frame_bytes, &df[4]);
            }

            for (int h = 0; h < n_hops && !ctx->cancel_flag; h++) {
                float u_dp = (n_hops > 1) ? ((float)h / (float)(n_hops - 1)) * 4.0f : 2.0f;
                int fidx = (int)u_dp;
                if (fidx >= 4) fidx = 3;
                HnmFrame fr;
                interp_frame(&df[fidx], &df[fidx + 1], u_dp - (float)fidx, &fr);

                float u = (float)cur_hop / (float)clause_hops;
                float decl = 1.08f - 0.18f * u;
                if (ctype == 2 && u > 0.78f) {
                    float tu = (u - 0.78f) / 0.22f;
                    decl -= 0.16f * ctx->inflection * (0.5f - 0.5f * cosf((float)M_PI * tu));
                } else if ((ctype == 1 || ctype == 6) && u > 0.80f) {
                    float tu = (u - 0.80f) / 0.20f;
                    decl += 0.12f * ctx->inflection * (0.5f - 0.5f * cosf((float)M_PI * tu));
                } else if (ctype == 3 && u > 0.70f) {
                    float tu = (u - 0.70f) / 0.30f;
                    decl += 0.30f * ctx->inflection * (0.5f - 0.5f * cosf((float)M_PI * tu));
                }
                if (seq[i].stress && is_v_fn(p1)) {
                    decl *= (1.0f + 0.08f * ctx->inflection * sinf((float)M_PI * (float)h / (float)n_hops));
                }
                synth_hnm_hop(ctx, &fr, base_f0 * decl, cb, user_data);
                cur_hop++;
            }
        }

        if (seq[c_end].ph == 0 && seq[c_end].pause_type > 0 && !ctx->cancel_flag) {
            int p_hops = dur_fn(v, seq[c_end], ctx->rate);
            HnmFrame sil_fr;
            memset(&sil_fr, 0, sizeof(sil_fr));
            for (int b = 0; b < 24; b++) sil_fr.h_db[b] = -80.0f;
            for (int b = 0; b < 12; b++) sil_fr.n_db[b] = -80.0f;
            for (int h = 0; h < p_hops; h++) synth_hnm_hop(ctx, &sil_fr, 0.0f, cb, user_data);
        }
        c_start = c_end + 1;
    }
}

/* ══════════════════════════════════════════════════════════════════════
 * 3. Modular Arabic Module (Hardcoded 8,693-Word Diacritizer + Tariq HNM)
 * ══════════════════════════════════════════════════════════════════════ */
#if CADENCE_ENABLE_ARABIC
static const uint16_t AR_CODE_TO_CP[37] = {
    0,
    0x0621, 0x0622, 0x0623, 0x0624, 0x0625, 0x0626, 0x0627, 0x0628,
    0x0629, 0x062A, 0x062B, 0x062C, 0x062D, 0x062E, 0x062F, 0x0630,
    0x0631, 0x0632, 0x0633, 0x0634, 0x0635, 0x0636, 0x0637, 0x0638,
    0x0639, 0x063A, 0x0641, 0x0642, 0x0643, 0x0644, 0x0645, 0x0646,
    0x0647, 0x0648, 0x0649, 0x064A
};

enum {
    D_NONE=0, D_FATHA=1, D_DAMMA=2, D_KASRA=3, D_SUKUN=4,
    D_FATHATAN=5, D_DAMMATAN=6, D_KASRATAN=7, D_SHADDA=8,
    D_SH_FATHA=9, D_SH_DAMMA=10, D_SH_KASRA=11,
    D_SH_FATHATAN=12, D_SH_DAMMATAN=13, D_SH_KASRATAN=14, D_SUP_ALEF=15
};
enum {
    C_HAMZA=1, C_MADDA=2, C_ALEF_H=3, C_WAW_H=4, C_ALEF_LH=5, C_YA_H=6,
    C_ALEF=7, C_BA=8, C_TA_MAR=9, C_TA=10, C_THA=11, C_JIM=12,
    C_HAA=13, C_KHA=14, C_DAL=15, C_DHAL=16, C_RA=17, C_ZAY=18,
    C_SIN=19, C_SHIN=20, C_SAD=21, C_DAD=22, C_TAA=23, C_ZAA=24,
    C_AYN=25, C_GHAYN=26, C_FA=27, C_QAF=28, C_KAF=29, C_LAM=30,
    C_MIM=31, C_NUN=32, C_HA=33, C_WAW=34, C_ALEF_MAQ=35, C_YA=36
};
enum {
    PH_SIL=0,
    PH_a=1, PH_i0=2, PH_u0=3, PH_aa=4, PH_ii0=5, PH_uu0=6,
    PH_A=7, PH_I0=8, PH_U0=9, PH_AA=10, PH_II0=11, PH_UU0=12,
    PH_GLOT=13, PH_b=14, PH_t=15, PH_th=16, PH_j=17, PH_H=18, PH_x=19,
    PH_d=20, PH_dh=21, PH_r=22, PH_z=23, PH_s=24, PH_sh=25,
    PH_S=26, PH_D=27, PH_T=28, PH_Z=29, PH_E=30, PH_g=31,
    PH_f=32, PH_q=33, PH_k=34, PH_l=35, PH_m=36, PH_n=37, PH_h=38, PH_w=39, PH_y=40,
    PH_bb=41, PH_tt=42, PH_jj=43, PH_HH=44, PH_xx=45, PH_dd=46, PH_rr=47, PH_zz=48,
    PH_ss=49, PH_shsh=50, PH_SS=51, PH_DD=52, PH_TT=53, PH_EE=54, PH_ff=55, PH_qq=56,
    PH_kk=57, PH_ll=58, PH_mm=59, PH_nn=60, PH_hh=61, PH_ww=62, PH_yy=63, PH_dhdh=64
};

static uint8_t cp_to_ar_code(uint32_t cp) {
    for (uint8_t i = 1; i <= 36; i++) if (AR_CODE_TO_CP[i] == cp) return i;
    return 0;
}
static int is_ar_diac_cp(uint32_t cp) { return (cp >= 0x064B && cp <= 0x0652) || cp == 0x0670; }
static int is_sun_code(uint8_t c) {
    return (c == C_TA || c == C_THA || c == C_DAL || c == C_DHAL || c == C_RA || c == C_ZAY ||
            c == C_SIN || c == C_SHIN || c == C_SAD || c == C_DAD || c == C_TAA || c == C_ZAA ||
            c == C_LAM || c == C_NUN);
}

static size_t utf8_decode(const char *s, uint32_t *cp) {
    const uint8_t *p = (const uint8_t *)s;
    if (p[0] < 0x80) { *cp = p[0]; return 1; }
    if ((p[0] & 0xE0) == 0xC0 && p[1]) { *cp = ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F); return 2; }
    if ((p[0] & 0xF0) == 0xE0 && p[1] && p[2]) {
        *cp = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F); return 3;
    }
    *cp = p[0]; return 1;
}

static size_t utf8_encode(uint32_t cp, char *out) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    return 0;
}

static int ar_lex_lookup(const uint8_t *codes, int len, uint8_t *diacs_out) {
    int lo = 0, hi = AR_LEX_COUNT - 1;
    while (lo <= hi) {
        int mid = lo + ((hi - lo) >> 1);
        const uint8_t *ent = &ar_lex_blob[ar_lex_offsets[mid]];
        int elen = ent[0];
        const uint8_t *ec = ent + 1;
        int minl = (len < elen) ? len : elen;
        int cmp = memcmp(codes, ec, (size_t)minl);
        if (cmp == 0) cmp = len - elen;
        if (cmp == 0) {
            const uint8_t *pd = ec + elen;
            for (int i = 0; i < len; i++)
                diacs_out[i] = (i & 1) ? ((pd[i >> 1] >> 4) & 0x0F) : (pd[i >> 1] & 0x0F);
            return 1;
        }
        if (cmp < 0) hi = mid - 1; else lo = mid + 1;
    }
    return 0;
}

static void ar_diac_morph_fallback(const uint8_t *c, int n, uint8_t *d) {
    memset(d, 0, (size_t)n);
    int start = 0;
    if (n >= 4 && c[0] == C_ALEF && c[1] == C_LAM) {
        d[0] = D_NONE;
        if (is_sun_code(c[2])) { d[1] = D_NONE; d[2] = D_SH_FATHA; } else { d[1] = D_SUKUN; }
        start = 2;
    }
    int rem = n - start;
    const uint8_t *s = c + start;
    uint8_t *sd = d + start;
    if (rem >= 6 && s[0] == C_ALEF && s[1] == C_SIN && s[2] == C_TA) {
        sd[0] = D_KASRA; sd[1] = D_SUKUN;
        if (rem >= 7 && s[rem - 2] == C_ALEF) { sd[2] = D_KASRA; sd[3] = D_SUKUN; sd[4] = D_FATHA; return; }
        sd[2] = D_FATHA; sd[3] = D_SUKUN; sd[4] = D_FATHA; sd[5] = D_FATHA; return;
    }
    if (rem >= 5 && s[0] == C_MIM && s[3] == C_WAW) { sd[0] = D_FATHA; sd[1] = D_SUKUN; sd[2] = D_DAMMA; return; }
    if (rem >= 4 && s[1] == C_ALEF) { sd[0] = D_FATHA; sd[2] = D_KASRA; return; }
    if (rem >= 4 && s[2] == C_YA && s[0] != C_YA && s[0] != C_TA) { sd[0] = D_FATHA; sd[1] = D_KASRA; return; }
    if (rem == 4 && (s[0] == C_YA || s[0] == C_TA || s[0] == C_NUN)) { sd[0] = D_FATHA; sd[1] = D_SUKUN; sd[2] = D_DAMMA; sd[3] = D_DAMMA; return; }
    for (int i = 0; i < rem; i++) {
        if (sd[i] != D_NONE) continue;
        if (s[i] == C_ALEF || s[i] == C_ALEF_MAQ) continue;
        if (i + 1 < rem && s[i + 1] == C_ALEF) { sd[i] = D_FATHA; continue; }
        if (i + 1 < rem && s[i + 1] == C_WAW)  { sd[i] = D_DAMMA; continue; }
        if (i + 1 < rem && s[i + 1] == C_YA)   { sd[i] = D_KASRA; continue; }
        if (i == rem - 1) continue;
        sd[i] = (i == 1 && rem >= 4) ? D_SUKUN : D_FATHA;
    }
}

static void ar_diac_word(const uint8_t *codes, int n, uint8_t *diacs) {
    if (ar_lex_lookup(codes, n, diacs)) return;
    if (n >= 3 && (codes[0] == C_WAW || codes[0] == C_FA || codes[0] == C_BA ||
                   codes[0] == C_KAF || codes[0] == C_LAM || codes[0] == C_SIN)) {
        if (ar_lex_lookup(codes + 1, n - 1, diacs + 1)) {
            diacs[0] = (codes[0] == C_BA || codes[0] == C_LAM) ? D_KASRA : D_FATHA;
            return;
        }
    }
    if (n >= 4 && codes[0] == C_ALEF && codes[1] == C_LAM) {
        if (ar_lex_lookup(codes + 2, n - 2, diacs + 2)) {
            diacs[0] = D_NONE;
            if (is_sun_code(codes[2])) {
                diacs[1] = D_NONE;
                if (diacs[2] >= 1 && diacs[2] <= 7) diacs[2] = (uint8_t)(diacs[2] + 8);
                else if (diacs[2] == D_NONE) diacs[2] = D_SH_FATHA;
            } else diacs[1] = D_SUKUN;
            uint8_t last = diacs[n - 1];
            if (last == D_FATHATAN) diacs[n - 1] = D_FATHA;
            else if (last == D_DAMMATAN) diacs[n - 1] = D_DAMMA;
            else if (last == D_KASRATAN) diacs[n - 1] = D_KASRA;
            return;
        }
    }
    if (n >= 5 && codes[n - 2] == C_HA && (codes[n - 1] == C_ALEF || codes[n - 1] == C_MIM || codes[n - 1] == C_NUN)) {
        if (ar_lex_lookup(codes, n - 2, diacs)) {
            diacs[n - 2] = (codes[n - 1] == C_ALEF) ? D_FATHA : D_DAMMA;
            diacs[n - 1] = (codes[n - 1] == C_NUN) ? D_SH_FATHA : (codes[n - 1] == C_MIM ? D_SUKUN : D_NONE);
            return;
        }
    }
    if (n >= 4 && (codes[n - 1] == C_HA || codes[n - 1] == C_KAF)) {
        if (ar_lex_lookup(codes, n - 1, diacs)) {
            diacs[n - 1] = (codes[n - 1] == C_HA) ? D_DAMMA : D_FATHA;
            return;
        }
    }
    ar_diac_morph_fallback(codes, n, diacs);
}

static int match_codes(const uint8_t *c, int n, const uint8_t *pat, int pn) {
    return (n == pn) && (memcmp(c, pat, (size_t)n) == 0);
}
static int is_genitive_trigger(const uint8_t *c, int n) {
    static const uint8_t w_fi[]={C_FA,C_YA}, w_min[]={C_MIM,C_NUN}, w_ila[]={C_ALEF_LH,C_LAM,C_ALEF_MAQ},
        w_ala[]={C_AYN,C_LAM,C_ALEF_MAQ}, w_an[]={C_AYN,C_NUN}, w_qurb[]={C_QAF,C_RA,C_BA},
        w_dakh[]={C_DAL,C_ALEF,C_KHA,C_LAM}, w_nahw[]={C_NUN,C_HAA,C_WAW}, w_qabl[]={C_QAF,C_BA,C_LAM},
        w_bad[]={C_BA,C_AYN,C_DAL}, w_maa[]={C_MIM,C_AYN}, w_ind[]={C_AYN,C_NUN,C_DAL};
    return match_codes(c,n,w_fi,2)||match_codes(c,n,w_min,2)||match_codes(c,n,w_ila,3)||
           match_codes(c,n,w_ala,3)||match_codes(c,n,w_an,2)||match_codes(c,n,w_qurb,3)||
           match_codes(c,n,w_dakh,4)||match_codes(c,n,w_nahw,3)||match_codes(c,n,w_qabl,3)||
           match_codes(c,n,w_bad,3)||match_codes(c,n,w_maa,2)||match_codes(c,n,w_ind,3);
}

static size_t emit_diac_nibble(uint8_t nb, char *out, size_t cap) {
    size_t w = 0;
    if (nb == D_NONE) return 0;
    if (nb >= D_SHADDA && nb <= D_SH_KASRATAN) {
        if (w + 2 < cap) w += utf8_encode(0x0651, out + w);
        nb = (uint8_t)(nb - D_SHADDA);
        if (nb == 0) return w;
    }
    uint32_t cp = 0;
    switch (nb) {
        case D_FATHA: cp=0x064E; break; case D_DAMMA: cp=0x064F; break;
        case D_KASRA: cp=0x0650; break; case D_SUKUN: cp=0x0652; break;
        case D_FATHATAN: cp=0x064B; break; case D_DAMMATAN: cp=0x064C; break;
        case D_KASRATAN: cp=0x064D; break; case D_SUP_ALEF: cp=0x0670; break;
        default: break;
    }
    if (cp && w + 2 < cap) w += utf8_encode(cp, out + w);
    return w;
}

CADENCE_EXPORT size_t cadence_ar_diacritize(const char *utf8_in, char *utf8_out, size_t out_cap) {
    const char *src = utf8_in;
#ifdef CADENCE_DESKTOP_LIB
    char barq_tmp[2048];
    if (g_barq.handle && g_barq.diac_into_fn) {
        size_t blen = 0;
        if (g_barq.diac_into_fn(g_barq.handle, utf8_in, strlen(utf8_in), barq_tmp, sizeof(barq_tmp), &blen)) {
            src = barq_tmp;
        }
    }
#endif
    size_t out_pos = 0;
    const char *p = src;
    int prev_was_gen_trig = 0;

    while (*p && out_pos + 8 < out_cap) {
        uint32_t cp = 0;
        size_t adv = utf8_decode(p, &cp);
        uint8_t code = cp_to_ar_code(cp);
        if (!code && !is_ar_diac_cp(cp)) {
            if (cp == '.' || cp == ',' || cp == 0x060C || cp == 0x061F || cp == '?' || cp == '!' || cp == ':' || cp == 0x061B)
                prev_was_gen_trig = 0;
            if (out_pos + adv < out_cap) { memcpy(utf8_out + out_pos, p, adv); out_pos += adv; }
            p += adv;
            continue;
        }

        uint8_t wcodes[24], wdiacs[24], in_diacs[24];
        int wlen = 0, has_in_diac = 0;
        memset(in_diacs, 0, sizeof(in_diacs));
        while (*p) {
            size_t a2 = utf8_decode(p, &cp);
            if (cp == 0x0640) { p += a2; continue; }
            if (is_ar_diac_cp(cp)) {
                has_in_diac = 1;
                if (wlen > 0) {
                    uint8_t cur = in_diacs[wlen - 1];
                    int sh = (cur >= D_SHADDA && cur <= D_SH_KASRATAN);
                    if (cp == 0x0651) in_diacs[wlen - 1] = (cur >= 1 && cur <= 7) ? (uint8_t)(cur + 8) : D_SHADDA;
                    else if (cp == 0x064E) in_diacs[wlen - 1] = sh ? D_SH_FATHA : D_FATHA;
                    else if (cp == 0x064F) in_diacs[wlen - 1] = sh ? D_SH_DAMMA : D_DAMMA;
                    else if (cp == 0x0650) in_diacs[wlen - 1] = sh ? D_SH_KASRA : D_KASRA;
                    else if (cp == 0x0652) in_diacs[wlen - 1] = D_SUKUN;
                    else if (cp == 0x064B) in_diacs[wlen - 1] = sh ? D_SH_FATHATAN : D_FATHATAN;
                    else if (cp == 0x064C) in_diacs[wlen - 1] = sh ? D_SH_DAMMATAN : D_DAMMATAN;
                    else if (cp == 0x064D) in_diacs[wlen - 1] = sh ? D_SH_KASRATAN : D_KASRATAN;
                }
                p += a2; continue;
            }
            uint8_t c2 = cp_to_ar_code(cp);
            if (!c2) break;
            if (wlen < 23) wcodes[wlen++] = c2;
            p += a2;
        }
        if (wlen == 0) continue;
        if (has_in_diac) memcpy(wdiacs, in_diacs, (size_t)wlen);
        else ar_diac_word(wcodes, wlen, wdiacs);

        /* OP MSA Post-Rules (runs after BOTH BARQ and hardcoded lexicon!) */
        if (prev_was_gen_trig && wlen >= 2) {
            uint8_t lc = wcodes[wlen - 1];
            if (lc != C_ALEF && lc != C_ALEF_MAQ && lc != C_YA && lc != C_WAW) {
                if (wdiacs[wlen - 1] == D_DAMMATAN) wdiacs[wlen - 1] = D_KASRATAN;
                else if (wdiacs[wlen - 1] == D_DAMMA && wcodes[0] == C_ALEF && wcodes[1] == C_LAM) wdiacs[wlen - 1] = D_KASRA;
            }
        }
        if (wlen == 3 && wcodes[0] == C_NUN && wcodes[1] == C_HAA && wcodes[2] == C_WAW) {
            wdiacs[0] = D_FATHA; wdiacs[1] = D_SUKUN; wdiacs[2] = D_FATHA;
        }
        if (wlen >= 3 && wcodes[0] == C_ALEF && wcodes[1] == C_LAM && is_sun_code(wcodes[2])) {
            wdiacs[1] = D_NONE;
            if (wdiacs[2] >= 1 && wdiacs[2] <= 7) wdiacs[2] = (uint8_t)(wdiacs[2] + 8);
            else if (wdiacs[2] == D_NONE) wdiacs[2] = D_SH_FATHA;
        }

        for (int i = 0; i < wlen && out_pos + 6 < out_cap; i++) {
            out_pos += utf8_encode(AR_CODE_TO_CP[wcodes[i]], utf8_out + out_pos);
            out_pos += emit_diac_nibble(wdiacs[i], utf8_out + out_pos, out_cap - out_pos);
        }
        prev_was_gen_trig = is_genitive_trigger(wcodes, wlen);
    }
    if (out_pos < out_cap) utf8_out[out_pos] = '\0';
    return out_pos;
}

static int ar_is_v(uint8_t p) { return p >= PH_a && p <= PH_UU0; }
static int ar_is_lv(uint8_t p) { return (p >= PH_aa && p <= PH_uu0) || (p >= PH_AA && p <= PH_UU0); }
static int ar_is_gem(uint8_t p) { return p >= PH_bb && p <= PH_dhdh; }
static int ar_is_emph(uint8_t p) {
    return (p == PH_S || p == PH_SS || p == PH_D || p == PH_DD || p == PH_T || p == PH_TT || p == PH_Z || p == PH_q || p == PH_qq);
}

static uint8_t ar_code_to_ph(uint8_t c, int sh) {
    switch (c) {
        case C_HAMZA: case C_ALEF_H: case C_WAW_H: case C_ALEF_LH: case C_YA_H: return PH_GLOT;
        case C_BA: return sh ? PH_bb : PH_b; case C_TA: return sh ? PH_tt : PH_t;
        case C_THA: return PH_th; case C_JIM: return sh ? PH_jj : PH_j;
        case C_HAA: return sh ? PH_HH : PH_H; case C_KHA: return sh ? PH_xx : PH_x;
        case C_DAL: return sh ? PH_dd : PH_d; case C_DHAL: return sh ? PH_dhdh : PH_dh;
        case C_RA: return sh ? PH_rr : PH_r; case C_ZAY: return sh ? PH_zz : PH_z;
        case C_SIN: return sh ? PH_ss : PH_s; case C_SHIN: return sh ? PH_shsh : PH_sh;
        case C_SAD: return sh ? PH_SS : PH_S; case C_DAD: return sh ? PH_DD : PH_D;
        case C_TAA: return sh ? PH_TT : PH_T; case C_ZAA: return PH_Z;
        case C_AYN: return sh ? PH_EE : PH_E; case C_GHAYN: return PH_g;
        case C_FA: return sh ? PH_ff : PH_f; case C_QAF: return sh ? PH_qq : PH_q;
        case C_KAF: return sh ? PH_kk : PH_k; case C_LAM: return sh ? PH_ll : PH_l;
        case C_MIM: return sh ? PH_mm : PH_m; case C_NUN: return sh ? PH_nn : PH_n;
        case C_HA: return sh ? PH_hh : PH_h; case C_WAW: return sh ? PH_ww : PH_w;
        case C_YA: return sh ? PH_yy : PH_y; default: return PH_SIL;
    }
}

static int ar_text_to_phones(const char *diac_utf8, PhoneItem *seq, int max_seq) {
    int n_seq = 0;
    seq[n_seq++] = (PhoneItem){PH_SIL, 0, 0};
    const char *p = diac_utf8;
    int utt_start = 1;

    while (*p && n_seq < max_seq - 4) {
        uint32_t cp = 0;
        size_t adv = utf8_decode(p, &cp);
        uint8_t code = cp_to_ar_code(cp);
        if (!code && !is_ar_diac_cp(cp)) {
            uint8_t ct = 0;
            if (cp == 0x061F || cp == '?') ct = 3;
            else if (cp == '!') ct = 4;
            else if (cp == '.') ct = 2;
            else if (cp == ':' || cp == 0x061B || cp == ';') ct = 6;
            else if (cp == 0x060C || cp == ',') ct = 1;
            if (ct) {
                if (seq[n_seq - 1].ph == PH_SIL) {
                    if (ct > seq[n_seq - 1].pause_type) seq[n_seq - 1].pause_type = ct;
                } else seq[n_seq++] = (PhoneItem){PH_SIL, 0, ct};
                utt_start = 1;
            }
            p += adv; continue;
        }
        uint8_t wc[24], wd[24];
        int wl = 0;
        memset(wd, 0, sizeof(wd));
        while (*p) {
            size_t a2 = utf8_decode(p, &cp);
            if (cp == 0x0640) { p += a2; continue; }
            if (is_ar_diac_cp(cp)) {
                if (wl > 0) {
                    uint8_t cur = wd[wl - 1];
                    int sh = (cur >= D_SHADDA && cur <= D_SH_KASRATAN);
                    if (cp == 0x0651) wd[wl - 1] = (cur >= 1 && cur <= 7) ? (uint8_t)(cur + 8) : D_SHADDA;
                    else if (cp == 0x064E) wd[wl - 1] = sh ? D_SH_FATHA : D_FATHA;
                    else if (cp == 0x064F) wd[wl - 1] = sh ? D_SH_DAMMA : D_DAMMA;
                    else if (cp == 0x0650) wd[wl - 1] = sh ? D_SH_KASRA : D_KASRA;
                    else if (cp == 0x0652) wd[wl - 1] = D_SUKUN;
                    else if (cp == 0x064B) wd[wl - 1] = sh ? D_SH_FATHATAN : D_FATHATAN;
                    else if (cp == 0x064C) wd[wl - 1] = sh ? D_SH_DAMMATAN : D_DAMMATAN;
                    else if (cp == 0x064D) wd[wl - 1] = sh ? D_SH_KASRATAN : D_KASRATAN;
                    else if (cp == 0x0670) wd[wl - 1] = D_SUP_ALEF;
                }
                p += a2; continue;
            }
            uint8_t c2 = cp_to_ar_code(cp);
            if (!c2) break;
            if (wl < 23) wc[wl++] = c2;
            p += a2;
        }
        if (wl == 0) continue;

        int is_pausal = 0;
        const char *q = p;
        while (*q == ' ') q++;
        if (*q == '\0') is_pausal = 1;
        else {
            uint32_t ncp = 0;
            utf8_decode(q, &ncp);
            if (ncp == '.' || ncp == 0x060C || ncp == ',' || ncp == 0x061F || ncp == '?' || ncp == '!' || ncp == ':')
                is_pausal = 1;
        }

        uint8_t wph[48];
        int np = 0, idx = 0;
        if (wl >= 3 && wc[0] == C_ALEF && wc[1] == C_LAM) {
            if (utt_start) { wph[np++] = PH_GLOT; wph[np++] = PH_a; }
            else if (n_seq > 1 && !ar_is_v(seq[n_seq - 1].ph)) { wph[np++] = PH_a; }
            if (is_sun_code(wc[2])) {
                if (wd[2] < D_SHADDA) wd[2] = (wd[2] >= 1 && wd[2] <= 7) ? (uint8_t)(wd[2] + 8) : D_SH_FATHA;
                idx = 2;
            } else { wph[np++] = PH_l; idx = 2; }
        }
        while (idx < wl && np < 44) {
            uint8_t c = wc[idx], d = wd[idx];
            int sh = (d >= D_SHADDA && d <= D_SH_KASRATAN);
            uint8_t vd = sh ? (uint8_t)(d - D_SHADDA) : d;
            int is_last = (idx == wl - 1);
            if (c == C_MADDA) { wph[np++] = PH_GLOT; wph[np++] = PH_aa; idx++; continue; }
            if (c == C_ALEF) {
                if (idx == 0) { wph[np++] = PH_GLOT; wph[np++] = (vd == D_KASRA) ? PH_i0 : (vd == D_DAMMA ? PH_u0 : PH_a); }
                else if (np > 0 && wph[np - 1] == PH_a) wph[np - 1] = PH_aa;
                idx++; continue;
            }
            if (c == C_ALEF_MAQ) { if (np > 0 && wph[np - 1] == PH_a) wph[np - 1] = PH_aa; else wph[np++] = PH_aa; idx++; continue; }
            if (c == C_TA_MAR) {
                if (is_pausal) wph[np++] = PH_h;
                else {
                    wph[np++] = PH_t;
                    if (vd == D_FATHA) wph[np++] = PH_a; else if (vd == D_KASRA) wph[np++] = PH_i0;
                    else if (vd == D_DAMMA) wph[np++] = PH_u0;
                    else if (vd == D_FATHATAN) { wph[np++] = PH_a; wph[np++] = PH_n; }
                    else if (vd == D_KASRATAN) { wph[np++] = PH_i0; wph[np++] = PH_n; }
                    else if (vd == D_DAMMATAN) { wph[np++] = PH_u0; wph[np++] = PH_n; }
                }
                idx++; continue;
            }
            if (c == C_WAW && !sh && vd == D_NONE && np > 0 && wph[np - 1] == PH_u0) { wph[np - 1] = PH_uu0; idx++; continue; }
            if (c == C_YA && !sh && vd == D_NONE && np > 0 && wph[np - 1] == PH_i0) { wph[np - 1] = PH_ii0; idx++; continue; }
            uint8_t ph = ar_code_to_ph(c, sh);
            if (ph != PH_SIL) wph[np++] = ph;
            if (d == D_SUP_ALEF) wph[np++] = PH_aa;
            else if (vd == D_FATHATAN) { if (is_pausal) wph[np++] = PH_aa; else { wph[np++] = PH_a; wph[np++] = PH_n; } }
            else if (vd == D_KASRATAN && !is_pausal) { wph[np++] = PH_i0; wph[np++] = PH_n; }
            else if (vd == D_DAMMATAN && !is_pausal) { wph[np++] = PH_u0; wph[np++] = PH_n; }
            else if (vd == D_FATHA && !(is_pausal && is_last)) wph[np++] = PH_a;
            else if (vd == D_KASRA && !(is_pausal && is_last)) wph[np++] = PH_i0;
            else if (vd == D_DAMMA && !(is_pausal && is_last)) wph[np++] = PH_u0;
            idx++;
        }
        for (int i = 0; i < np; i++) {
            if (wph[i] >= PH_a && wph[i] <= PH_uu0) {
                if ((i > 0 && ar_is_emph(wph[i - 1])) || (i + 1 < np && ar_is_emph(wph[i + 1])))
                    wph[i] = (uint8_t)(wph[i] + 6);
            }
        }
        int stress_idx = -1, v_cnt = 0, last_v = -1, pen_v = -1;
        for (int i = 0; i < np; i++) if (ar_is_v(wph[i])) { pen_v = last_v; last_v = i; v_cnt++; }
        if (v_cnt == 1) stress_idx = last_v;
        else if (v_cnt >= 2) stress_idx = ((ar_is_lv(wph[last_v]) && last_v < np - 1) || (np - 1 - last_v >= 2)) ? last_v : pen_v;
        for (int i = 0; i < np && n_seq < max_seq - 2; i++)
            seq[n_seq++] = (PhoneItem){wph[i], (uint8_t)(i == stress_idx ? 1 : 0), 0};
        utt_start = 0;
    }
    if (seq[n_seq - 1].ph != PH_SIL && n_seq < max_seq) seq[n_seq++] = (PhoneItem){PH_SIL, 0, 2};
    return n_seq;
}

static int ar_dur_hops(const CadenceHnmVoice *v, PhoneItem item, float rate) {
    if (item.ph == PH_SIL) {
        float ms = 25.0f;
        if (item.pause_type == 1) ms = 240.0f / powf(rate, 0.75f);
        else if (item.pause_type == 6) ms = 300.0f / powf(rate, 0.75f);
        else if (item.pause_type == 2) ms = 480.0f / powf(rate, 0.75f);
        else if (item.pause_type == 3 || item.pause_type == 4) ms = 500.0f / powf(rate, 0.75f);
        int h = (int)(ms / 10.0f + 0.5f); return h < 2 ? 2 : h;
    }
    float ms = (float)v->mono_durs_ms[item.ph] * 0.86f;
    if (ar_is_lv(item.ph)) { if (ms < 105.0f) ms = 105.0f; if (ms > 165.0f) ms = 165.0f; }
    else if (ar_is_v(item.ph)) { ms *= item.stress ? 1.05f : 0.88f; if (ms < 45.0f) ms = 45.0f; if (ms > 82.0f) ms = 82.0f; }
    else if (ar_is_gem(item.ph)) { if (ms < 85.0f) ms = 85.0f; if (ms > 125.0f) ms = 125.0f; }
    else { if (ms < 38.0f) ms = 38.0f; if (ms > 72.0f) ms = 72.0f; }
    int h = (int)((ms / rate) / 10.0f + 0.5f);
    return h < 2 ? 2 : h;
}

static const CadenceHnmVoice VOICE_AR_TARIQ = {
    "ar-tariq", "Tariq (Arabic MSA)", "ar", 113.2f,
    AR_NUM_PHONES, AR_NUM_DIPHONES, AR_FRAME_BYTES, AR_MONO_FRAMES, AR_DIPHONE_FRAMES,
    ar_mono_durs_ms, ar_mono_frames, ar_diphone_keys, ar_diphone_frames
};

CADENCE_EXPORT const CadenceHnmVoice *cadence_voice_ar_tariq(void) { return &VOICE_AR_TARIQ; }

CADENCE_EXPORT int cadence_esp32_speak_ar(CadenceEsp32Ctx *ctx, const char *utf8_text,
                                          CadencePcmCb cb, void *user_data) {
    char diac_buf[2048];
    PhoneItem seq[768];
    ctx->cancel_flag = 0;
    cadence_ar_diacritize(utf8_text, diac_buf, sizeof(diac_buf));
    int n_seq = ar_text_to_phones(diac_buf, seq, 768);
    if (n_seq < 2) return 0;
    render_phone_stream(ctx, seq, n_seq, ar_is_v, ar_dur_hops, cb, user_data);
    return 0;
}
#endif /* CADENCE_ENABLE_ARABIC */

/* ══════════════════════════════════════════════════════════════════════
 * 4. Modular English Module (JMK Studio HNM + Lightweight Rule G2P)
 * ══════════════════════════════════════════════════════════════════════ */
#if CADENCE_ENABLE_ENGLISH
enum {
    EN_PAU=0,
    EN_aa=1, EN_ae=2, EN_ah=3, EN_ao=4, EN_aw=5, EN_ax=6, EN_ay=7, EN_eh=8,
    EN_er=9, EN_ey=10, EN_ih=11, EN_iy=12, EN_ow=13, EN_oy=14, EN_uh=15, EN_uw=16,
    EN_b=17, EN_ch=18, EN_d=19, EN_dh=20, EN_f=21, EN_g=22, EN_hh=23, EN_jh=24,
    EN_k=25, EN_l=26, EN_m=27, EN_n=28, EN_ng=29, EN_p=30, EN_r=31, EN_s=32,
    EN_sh=33, EN_t=34, EN_th=35, EN_v=36, EN_w=37, EN_y=38, EN_z=39, EN_zh=40
};
static int en_is_v(uint8_t p) { return p >= EN_aa && p <= EN_uw; }

static int en_text_to_phones(const char *text, PhoneItem *seq, int max_seq) {
    int n_seq = 0;
    seq[n_seq++] = (PhoneItem){EN_PAU, 0, 0};
    const char *p = text;
    while (*p && n_seq < max_seq - 4) {
        if (!isalpha((unsigned char)*p)) {
            uint8_t ct = 0;
            if (*p == '?') ct = 3; else if (*p == '!') ct = 4;
            else if (*p == '.') ct = 2; else if (*p == ':' || *p == ';') ct = 6;
            else if (*p == ',') ct = 1;
            if (ct) {
                if (seq[n_seq - 1].ph == EN_PAU) {
                    if (ct > seq[n_seq - 1].pause_type) seq[n_seq - 1].pause_type = ct;
                } else seq[n_seq++] = (PhoneItem){EN_PAU, 0, ct};
            }
            p++; continue;
        }
        char w[32]; int wl = 0;
        while (*p && isalpha((unsigned char)*p)) {
            if (wl < 31) w[wl++] = (char)tolower((unsigned char)*p);
            p++;
        }
        w[wl] = '\0';
        int i = 0, first_v = 1;
        while (i < wl && n_seq < max_seq - 3) {
            uint8_t ph = EN_PAU;
            if (w[i]=='t'&&w[i+1]=='h') { ph = (i==0&&(strcmp(w,"the")==0||strcmp(w,"this")==0||strcmp(w,"that")==0))?EN_dh:EN_th; i+=2; }
            else if (w[i]=='s'&&w[i+1]=='h') { ph=EN_sh; i+=2; }
            else if (w[i]=='c'&&w[i+1]=='h') { ph=EN_ch; i+=2; }
            else if (w[i]=='n'&&w[i+1]=='g') { ph=EN_ng; i+=2; }
            else if (w[i]=='p'&&w[i+1]=='h') { ph=EN_f; i+=2; }
            else if (w[i]=='e'&&w[i+1]=='e') { ph=EN_iy; i+=2; }
            else if (w[i]=='o'&&w[i+1]=='o') { ph=EN_uw; i+=2; }
            else if (w[i]=='e'&&w[i+1]=='a') { ph=EN_iy; i+=2; }
            else if (w[i]=='a'&&w[i+1]=='i') { ph=EN_ey; i+=2; }
            else if (w[i]=='o'&&w[i+1]=='u') { ph=EN_aw; i+=2; }
            else if (w[i]=='e'&&w[i+1]=='r') { ph=EN_er; i+=2; }
            else {
                char c = w[i++];
                if (c=='e' && i==wl && wl>2) continue;
                switch(c) {
                    case 'a': ph=(i+1<wl&&w[wl-1]=='e')?EN_ey:EN_ae; break;
                    case 'e': ph=EN_eh; break; case 'i': ph=(i+1<wl&&w[wl-1]=='e')?EN_ay:EN_ih; break;
                    case 'o': ph=EN_ao; break; case 'u': ph=EN_ah; break;
                    case 'b': ph=EN_b; break; case 'c': ph=(w[i]=='e'||w[i]=='i')?EN_s:EN_k; break;
                    case 'd': ph=EN_d; break; case 'f': ph=EN_f; break; case 'g': ph=EN_g; break;
                    case 'h': ph=EN_hh; break; case 'j': ph=EN_jh; break; case 'k': ph=EN_k; break;
                    case 'l': ph=EN_l; break; case 'm': ph=EN_m; break; case 'n': ph=EN_n; break;
                    case 'p': ph=EN_p; break; case 'q': ph=EN_k; break; case 'r': ph=EN_r; break;
                    case 's': ph=EN_s; break; case 't': ph=EN_t; break; case 'v': ph=EN_v; break;
                    case 'w': ph=EN_w; break; case 'x': ph=EN_k; break; case 'y': ph=EN_y; break;
                    case 'z': ph=EN_z; break; default: break;
                }
            }
            if (ph != EN_PAU) {
                uint8_t st = (en_is_v(ph) && first_v) ? (first_v = 0, 1) : 0;
                seq[n_seq++] = (PhoneItem){ph, st, 0};
            }
        }
    }
    if (seq[n_seq - 1].ph != EN_PAU && n_seq < max_seq) seq[n_seq++] = (PhoneItem){EN_PAU, 0, 2};
    return n_seq;
}

static int en_dur_hops(const CadenceHnmVoice *v, PhoneItem item, float rate) {
    if (item.ph == EN_PAU) {
        float ms = 25.0f;
        if (item.pause_type == 1) ms = 220.0f / powf(rate, 0.75f);
        else if (item.pause_type == 6) ms = 280.0f / powf(rate, 0.75f);
        else if (item.pause_type == 2) ms = 420.0f / powf(rate, 0.75f);
        else if (item.pause_type == 3 || item.pause_type == 4) ms = 450.0f / powf(rate, 0.75f);
        int h = (int)(ms / 10.0f + 0.5f); return h < 2 ? 2 : h;
    }
    float ms = (float)v->mono_durs_ms[item.ph] * 0.90f;
    if (en_is_v(item.ph)) { ms *= item.stress ? 1.12f : 0.88f; if (ms < 52.0f) ms = 52.0f; if (ms > 130.0f) ms = 130.0f; }
    else { if (ms < 36.0f) ms = 36.0f; if (ms > 78.0f) ms = 78.0f; }
    int h = (int)((ms / rate) / 10.0f + 0.5f);
    return h < 2 ? 2 : h;
}

static const CadenceHnmVoice VOICE_EN_JMK = {
    "en-jmk", "JMK (Canadian English Male)", "en", 108.5f,
    EN_NUM_PHONES, EN_NUM_DIPHONES, 38, 3, 5,
    en_jmk_mono_durs_ms, en_jmk_mono_frames, en_jmk_diphone_keys, en_jmk_diphone_frames
};

CADENCE_EXPORT const CadenceHnmVoice *cadence_voice_en_jmk(void) { return &VOICE_EN_JMK; }

CADENCE_EXPORT int cadence_esp32_speak_en(CadenceEsp32Ctx *ctx, const char *utf8_text,
                                          CadencePcmCb cb, void *user_data) {
    PhoneItem seq[768];
    ctx->cancel_flag = 0;
    int n_seq = en_text_to_phones(utf8_text, seq, 768);
    if (n_seq < 2) return 0;
    render_phone_stream(ctx, seq, n_seq, en_is_v, en_dur_hops, cb, user_data);
    return 0;
}
#endif /* CADENCE_ENABLE_ENGLISH */

/* ══════════════════════════════════════════════════════════════════════
 * 5. Unified Initialization, Voice Switching & Desktop Convenience API
 * ══════════════════════════════════════════════════════════════════════ */
CADENCE_EXPORT void cadence_esp32_init(CadenceEsp32Ctx *ctx, const CadenceHnmVoice *voice) {
    memset(ctx, 0, sizeof(*ctx));
#if CADENCE_ENABLE_ARABIC
    ctx->voice = voice ? voice : &VOICE_AR_TARIQ;
#elif CADENCE_ENABLE_ENGLISH
    ctx->voice = voice ? voice : &VOICE_EN_JMK;
#else
    ctx->voice = voice;
#endif
    ctx->rate = 1.0f;
    ctx->pitch_scale = 1.0f;
    ctx->breathiness = 1.0f;
    ctx->inflection = 1.0f;
    ctx->rng = 0x13579BDFu;
}

CADENCE_EXPORT void cadence_esp32_set_voice(CadenceEsp32Ctx *ctx, const CadenceHnmVoice *voice) {
    if (ctx && voice) ctx->voice = voice;
}

CADENCE_EXPORT void cadence_esp32_set_voice_by_id(CadenceEsp32Ctx *ctx, const char *voice_id) {
    if (!ctx || !voice_id) return;
#if CADENCE_ENABLE_ARABIC
    if (strcmp(voice_id, "ar-tariq") == 0 || strcmp(voice_id, "ar") == 0) {
        ctx->voice = &VOICE_AR_TARIQ; return;
    }
#endif
#if CADENCE_ENABLE_ENGLISH
    if (strcmp(voice_id, "en-jmk") == 0 || strcmp(voice_id, "en") == 0) {
        ctx->voice = &VOICE_EN_JMK; return;
    }
#endif
}

CADENCE_EXPORT void cadence_esp32_cancel(CadenceEsp32Ctx *ctx) {
    if (ctx) ctx->cancel_flag = 1;
}

CADENCE_EXPORT int cadence_esp32_speak(CadenceEsp32Ctx *ctx, const char *utf8_text,
                                       CadencePcmCb cb, void *user_data) {
    if (!ctx || !ctx->voice || !utf8_text) return -1;
#if CADENCE_ENABLE_ARABIC
    if (strcmp(ctx->voice->lang, "ar") == 0)
        return cadence_esp32_speak_ar(ctx, utf8_text, cb, user_data);
#endif
#if CADENCE_ENABLE_ENGLISH
    if (strcmp(ctx->voice->lang, "en") == 0)
        return cadence_esp32_speak_en(ctx, utf8_text, cb, user_data);
#endif
    return -1;
}

#ifdef CADENCE_DESKTOP_LIB
CADENCE_EXPORT CadenceEsp32Ctx *cadence_desktop_create(const char *voice_id) {
    CadenceEsp32Ctx *ctx = (CadenceEsp32Ctx *)malloc(sizeof(CadenceEsp32Ctx));
    if (!ctx) return NULL;
    cadence_esp32_init(ctx, NULL);
    if (voice_id) cadence_esp32_set_voice_by_id(ctx, voice_id);
    return ctx;
}

CADENCE_EXPORT void cadence_desktop_destroy(CadenceEsp32Ctx *ctx) { free(ctx); }

CADENCE_EXPORT void cadence_desktop_set_params(CadenceEsp32Ctx *ctx, float rate, float pitch,
                                               float breathiness, float inflection) {
    if (!ctx) return;
    if (rate > 0.25f) ctx->rate = rate;
    if (pitch > 0.3f) ctx->pitch_scale = pitch;
    if (breathiness >= 0.0f) ctx->breathiness = breathiness;
    if (inflection >= 0.0f) ctx->inflection = inflection;
}

typedef struct { FILE *fp; uint32_t n_samples; } DeskWav;
static void desk_wav_cb(const int16_t *samples, size_t n, void *ud) {
    DeskWav *w = (DeskWav *)ud;
    fwrite(samples, sizeof(int16_t), n, w->fp);
    w->n_samples += (uint32_t)n;
}

CADENCE_EXPORT int cadence_desktop_speak_to_wav(CadenceEsp32Ctx *ctx, const char *utf8_text,
                                                const char *wav_path) {
    if (!ctx || !utf8_text || !wav_path) return -1;
    FILE *fp = fopen(wav_path, "wb");
    if (!fp) return -2;
    uint8_t zhdr[44] = {0};
    fwrite(zhdr, 1, 44, fp);
    DeskWav dw = {fp, 0};
    cadence_esp32_speak(ctx, utf8_text, desk_wav_cb, &dw);
    uint32_t db = dw.n_samples * 2, rs = 36 + db, sr = CADENCE_SR, br = CADENCE_SR * 2, fl = 16;
    uint16_t fmt = 1, ch = 1, al = 2, bi = 16;
    fseek(fp, 0, SEEK_SET);
    fwrite("RIFF",1,4,fp); fwrite(&rs,4,1,fp); fwrite("WAVE",1,4,fp);
    fwrite("fmt ",1,4,fp); fwrite(&fl,4,1,fp); fwrite(&fmt,2,1,fp);
    fwrite(&ch,2,1,fp); fwrite(&sr,4,1,fp); fwrite(&br,4,1,fp);
    fwrite(&al,2,1,fp); fwrite(&bi,2,1,fp);
    fwrite("data",1,4,fp); fwrite(&db,4,1,fp);
    fclose(fp);
    return (int)dw.n_samples;
}
#endif
