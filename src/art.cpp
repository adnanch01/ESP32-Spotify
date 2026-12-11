#include "art.h"

#include <HTTPClient.h>
#include <TJpg_Decoder.h>
#include <WiFiClientSecure.h>

#include "config.h"
#include "ui.h"

namespace Art {

bool draw(const String& url) {
  if (url.isEmpty()) {
    UI::clearArt();
    return false;
  }
  WiFiClientSecure c;
  c.setInsecure();
  HTTPClient http;
  http.setReuse(false);
  http.setTimeout(8000);
  if (!http.begin(c, url)) return false;
  int code = http.GET();
  int len = http.getSize();
  if (code != 200 || len <= 0 || len > ART_MAX_BYTES) {
    Serial.printf("art: code=%d len=%d\n", code, len);
    http.end();
    return false;
  }
  uint8_t* buf = (uint8_t*)malloc(len);
  if (!buf) {
    http.end();
    return false;
  }
  WiFiClient* s = http.getStreamPtr();
  int got = 0;
  uint32_t t0 = millis();
  while (got < len && millis() - t0 < 8000) {
    int n = s->readBytes(buf + got, len - got);
    got += n;
    if (n == 0) delay(5);
  }
  http.end();
  if (got < len) {
    free(buf);
    return false;
  }

  uint16_t w = 0, h = 0;
  bool ok = false;
  if (TJpgDec.getJpgSize(&w, &h, buf, len) == 0 && w > 0) {
    int scale = 1;
    while (scale < 8 && w / scale > UI::ART_BOX) scale *= 2;
    TJpgDec.setJpgScale(scale);
    UI::clearArt();
    UI::beginArt();
    int x = UI::ART_CENTER_X - (w / scale) / 2;
    int y = UI::ART_Y + (UI::ART_BOX - h / scale) / 2;
    ok = TJpgDec.drawJpg(x, y, buf, len) == 0;
    UI::endArt();
  }
  free(buf);
  return ok;
}

}  // namespace Art
