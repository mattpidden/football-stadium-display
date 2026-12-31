// Stand-alone LED strip test (env:ledtest). Not part of the main firmware.
//   Field strip: GPIO32   Stand strip: GPIO25   (WS2812B, GRB)
// Each strip shows solid red, green, blue for 1 s (checks colour order),
// then random colours that change every half second.
#include <Arduino.h>
#include <FastLED.h>

#define FIELD_PIN 32
#define STAND_PIN 25
#define FIELD_LEDS 216   // the light board; driving extra pixels on a strip is harmless
#define STAND_LEDS 180
#define BRIGHTNESS 40    // of 255: keeps current draw low while testing

CRGB field[FIELD_LEDS];
CRGB stand[STAND_LEDS];

static void solid(CRGB c, const char* name) {
  Serial.printf("All %s\n", name);
  fill_solid(field, FIELD_LEDS, c);
  fill_solid(stand, STAND_LEDS, c);
  FastLED.show();
  delay(1000);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n=== LED test: field GPIO32, stand GPIO25 ===");
  FastLED.addLeds<WS2812B, FIELD_PIN, GRB>(field, FIELD_LEDS);
  FastLED.addLeds<WS2812B, STAND_PIN, GRB>(stand, STAND_LEDS);
  FastLED.setBrightness(BRIGHTNESS);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, 2000);
  solid(CRGB::Red, "red");
  solid(CRGB::Green, "green");
  solid(CRGB::Blue, "blue");
  Serial.println("Random colours...");
}

void loop() {
  for (int i = 0; i < FIELD_LEDS; i++) field[i] = CHSV(random8(), 255, 255);
  for (int i = 0; i < STAND_LEDS; i++) stand[i] = CHSV(random8(), 255, 255);
  FastLED.show();
  delay(500);
}
