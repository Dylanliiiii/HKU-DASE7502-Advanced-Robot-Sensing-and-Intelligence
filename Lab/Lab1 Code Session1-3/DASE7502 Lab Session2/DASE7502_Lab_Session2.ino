const int LDR_PIN = A0;
const int LED_PIN = 11;
const unsigned long PRINT_MS = 200;

bool autoMode = true;          // start in automatic dimming
int  manualBrightness = 0;
int  threshold = 1023;         // LDR above this -> LED off (default: disabled)

void printHelp() {
  Serial.println(F("=============================================="));
  Serial.println(F("Session 2: LDR auto dimming + serial control"));
  Serial.println(F("Commands (case-insensitive):"));
  Serial.println(F("  auto                -> auto light-sensitive dimming"));
  Serial.println(F("  manual <0..255>     -> fixed LED brightness"));
  Serial.println(F("  threshold <0..1023> -> auto off-level (optional)"));
  Serial.println(F("  help                -> show this text"));
  Serial.println(F("=============================================="));
}

void setup() {
  pinMode(LED_PIN, OUTPUT);
  analogWrite(LED_PIN, 0);
  Serial.begin(9600);
  printHelp();                     // requirement 4: help on startup
}

// ---- non-blocking serial parser (does not disturb the 200 ms loop) ----
char cmdBuf[32];
int  cmdLen = 0;

void runCommand(char *cmd) {
  for (char *p = cmd; *p; p++) *p = tolower(*p);   // case-insensitive
  char *arg = strchr(cmd, ' ');                    // split "word 123"
  if (arg) { *arg = 0; arg++; }
  long v = arg ? atol(arg) : -1;

  if (strcmp(cmd, "auto") == 0) {
    autoMode = true;
    Serial.println(F("mode: auto"));
  } else if (strcmp(cmd, "manual") == 0 || strcmp(cmd, "man") == 0) {
    if (v < 0 || v > 255) { Serial.println(F("usage: manual 0..255")); return; }
    autoMode = false;
    manualBrightness = (int)v;
    analogWrite(LED_PIN, manualBrightness);
    Serial.print(F("manual brightness = ")); Serial.println(manualBrightness);
  } else if (strcmp(cmd, "threshold") == 0 || strcmp(cmd, "thr") == 0) {
    if (v < 0 || v > 1023) { Serial.println(F("usage: threshold 0..1023")); return; }
    threshold = (int)v;
    Serial.print(F("threshold = ")); Serial.println(threshold);
  } else if (strcmp(cmd, "help") == 0) {
    printHelp();
  } else {
    Serial.println(F("unknown command (type 'help')"));
  }
}

void handleSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (cmdLen > 0) { cmdBuf[cmdLen] = 0; runCommand(cmdBuf); cmdLen = 0; }
    } else if (c >= ' ' && cmdLen < 31) {
      cmdBuf[cmdLen++] = c;
    }
  }
}

void loop() {
  handleSerial();

  int ldr = analogRead(LDR_PIN);
  int pwm = 0;

  if (autoMode) {
    pwm = constrain(map(ldr, 0, 1023, 255, 0), 0, 255);   // darker -> brighter
    if (ldr > threshold) pwm = 0;                         // optional off-level
    analogWrite(LED_PIN, pwm);
  }

  static unsigned long last = 0;
  if (millis() - last >= PRINT_MS) {                      // requirement 2: every 200 ms
    last = millis();
    if (autoMode) {
      Serial.print(F("AUTO   LDR=")); Serial.print(ldr);
      Serial.print(F("   PWM=")); Serial.println(pwm);
    } else {
      Serial.print(F("MANUAL PWM=")); Serial.println(manualBrightness);
    }
  }
}
