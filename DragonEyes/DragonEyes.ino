/*
 * DragonEyes.ino
 * Animated dragon eyes for ESP32-32E on a 320×480 colour LCD display.
 *
 * ── Hardware ──────────────────────────────────────────────────────────────
 *   MCU  : ESP32-32E (DevKitC or equivalent, 240 MHz dual-core)
 *   LCD  : 320×480 TFT, SPI interface
 *          Most common driver ICs: ILI9488 / ILI9481 / ST7796S
 *          The panel is driven in LANDSCAPE mode → 480 W × 320 H
 *
 * ── Required library ──────────────────────────────────────────────────────
 *   TFT_eSPI by Bodmer
 *   Install via Arduino IDE → Library Manager → search "TFT_eSPI"
 *
 * ── TFT_eSPI configuration ────────────────────────────────────────────────
 *   A template User_Setup.h is included in this sketch folder.
 *   Copy it into:  <Arduino libraries>/TFT_eSPI/User_Setup.h
 *   (overwrite the existing file), then uncomment the correct driver line.
 *
 * ── Default SPI wiring (VSPI bus) ────────────────────────────────────────
 *   ESP32 GPIO 23  →  LCD MOSI (SDA)
 *   ESP32 GPIO 18  →  LCD SCLK (SCL)
 *   ESP32 GPIO 15  →  LCD CS   (chip select, active LOW)
 *   ESP32 GPIO  2  →  LCD DC   (data/command, a.k.a. RS or A0)
 *   ESP32 GPIO  4  →  LCD RST  (reset, active LOW)
 *   3.3 V          →  LCD LED / BL (backlight; add PWM on GPIO 32 for dimming)
 *   3.3 V / GND    →  LCD VCC / GND
 *
 * ── Animation features ────────────────────────────────────────────────────
 *   • Two amber slit-pupil dragon eyes, side by side in landscape mode
 *   • Random saccadic eye movements (both eyes track the same direction)
 *   • Periodic blinking with a top-heavy eyelid sweep
 *   • Occasional pupil dilation / contraction with an orange iris glow
 *   • Smooth dt-based lerp interpolation – framerate-independent motion
 *
 * ── Memory ────────────────────────────────────────────────────────────────
 *   One 210×210 sprite @ 16 bpp = 88 200 bytes (single sprite reused per eye)
 *   ILI9488 sends 3 bytes/pixel over SPI → pushSprite ≈ 26 ms per eye.
 *   Expected frame rate: 15–20 fps – smooth enough for a costume prop.
 */

#include <SPI.h>
#include <TFT_eSPI.h>
#include <math.h>

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

// ═══════════════════════════════════════════════════════════════════════════
//  Display constants  (landscape after setRotation(1))
// ═══════════════════════════════════════════════════════════════════════════
#define SCR_W 480
#define SCR_H 320

// ── Sprite ──────────────────────────────────────────────────────────────
#define SP    210          // sprite side length (square, pixels)
#define SPC   (SP / 2)     // sprite centre = 105

// ── Eye screen-centre positions ─────────────────────────────────────────
// Left  eye centre at x = 105  →  sprite top-left at x =   0
// Right eye centre at x = 375  →  sprite top-left at x = 270
// Both eyes vertically centred at y = 160  →  sprite top at y = 55
static const int16_t EYE_X[2] = { 105, 375 };
static const int16_t EYE_Y[2] = { 160, 160 };

// ═══════════════════════════════════════════════════════════════════════════
//  Eye geometry  (pixels within the sprite; origin = sprite centre SPC,SPC)
// ═══════════════════════════════════════════════════════════════════════════
#define SCLERA_R  88    // outer eyeball circle radius
#define IRIS_R    52    // iris disc radius
#define TRAVEL    18    // max iris offset from sclera centre (pixels)
#define PUPIL_HW   9    // pupil slit half-width  (horizontal, fixed)
#define PUPIL_HH  42    // pupil slit half-height (neutral / fully dilated)
#define PUPIL_MIN  5    // pupil slit half-height when contracted
#define LID_TOP   18    // always-visible top eyelid fringe height (px)
#define LID_BOT   12    // always-visible bottom eyelid fringe height (px)

