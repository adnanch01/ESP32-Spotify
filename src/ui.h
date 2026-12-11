#pragma once
#include <TFT_eSPI.h>

#include "spotify.h"

namespace UI {
enum class Hit { None, Prev, PlayPause, Next, Seek, Volume };

void begin();
TFT_eSPI& display();
void setBacklight(uint8_t level);

void showMessage(const String& line1, const String& line2 = "");
void setTrack(const Playback& pb);       // title/artist (art is drawn by Art)
void setPlaying(bool playing);
void setProgress(uint32_t ms, uint32_t durationMs);
void setVolume(int percent);

void clearArt();
Hit hitTest(int x, int y, int* value);   // value: seek permille or volume percent
int xToVolume(int x);

constexpr int ART_CENTER_X = 84;
constexpr int ART_Y = 6;
constexpr int ART_BOX = 160;
}  // namespace UI
