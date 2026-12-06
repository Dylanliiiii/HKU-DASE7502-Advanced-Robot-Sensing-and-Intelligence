/* ============================================================================
   DASE7502 Advanced Robot Sensing and Intelligence
   Tutorial 2 - Lab Session 5
   High-Frequency Kinematic Signal Characterization and Real-time
   Visualization via I2C-LCD
   ----------------------------------------------------------------------------
   HARDWARE
     IR speed sensor   VCC -> 5V      OUT -> D2 (INT0)      GND -> GND
     I2C LCD (PCF8574) VCC -> 5V      GND -> GND      SDA -> A4   SCL -> A5
     130 DC motor      separate 3-6 V supply, GND common with the Arduino
   ----------------------------------------------------------------------------
   HOW IT WORKS
     1. Every blade passing the IR beam produces one falling/rising edge on
        D2.  The ISR timestamps it with micros() and stores the interval
        between two consecutive edges (no polling, no pulseIn, no delay).
     2. The main loop samples that interval every 50 ms and converts it to
        RPM:  rpm = 60e6 / (interval_us * PULSES_PER_REV)
     3. Signal optimisation (the student task):
          gate     -> reject physically impossible intervals
          median-5 -> remove isolated outlier spikes (EMI, missed pulse)
          EMA      -> smooth the remaining jitter
     4. Raw and filtered values are both printed for the Serial Plotter.
     5. The LCD is refreshed at most every 200 ms and only when the value
        actually changed, so there is no flicker and no blocking delay().
   ========================================================================== */

#include <Arduino.h>

/* ------------------------------ User config ----------------------------- */
#define IR_PIN            2        // external interrupt pin (INT0 on Uno)
#define PULSES_PER_REV    3       // <-- CALIBRATE: pulses counted in 1 turn
// The brief suggests 230400 bps, but on a 16 MHz Uno that divider gives ~3.5 %
// baud error (garbled characters).  115200 is exact, so it is used here.
// If your tutor insists on 230400, change this AND the monitor to the same value.
#define SERIAL_BAUD       115200

#define SAMPLE_PERIOD_MS  50       // speed sampling period
#define LCD_PERIOD_MS     200      // LCD refresh period (5 Hz, non-blocking)
#define STALL_US          500000UL // no pulse for 500 ms  ->  0 RPM (>= 24 rpm)
#define MIN_PERIOD_US     200UL    // shorter than this = electrical ringing
#define MAX_VALID_RPM     30000.0f // anything above = impossible -> discard
#define EMA_ALPHA         0.25f
#define MEDIAN_N          5

/* ------------------------------- LCD setup ------------------------------
   The standard Wire based LiquidCrystal_I2C is used if it is installed;
   otherwise the bit-bang drop-in that is already on this machine is used.
   Both are wired to the standard I2C pins A4 / A5.                       */
#define LCD_I2C_ADDR 0x27               // use 0x3F if 0x27 does not respond

#if defined(__has_include)
  #if __has_include(<LiquidCrystal_I2C.h>)
    #define HAVE_STD_LCD 1
  #endif
#endif

#ifdef HAVE_STD_LCD
  #include <Wire.h>
  #include <LiquidCrystal_I2C.h>
  LiquidCrystal_I2C lcd(LCD_I2C_ADDR, 16, 2);
  #define LCD_INIT() lcd.begin(16, 2)
#else
  #include <BitBang_LiquidCrystal_I2C.h>
  LiquidCrystal_I2C lcd(LCD_I2C_ADDR, 16, 2, A4, A5);
  #define LCD_INIT() lcd.begin()
#endif

/* ------------------------------- Globals -------------------------------- */
volatile uint32_t lastEdgeUs = 0;   // time stamp of the previous pulse
volatile uint32_t periodUs   = 0;   // last single interval (raw trace only)
volatile uint32_t pulseCount = 0;   // total pulses since power-on

uint32_t prevEdgeUs  = 0;           // last edge at the previous sample
uint32_t prevCount   = 0;           // pulse count at the previous sample
bool     windowReady = false;

float  rawRpm      = 0.0f;          // unfiltered value, for the plotter
float  filteredRpm = 0.0f;          // stabilised value, for the LCD
bool   emaReady    = false;

float   medBuf[MEDIAN_N];
uint8_t medIndex  = 0;
uint8_t medCount  = 0;

uint32_t lastSampleMs = 0;
uint32_t lastLcdMs    = 0;
int      lcdShownRpm  = -1;

