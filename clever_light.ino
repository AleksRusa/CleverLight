#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <BH1750.h>
#include <avr/sleep.h>
#include <avr/wdt.h>

#define PIR_PIN 2
#define LAMP_PIN 3
#define MIC_PIN A0

#define LIGHT_THRESHOLD 60
#define DEBOUNCE_DELAY 200
#define LAMP_TIMEOUT 4000
#define LAMP_STABILIZE_TIME 2000

#define LCD_ADDRESS 0x27
#define BH1750_ADDR 0x23

LiquidCrystal_I2C lcd(LCD_ADDRESS, 16, 2);
BH1750 lightMeter;

bool isDark = false;
bool lampState = false;
bool lastMotionState = false;
bool wasDarkBeforeLamp = false;
unsigned long lampTurnOnTime = 0;

int micBaseline = 0;         
unsigned long lastClapTime = 0; 
int clapCount = 0;           
unsigned long firstClapTime = 0; 
const unsigned long CLAP_WINDOW = 500;
const int CLAP_THRESHOLD = 250;

unsigned long lastMotionTime = 0;
unsigned long lastDisplayUpdate = 0;
const unsigned long DISPLAY_UPDATE_INTERVAL = 500;

float lastLux = -1;
bool lastDarkState = false;
bool lastLampState = false;
int lastPirValue = -1;

// Состояния экрана
enum DisplayMode {
  SHOW_NORMAL,
  SHOW_DARK_ALERT,
  SHOW_MOTION_ALERT,
  SHOW_LAMP_ON,
  SHOW_LAMP_OFF
};

DisplayMode currentDisplayMode = SHOW_NORMAL;
unsigned long alertStartTime = 0;
const unsigned long ALERT_DURATION = 2000;

void setup() {
  pinMode(PIR_PIN, INPUT);
  pinMode(LAMP_PIN, OUTPUT);
  digitalWrite(LAMP_PIN, HIGH);

  Wire.begin();

  lcd.init();
  lcd.backlight();
  lcd.clear();
  

  lcd.setCursor(0, 0);
  lcd.print("System Init...");
  
  if (lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE)) {
    lcd.setCursor(0, 1);
    lcd.print("Sensors: OK    ");
  } else {
    lcd.setCursor(0, 1);
    lcd.print("Sensors: ERROR ");
    while (1);
  }
  
  delay(1500);
  updateNormalDisplay(); 

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Calibrating mic");
  lcd.setCursor(0, 1);
  lcd.print("Please wait...");

  long sum = 0;
  for (int i = 0; i < 100; i++) {
    sum += analogRead(MIC_PIN);
    delay(10);
  }
  micBaseline = sum / 100;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Mic baseline:");
  lcd.setCursor(0, 1);
  lcd.print(micBaseline);
  delay(1000);

  // Настройка Watchdog Timer
  // MCUSR &= ~(1 << WDRF);
  // WDTCSR |= (1 << WDCE) | (1 << WDE);
  // WDTCSR = (1 << WDIE) | (1 << WDP3) | (1 << WDP0);
}

void loop() {
  readLightLevel();
  checkMotion();
  checkDoubleClap();
  
  controlLamp();
  
  if (millis() - lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL) {
    updateDisplay();
    lastDisplayUpdate = millis();
  }
}

void readLightLevel() {
  static unsigned long lastReadTime = 0;
  
  if (millis() - lastReadTime >= 500) {
    float lux = lightMeter.readLightLevel();
    bool NewIsDark = (lux <= LIGHT_THRESHOLD);
    
    if (lampState) {
      isDark = wasDarkBeforeLamp;
    } else {
      isDark = (lux <= LIGHT_THRESHOLD);
    }
    
    lastLux = lux;
    lastReadTime = millis();
  }
}

