#include "serial_cli.h"

#include <WiFi.h>
#include <string.h>

#include "log.h"
#include "serial_cmd.h"

static char gLine[600];
static size_t gLen = 0;

void serialCliBegin() {
  gLen = 0;
  gLine[0] = 0;
}

static void replyOk(const char *msg) {
  Serial.print("OK ");
  Serial.println(msg);
}

static void replyErr(const char *msg) {
  Serial.print("ERR ");
  Serial.println(msg);
}

static SerialCliAction handleLine(DeviceConfig &cfg, const char *line) {
  SerialParsed p;
  serialParseLine(line, &p);
  switch (p.cmd) {
    case CMD_NONE:
      return CLI_NONE;
    case CMD_HELP:
      replyOk("commands: set-wifi <ssid><TAB><password> | add-wifi <ssid><TAB><password> | del-wifi <n> | set-key <key> | set-url <base_url> | show-config | reset-config | reboot");
      return CLI_NONE;
    case CMD_SHOW_CONFIG: {
      char msg[280];
      snprintf(msg, sizeof(msg), "wifi1=%s wifi2=%s wifi3=%s key=%s url=%s",
               cfg.wifiSsid[0].length() ? cfg.wifiSsid[0].c_str() : "(unset)",
               cfg.wifiSsid[1].length() ? cfg.wifiSsid[1].c_str() : "(unset)",
               cfg.wifiSsid[2].length() ? cfg.wifiSsid[2].c_str() : "(unset)",
               configHasKey(cfg) ? "set" : "unset",
               cfg.apiBase.length() ? cfg.apiBase.c_str() : "https://api.cursor.com");
      replyOk(msg);
      return CLI_NONE;
    }
    case CMD_SET_WIFI:
    case CMD_ADD_WIFI:
      if (p.arg1[0] == 0) {
        replyErr("empty ssid");
        return CLI_NONE;
      }
      if (strlen(p.arg1) > kSsidMax) {
        replyErr("ssid too long");
        return CLI_NONE;
      }
      if (p.cmd == CMD_SET_WIFI) {
        cfg.wifiSsid[0] = p.arg1;
        cfg.wifiPass[0] = p.arg2;
        configSaveWifiSlot(0, cfg.wifiSsid[0], cfg.wifiPass[0]);
        replyOk("wifi saved slot 1");
        logf("serial: wifi slot=1 ssid=%s", cfg.wifiSsid[0].c_str());
      } else {
        int slot = configAddWifi(cfg, String(p.arg1), String(p.arg2));
        if (slot < 0) {
          replyErr("wifi slots full");
          return CLI_NONE;
        }
        char msg[32];
        snprintf(msg, sizeof(msg), "wifi saved slot %d", slot + 1);
        replyOk(msg);
        logf("serial: wifi slot=%d ssid=%s", slot + 1, p.arg1);
      }
      return CLI_CONFIG_CHANGED;
    case CMD_DEL_WIFI: {
      int slot = p.arg1[0] - '0';
      if (!configDelWifi(cfg, slot)) {
        replyErr("wifi slot empty");
        return CLI_NONE;
      }
      char msg[32];
      snprintf(msg, sizeof(msg), "wifi deleted slot %d", slot);
      replyOk(msg);
      logf("serial: wifi deleted slot=%d", slot);
      return CLI_CONFIG_CHANGED;
    }
    case CMD_SET_KEY: {
      String key = configTrimSecret(String(p.argLong));
      if (key.length() < 8) {
        replyErr("key too short");
        return CLI_NONE;
      }
      if (key.length() > kApiKeyMax) {
        replyErr("key too long");
        return CLI_NONE;
      }
      cfg.apiKey = key;
      configSaveKey(cfg.apiKey);
      char msg[48];
      snprintf(msg, sizeof(msg), "key saved (%u chars)", (unsigned)cfg.apiKey.length());
      replyOk(msg);
      logf("serial: key saved len=%u", (unsigned)cfg.apiKey.length());
      return CLI_CONFIG_CHANGED;
    }
    case CMD_SET_URL: {
      String url = String(p.argLong);
      url.trim();
      if (url.length() && !(url.startsWith("http://") || url.startsWith("https://"))) {
        replyErr("url must start with http:// or https://");
        return CLI_NONE;
      }
      if (url.isEmpty()) url = "https://api.cursor.com";
      while (url.endsWith("/")) url.remove(url.length() - 1);
      cfg.apiBase = url;
      configSaveUrl(cfg.apiBase);
      replyOk("url saved");
      return CLI_CONFIG_CHANGED;
    }
    case CMD_RESET_CONFIG:
      configClear();
      WiFi.disconnect(true, true);
      replyOk("config cleared");
      return CLI_RESET;
    case CMD_REBOOT:
      replyOk("rebooting");
      return CLI_REBOOT;
    case CMD_UNKNOWN:
    default:
      replyErr(p.arg1[0] ? p.arg1 : "unknown command");
      return CLI_NONE;
  }
}

SerialCliAction serialCliPoll(DeviceConfig &cfg) {
  SerialCliAction action = CLI_NONE;
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      gLine[gLen] = 0;
      SerialCliAction a = handleLine(cfg, gLine);
      if (a != CLI_NONE) action = a;
      gLen = 0;
      gLine[0] = 0;
      continue;
    }
    if (gLen + 1 < sizeof(gLine)) {
      gLine[gLen++] = c;
    } else {
      gLen = 0;
      replyErr("line too long");
    }
  }
  return action;
}
