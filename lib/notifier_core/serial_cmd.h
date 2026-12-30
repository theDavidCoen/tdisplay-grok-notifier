#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  CMD_NONE = 0,
  CMD_SET_WIFI,
  CMD_ADD_WIFI,
  CMD_DEL_WIFI,
  CMD_SET_KEY,
  CMD_SET_URL,
  CMD_SHOW_CONFIG,
  CMD_RESET_CONFIG,
  CMD_REBOOT,
  CMD_HELP,
  CMD_UNKNOWN
} SerialCmd;

typedef struct {
  SerialCmd cmd;
  char arg1[64];
  char arg2[65];
  char argLong[513];
} SerialParsed;

/* Parse one line. set-wifi uses a tab between SSID and password. */
void serialParseLine(const char *line, SerialParsed *out);

/* Strip CR/LF and surrounding spaces. Returns trimmed length. */
size_t serialTrimCopy(const char *in, char *out, size_t outLen);

#ifdef __cplusplus
}
#endif
