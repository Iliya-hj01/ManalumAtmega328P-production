/// @file    DemoReel100.ino
/// @brief   FastLED "100 lines of code" demo reel, showing off some effects
/// @example DemoReel100.ino

// For atmega328p
// implementing short press to switch modes and long press to increas brightness
// implementing temp sensor reading
// 

#include <FastLED.h>
#include <Wire.h>
#include <avr/io.h>

// IP5306 configuration
// IP5306 I2C registers is available in that document: https://done.land/assets/files/ip5306_i2c_registers.pdf
static const uint8_t IP5306_ADDR_7BIT = 0xEA >> 1; // = 0x75
// Registers from your PDF
static const uint8_t REG_SYS_CTL0 = 0x00;
static const uint8_t REG_SYS_CTL1 = 0x01;

static const uint8_t SYS_CTL0_5      = (1 << 5); // should be HIGH
static const uint8_t SYS_CTL0_2      = (1 << 1); // should be HIGH
static const uint8_t SYS_CTL0_3      = (1 << 2); // should be LOW
static const uint8_t SYS_CTL1_8      = (1 << 7); // should be LOW
static const uint8_t SYS_CTL1_5      = (1 << 5); // should be HIGH

uint8_t ip5306_readReg(uint8_t reg)
{
  Wire.beginTransmission(IP5306_ADDR_7BIT);
  Wire.write(reg);
  Wire.endTransmission(false);            // repeated start

  Wire.requestFrom(IP5306_ADDR_7BIT, (uint8_t)1, (uint8_t)true); // ends read properly
  if (Wire.available()) return Wire.read();
  return 0xFF;
}

void ip5306_writeReg(uint8_t reg, uint8_t val)
{
  Wire.beginTransmission(IP5306_ADDR_7BIT);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission(true);
}

void ip5306_updateBits(uint8_t reg, uint8_t mask, bool setBits)
{
  uint8_t v = ip5306_readReg(reg);
  if (setBits) v |= mask;
  else         v &= ~mask;
  ip5306_writeReg(reg, v);
}

#define LED_VCC_CONTROL 3
#define BAT_NTC_POWER 1
#define BAT_NTC_PIN 15
#define DATA_PIN    2
#define LED_TYPE    WS2811
#define COLOR_ORDER GRB
#define NUM_LEDS    27
#define NUM_LEDS_MAP1    3
#define NUM_LEDS_MAP3 3
#define NUM_LEDS_MAP4 2
CRGB leds[NUM_LEDS];
CRGB ledsMap1[NUM_LEDS_MAP1];
#define FRAMES_PER_SECOND  120

// Button
#define BUTTON_PIN 4
#define DEBOUNCE_MS 25
#define LONG_PRESS_DURATION 1000

// Modes
#define MANUAL_MODE_COUNT 13

uint8_t map1Mapping[27] = {0,0,0,0,0,0,0,0,0,1,1,1,1,1,1,1,1,1,2,2,2,2,2,2,2,2,2}; // mapping array for map1
uint8_t map2brightness[27] = {0,1,0,0,1,0,0,1,0,0,1,1,0,1,1,0,1,1,1,1,1,1,1,1,1,1,1};

// Hold duration at the peaks during long press
const unsigned long BRIGHTNESS_HOLD_MS = 300; // adjust to taste

// Internal state for the peak-hold behavior
// 0 = ramping up, 1 = holding at max, 2 = holding at min
static uint8_t holdPhase = 0;
static unsigned long holdT0 = 0;

uint8_t currentMode = 0; // 0 = sequence, 1..5 = single pattern

//CHAT#1
// --- Debounce & press tracking ---
static bool rawLast = HIGH;
static bool stable  = HIGH;
static unsigned long tChanged = 0;

static bool pressActive = false;
static unsigned long tPressStart = 0;
static bool longUsed = false;

// --- Brightness step timing ---
static unsigned long tBright = 0;
const unsigned long BRIGHT_STEP_MS = 30;
//CHAT#1


bool manualModeActivated = LOW;
uint8_t maxBrightness = 200;
uint8_t minBrightness = 40;
uint8_t workingBrightness = 40; 
const uint8_t ZERO_CLAMP = 40;

