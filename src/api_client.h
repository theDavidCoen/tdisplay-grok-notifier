#pragma once

#include <Arduino.h>

#include "agent_state.h"
#include "config_store.h"

enum ApiResult {
  API_OK = 0,
  API_NO_WIFI,
  API_UNAUTHORIZED,
  API_FORBIDDEN,
  API_RATE_LIMITED,
  API_UNREACHABLE,
  API_BAD_PAYLOAD,
  API_TRANSIENT
};

struct ApiSnapshot {
  AgentView agents[12];
  int count;
  ApiResult result;
  uint32_t retryAfterSec;
  char detail[80];
};

void apiBegin(const DeviceConfig &cfg);
void apiSetConfig(const DeviceConfig &cfg);
ApiResult apiPoll(ApiSnapshot &snap);
const char *apiResultText(ApiResult r);
