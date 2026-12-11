#include "buzzer.h"
#include "pins.h"

struct ToneStep {
  uint16_t freqHz;
  uint16_t durationMs;
};

static constexpr size_t TONE_QUEUE_CAP = 16;
static ToneStep s_queue[TONE_QUEUE_CAP];
static size_t s_qHead = 0;
static size_t s_qTail = 0;
static bool s_playing = false;
static uint32_t s_stepEndMs = 0;
static bool s_muted = false;

static void enqueueStep(uint16_t freqHz, uint16_t durationMs) {
  size_t next = (s_qTail + 1) % TONE_QUEUE_CAP;
  if (next == s_qHead) return;  // Queue full
  s_queue[s_qTail] = {freqHz, durationMs};
  s_qTail = next;
}

void buzzerInit() {
  pinMode(PIN_SPEAKER, OUTPUT);
  noTone(PIN_SPEAKER);
  s_qHead = 0;
  s_qTail = 0;
  s_playing = false;
}

void buzzerUpdate(uint32_t nowMs) {
  if (s_playing) {
    if (static_cast<int32_t>(nowMs - s_stepEndMs) < 0) {
      return;
    }
    noTone(PIN_SPEAKER);
    s_playing = false;
  }

  if (s_qHead == s_qTail) return;

  ToneStep step = s_queue[s_qHead];
  s_qHead = (s_qHead + 1) % TONE_QUEUE_CAP;
  if (step.freqHz > 0) {
    tone(PIN_SPEAKER, step.freqHz, step.durationMs);
  }
  s_stepEndMs = nowMs + step.durationMs;
  s_playing = true;
}

void buzzerPlayStartup() {
  enqueueStep(880, 150);
  enqueueStep(0, 50);
  enqueueStep(1320, 150);
  enqueueStep(0, 50);
  enqueueStep(1760, 150);
}

void buzzerPlayClick() {
  enqueueStep(1000, 80);
}

void buzzerPlayWifiOk() {
  enqueueStep(1000, 100);
  enqueueStep(0, 120);
  enqueueStep(1000, 100);
}

void buzzerPlayApMode() {
  enqueueStep(800, 200);
  enqueueStep(0, 200);
  enqueueStep(800, 200);
  enqueueStep(0, 200);
  enqueueStep(800, 200);
}

void buzzerPlayAlarmPulse() {
  if (s_muted) return;
  enqueueStep(2000, 120);
}

void buzzerSetMuted(bool muted) {
  s_muted = muted;
}

bool buzzerIsMuted() {
  return s_muted;
}