/* ------------------------- Pulse capture (ISR) -------------------------- */
void onPulse() {
  uint32_t now = micros();
  uint32_t dt  = now - lastEdgeUs;

  // Contact bounce / ringing arrives far too early to be a real blade.
  if (dt < MIN_PERIOD_US) return;

  lastEdgeUs = now;
  pulseCount++;

  // Keep the single interval for the raw trace; it is NOT used for the LCD.
  if (dt <= 1000000UL) periodUs = dt;
}

/* ------------------------------ Filtering ------------------------------- */
float medianFilter(float value) {
  medBuf[medIndex] = value;
  medIndex = (medIndex + 1) % MEDIAN_N;
  if (medCount < MEDIAN_N) medCount++;

  float tmp[MEDIAN_N];
  for (uint8_t i = 0; i < medCount; i++) tmp[i] = medBuf[i];

  for (uint8_t i = 1; i < medCount; i++) {
    float key = tmp[i];
    int8_t j = (int8_t)i - 1;
    while (j >= 0 && tmp[j] > key) {
      tmp[j + 1] = tmp[j];
      j--;
    }
    tmp[j + 1] = key;
  }
  return tmp[medCount / 2];
}

/* --------------------------- Speed estimation --------------------------- */
void updateSpeed() {
  uint32_t edge, count, lastPeriod;
  noInterrupts();
  edge       = lastEdgeUs;
  count      = pulseCount;
  lastPeriod = periodUs;
  interrupts();

  uint32_t n  = count - prevCount;    // pulses measured in this window
  uint32_t dt = edge - prevEdgeUs;    // time those pulses span

  if (!windowReady) {                 // first call only takes a reference
    prevEdgeUs  = edge;
    prevCount   = count;
    windowReady = true;
    return;
  }
  prevEdgeUs = edge;
  prevCount  = count;

  bool alive = (uint32_t)(micros() - edge) < STALL_US;

  // ---- raw trace: the latest single interval (deliberately noisy) ----
  if (alive && lastPeriod >= MIN_PERIOD_US) {
    rawRpm = 60000000.0f / ((float)lastPeriod * PULSES_PER_REV);
  } else if (!alive) {
    rawRpm = 0.0f;
  }

  // ---- LCD value: mean interval over EVERY pulse in the window ----
  float rpm;
  if (n >= 1 && dt > 0) {
    float meanPeriodUs = (float)dt / (float)n;
    rpm = 60000000.0f / (meanPeriodUs * PULSES_PER_REV);
  } else if (!alive) {
    rpm = 0.0f;
  } else {
    return;                           // too slow to fill one interval yet
  }

  // Gate: a value this high can only come from a corrupted interval.
  if (rpm > MAX_VALID_RPM) return;

  float medianRpm = medianFilter(rpm);

  if (!emaReady) {
    filteredRpm = medianRpm;
    emaReady    = true;
  } else {
    filteredRpm = EMA_ALPHA * medianRpm + (1.0f - EMA_ALPHA) * filteredRpm;
  }
}

/* ---------------------------- LCD refresh ------------------------------- */
void updateLcd() {
  uint32_t now = millis();
  if (now - lastLcdMs < LCD_PERIOD_MS) return;
  lastLcdMs = now;

  int shown = (int)(filteredRpm + 0.5f);
  if (shown == lcdShownRpm) return;     // nothing changed -> no write at all
  lcdShownRpm = shown;

  char line[17];
  snprintf(line, sizeof(line), "%5d RPM       ", shown);   // exactly 16 chars
  lcd.setCursor(0, 1);
  lcd.print(line);
}

/* -------------------------------- Setup --------------------------------- */
void setup() {
  Serial.begin(SERIAL_BAUD);
  pinMode(IR_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(IR_PIN), onPulse, RISING);

  LCD_INIT();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print(F("Motor Speed:"));
  lcd.setCursor(0, 1);
  lcd.print(F("    0 RPM       "));

  Serial.println(F("Lab5 IR speed monitor ready"));
  Serial.print(F("Pulses per revolution: "));
  Serial.println(PULSES_PER_REV);
  Serial.println(F("Raw:<rpm> Filtered:<rpm>"));
}

/* --------------------------------- Loop --------------------------------- */
void loop() {
  uint32_t now = millis();

  if (now - lastSampleMs >= SAMPLE_PERIOD_MS) {
    lastSampleMs = now;
    updateSpeed();

    // Same line feeds Serial Monitor (text) and Serial Plotter (two traces).
    Serial.print(F("Raw:"));
    Serial.print(rawRpm, 1);
    Serial.print(F(" Filtered:"));
    Serial.println(filteredRpm, 1);
  }

  updateLcd();   // never blocks: max 5 Hz, only when the number changed
}
