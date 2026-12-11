#pragma once

// ---- Touch (XPT2046 on its own SPI bus, standard CYD wiring) ----
#define TOUCH_CLK 25
#define TOUCH_MOSI 32
#define TOUCH_MISO 39
#define TOUCH_CS 33
#define TOUCH_IRQ 36

// Raw ADC range -> pixels. If taps land in the wrong place, run `pio run -e hwtest`
// and adjust these (or flip the swap/invert flags).
#define TOUCH_X_MIN 200
#define TOUCH_X_MAX 3700
#define TOUCH_Y_MIN 240
#define TOUCH_Y_MAX 3800
#define TOUCH_SWAP_XY 0
#define TOUCH_INVERT_X 0
#define TOUCH_INVERT_Y 0

// ---- Display ----
#define EPAPER_THEME 1       // 1 = paper-white, black ink, dithered art; 0 = dark Spotify look
#define BACKLIGHT_PIN 21
#define DISPLAY_ROTATION 1   // 1 = landscape 320x240 (3 = landscape flipped 180 degrees)
#define BACKLIGHT_FULL 255
#define BACKLIGHT_DIM 25
#define DIM_AFTER_MS 45000

// ---- Spotify polling ----
#define POLL_INTERVAL_MS 3000
#define ART_MAX_BYTES 60000
