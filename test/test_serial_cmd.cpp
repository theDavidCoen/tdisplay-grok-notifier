#include "serial_cmd.h"

#include <stdio.h>
#include <string.h>

static int gFails = 0;

static void expect(bool cond, const char *msg) {
  if (!cond) {
    fprintf(stderr, "FAIL: %s\n", msg);
    ++gFails;
  } else {
    printf("ok: %s\n", msg);
  }
}

int main() {
  SerialParsed p;

  serialParseLine("show-config", &p);
  expect(p.cmd == CMD_SHOW_CONFIG, "show-config");

  serialParseLine("  reset-config\r", &p);
  expect(p.cmd == CMD_RESET_CONFIG, "reset-config trimmed");

  serialParseLine("reboot", &p);
  expect(p.cmd == CMD_REBOOT, "reboot");

  serialParseLine("set-wifi Home LAN\tsecret pass", &p);
  expect(p.cmd == CMD_SET_WIFI, "set-wifi cmd");
  expect(strcmp(p.arg1, "Home LAN") == 0, "ssid with spaces");
  expect(strcmp(p.arg2, "secret pass") == 0, "password with spaces");

  serialParseLine("set-wifi Cafe Wifi\t  keep edges  ", &p);
  expect(p.cmd == CMD_SET_WIFI, "set-wifi keeps password edges");
  expect(strcmp(p.arg2, "  keep edges  ") == 0, "password not trimmed");

  serialParseLine("set-wifi NoTabPassword", &p);
  expect(p.cmd == CMD_UNKNOWN, "set-wifi requires tab");

  serialParseLine("set-wifi OpenNet\t", &p);
  expect(p.cmd == CMD_SET_WIFI, "open network empty password");
  expect(strcmp(p.arg1, "OpenNet") == 0, "open ssid");
  expect(p.arg2[0] == 0, "empty password");

  serialParseLine("add-wifi Office LAN\tother pass", &p);
  expect(p.cmd == CMD_ADD_WIFI, "add-wifi cmd");
  expect(strcmp(p.arg1, "Office LAN") == 0, "add-wifi ssid");
  expect(strcmp(p.arg2, "other pass") == 0, "add-wifi password");

  serialParseLine("add-wifi NoTab", &p);
  expect(p.cmd == CMD_UNKNOWN, "add-wifi requires tab");

  serialParseLine("del-wifi 2", &p);
  expect(p.cmd == CMD_DEL_WIFI, "del-wifi cmd");
  expect(strcmp(p.arg1, "2") == 0, "del-wifi slot");

  serialParseLine("del-wifi 4", &p);
  expect(p.cmd == CMD_UNKNOWN, "del-wifi rejects slot 4");

  char longKey[220];
  memset(longKey, 'a', 200);
  longKey[200] = 0;
  char line[240];
  snprintf(line, sizeof(line), "set-key %s", longKey);
  serialParseLine(line, &p);
  expect(p.cmd == CMD_SET_KEY, "set-key long");
  expect(strlen(p.argLong) == 200, "200 char key accepted");
  expect(strcmp(p.argLong, longKey) == 0, "200 char key preserved");

  char key512[513];
  memset(key512, 'b', 512);
  key512[512] = 0;
  char line512[540];
  snprintf(line512, sizeof(line512), "set-key %s", key512);
  serialParseLine(line512, &p);
  expect(p.cmd == CMD_SET_KEY, "set-key 512");
  expect(strlen(p.argLong) == 512, "512 char key accepted");

  serialParseLine("set-url http://192.168.1.10:8787", &p);
  expect(p.cmd == CMD_SET_URL, "set-url");
  expect(strcmp(p.argLong, "http://192.168.1.10:8787") == 0, "url value");

  serialParseLine("set-url", &p);
  expect(p.cmd == CMD_SET_URL, "set-url optional empty");
  expect(p.argLong[0] == 0, "empty url arg");

  serialParseLine("not-a-command", &p);
  expect(p.cmd == CMD_UNKNOWN, "unknown command");

  if (gFails) {
    fprintf(stderr, "%d serial parser checks failed\n", gFails);
    return 1;
  }
  printf("all serial parser checks passed\n");
  return 0;
}
