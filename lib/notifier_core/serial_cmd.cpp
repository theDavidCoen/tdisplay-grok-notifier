#include "serial_cmd.h"

#include <ctype.h>
#include <string.h>

size_t serialTrimCopy(const char *in, char *out, size_t outLen) {
  if (!out || outLen == 0) return 0;
  out[0] = 0;
  if (!in) return 0;
  while (*in && isspace((unsigned char)*in)) ++in;
  size_t n = strlen(in);
  while (n > 0 && isspace((unsigned char)in[n - 1])) --n;
  if (n >= outLen) n = outLen - 1;
  memcpy(out, in, n);
  out[n] = 0;
  return n;
}

static void copyExact(const char *in, size_t n, char *out, size_t outLen) {
  if (!out || outLen == 0) return;
  if (n >= outLen) n = outLen - 1;
  if (in && n) memcpy(out, in, n);
  out[n] = 0;
}

static void stripLineEnd(const char *in, char *out, size_t outLen) {
  if (!out || outLen == 0) return;
  out[0] = 0;
  if (!in) return;
  while (*in == ' ') ++in;
  size_t n = strlen(in);
  while (n > 0 && (in[n - 1] == '\r' || in[n - 1] == '\n')) --n;
  copyExact(in, n, out, outLen);
}

static bool startsWithCmd(const char *line, const char *cmd, const char **rest) {
  size_t n = strlen(cmd);
  if (strncmp(line, cmd, n) != 0) return false;
  if (line[n] != 0 && line[n] != ' ' && line[n] != '\t') return false;
  const char *p = line + n;
  while (*p == ' ') ++p;
  *rest = p;
  return true;
}

void serialParseLine(const char *line, SerialParsed *out) {
  memset(out, 0, sizeof(*out));
  char raw[600];
  stripLineEnd(line, raw, sizeof(raw));
  if (raw[0] == 0) {
    out->cmd = CMD_NONE;
    return;
  }

  char trimmed[600];
  serialTrimCopy(raw, trimmed, sizeof(trimmed));

  const char *rest = "";
  if (strcmp(trimmed, "show-config") == 0) {
    out->cmd = CMD_SHOW_CONFIG;
    return;
  }
  if (strcmp(trimmed, "reset-config") == 0) {
    out->cmd = CMD_RESET_CONFIG;
    return;
  }
  if (strcmp(trimmed, "reboot") == 0) {
    out->cmd = CMD_REBOOT;
    return;
  }
  if (strcmp(trimmed, "help") == 0) {
    out->cmd = CMD_HELP;
    return;
  }
  if (startsWithCmd(raw, "del-wifi", &rest)) {
    out->cmd = CMD_DEL_WIFI;
    serialTrimCopy(rest, out->arg1, sizeof(out->arg1));
    if (strcmp(out->arg1, "1") != 0 && strcmp(out->arg1, "2") != 0 && strcmp(out->arg1, "3") != 0) {
      out->cmd = CMD_UNKNOWN;
      strncpy(out->arg1, "del-wifi needs slot 1, 2, or 3", sizeof(out->arg1) - 1);
    }
    return;
  }
  if (startsWithCmd(raw, "set-wifi", &rest) || startsWithCmd(raw, "add-wifi", &rest)) {
    bool add = strncmp(raw, "add-wifi", 8) == 0;
    out->cmd = add ? CMD_ADD_WIFI : CMD_SET_WIFI;
    const char *tab = strchr(rest, '\t');
    if (!tab) {
      out->cmd = CMD_UNKNOWN;
      strncpy(out->arg1, add ? "add-wifi needs SSID<TAB>password" : "set-wifi needs SSID<TAB>password",
              sizeof(out->arg1) - 1);
      return;
    }
    size_t ssidLen = (size_t)(tab - rest);
    if (ssidLen == 0 || ssidLen >= sizeof(out->arg1)) {
      out->cmd = CMD_UNKNOWN;
      strncpy(out->arg1, "bad ssid", sizeof(out->arg1) - 1);
      return;
    }
    memcpy(out->arg1, rest, ssidLen);
    out->arg1[ssidLen] = 0;
    // Keep password bytes, including spaces. Only CR/LF were stripped from the line.
    if (strlen(tab + 1) >= sizeof(out->arg2)) {
      out->cmd = CMD_UNKNOWN;
      strncpy(out->arg1, "password too long", sizeof(out->arg1) - 1);
      return;
    }
    copyExact(tab + 1, strlen(tab + 1), out->arg2, sizeof(out->arg2));
    return;
  }
  if (startsWithCmd(raw, "set-key", &rest)) {
    out->cmd = CMD_SET_KEY;
    serialTrimCopy(rest, out->argLong, sizeof(out->argLong));
    if (strlen(rest) >= sizeof(out->argLong)) {
      out->cmd = CMD_UNKNOWN;
      strncpy(out->arg1, "key too long", sizeof(out->arg1) - 1);
    }
    return;
  }
  if (startsWithCmd(raw, "set-url", &rest)) {
    out->cmd = CMD_SET_URL;
    serialTrimCopy(rest, out->argLong, sizeof(out->argLong));
    return;
  }
  out->cmd = CMD_UNKNOWN;
  strncpy(out->arg1, "unknown command", sizeof(out->arg1) - 1);
}