// Forward declarations
void rainbowMap1();
void confetti();
void confettiFlowerB();
void confettiFlowerR();
void spinningVortex();
void spinningVortex(int baseColor1);
void spinningVortexB();
void spinningVortexG();
void spinningVortexR();
void portal();
void portal(int baseColor, int amplitudeColor);
void portalB();
void portalG();
void portalR();
void wings();
void wingsG();
void wingsR();
void wingsB();
void handleButtonCHAT();
void nextPattern();
void handleTempSensor();
uint8_t tri2beatsin8(uint8_t bpm, uint8_t timeBase, uint8_t phaseOffset);

void setup() {
  MCUSR = 0; // reset reset flags

  delay(50);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_VCC_CONTROL, OUTPUT); // LED vcc supply voltage control
  digitalWrite(LED_VCC_CONTROL,LOW); 
  pinMode(BAT_NTC_POWER,OUTPUT); // battery NTC sensor 5v voltage for the resistor divider
  digitalWrite(BAT_NTC_POWER,LOW);
  
  analogReference(INTERNAL); // sets the internal reference voltage of the ADC converter to 1.1 volts

  // IP5306 I2C configuration
  Wire.begin();
  Wire.setClock(100000);
  ip5306_updateBits(REG_SYS_CTL0, SYS_CTL0_5, HIGH); // enable boost mode
  ip5306_updateBits(REG_SYS_CTL0, SYS_CTL0_2, HIGH); // enable boost output
  ip5306_updateBits(REG_SYS_CTL0, SYS_CTL0_3, LOW); // disable power on load
  ip5306_updateBits(REG_SYS_CTL1, SYS_CTL1_8, LOW); // disable boost control signal
  ip5306_updateBits(REG_SYS_CTL1, SYS_CTL1_5, HIGH); // enable short press boost 
  
  // FASTLED configuration
  FastLED.addLeds<LED_TYPE, DATA_PIN, COLOR_ORDER>(leds, NUM_LEDS).setCorrection(TypicalLEDStrip);
  FastLED.setDither(BINARY_DITHER);
  FastLED.setMaxRefreshRate(0);
  FastLED.setBrightness(workingBrightness);
}

uint8_t gCurrentPatternNumber = 0;
uint8_t gHueModifier = 0;

// List of patterns to cycle through.  Each is defined as a separate function below.
typedef void (*SimplePatternList[])();

SimplePatternList gPatterns = { rainbowMap1 , confetti , spinningVortex, portal, wings};
SimplePatternList gPatternsManual = {rainbowMap1,confetti, confettiFlowerB, confettiFlowerR   , spinningVortexB,spinningVortexG ,spinningVortexR, portalB,portalG,portalR, wingsG, wingsR, wingsB};

void loop() {
  handleButtonCHAT();

  if (!manualModeActivated) {
    // Sequence mode
    gPatterns[gCurrentPatternNumber]();
    EVERY_N_SECONDS(40) {nextPattern();}
  } else {
    // Single pattern mode
    gPatternsManual[currentMode]();
  }

  handleTempSensor();

  FastLED.show();
  FastLED.delay(1000 / FRAMES_PER_SECOND);
  EVERY_N_MILLISECONDS(15) { gHueModifier++; }
  }

void handleTempSensor(){
  digitalWrite(BAT_NTC_POWER,HIGH); // Bring the NTC power up
  int tempReading = analogRead(BAT_NTC_PIN);
  int thresholdTemp = 176; // about 45 deg celcius 
  if (tempReading < thresholdTemp) {fill_solid(&leds[0],27,{0,0,0});  digitalWrite(LED_VCC_CONTROL,HIGH);} else {digitalWrite(LED_VCC_CONTROL,LOW);}
  digitalWrite(BAT_NTC_POWER,LOW); // Bring the NTC power back down
}