// ═══════════════════════════════════════════════════════════════════════════
//  Colour palette  (RGB 5-6-5)
// ═══════════════════════════════════════════════════════════════════════════
#define C_BG       0x0000    // screen / sprite background – pitch black
#define C_SCLERA   0x0000    // reptile sclera – pure black
#define C_IRIS_OUT 0x6000    // deep amber outer iris ring
#define C_IRIS_MID 0xFAC0    // warm gold mid iris
#define C_IRIS_IN  0xFEE0    // pale bright gold iris centre
#define C_PUPIL    0x0000    // slit pupil
#define C_HLT_SOFT 0xCE79    // soft greyish-white catchlight
#define C_HLT_HARD 0xFFFF    // bright specular sparkle
#define C_LID      0x1904    // dark teal eyelid skin
#define C_LID_EDGE 0x2985    // lighter eyelid rim highlight
#define C_GLOW     0xFB20    // fierce amber-orange iris glow

/* ── Alternative: serpent-green iris ────────────────────────────────────
 * #define C_IRIS_OUT 0x0300
 * #define C_IRIS_MID 0x07E0
 * #define C_IRIS_IN  0xAFE5
 * #define C_GLOW     0x07E0
 * ─────────────────────────────────────────────────────────────────────── */

// ═══════════════════════════════════════════════════════════════════════════
//  Animation state
// ═══════════════════════════════════════════════════════════════════════════

// Per-eye interpolated values (both eyes share one state for synchronised tracking)
struct EyeState {
  float cx,  cy;    // iris centre offset from sclera centre, pixels (current)
  float tx,  ty;    // iris offset target
  float ph;         // pupil slit half-height, pixels (current)
  float tph;        // pupil half-height target
  float blink;      // eyelid closure: 0.0 = fully open, 1.0 = fully shut
  float tBlink;     // (not used directly; blink driven by FSM)
  float glow;       // iris glow intensity 0–1 (current)
  float tGlow;      // glow target
};

// Blink finite-state machine
enum BlinkPhase : uint8_t { BP_OPEN, BP_CLOSING, BP_CLOSED, BP_OPENING };

struct AnimState {
  EyeState   eye;
  BlinkPhase blinkPhase;
  uint32_t   blinkTimer;     // millis() deadline for current blink phase
  uint32_t   nextBlinkMs;    // when BP_OPEN triggers the next blink
  uint32_t   saccadeTimer;   // next random eye-movement trigger
  uint32_t   flareTimer;     // next pupil-flare / contraction trigger
};

AnimState anim;
uint32_t  lastFrameMs = 0;

// ═══════════════════════════════════════════════════════════════════════════
//  TFT & sprite
// ═══════════════════════════════════════════════════════════════════════════
TFT_eSPI    tft;
TFT_eSprite spr(&tft);

// ═══════════════════════════════════════════════════════════════════════════
//  Math helpers
// ═══════════════════════════════════════════════════════════════════════════
static inline float lerpf(float a, float b, float t) {
  return a + (b - a) * t;
}

static inline float clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

// Interpolate two RGB565 colours
static uint16_t lerpCol(uint16_t a, uint16_t b, float t) {
  float r  = lerpf((a >> 11) & 0x1F, (b >> 11) & 0x1F, t);
  float g  = lerpf((a >>  5) & 0x3F, (b >>  5) & 0x3F, t);
  float bl = lerpf( a        & 0x1F,  b        & 0x1F, t);
  return ((uint16_t)r << 11) | ((uint16_t)g << 5) | (uint16_t)bl;
}

// Dim an RGB565 colour by scalar s (0 = black, 1 = full colour)
static uint16_t dimCol(uint16_t c, float s) {
  if (s <= 0.0f) return 0x0000;
  if (s >= 1.0f) return c;
  return lerpCol(0x0000, c, s);
}

