#pragma once
#include <Arduino.h>

struct Playback {
  bool active = false;   // false => nothing playing / no device
  bool playing = false;
  String trackId;
  String title;
  String artist;
  String artUrl;
  uint32_t progressMs = 0;
  uint32_t durationMs = 0;
  int volume = -1;       // 0..100, -1 unknown
};

enum class ApiResult { Ok, NoContent, AuthError, RateLimited, NoDevice, Forbidden, Error };

namespace Spotify {
void begin(const char* clientId, const char* refreshToken);
ApiResult getPlayback(Playback& out);
ApiResult play();
ApiResult pause();
ApiResult next();
ApiResult previous();
ApiResult setVolume(int percent);
ApiResult seek(uint32_t positionMs);
uint32_t retryAfterMs();  // set after a RateLimited result
}  // namespace Spotify
