#pragma once

#include "config_store.h"

// Starts the captive portal. Blocks until the user saves Wi-Fi + API key
// or the portal times out. Returns true if a key was stored.
bool portalRun(DeviceConfig &cfg, const char *apName);