// ═══════════════════════════════════════════════════════════════════════════
//  Eye renderer  –  draws one eye into the sprite then caller pushes it
// ═══════════════════════════════════════════════════════════════════════════
void renderEye(const EyeState& e) {

  // ── Step 1: Clear sprite ─────────────────────────────────────────────────
  spr.fillSprite(C_BG);

  // ── Step 2: Sclera (black eyeball disc) ──────────────────────────────────
  spr.fillCircle(SPC, SPC, SCLERA_R, C_SCLERA);

  // ── Step 3: Iris centre position ──────────────────────────────────────────
  // Clamp so the iris edge never leaves the sclera circle.
  float maxTravel = (float)(SCLERA_R - IRIS_R);
  int ix = SPC + (int)roundf(clampf(e.cx, -maxTravel, maxTravel));
  int iy = SPC + (int)roundf(clampf(e.cy, -maxTravel, maxTravel));

  // ── Step 4: Iris glow halo (soft ring just outside the iris disc) ─────────
  if (e.glow > 0.02f) {
    int gr = IRIS_R + 2 + (int)(12.0f * e.glow);
    for (int r = IRIS_R + 1; r <= gr; ++r) {
      float t = (float)(r - IRIS_R - 1) / (float)(gr - IRIS_R);
      spr.drawCircle(ix, iy, r, dimCol(C_GLOW, e.glow * (1.0f - t) * 0.85f));
    }
  }

  // ── Step 5: Iris radial gradient ──────────────────────────────────────────
  // Draw concentric filled circles from IRIS_R down to 0.
  // Because each smaller circle overwrites the centre of the previous one,
  // the result is dark at the rim and bright at the pupil edge – like a real eye.
  for (int r = IRIS_R; r >= 0; --r) {
    float t   = 1.0f - (float)r / (float)IRIS_R;
    uint16_t col = (t < 0.40f)
      ? lerpCol(C_IRIS_OUT, C_IRIS_MID, t / 0.40f)
      : lerpCol(C_IRIS_MID, C_IRIS_IN,  (t - 0.40f) / 0.60f);
    spr.fillCircle(ix, iy, r, col);
  }

  // ── Step 6: Vertical slit pupil (rounded rectangle) ──────────────────────
  int ph = max(1, (int)e.ph);
  spr.fillRoundRect(ix - PUPIL_HW, iy - ph, 2 * PUPIL_HW, 2 * ph, PUPIL_HW, C_PUPIL);

  // ── Step 7: Specular catchlights (fixed position, ignores gaze) ──────────
  {
    int hx = SPC - IRIS_R / 3;
    int hy = SPC - IRIS_R / 3;
    spr.fillCircle(hx,     hy,     7, C_HLT_SOFT);
    spr.fillCircle(hx - 1, hy - 1, 3, C_HLT_HARD);
    spr.fillCircle(SPC + IRIS_R / 3, SPC + IRIS_R / 4, 3, C_HLT_SOFT);
  }

  // ── Step 8: Eyelids ───────────────────────────────────────────────────────
  // Top lid does 72% of closure; bottom lid does 28%, giving the heavy-lidded
  // reptile look.  Each lid is drawn by painting lid-coloured scanlines over
  // the already-rendered iris/pupil within the sclera circle.
  {
    int   top0    = SPC - SCLERA_R;
    int   bot0    = SPC + SCLERA_R;
    int   span    = 2 * SCLERA_R;
    float b       = e.blink;

    int topLidY   = top0 + LID_TOP + (int)(b * span * 0.72f);
    int botLidY   = bot0 - LID_BOT - (int)(b * span * 0.28f);

    for (int y = top0; y <= bot0; ++y) {
      int dy  = y - SPC;
      int dx2 = SCLERA_R * SCLERA_R - dy * dy;
      if (dx2 <= 0) continue;

      int dx   = (int)sqrtf((float)dx2);
      int xl   = SPC - dx;
      int xlen = 2 * dx + 1;

      if (y <= topLidY) {
        int dist = topLidY - y;
        spr.drawFastHLine(xl, y, xlen, dist < 3 ? C_LID_EDGE : C_LID);
      }
      if (y >= botLidY) {
        int dist = y - botLidY;
        spr.drawFastHLine(xl, y, xlen, dist < 3 ? C_LID_EDGE : C_LID);
      }
    }
  }

  // ── Step 9: Clip – black out everything outside the sclera circle ────────
  for (int y = 0; y < SP; ++y) {
    int dy  = y - SPC;
    int dx2 = SCLERA_R * SCLERA_R - dy * dy;
    if (dx2 < 0) {
      spr.drawFastHLine(0, y, SP, C_BG);
    } else {
      int dx = (int)sqrtf((float)dx2);
      int x0 = SPC - dx;
      int x1 = SPC + dx;
      if (x0 > 0)       spr.drawFastHLine(0,      y, x0,            C_BG);
      if (x1 < SP - 1)  spr.drawFastHLine(x1 + 1, y, SP - 1 - x1,  C_BG);
    }
  }
}

