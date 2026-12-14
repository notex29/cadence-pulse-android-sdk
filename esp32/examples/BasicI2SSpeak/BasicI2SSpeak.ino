/*
 * Cadence Pulse ESP32 - Basic I2S Streaming Speech Example
 *
 * Works with MAX98357A or PCM5102A I2S DAC boards on ESP32 / ESP32-S3.
 * Toggle voices via build flags:
 *   -DCADENCE_ENABLE_ARABIC=1   (Tariq MSA + 8,693-word hardcoded diacritizer, ~458 KB Flash)
 *   -DCADENCE_ENABLE_ENGLISH=1  (JMK English, ~246 KB Flash)
 */

#include <Arduino.h>
#include <driver/i2s.h>
#include "cadence_pulse_esp32.h"

#define I2S_BCLK_PIN  26
#define I2S_LRC_PIN   25
#define I2S_DOUT_PIN  22

static CadenceEsp32Ctx tts;

static void i2s_pcm_callback(const int16_t *pcm, size_t num_samples, void *userdata) {
    (void)userdata;
    size_t written = 0;
    i2s_write(I2S_NUM_0, pcm, num_samples * sizeof(int16_t), &written, portMAX_DELAY);
}

void setup() {
    Serial.begin(115200);
    delay(500);

    i2s_config_t i2s_cfg = {};
    i2s_cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
    i2s_cfg.sample_rate = CADENCE_SR;
    i2s_cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    i2s_cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    i2s_cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    i2s_cfg.dma_buf_count = 8;
    i2s_cfg.dma_buf_len = 256;
    i2s_cfg.use_apll = false;
    i2s_cfg.tx_desc_auto_clear = true;

    i2s_pin_config_t pin_cfg = {};
    pin_cfg.bck_io_num = I2S_BCLK_PIN;
    pin_cfg.ws_io_num = I2S_LRC_PIN;
    pin_cfg.data_out_num = I2S_DOUT_PIN;
    pin_cfg.data_in_num = I2S_PIN_NO_CHANGE;

    i2s_driver_install(I2S_NUM_0, &i2s_cfg, 0, NULL);
    i2s_set_pin(I2S_NUM_0, &pin_cfg);

#if CADENCE_ENABLE_ARABIC
    cadence_esp32_init(&tts, cadence_voice_ar_tariq());
    tts.rate = 1.0f;
    tts.pitch_scale = 1.0f;
    Serial.println("Speaking Arabic (Tariq)...");
    cadence_esp32_speak(&tts, "مرحبا بكم في محرك كادنس بالس على شريحة إي إس بي.", i2s_pcm_callback, NULL);
    delay(600);
#endif

#if CADENCE_ENABLE_ENGLISH
#if !CADENCE_ENABLE_ARABIC
    cadence_esp32_init(&tts, cadence_voice_en_jmk());
#else
    cadence_esp32_set_voice(&tts, cadence_voice_en_jmk());
#endif
    tts.rate = 1.0f;
    tts.pitch_scale = 1.0f;
    Serial.println("Speaking English (JMK)...");
    cadence_esp32_speak(&tts, "Hello from Cadence Pulse running directly on an ESP32 microcontroller.", i2s_pcm_callback, NULL);
#endif
}

void loop() {
    delay(1000);
}
