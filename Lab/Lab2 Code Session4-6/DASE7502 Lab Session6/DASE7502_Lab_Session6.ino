/* ============================================================================
   DASE7502 - Tutorial 2 - Lab Session 6 (DIY)
   PIR-ACTIVATED PASSWORD ENTRY TERMINAL
   ----------------------------------------------------------------------------
   IDLE   : LCD backlight off, nothing accepted
   ENTER  : PIR saw a person -> backlight on, "Enter PIN  T:<tries>"
            every digit is echoed as '*' on the second line;
            '#' confirms the entry (it is never part of the code),
            '*' clears the buffer
   OK     : correct 4-digit code -> "Access granted"
   WRONG  : "Wrong PIN", tries left is shown
   LOCKED : tries exhausted -> 3 s alarm on the buzzer, 10 s lockout

   Pins: PIR D2, keypad rows D4-D7 / cols D8-D11, buzzer D12, LCD A4/A5.
   Preset code: 8888
   ========================================================================== */

#include <Arduino.h>

/* ------------------------------- Pins ----------------------------------- */
const uint8_t PIR_PIN     = 2;
const uint8_t BUZZER_PIN  = 12;

const uint8_t ROW_PINS[4] = {4, 5, 6, 7};
const uint8_t COL_PINS[4] = {8, 9, 10, 11};

const char KEYMAP[4][4] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};

/* ------------------------------ Security -------------------------------- */
const char PASSWORD[]   = "8888";    // preset code
const uint8_t PIN_LEN   = 4;
const uint8_t MAX_TRIES = 3;

const uint32_t SLEEP_MS    = 10000;  // no key + no PIR for this long -> idle
const uint32_t OK_MS       = 2000;
const uint32_t WRONG_MS    = 1500;
const uint32_t LOCK_MS     = 10000;
const uint16_t DEBOUNCE_MS = 40;

/* ------------------------------- LCD ------------------------------------ */
#define LCD_I2C_ADDR 0x27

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

/* ------------------------------- State ---------------------------------- */
enum UiState { UI_IDLE, UI_ENTER, UI_OK, UI_WRONG, UI_LOCKED };
UiState uiState = UI_IDLE;

char     entry[PIN_LEN + 1] = "";
uint8_t  entryLen = 0;
uint8_t  attempts = MAX_TRIES;

uint32_t stateMs     = 0;
uint32_t lastKeyMs   = 0;
uint32_t buzzerOffMs = 0;
bool     waitRelease = false;
bool     screenOn    = false;

char     prev1[17] = "", prev2[17] = "";
char     rawKey    = 0;
uint32_t rawKeyMs  = 0;
bool     keyLatched = false;

/* ------------------------------- Buzzer --------------------------------- */
void beep(uint16_t freq, uint16_t ms) {
  tone(BUZZER_PIN, freq);
  buzzerOffMs = millis() + ms;
}

/* ------------------------------ Keypad ---------------------------------- */
char scanKeypad() {
  for (uint8_t r = 0; r < 4; r++) {
    digitalWrite(ROW_PINS[r], LOW);
    delayMicroseconds(5);

    for (uint8_t c = 0; c < 4; c++) {
      if (digitalRead(COL_PINS[c]) == LOW) {
        digitalWrite(ROW_PINS[r], HIGH);
        return KEYMAP[r][c];
      }
    }
    digitalWrite(ROW_PINS[r], HIGH);
  }
  return 0;
}

/* ------------------------------- LCD text -------------------------------- */
void pad16(char *s) {
  uint8_t n = strlen(s);
  while (n < 16) s[n++] = ' ';
  s[16] = '\0';
}

void buildLines(char *l1, char *l2) {
  l1[0] = '\0';
  l2[0] = '\0';

  switch (uiState) {
    case UI_ENTER:
      if (entryLen >= PIN_LEN) strcpy(l1, "Press # = OK");
      else                     snprintf(l1, 17, "Enter PIN  T:%d", attempts);
      strcpy(l2, "PIN:");
      for (uint8_t i = 0; i < entryLen; i++) strcat(l2, "* ");
      break;

    case UI_OK:
      strcpy(l1, "Access granted");
      strcpy(l2, "Password OK");
      break;

    case UI_WRONG:
      strcpy(l1, "Wrong PIN");
      snprintf(l2, 17, "Tries left: %d", attempts);
      break;

    case UI_LOCKED:
      strcpy(l1, "SYSTEM LOCKED");
      strcpy(l2, "Alarm!");
      break;

    default:
      break;
  }
  pad16(l1);
  pad16(l2);
}

