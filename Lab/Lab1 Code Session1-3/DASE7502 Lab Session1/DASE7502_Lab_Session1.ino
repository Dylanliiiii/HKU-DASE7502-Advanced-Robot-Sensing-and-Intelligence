const int PIR_PIN = 12;
const int OUT_PIN = 13;
const unsigned long HOLD_MS = 3000; 

const bool OUT_ACTIVE_LOW = false;

void writeOut(bool on) {
  bool level = OUT_ACTIVE_LOW ? !on : on;
  digitalWrite(OUT_PIN, level ? HIGH : LOW);
}

void setup() {
  pinMode(PIR_PIN, INPUT);
  pinMode(OUT_PIN, OUTPUT);
  writeOut(false);             

  Serial.begin(9600);
}

void loop() {
  if (digitalRead(PIR_PIN) == HIGH) {     
    writeOut(true);

    delay(HOLD_MS);                      
    
    if (digitalRead(PIR_PIN) == LOW) {
      writeOut(false);
    }
  }
}
