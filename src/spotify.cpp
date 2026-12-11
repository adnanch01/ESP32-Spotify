#include "spotify.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>

namespace {
WiFiClientSecure apiClient;  // persistent, keep-alive
String clientId, refreshToken, accessToken;
uint32_t tokenExpiry = 0;
uint32_t retryAfter = 0;

bool tokenValid() { return accessToken.length() && (int32_t)(millis() - tokenExpiry) < 0; }

bool refreshAccessToken() {
  WiFiClientSecure c;
  c.setInsecure();  // TODO: pin the Spotify root CA instead
  HTTPClient http;
  http.begin(c, "https://accounts.spotify.com/api/token");
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  String body = "grant_type=refresh_token&refresh_token=" + refreshToken + "&client_id=" + clientId;
  int code = http.POST(body);
  String resp = http.getString();
  http.end();
  if (code != 200) {
    Serial.printf("token refresh failed: %d %s\n", code, resp.c_str());
    return false;
  }
  JsonDocument doc;
  if (deserializeJson(doc, resp)) return false;
  accessToken = doc["access_token"].as<String>();
  uint32_t ttl = doc["expires_in"] | 3600;
  tokenExpiry = millis() + (ttl > 120 ? ttl - 60 : ttl / 2) * 1000UL;
  if (doc["refresh_token"].is<const char*>()) {  // Spotify may rotate it
    refreshToken = doc["refresh_token"].as<String>();
    Preferences p;
    p.begin("spotify", false);
    p.putString("rt", refreshToken);
    p.end();
  }
  apiClient.stop();  // new token, fresh connection
  return accessToken.length() > 0;
}

// Returns HTTP status (or -1). Body (if wanted) is returned in *out.
int request(const char* method, const String& path, String* out = nullptr) {
  for (int attempt = 0; attempt < 2; attempt++) {
    if (!tokenValid() && !refreshAccessToken()) return 401;
    apiClient.setInsecure();
    HTTPClient http;
    http.setReuse(true);
    http.setTimeout(8000);
    if (!http.begin(apiClient, "https://api.spotify.com" + path)) return -1;
    http.addHeader("Authorization", "Bearer " + accessToken);
    int code;
    if (strcmp(method, "GET") == 0) {
      code = http.GET();
    } else {
      http.addHeader("Content-Length", "0");
      code = http.sendRequest(method, "");
    }
    if (code == 429) {
      retryAfter = 10000;  // conservative back-off
    }
    if (out && code > 0) *out = http.getString();
    Serial.printf("HTTP %s %s -> %d\n", method, path.c_str(), code);
    http.end();
    if (code == 401 && attempt == 0) {
      accessToken = "";  // expired early; refresh and retry once
      continue;
    }
    return code;
  }
  return 401;
}

ApiResult mapCode(int code) {
  if (code == 200 || code == 202) return ApiResult::Ok;
  if (code == 204) return ApiResult::NoContent;
  if (code == 401) return ApiResult::AuthError;
  if (code == 403) return ApiResult::Forbidden;
  if (code == 404) return ApiResult::NoDevice;
  if (code == 429) return ApiResult::RateLimited;
  return ApiResult::Error;
}

ApiResult command(const char* method, const String& path) {
  int code = request(method, path);
  if (code == 204) return ApiResult::Ok;
  return mapCode(code);
}
}  // namespace

namespace Spotify {

void begin(const char* id, const char* secretsToken) {
  clientId = id;
  refreshToken = secretsToken;
  // A rotated token saved in NVS wins, unless secrets.h was changed since.
  Preferences p;
  p.begin("spotify", false);
  String orig = p.getString("orig", "");
  if (orig != secretsToken) {
    p.putString("orig", secretsToken);
    p.remove("rt");
  } else {
    String saved = p.getString("rt", "");
    if (saved.length()) refreshToken = saved;
  }
  p.end();
}

ApiResult getPlayback(Playback& out) {
  String body;
  int code = request("GET", "/v1/me/player?additional_types=episode", &body);
  if (code == 204) {
    out.active = false;
    return ApiResult::NoContent;
  }
  if (code != 200) return mapCode(code);

  JsonDocument filter;
  filter["is_playing"] = true;
  filter["progress_ms"] = true;
  filter["device"]["volume_percent"] = true;
  filter["shuffle_state"] = true;
  filter["repeat_state"] = true;
  JsonObject item = filter["item"].to<JsonObject>();
  item["id"] = true;
  item["name"] = true;
  item["duration_ms"] = true;
  item["artists"][0]["name"] = true;
  item["show"]["name"] = true;
  item["album"]["images"][0]["url"] = true;
  item["album"]["images"][0]["width"] = true;
  item["images"][0]["url"] = true;
  item["images"][0]["width"] = true;

  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return ApiResult::Error;
  if (doc["item"].isNull()) {  // e.g. ad or private session
    out.active = false;
    return ApiResult::NoContent;
  }

  out.active = true;
  out.playing = doc["is_playing"] | false;
  out.progressMs = doc["progress_ms"] | 0;
  out.durationMs = doc["item"]["duration_ms"] | 0;
  out.volume = doc["device"]["volume_percent"] | -1;
  out.shuffle = doc["shuffle_state"] | false;
  String rep = doc["repeat_state"] | "off";
  out.repeat = rep == "context" ? 1 : rep == "track" ? 2 : 0;
  out.trackId = doc["item"]["id"].as<String>();
  out.title = doc["item"]["name"].as<String>();
  out.artist = doc["item"]["artists"][0]["name"] | (const char*)(doc["item"]["show"]["name"] | "");

  JsonArray images = doc["item"]["album"]["images"].as<JsonArray>();
  if (images.isNull()) images = doc["item"]["images"].as<JsonArray>();
  out.artUrl = "";
  if (!images.isNull() && images.size() > 0) {
    JsonObject pick = images[images.size() > 1 ? 1 : 0];  // usually the 300px one
    for (JsonObject im : images)
      if ((int)im["width"] == 300) pick = im;
    out.artUrl = pick["url"].as<String>();
  }
  return ApiResult::Ok;
}

ApiResult play() { return command("PUT", "/v1/me/player/play"); }
ApiResult pause() { return command("PUT", "/v1/me/player/pause"); }
ApiResult next() { return command("POST", "/v1/me/player/next"); }
ApiResult previous() { return command("POST", "/v1/me/player/previous"); }
ApiResult setVolume(int percent) {
  return command("PUT", "/v1/me/player/volume?volume_percent=" + String(constrain(percent, 0, 100)));
}
ApiResult seek(uint32_t ms) { return command("PUT", "/v1/me/player/seek?position_ms=" + String(ms)); }
ApiResult setShuffle(bool on) { return command("PUT", String("/v1/me/player/shuffle?state=") + (on ? "true" : "false")); }
ApiResult setRepeat(uint8_t mode) {
  const char* s = mode == 1 ? "context" : mode == 2 ? "track" : "off";
  return command("PUT", String("/v1/me/player/repeat?state=") + s);
}
uint32_t retryAfterMs() { return retryAfter; }

}  // namespace Spotify
