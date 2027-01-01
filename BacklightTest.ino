// CYD backlight test. Needs no libraries and no User_Setup.h.
// Board: ESP32 Dev Module. Serial Monitor: 115200.
const int PIN_A = 21;  // backlight pin on the ESP32-2432S028R
const int PIN_B = 27;  // backlight pin on some similar boards

void setup() {
  Serial.begin(115200);
  pinMode(PIN_A, OUTPUT);
  pinMode(PIN_B, OUTPUT);
}

void loop() {
  digitalWrite(PIN_B, LOW);
  digitalWrite(PIN_A, HIGH);
  Serial.println("Testing pin 21");
  delay(3000);

  digitalWrite(PIN_A, LOW);
  digitalWrite(PIN_B, HIGH);
  Serial.println("Testing pin 27");
  delay(3000);
}
