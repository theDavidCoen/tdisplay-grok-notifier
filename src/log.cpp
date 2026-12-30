#include "log.h"

#include <stdarg.h>
#include <stdio.h>

void logBegin() {
  Serial.begin(115200);
  // Do not block the firmware if no host is reading the CDC port.
  Serial.setTxTimeoutMs(20);
  uint32_t start = millis();
  while (!Serial && millis() - start < 1500) {
    delay(10);
  }
  delay(50);
  Serial.println();
  Serial.println("Grok Build notifier boot");
  Serial.println("USB CDC 115200  help / show-config / reset-config");
  Serial.flush();
}

void logLine(const char *msg) {
  Serial.println(msg);
}

void logf(const char *fmt, ...) {
  char buf[192];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  Serial.println(buf);
}