void handleButtonCHAT() {
  bool raw = digitalRead(BUTTON_PIN);
  unsigned long now = millis();

  // Track raw changes
  if (raw != rawLast) {
    rawLast = raw;
    tChanged = now;
  }

  // Update stable state only if raw has been steady long enough
  if ((now - tChanged) >= DEBOUNCE_MS) {
    if (stable != raw) {
      stable = raw;

      // ---- STABLE PRESS edge (HIGH -> LOW) ----
      if (stable == LOW) {
        pressActive = true;
        longUsed = false;
        tPressStart = now;

        // reset your hold animation state
        holdPhase = 0;
        holdT0 = 0;
        tBright = now;
      }

      // ---- STABLE RELEASE edge (LOW -> HIGH) ----
      else {
        if (pressActive) {
          unsigned long dur = now - tPressStart;

          if (!longUsed && dur < LONG_PRESS_DURATION) {
            // short press
            currentMode = (currentMode + 1) % MANUAL_MODE_COUNT;
            manualModeActivated = true;
          }

          pressActive = false;
          holdPhase = 0;
        }
      }
    }
  }

  // While stably pressed: long press brightness ramp
  if (pressActive && stable == LOW) {
    unsigned long held = now - tPressStart;

    if (held >= LONG_PRESS_DURATION) {
      longUsed = true;

      if ((now - tBright) >= BRIGHT_STEP_MS) {
        tBright = now;

        // Your peak-hold behavior:
        switch (holdPhase) {
          case 0: // ramp up
            if (workingBrightness < maxBrightness) workingBrightness++;
            if (workingBrightness >= maxBrightness) {
              workingBrightness = maxBrightness;
              holdPhase = 1;
              holdT0 = now;
            }
            break;

          case 1: // hold max
            workingBrightness = maxBrightness;
            if ((now - holdT0) >= BRIGHTNESS_HOLD_MS) {
              workingBrightness = minBrightness;
              holdPhase = 2;
              holdT0 = now;
            }
            break;

          case 2: // hold min
            workingBrightness = minBrightness;
            if ((now - holdT0) >= BRIGHTNESS_HOLD_MS) {
              holdPhase = 0;
            }
            break;
        }
           }
    }
  }
}

uint8_t beatcubic8(accum88 beats_per_minute, uint8_t lowest = 0, uint8_t highest = 255, uint32_t timebase = 0, uint8_t phase_offset = 0){
    uint8_t tribeatsin = tri2beatsin8(beats_per_minute, timebase, phase_offset);
    uint8_t rangewidth = highest - lowest;
    uint8_t scaledbeat = scale8( tribeatsin, rangewidth);
    uint8_t result = lowest + scaledbeat;
    return result;}

#define ARRAY_SIZE(A) (sizeof(A) / sizeof((A)[0]))

void nextPattern() {
  gCurrentPatternNumber = (gCurrentPatternNumber + 1) % ARRAY_SIZE(gPatterns);
}

void map1Mapper(){
  // pixel: 1-->1,10,9; 2-->2,8,11,18,19,20; 3-->12,17,21,22,26,27; 4-->3,7,13,16,23,24,25; 5-->4,5,6,14,15
    for (uint8_t i=0;i<NUM_LEDS;i++){
      leds[i] = ledsMap1[map1Mapping[i]];
    }
}

void map2Mapper(uint8_t hueBase,uint8_t hueVariance){ // RED 100 50 Blue 10 20
  uint8_t modeHue = beatsin8(15,hueBase,hueBase+hueVariance);
    for (uint8_t i=0;i<NUM_LEDS;i++){
      if (map2brightness[i]==0) leds[i] = CHSV(modeHue,255,255);
    }
}

void rainbowMap1(){
  fill_rainbow(ledsMap1,NUM_LEDS_MAP1,gHueModifier, 30);
  map1Mapper();
  FastLED.setBrightness(workingBrightness/2);
}
void confetti() {
  // random colored speckles that blink in and fade smoothly
  fadeToBlackBy( leds, NUM_LEDS, 12);
  int pos = random8(NUM_LEDS);
  leds[pos] += CHSV( gHueModifier + random8(64), 200, 255);
  FastLED.setBrightness(workingBrightness);
}

void confettiFlower(uint8_t hueBase,uint8_t hueVariance, uint8_t edgeHueBase, uint8_t edgeHueVariance) { // RED 230, 30, Blue 150 50 30
  // random colored speckles that blink in and fade smoothly 
  uint8_t saturationVariance = 30;
  fadeToBlackBy( leds, NUM_LEDS, 3);
  int pos = random8(NUM_LEDS);
  EVERY_N_MILLISECONDS(20) { leds[pos] += CHSV( hueBase + random8(hueVariance), 180+random8(saturationVariance), 255); }
  map2Mapper(edgeHueBase,edgeHueVariance);
  FastLED.setBrightness(workingBrightness);
}

