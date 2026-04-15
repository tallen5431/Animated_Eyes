// ─────────────────────────────────────────────────────────────────────────
//  TFT_eSPI User_Setup.h  –  Dragon Eyes project (ESP32 + 320×480 LCD)
// ─────────────────────────────────────────────────────────────────────────
//  HOW TO USE:
//    Copy this file to:  <Arduino libraries folder>/TFT_eSPI/User_Setup.h
//    (Replace / overwrite the existing User_Setup.h in the library folder.)
//
//  FIND YOUR ARDUINO LIBRARIES FOLDER:
//    Windows : C:\Users\<you>\Documents\Arduino\libraries\TFT_eSPI\
//    macOS   : ~/Documents/Arduino/libraries/TFT_eSPI/
//    Linux   : ~/Arduino/libraries/TFT_eSPI/
// ─────────────────────────────────────────────────────────────────────────

// ── 1. Display driver ──────────────────────────────────────────────────────
// Uncomment ONE line that matches your panel's driver chip.
// If unsure, ILI9488 is the most common chip for 320×480 SPI panels.

#define ILI9488_DRIVER        // 320×480 – most common; colour order BGR
//#define ILI9481_DRIVER      // 320×480 alternative
//#define ST7796_DRIVER       // 320×480 alternative (often faster SPI)
//#define ILI9341_DRIVER      // 240×320 – only if your panel is NOT 480 px tall

// ── 2. Display dimensions ─────────────────────────────────────────────────
#define TFT_WIDTH  320
#define TFT_HEIGHT 480

// ── 3. Colour order ───────────────────────────────────────────────────────
// If colours look wrong (e.g., red appears blue), swap this.
#define TFT_RGB_ORDER TFT_BGR   // try TFT_RGB if colours are inverted

// ── 4. SPI pin mapping for ESP32 (VSPI bus) ───────────────────────────────
// Change these to match YOUR wiring.
#define TFT_MOSI  23    // SDA / MOSI
#define TFT_SCLK  18    // SCL  / SCLK / Clock
#define TFT_CS    15    // CS   / Chip Select (active LOW)
#define TFT_DC     2    // DC   / RS / A0  (Data/Command)
#define TFT_RST    4    // RST  / Reset (active LOW); use -1 if tied to EN

// Backlight pin (optional).
// Uncomment and set if you want software control over the backlight.
// Add to setup():  pinMode(TFT_BL, OUTPUT); digitalWrite(TFT_BL, HIGH);
//#define TFT_BL  32

// ── 5. SPI speed ──────────────────────────────────────────────────────────
// 40 MHz is reliable for most ILI9488 panels; drop to 27 MHz if you see
// visual glitches or corrupted pixels.
#define SPI_FREQUENCY      40000000
#define SPI_READ_FREQUENCY  6000000

// ── 6. Fonts ──────────────────────────────────────────────────────────────
// The DragonEyes sketch draws only graphics, no text.
// Leaving all fonts undefined saves flash space.
// (Uncomment any you need if you extend the sketch with text.)
//#define LOAD_GLCD
//#define LOAD_FONT2
//#define LOAD_FONT4
//#define LOAD_FONT6
//#define LOAD_FONT7
//#define LOAD_FONT8
//#define LOAD_GFXFF
//#define SMOOTH_FONT
