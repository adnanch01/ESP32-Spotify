#include "ui.h"

#include <TJpg_Decoder.h>

#include "config.h"

// Landscape layout, 320x240:
//   [ album art 160x160 ] [ title / artist / volume ]
//   [ ============ progress bar ============ ]
//   [   prev        play/pause        next   ]
namespace UI {
namespace {
TFT_eSPI tft;

constexpr int SW = 320;
// right-hand text column
constexpr int COL_X = 172, COL_W = 144;
constexpr int TITLE_Y = 8, TITLE_H = 56;
constexpr int ARTIST_Y = 68, ARTIST_H = 20;
constexpr int VOL_X = COL_X, VOL_W = COL_W, VOL_Y = 124, VOL_H = 10;
// full-width rows
constexpr int BAR_X = 16, BAR_W = 288, SEEK_Y = 172, SEEK_H = 6;
constexpr int TIME_Y = 182;
constexpr int BTN_Y = 202, BTN_W = 80, BTN_H = 34;
constexpr int BTN_X[3] = {28, 120, 212};

uint16_t cBg, cPanel, cText, cDim, cGreen, cTrack, cMainIcon, cIcon;
bool playingShown = false, playingKnown = false;
int lastBarPx = -1;
int lastSec = -1, lastDurSec = -1;
int lastVol = -2;

String ascii(const String& in) {
  String out;
  for (size_t i = 0; i < in.length(); i++) {
    uint8_t c = in[i];
    if (c < 0x80) out += (char)c;
    else if (c >= 0xC0) out += '?';  // lead byte of a multi-byte char; skip continuation bytes
  }
  return out;
}

String fit(String s, int font, int maxW) {
  if (tft.textWidth(s, font) <= maxW) return s;
  while (s.length() > 1 && tft.textWidth(s + "...", font) > maxW) s.remove(s.length() - 1);
  return s + "...";
}

// Greedy word wrap. Returns the number of lines needed; stops storing after maxLines
// and returns maxLines + 1 if the text does not fit.
int wrap(const String& s, int font, int w, String* lines, int maxLines) {
  int n = 0;
  String cur;
  int pos = 0;
  while (pos <= (int)s.length()) {
    int sp = s.indexOf(' ', pos);
    if (sp < 0) sp = s.length();
    String word = s.substring(pos, sp);
    pos = sp + 1;
    if (word.isEmpty()) continue;
    String test = cur.isEmpty() ? word : cur + " " + word;
    if (tft.textWidth(test, font) <= w) {
      cur = test;
    } else {
      if (!cur.isEmpty()) {
        if (n >= maxLines) return maxLines + 1;
        lines[n++] = cur;
      }
      cur = word;
    }
  }
  if (!cur.isEmpty()) {
    if (n >= maxLines) return maxLines + 1;
    lines[n++] = cur;
  }
  return n;
}

void drawTitle(const String& raw) {
  String s = ascii(raw);
  tft.fillRect(COL_X, TITLE_Y, COL_W, TITLE_H, cBg);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cText, cBg);
  tft.setTextPadding(0);
  String L[4];
  int n = wrap(s, 4, COL_W, L, 2);
  if (n <= 2) {  // big font, up to two lines
    for (int i = 0; i < n; i++) tft.drawString(fit(L[i], 4, COL_W), COL_X, TITLE_Y + i * 28, 4);
    return;
  }
  n = wrap(s, 2, COL_W, L, 3);  // small font, up to three lines
  if (n > 3) {
    n = 3;
    wrap(s, 2, COL_W, L, 3);
    L[2] += "...";
  }
  for (int i = 0; i < n; i++) tft.drawString(fit(L[i], 2, COL_W), COL_X, TITLE_Y + i * 18, 2);
}

void drawArtist(const String& raw) {
  tft.fillRect(COL_X, ARTIST_Y, COL_W, ARTIST_H, cBg);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cDim, cBg);
  tft.setTextPadding(0);
  tft.drawString(fit(ascii(raw), 2, COL_W), COL_X, ARTIST_Y, 2);
}

String fmt(uint32_t ms) {
  uint32_t s = ms / 1000;
  char b[12];
  snprintf(b, sizeof b, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
  return b;
}

void drawButton(int idx) {
  int x = BTN_X[idx], cx = x + BTN_W / 2, cy = BTN_Y + BTN_H / 2;
  bool main = idx == 1;
  tft.fillRoundRect(x, BTN_Y, BTN_W, BTN_H, 10, main ? cGreen : cPanel);
#if EPAPER_THEME
  if (!main) {
    tft.drawRoundRect(x, BTN_Y, BTN_W, BTN_H, 10, cText);
    tft.drawRoundRect(x + 1, BTN_Y + 1, BTN_W - 2, BTN_H - 2, 9, cText);
  }
#endif
  uint16_t ic = main ? cMainIcon : cIcon;
  if (idx == 0) {  // previous
    tft.fillRect(cx - 12, cy - 9, 3, 18, ic);
    tft.fillTriangle(cx + 10, cy - 10, cx + 10, cy + 10, cx - 8, cy, ic);
  } else if (idx == 2) {  // next
    tft.fillRect(cx + 9, cy - 9, 3, 18, ic);
    tft.fillTriangle(cx - 10, cy - 10, cx - 10, cy + 10, cx + 8, cy, ic);
  } else if (playingShown) {  // pause
    tft.fillRect(cx - 8, cy - 10, 6, 20, ic);
    tft.fillRect(cx + 2, cy - 10, 6, 20, ic);
  } else {  // play
    tft.fillTriangle(cx - 7, cy - 11, cx - 7, cy + 11, cx + 11, cy, ic);
  }
}

void drawStatic() {
  tft.fillScreen(cBg);
  for (int i = 0; i < 3; i++) drawButton(i);
  tft.fillRoundRect(BAR_X, SEEK_Y, BAR_W, SEEK_H, 3, cTrack);
  tft.fillRoundRect(VOL_X, VOL_Y, VOL_W, VOL_H, 5, cTrack);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cDim, cBg);
  tft.drawString("VOLUME", VOL_X, VOL_Y - 20, 2);
}