void confettiFlowerB(){confettiFlower(150,50,10,20);}
void confettiFlowerR(){confettiFlower(230,30,100,50);}

void spinningVortexR() {spinningVortex(240);}
void spinningVortexB() {spinningVortex(150);}
void spinningVortexG() {spinningVortex(70);}
void spinningVortex(int baseColor1) {
  // Three colored dots sweeping forward and wrap every 9 LEDs, with fading trails
  fadeToBlackBy(leds, NUM_LEDS, 20);

  const uint8_t brightnessBPM = 60;
  const uint8_t minV          = 0;
  const uint8_t maxV          = 200;
  
  uint8_t colorAmplitude = 50;
  uint8_t modeHueDes1 = beatsin8(10,baseColor1,baseColor1+colorAmplitude,0,0);
  int8_t modeHueDes2 = beatsin8(10,baseColor1,baseColor1+colorAmplitude,0,60);
  uint8_t modeHueDes3 = beatsin8(10,baseColor1,baseColor1+colorAmplitude,0,120);

  // Phase offsets to preserve your original visual spacing
  const uint8_t OFFS[9] = { 0, 28, 56, 84, 112, 140, 168, 196, 224 };

  for (uint8_t i = 0; i < 9; i++) {
    uint8_t briO = beatsin8(brightnessBPM, minV, maxV, 0, OFFS[8-i]);
    uint8_t briM = beatsin8(brightnessBPM, minV, maxV, 0, OFFS[8-i]+56);
    uint8_t briI = beatsin8(brightnessBPM, minV, maxV, 0, OFFS[8-i]+112);
    if (briO < ZERO_CLAMP) briO = 0;
    if (briM < ZERO_CLAMP) briM = 0;
    if (briI < ZERO_CLAMP) briI = 0;
    leds[i] = CHSV(modeHueDes1, 255, briO);
    leds[i+9] = CHSV(modeHueDes2, 255, briM);
    if ((i+19)!=27){leds[i+19] = CHSV(modeHueDes3, 255, briI);} else {leds[18] = CHSV(modeHueDes3, 255, briI);}
  }
  FastLED.setBrightness(workingBrightness);
}

void wings(uint8_t baseColor,uint8_t colorVariance,uint8_t saturationVariance){
  // a colored dot sweeping back and forth, with fading trails
  fadeToBlackBy( leds, NUM_LEDS, 10);
  uint8_t HueRing1 = beatsin8(15,baseColor,baseColor+colorVariance,0,0);
  uint8_t HueRing2 = beatsin8(15,baseColor,baseColor+colorVariance,0,60);
  uint8_t HueRing3 = beatsin8(15,baseColor,baseColor+colorVariance,0,120);
  uint8_t ringsSaturation = beatsin8(10,255-saturationVariance,255);

  int calcPos = beatcubic8( 40, 0, 4);

  int pos11 = 4-calcPos;
  leds[pos11] = CHSV(HueRing1, ringsSaturation, 255);
  int pos12 = 4+calcPos;
  if (pos12!=4) leds[pos12] = CHSV(HueRing1, ringsSaturation, 255);
  int pos21 = 13-calcPos;
  leds[pos21] = CHSV( HueRing2, ringsSaturation, 255);
  int pos22 = 27 - pos21;
  if (pos22!=18) leds[pos22] = CHSV( HueRing2, ringsSaturation, 255);
  int pos31 = 22-calcPos;
  leds[pos31] = CHSV( HueRing3, ringsSaturation, 255);
  int pos32 = 44-pos31;
  if (pos32!=22) leds[pos32] = CHSV( HueRing3, ringsSaturation, 255);
  FastLED.setBrightness(workingBrightness);
}
void wings(){
  // a colored dot sweeping back and forth, with fading trails
  fadeToBlackBy( leds, NUM_LEDS, 10);

  uint8_t colorVariance = 50;
  uint8_t HueRing1 = beatsin8(10,gHueModifier,gHueModifier+colorVariance,0,0);
  uint8_t HueRing2 = beatsin8(10,gHueModifier,gHueModifier+colorVariance,0,60);
  uint8_t HueRing3 = beatsin8(10,gHueModifier,gHueModifier+colorVariance,0,120);
  uint8_t ringsSaturation = 255;

  int calcPos = beatcubic8( 40, 0, 4);
  int pos11 = 4-calcPos;
  leds[pos11] = CHSV(HueRing1, ringsSaturation, 255);
  int pos12 = 4+calcPos;
  if (pos12!=4) leds[pos12] = CHSV(HueRing1, ringsSaturation, 255);
  int pos21 = 13-calcPos;
  leds[pos21] = CHSV( HueRing2, ringsSaturation, 255);
  int pos22 = 27 - pos21;
  if (pos22!=18) leds[pos22] = CHSV( HueRing2, ringsSaturation, 255);
  int pos31 = 22-calcPos;
  leds[pos31] = CHSV( HueRing3, ringsSaturation, 255);
  int pos32 = 44-pos31;
  if (pos32!=22) leds[pos32] = CHSV( HueRing3, ringsSaturation, 255);
  FastLED.setBrightness(workingBrightness);
}
void wingsR(){wings(250,40,0);}
void wingsG(){wings(100,60,60);}
void wingsB(){wings(175,60,100);}