void checkMotion() {
  int pirValue = digitalRead(PIR_PIN);
  static unsigned long lastStableTime = 0;
  static int lastStableValue = LOW;
  
  if (pirValue != lastStableValue) {
    lastStableTime = millis();
    lastStableValue = pirValue;
  }
  
  if (millis() - lastStableTime > 50) {
    if (pirValue == HIGH && lastMotionState == false) {
      lastMotionTime = millis();
      if (isDark) {
        currentDisplayMode = SHOW_MOTION_ALERT;
        alertStartTime = millis();
      }
    }
    lastMotionState = (pirValue == HIGH);
  }
  
  lastPirValue = pirValue;
}

void checkDoubleClap() {
  int raw = analogRead(MIC_PIN);
  int amplitude = abs(raw - micBaseline);
  
  if (amplitude > CLAP_THRESHOLD && millis() - lastClapTime > 100) {
    lastClapTime = millis();
    clapCount++;
    
    if (clapCount == 1) {
      firstClapTime = millis();
    }
    
    lcd.setCursor(0, 1);
    lcd.print("Clap ");
    lcd.print(clapCount);
    lcd.print("     ");
  }
  
  if (clapCount >= 2) {
    if (millis() - firstClapTime <= CLAP_WINDOW) {
      
      if (lampState) {
        turnOffLamp();
        lcd.clear();
        lcd.setCursor(0, 0);
        lcd.print("2 CLAPS: OFF");
        lastMotionState = false;
        isDark = false;
        delay(3000);
      }
    }
    clapCount = 0;
  }
  
  if (clapCount == 1 && millis() - firstClapTime > CLAP_WINDOW) {
    clapCount = 0;
  }
}

void controlLamp() {
  bool shouldLampBeOn = false;
  
  if (isDark) {
    if (lastMotionState) {
      shouldLampBeOn = true;
      lastMotionTime = millis();
    } else {
      if (millis() - lastMotionTime < LAMP_TIMEOUT) {
        shouldLampBeOn = true;
      }
    }
  }
  
  if (shouldLampBeOn && !lampState) {
    turnOnLamp();
  } else if (!shouldLampBeOn && lampState) {
    turnOffLamp();
  }
}

void turnOnLamp() {
  digitalWrite(LAMP_PIN, LOW);
  lampState = true;

  wasDarkBeforeLamp = isDark;
  lampTurnOnTime = millis(); 

  currentDisplayMode = SHOW_LAMP_ON;
  alertStartTime = millis();
}

void turnOffLamp() {
  digitalWrite(LAMP_PIN, HIGH);
  lampState = false;
  currentDisplayMode = SHOW_LAMP_OFF;
  alertStartTime = millis();
}

void updateDisplay() {
  if (currentDisplayMode != SHOW_NORMAL) {
    if (millis() - alertStartTime >= ALERT_DURATION) {
      currentDisplayMode = SHOW_NORMAL;
    }
  }
  
  switch (currentDisplayMode) {
    case SHOW_NORMAL:
      updateNormalDisplay();
      break;
      
    case SHOW_DARK_ALERT:
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("*** ALERT ***");
      lcd.setCursor(0, 1);
      lcd.print("Dark detected!");
      break;
      
    case SHOW_MOTION_ALERT:
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("*** ALERT ***");
      lcd.setCursor(0, 1);
      lcd.print("Motion detected!");
      break;
      
    case SHOW_LAMP_ON:
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Lamp is ON");
      lcd.setCursor(0, 1);
      lcd.print("Light: ");
      lcd.print(lastLux, 1);
      lcd.print(" lx");
      break;
      
    case SHOW_LAMP_OFF:
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Lamp is OFF");
      lcd.setCursor(0, 1);
      lcd.print("Light: ");
      lcd.print(lastLux, 1);
      lcd.print(" lx");
      break;
  }
}

void updateNormalDisplay() {
  lcd.clear();
  lcd.setCursor(0, 0);
  if (lampState) {
    lcd.print("LAMP:ON ");
  } else {
    lcd.print("LAMP:OFF ");
  }
  
  lcd.setCursor(9, 0);
  lcd.print(lastLux, 1);
  lcd.print("lx");
  lcd.setCursor(0, 1);
  if (lastMotionState) {
    lcd.print("MOTION: YES ");
  } else {
    lcd.print("MOTION: NO  ");
  }
}
