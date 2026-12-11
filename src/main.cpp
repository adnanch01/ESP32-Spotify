#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <XPT2046_Touchscreen.h>

#include "art.h"
#include "lyrics.h"
#include "config.h"
#include "secrets.h"
#include "spotify.h"
#include "ui.h"

SPIClass touchSPI(VSPI);
XPT2046_Touchscreen ts(TOUCH_CS, TOUCH_IRQ);

// Reads the touchscreen; returns true and pixel coords while pressed.
bool readTouch(int& x, int& y, int* rawX = nullptr, int* rawY = nullptr) {
  if (!ts.touched()) return false;
  TS_Point p = ts.getPoint();
  if (rawX) *rawX = p.x;
  if (rawY) *rawY = p.y;
  int rx = p.x, ry = p.y;
  if (TOUCH_SWAP_XY) std::swap(rx, ry);
  int w = UI::display().width(), h = UI::display().height();
  x = map(rx, TOUCH_X_MIN, TOUCH_X_MAX, 0, w - 1);
  y = map(ry, TOUCH_Y_MIN, TOUCH_Y_MAX, 0, h - 1);
  if (TOUCH_INVERT_X) x = w - 1 - x;
  if (TOUCH_INVERT_Y) y = h - 1 - y;
  x = constrain(x, 0, w - 1);
  y = constrain(y, 0, h - 1);
  return true;
}

void startTouch() {
  touchSPI.begin(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
  ts.begin(touchSPI);
  ts.setRotation(DISPLAY_ROTATION);
}

#ifdef HW_TEST
// ---------------- Hardware test: colours + touch crosshair ----------------
void setup() {
  Serial.begin(115200);
  UI::begin();
  startTouch();
  TFT_eSPI& t = UI::display();
  t.fillScreen(TFT_RED);   delay(500);
  t.fillScreen(TFT_GREEN); delay(500);
  t.fillScreen(TFT_BLUE);  delay(500);
  t.fillScreen(TFT_BLACK);
  t.setTextColor(TFT_WHITE, TFT_BLACK);
  t.drawString("Red, green, blue seen? Touch me.", 4, 4, 2);
  t.drawString("Corners should hit corners.", 4, 24, 2);
}
void loop() {
  int x, y, rx, ry;
  if (readTouch(x, y, &rx, &ry)) {
    TFT_eSPI& t = UI::display();
    t.fillCircle(x, y, 3, TFT_YELLOW);
    Serial.printf("raw=(%d,%d) px=(%d,%d)\n", rx, ry, x, y);
  }
  delay(10);
}
#else
// ---------------- Spotify now-playing remote ----------------
Playback pb;
uint32_t baseProgress = 0, baseAt = 0;
uint32_t lastPollAt = 0, pollInterval = POLL_INTERVAL_MS, lastTickAt = 0;
uint32_t lastTouchAt = 0, lastSeenTouch = 0, lastWifiTry = 0;
bool wasTouching = false, dimmed = false, ignoreUntilUp = false, draggingVolume = false;
int dragVolume = 0;
String shownTrack;

void connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  UI::showMessage("Connecting to WiFi", WIFI_SSID);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) delay(200);
  if (WiFi.status() != WL_CONNECTED) UI::showMessage("WiFi failed", "Check secrets.h");
  else Serial.printf("WiFi ok, IP %s\n", WiFi.localIP().toString().c_str());
}

void pollSoon(uint32_t ms) { lastPollAt = millis() - pollInterval + ms; }

void explain(ApiResult r) {
  switch (r) {
    case ApiResult::AuthError: UI::showMessage("Auth failed", "Check refresh token"); break;
    case ApiResult::Forbidden: UI::showMessage("Premium required", "for playback control"); break;
    case ApiResult::NoDevice: UI::showMessage("No active device", "Start Spotify somewhere"); break;
    case ApiResult::RateLimited: break;
    default: break;
  }
}

void poll() {
  lastPollAt = millis();
  if (WiFi.status() != WL_CONNECTED) return;
  Playback fresh;
  ApiResult r = Spotify::getPlayback(fresh);
  Serial.printf("poll: result=%d active=%d title=%s heap=%u\n", (int)r, fresh.active, fresh.title.c_str(), ESP.getFreeHeap());
  if (r == ApiResult::Ok) {
    pollInterval = POLL_INTERVAL_MS;
    pb = fresh;
    baseProgress = pb.progressMs;
    baseAt = millis();
    if (pb.trackId != shownTrack) {
      shownTrack = pb.trackId;
      UI::setTrack(pb);
      Lyrics::clear();
      UI::setLyric("");
      Art::draw(pb.artUrl);
      Lyrics::fetch(pb.artist, pb.title, pb.durationMs);
      UI::setProgress(pb.progressMs, pb.durationMs);
    }
    UI::setPlaying(pb.playing);
    UI::setModes(pb.shuffle, pb.repeat);
    if (pb.volume >= 0 && !draggingVolume) UI::setVolume(pb.volume);
  } else if (r == ApiResult::NoContent) {
    pollInterval = POLL_INTERVAL_MS * 2;
    pb.active = pb.playing = false;
    if (shownTrack != "") {
      shownTrack = "";
      UI::showMessage("Nothing playing", "Start Spotify on a device");
      UI::setPlaying(false);
    }
  } else if (r == ApiResult::RateLimited) {
    pollInterval = max<uint32_t>(POLL_INTERVAL_MS, Spotify::retryAfterMs());
  } else {
    Serial.printf("poll error %d\n", (int)r);
    if (r == ApiResult::AuthError) { shownTrack = ""; explain(r); }
    pollInterval = POLL_INTERVAL_MS * 2;
  }
}