void spinningVortex() {
  // Three colored dots sweeping forward and wrap every 9 LEDs, with fading trails
  fadeToBlackBy(leds, NUM_LEDS, 20);

  const uint8_t brightnessBPM = 60;
  const uint8_t minV          = 0;
  const uint8_t maxV          = 200;
  
  uint8_t colorAmplitude = 50;
  uint8_t modeHueDes1 = beatsin8(10,gHueModifier,gHueModifier+colorAmplitude,0,0);
  int8_t modeHueDes2 = beatsin8(10,gHueModifier,gHueModifier+colorAmplitude,0,60);
  uint8_t modeHueDes3 = beatsin8(10,gHueModifier,gHueModifier+colorAmplitude,0,120);

  // Phase offsets to preserve your original visual spacing
  const uint8_t OFFS[9] = { 0, 28, 56, 84, 112, 140, 168, 196, 224 };

  for (uint8_t i = 0; i < 9; i++) {
    uint8_t briO = beatsin8(brightnessBPM, minV, maxV, 0, OFFS[8-i]);
    uint8_t briM = beatsin8(brightnessBPM, minV, maxV, 0, OFFS[8-i]+56);
    uint8_t briI = beatsin8(brightnessBPM, minV, maxV, 0, OFFS[8-i]+112);
    if (briO < ZERO_CLAMP) briO = 0;
    if (briM < ZERO_CLAMP) briM = 0;
    if (briI < ZERO_CLAMP) briI = 0;
    leds[i] = CHSV(modeHueDes1, 255, briO);
    leds[i+9] = CHSV(modeHueDes2, 255, briM);
    if ((i+19)!=27){leds[i+19] = CHSV(modeHueDes3, 255, briI);} else {leds[18] = CHSV(modeHueDes3, 255, briI);}
  }
  FastLED.setBrightness(workingBrightness);
}
void portalR(){portal(253,37);}
void portalG(){portal(70,50);}
void portalB() {portal(170,60);}
void portal(int baseColor,int amplitudeColor) {
  const uint16_t cycleTime = 1700;       // ms for full cycle

  // Convert cycle time to BPM for beatsin8
  const uint8_t bpm = (uint8_t)(60000UL / cycleTime); // e.g. 2000ms -> 30 BPM

  // Segment lengths (last segment gets the remainder if NUM_LEDS % 3 != 0)
  const uint8_t segLen = NUM_LEDS / 3;

  // Phase offsets ~120° apart in 8-bit phase space (256/3 ≈ 85)
  const uint8_t P0 = 0;
  const uint8_t P1 = 85;
  const uint8_t P2 = 170;

  uint8_t modeHue1 = beatsin8(15,baseColor,baseColor+amplitudeColor,0,0);
  int8_t modeHue2 = beatsin8(15,baseColor,baseColor+amplitudeColor,0,85);
  uint8_t modeHue3 = beatsin8(15,baseColor,baseColor+amplitudeColor,0,170);

  uint8_t b0 = beatsin8(bpm, 0, 255, 0, P0);
  uint8_t b1 = beatsin8(bpm, 0, 255, 0, P1);
  uint8_t b2 = beatsin8(bpm, 0, 255, 0, P2);

  if (b0 < ZERO_CLAMP) b0 = 0;
  if (b1 < ZERO_CLAMP) b1 = 0;
  if (b2 < ZERO_CLAMP) b2 = 0;

  fill_solid(&leds[0],           segLen,  CHSV(modeHue1, 255, b0));
  fill_solid(&leds[segLen],      segLen, CHSV(modeHue2, 255, b1));
  fill_solid(&leds[segLen*2],    segLen, CHSV(modeHue3, 255, b2));


  FastLED.setBrightness(workingBrightness);
}

