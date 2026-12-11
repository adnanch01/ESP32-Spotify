#include "ui.h"

#include <TJpg_Decoder.h>

#include "config.h"

// Landscape layout, 320x240, dark Spotify styling:
//   [ album art 160x160 ] [ title / artist / device / shuffle+repeat / volume ]
//   [ ============== progress bar ============== ]
//   [        prev      (play/pause)      next        ]
namespace UI {
namespace {
TFT_eSPI tft;

// right-hand text column
constexpr int COL_X = 172, COL_W = 144;
constexpr int TITLE_Y = 6, TITLE_H = 56;
constexpr int ARTIST_Y = 64;
constexpr int LYRIC_Y = 85, LYRIC_H = 34;
constexpr int TOG_Y = 122, TOG_H = 26, TOG_W = 70;
constexpr int TOG_X[2] = {COL_X, COL_X + COL_W - TOG_W};
constexpr int VOL_X = COL_X + 22, VOL_W = COL_W - 22, VOL_Y = 158, VOL_H = 8;
// full-width rows
constexpr int BAR_X = 16, BAR_W = 288, SEEK_Y = 176, SEEK_H = 5;
constexpr int TIME_Y = 184;
constexpr int BTN_CY = 220, BTN_R = 18;
constexpr int PREV_CX = 90, PLAY_CX = 160, NEXT_CX = 230;

uint16_t cBg, cPanel, cText, cDim, cGreen, cTrack, cAccent;
bool playingShown = false, playingKnown = false;
int lastBarPx = -1;
int lastSec = -1, lastDurSec = -1;
int lastVol = -2;
bool shuffleShown = false, modesKnown = false;
uint8_t repeatShown = 0;
String lyricShown;
bool lyricShownDim = false;

// cover colour accumulation
uint32_t accW = 0, accR = 0, accG = 0, accB = 0;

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

// Greedy word wrap. Returns the number of lines needed, or maxLines + 1 if it doesn't fit.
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

void drawLine(const String& raw, int y, uint16_t color) {
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(color, cBg);
  tft.setTextPadding(COL_W);
  tft.drawString(fit(ascii(raw), 2, COL_W), COL_X, y, 2);
  tft.setTextPadding(0);
}

String fmt(uint32_t ms) {
  uint32_t s = ms / 1000;
  char b[12];
  snprintf(b, sizeof b, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
  return b;
}

void drawTransport(int cx, bool next) {
  int cy = BTN_CY;
  int dir = next ? 1 : -1;
  tft.fillTriangle(cx - dir * 10, cy - 11, cx - dir * 10, cy + 11, cx + dir * 8, cy, cText);
  tft.fillRect(cx + dir * 9 - (next ? 0 : 2), cy - 11, 3, 22, cText);
}

void drawPlayButton() {
  int cx = PLAY_CX, cy = BTN_CY;
  tft.fillCircle(cx, cy, BTN_R + 2, cText);  // white disc like the Spotify app
  if (playingShown) {
    tft.fillRect(cx - 7, cy - 8, 5, 16, cBg);
    tft.fillRect(cx + 2, cy - 8, 5, 16, cBg);
  } else {
    tft.fillTriangle(cx - 5, cy - 9, cx - 5, cy + 9, cx + 9, cy, cBg);
  }
}

void drawToggle(int idx) {
  bool on = idx == 0 ? shuffleShown : repeatShown != 0;
  const char* label = idx == 0 ? "SHUFFLE" : (repeatShown == 2 ? "REPEAT 1" : "REPEAT");
  uint16_t fg = on ? cGreen : cDim;
  tft.fillRoundRect(TOG_X[idx], TOG_Y, TOG_W, TOG_H, 14, cBg);
  tft.drawRoundRect(TOG_X[idx], TOG_Y, TOG_W, TOG_H, 14, on ? cGreen : cTrack);
  int font = tft.textWidth(label, 2) <= TOG_W - 8 ? 2 : 1;
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(fg, cBg);
  tft.setTextPadding(0);
  tft.drawString(label, TOG_X[idx] + TOG_W / 2, TOG_Y + TOG_H / 2 + 1, font);
}

void drawVolumeIcon() {  // small speaker
  int x = COL_X, y = VOL_Y + VOL_H / 2;
  tft.fillRect(x, y - 3, 5, 7, cDim);
  tft.fillTriangle(x + 5, y - 3, x + 5, y + 3, x + 11, y + 7, cDim);
  tft.fillTriangle(x + 5, y - 3, x + 11, y - 7, x + 11, y + 7, cDim);
}

void drawStatic() {
  tft.fillScreen(cBg);
  drawTransport(PREV_CX, false);
  drawTransport(NEXT_CX, true);
  drawPlayButton();
  drawToggle(0);
  drawToggle(1);
  drawVolumeIcon();
  tft.fillRoundRect(BAR_X, SEEK_Y, BAR_W, SEEK_H, 2, cTrack);
  tft.fillRoundRect(VOL_X, VOL_Y, VOL_W, VOL_H, 4, cTrack);
}

bool jpgOut(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (y >= tft.height()) return false;
  // Sample the cover for a vivid accent colour (weight by saturation).
  for (int j = 0; j < h; j += 3) {
    for (int i = 0; i < w; i += 3) {
      uint16_t c = bitmap[j * w + i];
      int r = (c >> 8) & 0xF8, g = (c >> 3) & 0xFC, b = (c << 3) & 0xF8;
      int mx = max(r, max(g, b)), mn = min(r, min(g, b));
      uint32_t wt = (mx - mn) + 4;
      if (mx < 40) wt = 1;  // near-black pixels barely count
      accW += wt; accR += r * wt; accG += g * wt; accB += b * wt;
    }
  }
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
  cBg = tft.color565(18, 18, 18);        // Spotify black
  cPanel = tft.color565(40, 40, 40);
  cText = TFT_WHITE;
  cDim = tft.color565(179, 179, 179);
  cGreen = tft.color565(30, 215, 96);    // Spotify green
  cTrack = tft.color565(83, 83, 83);
  cAccent = cGreen;

  TJpgDec.setCallback(jpgOut);
  TJpgDec.setSwapBytes(false);  // native RGB565; tft.setSwapBytes(true) swaps on push
  drawStatic();
}

void clearArt() {
  tft.fillRect(0, 0, COL_X - 4, ART_Y + ART_BOX + 4, cBg);
}

void beginArt() { accW = accR = accG = accB = 0; }

void endArt() {
  if (!accW) { cAccent = cGreen; return; }
  int r = accR / accW, g = accG / accW, b = accB / accW;
  int mx = max(r, max(g, b));
  if (mx < 30) { cAccent = cGreen; return; }
  int k = 100 * 200 / mx;  // lift the brightest channel to ~200 so it reads on black
  r = min(255, r * k / 100); g = min(255, g * k / 100); b = min(255, b * k / 100);
  cAccent = tft.color565(r, g, b);
  lastBarPx = -1;  // force the progress bar to repaint in the new colour
  lastVol = -2;
}

void showMessage(const String& l1, const String& l2) {
  clearArt();
  cAccent = cGreen;
  drawTitle(l1);
  drawLine(l2, ARTIST_Y, cDim);
  setLyric("");
  lastBarPx = lastSec = lastDurSec = -1;
  setProgress(0, 0);
}

void setTrack(const Playback& pb) {
  drawTitle(pb.title);
  drawLine(pb.artist, ARTIST_Y, cDim);
}

void setLyric(const String& raw, bool dim) {
  if (raw == lyricShown && dim == lyricShownDim) return;
  lyricShown = raw;
  lyricShownDim = dim;
  tft.fillRect(COL_X, LYRIC_Y, COL_W, LYRIC_H, cBg);
  if (raw.isEmpty()) return;
  String s = ascii(raw);
  String L[3];
  int n = wrap(s, 2, COL_W, L, 2);
  if (n > 2) {  // too long: keep two lines, ellipsis on the second
    n = 2;
    wrap(s, 2, COL_W, L, 2);
    L[1] += "...";
  }
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(dim ? cTrack : cText, cBg);
  tft.setTextPadding(0);
  for (int i = 0; i < n; i++) tft.drawString(fit(L[i], 2, COL_W), COL_X, LYRIC_Y + i * 17, 2);
}

void setPlaying(bool playing) {
  if (playingKnown && playing == playingShown) return;
  playingKnown = true;
  playingShown = playing;
  drawPlayButton();
}

void setModes(bool shuffle, uint8_t repeat) {
  if (modesKnown && shuffle == shuffleShown && repeat == repeatShown) return;
  modesKnown = true;
  shuffleShown = shuffle;
  repeatShown = repeat;
  drawToggle(0);
  drawToggle(1);
}

void setProgress(uint32_t ms, uint32_t dur) {
  if (dur && ms > dur) ms = dur;
  int px = dur ? (int)((uint64_t)BAR_W * ms / dur) : 0;
  if (px != lastBarPx) {
    tft.fillRect(BAR_X - 6, SEEK_Y - 6, BAR_W + 12, SEEK_H + 12, cBg);  // also wipes the old knob
    tft.fillRoundRect(BAR_X, SEEK_Y, BAR_W, SEEK_H, 2, cTrack);
    if (px > 0) tft.fillRoundRect(BAR_X, SEEK_Y, max(px, 5), SEEK_H, 2, cAccent);
    if (px > 0) tft.fillCircle(BAR_X + px, SEEK_Y + SEEK_H / 2, 5, cText);  // knob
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
  tft.fillRoundRect(VOL_X - 4, VOL_Y - 4, VOL_W + 8, VOL_H + 8, 4, cBg);
  tft.fillRoundRect(VOL_X, VOL_Y, VOL_W, VOL_H, 4, cTrack);
  if (px > 0) tft.fillRoundRect(VOL_X, VOL_Y, max(px, 8), VOL_H, 4, cText);
  tft.fillCircle(VOL_X + px, VOL_Y + VOL_H / 2, 5, cText);
  lastVol = pct;
}

int xToVolume(int x) { return constrain((x - VOL_X) * 100 / VOL_W, 0, 100); }

Hit hitTest(int x, int y, int* value) {
  if (y >= BTN_CY - BTN_R - 8) {
    if (abs(x - PREV_CX) <= 34) return Hit::Prev;
    if (abs(x - PLAY_CX) <= 34) return Hit::PlayPause;
    if (abs(x - NEXT_CX) <= 34) return Hit::Next;
  } else if (y >= SEEK_Y - 12 && y <= SEEK_Y + SEEK_H + 8) {
    if (value) *value = constrain((x - BAR_X) * 1000 / BAR_W, 0, 1000);
    return Hit::Seek;
  } else if (x >= COL_X - 6) {
    if (y >= TOG_Y - 4 && y <= TOG_Y + TOG_H + 2) return x < COL_X + COL_W / 2 ? Hit::Shuffle : Hit::Repeat;
    if (y >= VOL_Y - 10 && y <= VOL_Y + VOL_H + 10) {
      if (value) *value = xToVolume(x);
      return Hit::Volume;
    }
  }
  return Hit::None;
}

}  // namespace UI
