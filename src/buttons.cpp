#include "buttons.h"

#include "pins.h"

static const uint32_t kDebounceMs = 30;
static const uint32_t kLongMs = 800;
static const uint32_t kBothMs = 1200;

static bool readA() { return digitalRead(PIN_BUTTON_A) == LOW; }
static bool readB() { return digitalRead(PIN_BUTTON_B) == LOW; }

void buttonsBegin() {
  pinMode(PIN_BUTTON_A, INPUT_PULLUP);
  pinMode(PIN_BUTTON_B, INPUT_PULLUP);
}

bool buttonsBothDown() { return readA() && readB(); }

bool buttonsHeldAtBoot(uint32_t holdMs) {
  uint32_t start = millis();
  while (millis() - start < holdMs) {
    if (!buttonsBothDown()) return false;
    delay(20);
  }
  return buttonsBothDown();
}

ButtonEvent buttonsPoll() {
  static bool aStable = false, bStable = false;
  static bool aPrev = false, bPrev = false;
  static uint32_t aChange = 0, bChange = 0;
  static uint32_t aDownAt = 0, bDownAt = 0;
  static bool aLongFired = false, bLongFired = false, bothFired = false;

  uint32_t now = millis();
  bool aRaw = readA();
  bool bRaw = readB();

  if (aRaw != aPrev) {
    aPrev = aRaw;
    aChange = now;
  }
  if (bRaw != bPrev) {
    bPrev = bRaw;
    bChange = now;
  }
  if (now - aChange >= kDebounceMs) aStable = aRaw;
  if (now - bChange >= kDebounceMs) bStable = bRaw;

  if (aStable && bStable) {
    if (!bothFired && aDownAt && bDownAt &&
        now - (aDownAt > bDownAt ? aDownAt : bDownAt) >= kBothMs) {
      bothFired = true;
      return BTN_BOTH_LONG;
    }
    return BTN_NONE;
  }
  bothFired = false;

  if (aStable && !aDownAt) {
    aDownAt = now;
    aLongFired = false;
  }
  if (!aStable && aDownAt) {
    uint32_t held = now - aDownAt;
    aDownAt = 0;
    if (!aLongFired && held >= kDebounceMs && held < kLongMs) return BTN_A_SHORT;
  }

  if (bStable && !bDownAt) {
    bDownAt = now;
    bLongFired = false;
  }
  if (bStable && bDownAt && !bLongFired && now - bDownAt >= kLongMs) {
    bLongFired = true;
    return BTN_B_LONG;
  }
  if (!bStable && bDownAt) {
    uint32_t held = now - bDownAt;
    bDownAt = 0;
    if (!bLongFired && held >= kDebounceMs) return BTN_B_SHORT;
  }

  return BTN_NONE;
}
