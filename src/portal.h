#pragma once

#include "config_store.h"

void portalStart(DeviceConfig &cfg, const char *apName);
bool portalActive();
// Returns true once the portal has saved credentials or timed out.
bool portalPoll();
void portalStop();
bool portalSaved();
