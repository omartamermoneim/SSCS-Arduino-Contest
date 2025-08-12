#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <BluetoothSerial.h>
#include <time.h>

// === Wi-Fi Credentials ===
const char* ssid = "My SSID";
const char* password = "MY_Password";

// === LCD Setup ===
LiquidCrystal_I2C lcd(0x27, 16, 2);

// === Bluetooth ===
BluetoothSerial SerialBT;

// === Sensor & Output Pins ===
const int flameSensorPin = 25;
const int smokeSensorPin = 14;
const int soundSensorPin = 34;     // Sound sensor
const int redLEDPin = 12;           // Fire alert LED
const int soundAlertLED = 23;       // Sound alert LED
const int smokeOnlyLED = 27;        // Smoke-only alert LED
const int vibrationPin = 13;
const int soundButtonPin = 26;      // Sound test button
const int resetButtonPin = 19;      // Reset button

// === Timezone Offset for Cairo (UTC+3) ===
const long gmtOffset_sec = 3 * 3600;
const int daylightOffset_sec = 0;

// === Alert System Variables ===
bool alertActive = false;
bool soundConfirmMode = false;     // Sound confirmation mode
String alertMessage = "";
String alertCause = "";
unsigned long alertStartTime = 0;
const unsigned long alertDuration = 60000;    // 5 seconds
const unsigned long confirmDuration = 60000; // 60 seconds for sound confirmation
const int soundThreshold = 100;              // Adjust based on testing

// === Button Debounce ===
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;

void setup() {
  // I2C for LCD
  Wire.begin(21, 22);  // SDA, SCL
  lcd.begin();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Connecting WiFi");

  // Pin modes
  pinMode(flameSensorPin, INPUT);
  pinMode(smokeSensorPin, INPUT);
  pinMode(soundSensorPin, INPUT);         // Sound sensor input
  pinMode(soundButtonPin, INPUT_PULLUP);  // Buttons with pull-up
  pinMode(resetButtonPin, INPUT_PULLUP);
  pinMode(redLEDPin, OUTPUT);
  pinMode(soundAlertLED, OUTPUT);         // Sound alert LED
  pinMode(smokeOnlyLED, OUTPUT);          // Smoke-only LED
  pinMode(vibrationPin, OUTPUT);
  digitalWrite(vibrationPin, HIGH);       
  digitalWrite(redLEDPin, LOW);
  digitalWrite(soundAlertLED, LOW);
  digitalWrite(smokeOnlyLED, LOW);

  // Serial & Bluetooth
  Serial.begin(115200);
  SerialBT.begin("ESP32_Alert");  // Bluetooth device name

  // Connect to Wi-Fi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\nWiFi Connected");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("WiFi Connected");

  // Configure NTP time
  configTime(gmtOffset_sec, daylightOffset_sec, "pool.ntp.org", "time.nist.gov");
  delay(1000);
}

void loop() {
  // Read sensors
  int flameStatus = digitalRead(flameSensorPin);  // LOW = detected
  int smokeStatus = digitalRead(smokeSensorPin);  // LOW = detected
  int soundValue = analogRead(soundSensorPin);    // Higher value = louder sound

  Serial.print("Flame: ");
  Serial.print(flameStatus);
  Serial.print(" | Smoke: ");
  Serial.print(smokeStatus);
  Serial.print(" | Sound: ");
  Serial.println(soundValue);

  // Handle sound confirmation mode
  if (soundConfirmMode) {
    unsigned long elapsed = millis() - alertStartTime;
    
    // Update LCD display
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("LISTENING FOR");
    lcd.setCursor(0, 1);
    lcd.print("SOUND... ");
    lcd.print((confirmDuration - elapsed) / 1000);
    lcd.print("s");
    
    // Check for sound
    if (soundValue > soundThreshold) {
      triggerAlert("SOUND DETECTED", "CONFIRMED!", "Sound confirmed", "SOUND");
      soundConfirmMode = false;
    }
    // End confirmation mode after 60 seconds
    else if (elapsed > confirmDuration) {
      soundConfirmMode = false;
      lcd.clear();
    }
  }
  // Check fire alert conditions
  else if (flameStatus == LOW && smokeStatus == LOW) {
    triggerAlert("FLAME + SMOKE!", "ALERT!", "FLAME+SMOKE detected", "FIRE");
  } 
  else if (flameStatus == LOW) {
    triggerAlert("FLAME DETECTED", "ALERT!", "Flame detected", "FIRE");
  } 
  else if (smokeStatus == LOW) {
    // Special handling for smoke-only detection
    triggerAlert("SMOKE DETECTED", "ALERT!", "Smoke detected", "SMOKE");
  } 
  else if (!alertActive) {
    showTime();  // Normal operation
  }

  // Handle active alerts
  if (alertActive) {
    updateAlertDisplay();
  }

  // Process button presses
  handleButtons();

  delay(100);  // Main loop delay
}