bool jpgOut(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (y >= tft.height()) return false;
#if EPAPER_THEME
  // Ordered (Bayer 4x4) 1-bit dither in ink/paper colours, keyed on absolute pixel position.
  static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  for (int j = 0; j < h; j++) {
    for (int i = 0; i < w; i++) {
      uint16_t c = bitmap[j * w + i];
      int r = (c >> 8) & 0xF8, g = (c >> 3) & 0xFC, b = (c << 3) & 0xF8;
      int gray = (r * 30 + g * 59 + b * 11) / 100;
      gray = constrain((gray - 128) * 12 / 10 + 128, 0, 255);
      bitmap[j * w + i] = gray > bayer[(y + j) & 3][(x + i) & 3] * 16 + 8 ? cBg : cText;
    }
  }
#endif
  tft.pushImage(x, y, w, h, bitmap);
  return true;
}
}  // namespace

TFT_eSPI& display() { return tft; }

void setBacklight(uint8_t level) { ledcWrite(0, level); }

void begin() {
  ledcSetup(0, 5000, 8);
  ledcAttachPin(BACKLIGHT_PIN, 0);
  setBacklight(BACKLIGHT_FULL);

  tft.init();
  tft.setRotation(DISPLAY_ROTATION);
  tft.setSwapBytes(true);
#if EPAPER_THEME
  cBg = tft.color565(226, 222, 208);     // paper
  cPanel = cBg;
  cText = tft.color565(24, 24, 22);      // ink
  cDim = tft.color565(96, 94, 88);
  cGreen = cText;                        // accent = ink
  cTrack = tft.color565(186, 182, 168);
  cMainIcon = cBg;
  cIcon = cText;
#else
  cBg = tft.color565(10, 10, 10);
  cPanel = tft.color565(40, 40, 40);
  cText = TFT_WHITE;
  cDim = tft.color565(150, 150, 150);
  cGreen = tft.color565(29, 185, 84);
  cTrack = tft.color565(60, 60, 60);
  cMainIcon = TFT_BLACK;
  cIcon = TFT_WHITE;
#endif

  TJpgDec.setCallback(jpgOut);
  TJpgDec.setSwapBytes(false);  // native RGB565; tft.setSwapBytes(true) swaps on push
  drawStatic();
}

void clearArt() {
  tft.fillRect(0, ART_Y, COL_X - 4, ART_BOX, cBg);
}

void showMessage(const String& l1, const String& l2) {
  clearArt();
  drawTitle(l1);
  drawArtist(l2);
  lastBarPx = lastSec = lastDurSec = -1;
  setProgress(0, 0);
}

void setTrack(const Playback& pb) {
  drawTitle(pb.title);
  drawArtist(pb.artist);
}

void setPlaying(bool playing) {
  if (playingKnown && playing == playingShown) return;
  playingKnown = true;
  playingShown = playing;
  drawButton(1);
}

void setProgress(uint32_t ms, uint32_t dur) {
  if (dur && ms > dur) ms = dur;
  int px = dur ? (int)((uint64_t)BAR_W * ms / dur) : 0;
  if (px != lastBarPx) {
    if (lastBarPx < 0 || px < lastBarPx) tft.fillRoundRect(BAR_X, SEEK_Y, BAR_W, SEEK_H, 3, cTrack);
    if (px > 0) tft.fillRoundRect(BAR_X, SEEK_Y, max(px, 6), SEEK_H, 3, cText);
    lastBarPx = px;
  }
  int sec = ms / 1000, dsec = dur / 1000;
  if (sec != lastSec || dsec != lastDurSec) {
    tft.setTextColor(cDim, cBg);
    tft.setTextDatum(TL_DATUM);
    tft.setTextPadding(48);
    tft.drawString(fmt(ms), BAR_X, TIME_Y, 2);
    tft.setTextDatum(TR_DATUM);
    tft.drawString(fmt(dur), BAR_X + BAR_W, TIME_Y, 2);
    tft.setTextPadding(0);
    lastSec = sec;
    lastDurSec = dsec;
  }
}

void setVolume(int pct) {
  pct = constrain(pct, 0, 100);
  if (pct == lastVol) return;
  int px = VOL_W * pct / 100;
  tft.fillRoundRect(VOL_X, VOL_Y, VOL_W, VOL_H, 5, cTrack);
  if (px > 0) tft.fillRoundRect(VOL_X, VOL_Y, max(px, 10), VOL_H, 5, cGreen);
  lastVol = pct;
}

int xToVolume(int x) { return constrain((x - VOL_X) * 100 / VOL_W, 0, 100); }

Hit hitTest(int x, int y, int* value) {
  if (y >= BTN_Y - 6) {
    for (int i = 0; i < 3; i++)
      if (x >= BTN_X[i] - 6 && x <= BTN_X[i] + BTN_W + 6) return i == 0 ? Hit::Prev : i == 1 ? Hit::PlayPause : Hit::Next;
  } else if (y >= SEEK_Y - 10 && y <= SEEK_Y + SEEK_H + 8) {
    if (value) *value = constrain((x - BAR_X) * 1000 / BAR_W, 0, 1000);
    return Hit::Seek;
  } else if (x >= VOL_X - 10 && y >= VOL_Y - 22 && y <= VOL_Y + VOL_H + 16) {
    if (value) *value = xToVolume(x);
    return Hit::Volume;
  }
  return Hit::None;
}

}  // namespace UI