void portal() {
  const uint16_t cycleTime = 1700;       // ms for full cycle

  // Convert cycle time to BPM for beatsin8
  const uint8_t bpm = (uint8_t)(60000UL / cycleTime); // e.g. 2000ms -> 30 BPM

  // Segment lengths (last segment gets the remainder if NUM_LEDS % 3 != 0)
  const uint8_t segLen = NUM_LEDS / 3;

  // Phase offsets ~120° apart in 8-bit phase space (256/3 ≈ 85)
  const uint8_t P0 = 0;
  const uint8_t P1 = 85;
  const uint8_t P2 = 170;

  uint8_t modeHue1 = beatsin8(15,gHueModifier,gHueModifier+50,0,0);
  int8_t modeHue2 = beatsin8(15,gHueModifier,gHueModifier+50,0,85);
  uint8_t modeHue3 = beatsin8(15,gHueModifier,gHueModifier+50,0,170);

  uint8_t b0 = beatsin8(bpm, 0, 255, 0, P0);
  uint8_t b1 = beatsin8(bpm, 0, 255, 0, P1);
  uint8_t b2 = beatsin8(bpm, 0, 255, 0, P2);

  if (b0 < ZERO_CLAMP) b0 = 0;
  if (b1 < ZERO_CLAMP) b1 = 0;
  if (b2 < ZERO_CLAMP) b2 = 0;

  fill_solid(&leds[0],           segLen,  CHSV(modeHue1, 255, b0));
  fill_solid(&leds[segLen],      segLen, CHSV(modeHue2, 255, b1));
  fill_solid(&leds[segLen*2],    segLen, CHSV(modeHue3, 255, b2));
  FastLED.setBrightness(workingBrightness);
}

uint8_t tri2beatsin8(uint8_t bpm, uint8_t timeBase,uint8_t phaseOffset){
  const uint8_t sinelookup[256] PROGMEM = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2,
    3, 4, 5, 6, 8, 9, 11, 13, 16, 18, 20, 23, 26, 29, 32, 35,
    38, 42, 45, 49, 53, 56, 60, 64, 69, 73, 77, 81, 86, 90, 95, 99,
    104, 109, 113, 118, 123, 128, 132, 137, 142, 146, 151, 156, 160, 165, 169, 174,
    178, 182, 186, 191, 195, 199, 202, 206, 210, 213, 217, 220, 223, 226, 229, 232,
    235, 237, 239, 242, 244, 246, 247, 249, 250, 251, 252, 253, 254, 254, 255, 255,
    255, 255, 254, 254, 253, 252, 251, 250, 249, 247, 246, 244, 242, 239, 237, 235,
    232, 229, 226, 223, 220, 217, 213, 210, 206, 202, 199, 195, 191, 186, 182, 178,
    174, 169, 165, 160, 156, 151, 146, 142, 137, 132, 128, 123, 118, 113, 109, 104,
    99, 95, 90, 86, 81, 77, 73, 69, 64, 60, 56, 53, 49, 45, 42, 38,
    35, 32, 29, 26, 23, 20, 18, 16, 13, 11, 9, 8, 6, 5, 4, 3,
    2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
  };
  return sinelookup[beat8(bpm, timeBase)+phaseOffset];
}