void triggerAlert(const char* lcdLine1, const char* lcdLine2, const char* btMessage, const char* cause) {
  if (!alertActive) {
    alertMessage = String(lcdLine1) + "|" + String(lcdLine2);
    alertCause = cause;
    sendBT("ALERT: " + String(btMessage));
    alertStartTime = millis();
    alertActive = true;
    
    // Start vibration for all alerts except smoke-only
    if (alertCause != "SMOKE") {
      digitalWrite(vibrationPin, LOW);
    }
  }
}

// === Update Alert Display ===
void updateAlertDisplay() {
  // Split combined alert message
  int splitIndex = alertMessage.indexOf('|');
  String line1 = alertMessage.substring(0, splitIndex);
  String line2 = alertMessage.substring(splitIndex + 1);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1);
  lcd.setCursor(0, 1);
  lcd.print(line2);

  // Handle LED blinking (non-blocking)
  static unsigned long lastBlink = 0;
  static bool ledState = false;

  if (millis() - lastBlink > 250) {
    ledState = !ledState;
    lastBlink = millis();
    
    // Control LEDs based on alert type
    if (alertCause == "SOUND") {
      digitalWrite(soundAlertLED, ledState);
      digitalWrite(redLEDPin, LOW);
      digitalWrite(smokeOnlyLED, LOW);
    } 
    else if (alertCause == "FIRE") {
      digitalWrite(redLEDPin, ledState);
      digitalWrite(soundAlertLED, LOW);
      digitalWrite(smokeOnlyLED, LOW);
    }
    else if (alertCause == "SMOKE") {
      digitalWrite(smokeOnlyLED, ledState);  // Blink smoke-only LED
      digitalWrite(redLEDPin, LOW);
      digitalWrite(soundAlertLED, LOW);
    }
  }

  // End alert after duration
  if (millis() - alertStartTime > alertDuration) {
    digitalWrite(redLEDPin, LOW);
    digitalWrite(soundAlertLED, LOW);
    digitalWrite(smokeOnlyLED, LOW);
    digitalWrite(vibrationPin, HIGH);
    alertActive = false;
    lcd.clear();
  }
}

// === Button Handling ===
void handleButtons() {
  unsigned long currentTime = millis();
  
  // Sound Test Button (GPIO 26) - Manual Sound Check
  if (digitalRead(soundButtonPin) == LOW) {
    if (currentTime - lastDebounceTime > debounceDelay) {
      // Enter sound confirmation mode
      if (!alertActive) {
        soundConfirmMode = true;
        alertStartTime = currentTime;  // Start 60-second timer
        lastDebounceTime = currentTime;
        Serial.println("Sound test activated");
      }
    }
  }

  // Reset Button (GPIO 19)
  if (digitalRead(resetButtonPin) == LOW) {
    if (currentTime - lastDebounceTime > debounceDelay) {
      // Reset all alerts and modes
      alertActive = false;
      soundConfirmMode = false;
      digitalWrite(vibrationPin, HIGH);
      digitalWrite(redLEDPin, LOW);
      digitalWrite(soundAlertLED, LOW);
      digitalWrite(smokeOnlyLED, LOW);
      lcd.clear();
      
      lastDebounceTime = currentTime;
      Serial.println("Reset activated");
    }
  }
}

// === Send Bluetooth Message ===
void sendBT(String message) {
  SerialBT.println(message);
  Serial.println("Sent to phone: " + message);
}

// === Display Date and Time ===
void showTime() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    clearLine(0);
    lcd.setCursor(0, 0);
    lcd.print("Time Error");
    clearLine(1);
    return;
  }

  char dateStr[17];
  char timeStr[17];
  strftime(dateStr, sizeof(dateStr), "%m-%d-%Y", &timeinfo);
  strftime(timeStr, sizeof(timeStr), "%H:%M:%S", &timeinfo);

  clearLine(0);
  lcd.setCursor(0, 0);
  lcd.print(dateStr);
  clearLine(1);
  lcd.setCursor(0, 1);
  lcd.print(timeStr);

  // Ensure outputs are OFF
  digitalWrite(redLEDPin, LOW);
  digitalWrite(soundAlertLED, LOW);
  digitalWrite(smokeOnlyLED, LOW);
  digitalWrite(vibrationPin, HIGH);
}

// === Clear LCD Line ===
void clearLine(int line) {
  lcd.setCursor(0, line);
  lcd.print("                ");
}
