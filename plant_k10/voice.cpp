#include "voice.h"

#include <Arduino.h>
#include <driver/i2s.h>

#include "unihiker_k10.h"
#include "voice_clips.h"

namespace {

const uint8_t VOLUME_PCT = 80;            // headroom for the small speaker
const size_t FRAMES_PER_CHUNK = 256;      // stereo frames per i2s_write
const uint32_t I2S_WRITE_TIMEOUT_MS = 500;

QueueHandle_t queue = nullptr;

// The K10's I2S runs 16-bit stereo; duplicate each mono sample to both sides.
void playClip(const VoiceClip &clip) {
  // xI2SMutex serialises the bus with the K10 library's own audio users.
  xSemaphoreTake(xI2SMutex, portMAX_DELAY);
  uint32_t previousRate = i2s_get_clk(I2S_NUM_0);
  i2s_set_sample_rates(I2S_NUM_0, VOICE_SAMPLE_RATE);

  int16_t frames[FRAMES_PER_CHUNK * 2];
  for (size_t pos = 0; pos < clip.count; pos += FRAMES_PER_CHUNK) {
    size_t n = clip.count - pos < FRAMES_PER_CHUNK ? clip.count - pos : FRAMES_PER_CHUNK;
    for (size_t i = 0; i < n; i++) {
      int16_t s = (int16_t)((int32_t)clip.samples[pos + i] * VOLUME_PCT / 100);
      frames[2 * i] = s;
      frames[2 * i + 1] = s;
    }
    size_t written = 0;
    i2s_write(I2S_NUM_0, frames, n * 2 * sizeof(int16_t), &written, pdMS_TO_TICKS(I2S_WRITE_TIMEOUT_MS));
  }

  i2s_zero_dma_buffer(I2S_NUM_0);
  i2s_set_sample_rates(I2S_NUM_0, previousRate);
  xSemaphoreGive(xI2SMutex);
}

void voiceTask(void *) {
  Situation situation;
  for (;;) {
    if (xQueueReceive(queue, &situation, portMAX_DELAY) != pdTRUE) continue;
    const VoiceClip *clip = voiceClipFor(situation);
    if (clip) playClip(*clip);
  }
}

}  // namespace

void voiceBegin() {
  queue = xQueueCreate(1, sizeof(Situation));
  xTaskCreatePinnedToCore(voiceTask, "voice", 4 * 1024, nullptr, 3, nullptr, 1);
}

bool voiceSay(Situation situation) {
  return queue && xQueueSend(queue, &situation, 0) == pdTRUE;
}
