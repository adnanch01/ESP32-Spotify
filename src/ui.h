#pragma once
#include <TFT_eSPI.h>

#include "spotify.h"

namespace UI {
enum class Hit { None, Prev, PlayPause, Next, Seek, Volume, Shuffle, Repeat };

void begin();
TFT_eSPI& display();
void setBacklight(uint8_t level);

void showMessage(const String& line1, const String& line2 = "");
void setTrack(const Playback& pb);       // title/artist (art is drawn by Art)
void setPlaying(bool playing);
void setProgress(uint32_t ms, uint32_t durationMs);
void setVolume(int percent);
void setModes(bool shuffle, uint8_t repeat);
void setLyric(const String& line, bool dim = false);  // current subtitle line

void clearArt();
void beginArt();                         // call before decoding a cover
void endArt();                           // derives the accent colour from the cover
Hit hitTest(int x, int y, int* value);   // value: seek permille or volume percent
int xToVolume(int x);

constexpr int ART_CENTER_X = 84;
constexpr int ART_Y = 6;
constexpr int ART_BOX = 160;
}  // namespace UI
