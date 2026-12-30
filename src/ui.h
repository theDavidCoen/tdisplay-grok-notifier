#pragma once

#include <Arduino.h>

#include "agent_state.h"
#include "api_client.h"

enum UiMode {
  MODE_BOOT = 0,
  MODE_PORTAL,
  MODE_CONNECTING,
  MODE_NO_WIFI,
  MODE_BAD_KEY,
  MODE_UNREACHABLE,
  MODE_RATE_LIMITED,
  MODE_LIVE
};

enum UiReaction {
  REACT_NONE = 0,
  REACT_WINK,
  REACT_HOP
};

struct UiModel {
  UiMode mode;
  ApiSnapshot snap;
  int focusIndex;     // -1 idle, otherwise agent index
  int overviewSel;
  bool overview;
  bool dimmed;
  char portalAp[32];
  char portalHint[64];
  char statusLine[48];
  char statusDetail[64];
  char clockHm[8];
  char dateLine[20];
  int resetCountdown;
  int retrySec;
  int wifiRssi;       // 0 unknown, otherwise dBm
  bool nightIdle;
  bool multi;
  float multiT;
  float bootT;
  UiReaction reaction;
  float reactionT;
};

void uiBegin();
void uiSetBrightness(uint8_t v);
void uiRender(const UiModel &m, float tSec);
