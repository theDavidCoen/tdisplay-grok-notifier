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
      replyOk("commands: set-wifi <ssid><TAB><password> | set-key <key> | set-url <base_url> | show-config | reset-config | reboot");
      return CLI_NONE;
    case CMD_SHOW_CONFIG: {
      char msg[200];
      snprintf(msg, sizeof(msg), "ssid=%s key=%s url=%s",
               cfg.wifiSsid.length() ? cfg.wifiSsid.c_str() : "(unset)",
               configHasKey(cfg) ? "set" : "unset",
               cfg.apiBase.length() ? cfg.apiBase.c_str() : "https://api.cursor.com");
      replyOk(msg);
      return CLI_NONE;
    }
    case CMD_SET_WIFI:
      if (p.arg1[0] == 0) {
        replyErr("empty ssid");
        return CLI_NONE;
      }
      if (strlen(p.arg1) > kSsidMax) {
        replyErr("ssid too long");
        return CLI_NONE;
      }
      cfg.wifiSsid = p.arg1;
      cfg.wifiPass = p.arg2;
      configSaveWifi(cfg.wifiSsid, cfg.wifiPass);
      replyOk("wifi saved");
      logf("serial: wifi ssid=%s", cfg.wifiSsid.c_str());
      return CLI_CONFIG_CHANGED;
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
