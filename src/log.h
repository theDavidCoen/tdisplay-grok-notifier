#pragma once

#include <Arduino.h>

void logBegin();
void logf(const char *fmt, ...);
void logLine(const char *msg);
