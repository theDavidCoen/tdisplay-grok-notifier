#include "buttons.h"

#include "pins.h"

static const uint32_t kDebounceMs = 40;
static const uint32_t kLongMs = 800;
static const uint32_t kBothMs = 3000;
static const uint32_t kAResetMs = 8000;

static bool readA() { return digitalRead(PIN_BUTTON_A) == LOW; }
static bool readB() { return digitalRead(PIN_BUTTON_B) == LOW; }

static bool aStable = false, bStable = false;
static bool aRawPrev = false, bRawPrev = false;
static uint32_t aChange = 0, bChange = 0;

static bool aDown = false, bDown = false;
static uint32_t aDownAt = 0, bDownAt = 0;
static uint32_t bothDownAt = 0;
static bool bothFired = false;
static bool aResetFired = false;
static bool bLongFired = false;
static bool suppressRelease = false;

void buttonsBegin() {
  pinMode(PIN_BUTTON_A, INPUT_PULLUP);
  pinMode(PIN_BUTTON_B, INPUT_PULLUP);
  delay(5);
  aStable = readA();
  bStable = readB();
  aRawPrev = aStable;
  bRawPrev = bStable;
}

bool buttonsBothDown() { return readA() && readB(); }

int buttonsResetCountdown() {
  uint32_t now = millis();
  if (aStable && bStable && bothDownAt && !bothFired) {
    uint32_t held = now - bothDownAt;
    if (held >= kBothMs) return 0;
    return (int)((kBothMs - held + 999) / 1000);
  }
  if (aStable && !bStable && aDownAt && !aResetFired) {
    uint32_t held = now - aDownAt;
    if (held < 2000) return 0;
    if (held >= kAResetMs) return 0;
    return (int)((kAResetMs - held + 999) / 1000);
  }
  return 0;
}

ButtonEvent buttonsPoll() {
  uint32_t now = millis();
  bool aRaw = readA();
  bool bRaw = readB();

  if (aRaw != aRawPrev) {
    aRawPrev = aRaw;
    aChange = now;
  }
  if (bRaw != bRawPrev) {
    bRawPrev = bRaw;
    bChange = now;
  }
  if (now - aChange >= kDebounceMs) aStable = aRaw;
  if (now - bChange >= kDebounceMs) bStable = bRaw;

  if (aStable && !aDown) {
    aDown = true;
    aDownAt = now;
    aResetFired = false;
  }
  if (bStable && !bDown) {
    bDown = true;
    bDownAt = now;
    bLongFired = false;
  }

  if (aStable && bStable) {
    if (!bothDownAt) bothDownAt = now;
    suppressRelease = true;
    if (!bothFired && now - bothDownAt >= kBothMs) {
      bothFired = true;
      aResetFired = true;
      return BTN_BOTH_LONG;
    }
    return BTN_NONE;
  }

  if (!aStable && !bStable) {
    bothDownAt = 0;
    bothFired = false;
  } else if (!(aStable && bStable)) {
    bothDownAt = 0;
  }

  if (aStable && !bStable && aDownAt && !aResetFired && !suppressRelease &&
      now - aDownAt >= kAResetMs) {
    aResetFired = true;
    suppressRelease = true;
    return BTN_A_HOLD_RESET;
  }

  if (bStable && !aStable && bDownAt && !bLongFired && !suppressRelease &&
      now - bDownAt >= kLongMs) {
    bLongFired = true;
    return BTN_B_LONG;
  }

  ButtonEvent ev = BTN_NONE;
  if (aDown && !aStable) {
    uint32_t held = now - aDownAt;
    aDown = false;
    if (!suppressRelease && !aResetFired && held >= kDebounceMs && held < kLongMs) {
      ev = BTN_A_SHORT;
    }
  }
  if (bDown && !bStable) {
    uint32_t held = now - bDownAt;
    bDown = false;
    if (ev == BTN_NONE && !suppressRelease && !bLongFired && held >= kDebounceMs &&
        held < kLongMs) {
      ev = BTN_B_SHORT;
    }
  }
  if (!aStable && !bStable) suppressRelease = false;
  return ev;
}