uint32_t currentProgress() {
  uint32_t p = baseProgress + (pb.playing ? millis() - baseAt : 0);
  return pb.durationMs && p > pb.durationMs ? pb.durationMs : p;
}

void handleResult(ApiResult r) {
  if (r != ApiResult::Ok) { explain(r); shownTrack = ""; }
  pollSoon(700);
}

void onDown(int x, int y) {
  int v = 0;
  switch (UI::hitTest(x, y, &v)) {
    case UI::Hit::PlayPause: {
      bool wantPlay = !pb.playing;
      pb.playing = wantPlay;
      baseProgress = currentProgress();
      baseAt = millis();
      UI::setPlaying(wantPlay);
      handleResult(wantPlay ? Spotify::play() : Spotify::pause());
      break;
    }
    case UI::Hit::Shuffle:
      pb.shuffle = !pb.shuffle;
      UI::setModes(pb.shuffle, pb.repeat);
      handleResult(Spotify::setShuffle(pb.shuffle));
      break;
    case UI::Hit::Repeat:
      pb.repeat = (pb.repeat + 1) % 3;  // off -> all -> one -> off
      UI::setModes(pb.shuffle, pb.repeat);
      handleResult(Spotify::setRepeat(pb.repeat));
      break;
    case UI::Hit::Next: handleResult(Spotify::next()); break;
    case UI::Hit::Prev: handleResult(Spotify::previous()); break;
    case UI::Hit::Seek:
      if (pb.active && pb.durationMs) {
        uint32_t ms = (uint64_t)pb.durationMs * v / 1000;
        baseProgress = ms;
        baseAt = millis();
        UI::setProgress(ms, pb.durationMs);
        handleResult(Spotify::seek(ms));
      }
      break;
    case UI::Hit::Volume:
      draggingVolume = true;
      dragVolume = v;
      UI::setVolume(v);
      break;
    default: break;
  }
}

void handleTouch() {
  uint32_t now = millis();
  int x, y;
  bool touching = readTouch(x, y);
  if (touching) lastSeenTouch = now;
  // Resistive panels flicker; only call it a release after 80 ms of nothing.
  bool down = touching || (wasTouching && now - lastSeenTouch < 80);

  if (down) lastTouchAt = now;
  if (down && !wasTouching) {
    if (dimmed) {  // first tap just wakes the screen
      dimmed = false;
      UI::setBacklight(BACKLIGHT_FULL);
      ignoreUntilUp = true;
    } else {
      ignoreUntilUp = false;
      if (touching) onDown(x, y);
    }
  } else if (down && touching && draggingVolume && !ignoreUntilUp) {
    int v = UI::xToVolume(x);
    if (v != dragVolume) { dragVolume = v; UI::setVolume(v); }
  } else if (!down && wasTouching) {
    if (draggingVolume) {
      draggingVolume = false;
      pb.volume = dragVolume;
      handleResult(Spotify::setVolume(dragVolume));
    }
    ignoreUntilUp = false;
  }
  wasTouching = down;
}

void setup() {
  Serial.begin(115200);
  UI::begin();
  startTouch();
  Spotify::begin(SPOTIFY_CLIENT_ID, SPOTIFY_REFRESH_TOKEN);
  connectWifi();
  UI::showMessage("Connected", "Loading Spotify...");
  UI::setVolume(0);
  pollSoon(0);
  lastTouchAt = millis();
}

void loop() {
  uint32_t now = millis();
  handleTouch();

  if (ESP.getFreeHeap() < 60000) ESP.restart();  // safety net against slow heap drift

  if (WiFi.status() != WL_CONNECTED && now - lastWifiTry > 10000) {
    lastWifiTry = now;
    WiFi.reconnect();
  }
  if (!draggingVolume && now - lastPollAt >= pollInterval) poll();

  if (now - lastTickAt >= 250 && pb.active) {
    lastTickAt = now;
    UI::setProgress(currentProgress(), pb.durationMs);
    if (Lyrics::available()) UI::setLyric(Lyrics::lineAt(currentProgress() + 300));
    else UI::setLyric("No synced lyrics", true);
  }

  if (DIM_AFTER_MS > 0 && !dimmed && now - lastTouchAt > DIM_AFTER_MS) {
    dimmed = true;
    UI::setBacklight(BACKLIGHT_DIM);
  }
  delay(5);
}
#endif
