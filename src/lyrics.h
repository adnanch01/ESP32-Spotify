#pragma once
#include <Arduino.h>

// Time-synced lyrics ("subtitles") from LRCLIB (https://lrclib.net), a free community lyrics database.
namespace Lyrics {
void clear();
// Looks the track up by artist/title/duration. Blocks for a second or two. Returns true if synced lyrics were found.
bool fetch(const String& artist, const String& title, uint32_t durationMs);
bool available();
// Text of the line that should be on screen at the given playback position ("" before the first line).
String lineAt(uint32_t positionMs);
}  // namespace Lyrics