void renderLcd() {
  if (uiState == UI_IDLE) {
    if (screenOn) {
      lcd.clear();
      lcd.noBacklight();
      screenOn = false;
      prev1[0] = '\0';
      prev2[0] = '\0';
    }
    return;
  }

  if (!screenOn) {
    lcd.backlight();
    lcd.clear();
    screenOn = true;
    prev1[0] = '\0';
    prev2[0] = '\0';
  }

  char l1[17], l2[17];
  buildLines(l1, l2);

  if (strcmp(l1, prev1)) { lcd.setCursor(0, 0); lcd.print(l1); strcpy(prev1, l1); }
  if (strcmp(l2, prev2)) { lcd.setCursor(0, 1); lcd.print(l2); strcpy(prev2, l2); }
}

/* ------------------------------ Password -------------------------------- */
bool checkPassword() {
  return (strcmp(entry, PASSWORD) == 0);
}

void submitEntry(uint32_t now) {
  if (checkPassword()) {
    uiState  = UI_OK;
    stateMs  = now;
    attempts = MAX_TRIES;          // a successful entry resets the counter
    beep(2500, 90);
    Serial.println(F("EVENT: access granted"));
  } else {
    if (attempts > 0) attempts--;
    uiState = UI_WRONG;
    stateMs = now;
    beep(350, 400);
    Serial.print(F("EVENT: wrong PIN, tries left "));
    Serial.println(attempts);
  }

  entryLen = 0;
  entry[0] = '\0';
}

/* ------------------------------ Key events ------------------------------- */
void handleKey(char k, uint32_t now) {
  lastKeyMs = now;

  if (uiState != UI_ENTER) return;

  Serial.print(F("KEY: "));
  Serial.println(k);

  if (k >= '0' && k <= '9') {
    if (entryLen < PIN_LEN) {
      entry[entryLen++] = k;
      entry[entryLen]   = '\0';
      beep(1800, 30);
    } else {
      beep(500, 60);            // buffer full: press # or * first
    }
  } else if (k == '*') {
    entryLen = 0;
    entry[0] = '\0';
    beep(1200, 30);
  } else if (k == '#') {
    if (entryLen == PIN_LEN) submitEntry(now);   // '#' = confirm
    else beep(500, 80);                          // too short, ignored
  }
}

void pollKeypad(uint32_t now) {
  char k = scanKeypad();

  if (k != rawKey) {
    rawKey   = k;
    rawKeyMs = now;
  }

  if (k != 0 && (now - rawKeyMs) >= DEBOUNCE_MS && !keyLatched) {
    keyLatched = true;
    handleKey(k, now);
  }

  if (k == 0) keyLatched = false;
}

/* -------------------------------- Setup ---------------------------------- */
void setup() {
  Serial.begin(115200);

  pinMode(PIR_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  for (uint8_t i = 0; i < 4; i++) {
    pinMode(ROW_PINS[i], OUTPUT);
    digitalWrite(ROW_PINS[i], HIGH);
    pinMode(COL_PINS[i], INPUT_PULLUP);
  }

  LCD_INIT();
  lcd.noBacklight();
  screenOn = false;

  Serial.println(F("PIR password terminal ready (115200)"));
  Serial.println(F("Preset code: 8888, 3 tries"));
}

/* --------------------------------- Loop ---------------------------------- */
void loop() {
  uint32_t now = millis();
  bool pir = (digitalRead(PIR_PIN) == HIGH);

  if (!pir) waitRelease = false;

  /* --- wake up when a person is in front of the PIR --- */
  if (uiState == UI_IDLE && pir && !waitRelease) {
    uiState   = UI_ENTER;
    stateMs   = now;
    lastKeyMs = now;
    attempts  = MAX_TRIES;
    entryLen  = 0;
    entry[0]  = '\0';
    Serial.println(F("EVENT: PIR detected, keypad active"));
  }

  /* --- go back to sleep when nobody is there --- */
  if (uiState == UI_ENTER && !pir && (now - lastKeyMs > SLEEP_MS)) {
    uiState  = UI_IDLE;
    entryLen = 0;
    entry[0] = '\0';
    Serial.println(F("EVENT: idle"));
  }

  pollKeypad(now);

  /* --- timed states --- */
  if (uiState == UI_OK && (now - stateMs) >= OK_MS) {
    uiState     = UI_IDLE;
    waitRelease = true;
  }

  if (uiState == UI_WRONG && (now - stateMs) >= WRONG_MS) {
    if (attempts > 0) {
      uiState = UI_ENTER;
    } else {
      uiState = UI_LOCKED;
      stateMs = now;
      beep(900, 3000);
      Serial.println(F("EVENT: too many attempts, alarm"));
    }
  }

  if (uiState == UI_LOCKED && (now - stateMs) >= LOCK_MS) {
    attempts    = MAX_TRIES;
    uiState     = UI_IDLE;
    waitRelease = true;
  }

  /* --- buzzer off timer --- */
  if (buzzerOffMs && millis() >= buzzerOffMs) {
    noTone(BUZZER_PIN);
    buzzerOffMs = 0;
  }

  renderLcd();
}
