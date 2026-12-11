#include "lyrics.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <vector>

namespace {
struct Line {
  uint32_t t;
  String text;
};
std::vector<Line> lines;

String urlEncode(const String& s) {
  String out;
  char buf[4];
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      snprintf(buf, sizeof buf, "%%%02X", c);
      out += buf;
    }
  }
  return out;
}

bool httpGet(const String& url, String& body) {
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  http.setReuse(false);
  if (!http.begin(c, url)) return false;
  http.addHeader("User-Agent", "ESP32-Spotify-Remote (github.com/adnanch01/ESP32-Spotify)");
  int code = http.GET();
  if (code == 200) body = http.getString();
  http.end();
  Serial.printf("lyrics: GET %d (%u bytes)\n", code, (unsigned)body.length());
  return code == 200;
}

// Parses "[mm:ss.xx] text" lines.
void parseLrc(const String& lrc) {
  lines.clear();
  int pos = 0;
  while (pos < (int)lrc.length() && lines.size() < 400) {
    int nl = lrc.indexOf('\n', pos);
    if (nl < 0) nl = lrc.length();
    String ln = lrc.substring(pos, nl);
    pos = nl + 1;
    if (ln.length() < 6 || ln[0] != '[' || !isdigit(ln[1])) continue;  // skips [ar:...] style tags
    int close = ln.indexOf(']');
    int colon = ln.indexOf(':');
    if (close < 0 || colon < 0 || colon > close) continue;
    uint32_t min = ln.substring(1, colon).toInt();
    float sec = ln.substring(colon + 1, close).toFloat();
    String text = ln.substring(close + 1);
    text.trim();
    lines.push_back({(uint32_t)(min * 60000UL + sec * 1000.0f), text});
  }
}

bool useSynced(const char* synced) {
  if (!synced || !*synced) return false;
  parseLrc(String(synced));
  return !lines.empty();
}
}  // namespace

namespace Lyrics {

void clear() { lines.clear(); }
bool available() { return !lines.empty(); }

bool fetch(const String& artist, const String& title, uint32_t durationMs) {
  lines.clear();
  if (title.isEmpty()) return false;
  String base = "https://lrclib.net/api/";
  String body;

  JsonDocument filter;
  filter["syncedLyrics"] = true;
  JsonDocument doc;

  // 1) exact lookup (artist + title + duration)
  String url = base + "get?artist_name=" + urlEncode(artist) + "&track_name=" + urlEncode(title) +
               "&duration=" + String((durationMs + 500) / 1000);
  if (httpGet(url, body) &&
      !deserializeJson(doc, body, DeserializationOption::Filter(filter)) &&
      useSynced(doc["syncedLyrics"] | (const char*)nullptr)) {
    return true;
  }

  // 2) fuzzy search; take the result whose duration is closest to ours
  body = "";
  url = base + "search?artist_name=" + urlEncode(artist) + "&track_name=" + urlEncode(title);
  JsonDocument sfilter;
  sfilter[0]["syncedLyrics"] = true;
  sfilter[0]["duration"] = true;
  JsonDocument sdoc;
  if (!httpGet(url, body) || deserializeJson(sdoc, body, DeserializationOption::Filter(sfilter))) return false;
  const char* best = nullptr;
  float bestDiff = 1e9;
  for (JsonObject o : sdoc.as<JsonArray>()) {
    const char* s = o["syncedLyrics"] | (const char*)nullptr;
    if (!s || !*s) continue;
    float diff = fabsf((float)(o["duration"] | 0.0f) * 1000.0f - (float)durationMs);
    if (diff < bestDiff) { bestDiff = diff; best = s; }
  }
  return bestDiff < 8000 && useSynced(best);
}

String lineAt(uint32_t ms) {
  int idx = -1;
  for (size_t i = 0; i < lines.size(); i++) {
    if (lines[i].t <= ms) idx = i;
    else break;
  }
  return idx < 0 ? String("") : lines[idx].text;
}

}  // namespace Lyrics
