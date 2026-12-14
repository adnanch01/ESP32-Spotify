# Spotify now-playing remote - ESP32 CYD (2.8", 240x320)

Dark Spotify-style landscape UI: album art, title, artist, active device, progress bar (tap to seek), prev / play-pause / next, shuffle and repeat (off / all / one) toggles, and a volume slider. The progress bar takes its colour from the album cover. Audio plays on whatever device Spotify is using (phone, PC, speaker) — the ESP32 is the remote. Controls need **Spotify Premium**.

## Setup
1. **Spotify app**: https://developer.spotify.com/dashboard → Create app. Add Redirect URI `http://127.0.0.1:8888/callback`. Copy the Client ID.
2. **Refresh token**: `python tools/get_refresh_token.py <CLIENT_ID>` → approve in the browser → it prints two `#define` lines.
3. **Secrets**: edit `src/secrets.h` (template: `secrets.h.example`) with WiFi + the printed lines.
4. **PlatformIO**: install the VS Code extension (or `pip install platformio`).
5. **Hardware test first**: `pio run -e hwtest -t upload`. You should see red/green/blue, then yellow dots where you touch.
   - Colours inverted or white screen → use `-e cyd_st7789` for everything below.
   - Dots land in the wrong place → adjust `TOUCH_*` in `src/config.h` (swap/invert flags, ranges).
6. **Flash the app**: `pio run -e cyd -t upload` (then `pio device monitor` for logs).

## Notes
- Board label says ESP32-32E 2.8"; the Amazon listing says 4.0" ST7796. This project targets the 2.8" CYD pinout. If yours is truly the 4.0" panel, the TFT driver/pins/resolution in `platformio.ini` and `ui.cpp` layout need changing.
- Non-Latin characters in titles show as `?` (built-in fonts are ASCII).
- TLS uses `setInsecure()` (no certificate check); pin Spotify's root CA if that matters to you.
- The first tap after the screen dims only wakes it.