// ═══════════════════════════════════════════════════════════════════════════
//  Animation update  (called every frame; dt = elapsed seconds)
// ═══════════════════════════════════════════════════════════════════════════
void updateAnim(float dt, uint32_t now) {
  EyeState& e = anim.eye;

  // ── Saccadic eye movement ─────────────────────────────────────────────────
  if (now >= anim.saccadeTimer) {
    e.tx = (float)random(-TRAVEL * 10, TRAVEL * 10 + 1) / 10.0f;
    e.ty = (float)random(-TRAVEL *  5, TRAVEL *  5 + 1) / 10.0f;
    anim.saccadeTimer = now + (uint32_t)random(600, 2800);
  }
  // Fast snap toward target (saccades are rapid in real eyes)
  float moveLerp = clampf(dt * 14.0f, 0.0f, 1.0f);
  e.cx = lerpf(e.cx, e.tx, moveLerp);
  e.cy = lerpf(e.cy, e.ty, moveLerp);

  // ── Pupil dilation / contraction + iris glow ─────────────────────────────
  if (now >= anim.flareTimer) {
    bool contract = (bool)random(2);
    e.tph   = contract
      ? lerpf((float)PUPIL_MIN, (float)PUPIL_MIN * 2.5f, (float)random(0, 101) / 100.0f)
      : lerpf((float)PUPIL_HH  * 0.85f, (float)PUPIL_HH, (float)random(0, 101) / 100.0f);
    e.tGlow = contract ? (float)random(40, 96) / 100.0f : 0.0f;
    anim.flareTimer = now + (uint32_t)random(5000, 14000);
  }
  e.ph   = lerpf(e.ph,   e.tph,   clampf(dt * 4.0f, 0.0f, 1.0f));
  e.glow = lerpf(e.glow, e.tGlow, clampf(dt * 2.5f, 0.0f, 1.0f));

  // ── Blink finite-state machine ────────────────────────────────────────────
  switch (anim.blinkPhase) {

    case BP_OPEN:
      if (now >= anim.nextBlinkMs) {
        anim.blinkPhase  = BP_CLOSING;
        anim.blinkTimer  = now + 80;                              // 80 ms to close
        anim.nextBlinkMs = now + (uint32_t)random(2500, 7000);   // schedule next
      }
      break;

    case BP_CLOSING:
      e.blink = lerpf(e.blink, 1.0f, clampf(dt * 18.0f, 0.0f, 1.0f));
      if (now >= anim.blinkTimer) {
        e.blink         = 1.0f;
        anim.blinkPhase = BP_CLOSED;
        anim.blinkTimer = now + 60;   // hold closed for 60 ms
      }
      break;

    case BP_CLOSED:
      // Hold fully shut – nothing to lerp
      if (now >= anim.blinkTimer) {
        anim.blinkPhase = BP_OPENING;
        anim.blinkTimer = now + 110;  // 110 ms to re-open (slightly slower)
      }
      break;

    case BP_OPENING:
      e.blink = lerpf(e.blink, 0.0f, clampf(dt * 12.0f, 0.0f, 1.0f));
      if (now >= anim.blinkTimer) {
        e.blink         = 0.0f;
        anim.blinkPhase = BP_OPEN;
      }
      break;
  }
}

// ═══════════════════════════════════════════════════════════════════════════
//  setup()
// ═══════════════════════════════════════════════════════════════════════════
void setup() {
  // Use the ESP32 hardware RNG for better randomness
  randomSeed((uint32_t)esp_random());

  tft.init();
  tft.setRotation(1);    // landscape: 480 × 320
  tft.fillScreen(C_BG);

  // Allocate sprite – halt with a flashing LED if SRAM is insufficient
  if (!spr.createSprite(SP, SP)) {
    pinMode(LED_BUILTIN, OUTPUT);
    for (;;) {
      digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
      delay(200);
    }
  }
  spr.setColorDepth(16);

  // Initialise animation state
  anim.eye = {
    0.0f, 0.0f,               // cx, cy
    0.0f, 0.0f,               // tx, ty
    (float)PUPIL_HH,          // ph
    (float)PUPIL_HH,          // tph
    0.0f, 0.0f,               // blink, tBlink
    0.0f, 0.0f                // glow, tGlow
  };
  anim.blinkPhase  = BP_OPEN;
  anim.blinkTimer  = 0;
  anim.nextBlinkMs = millis() + (uint32_t)random(1000, 3000);
  anim.saccadeTimer = millis() + 500;
  anim.flareTimer   = millis() + (uint32_t)random(4000, 8000);

  lastFrameMs = millis();
}

// ═══════════════════════════════════════════════════════════════════════════
//  loop()
// ═══════════════════════════════════════════════════════════════════════════
void loop() {
  uint32_t now = millis();

  // Cap dt at 50 ms to avoid huge jumps after a slow frame
  float dt = clampf((float)(now - lastFrameMs) / 1000.0f, 0.0f, 0.05f);
  lastFrameMs = now;

  updateAnim(dt, now);

  // Render and push each eye using the single shared sprite
  for (int i = 0; i < 2; i++) {
    renderEye(anim.eye);
    spr.pushSprite(EYE_X[i] - SP / 2, EYE_Y[i] - SP / 2);
  }
}
