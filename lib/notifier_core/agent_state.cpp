#include "agent_state.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool eqi(const char *a, const char *b) {
  if (!a || !b) return false;
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    ++a;
    ++b;
  }
  return *a == 0 && *b == 0;
}

RunStatus parseRunStatus(const char *s) {
  if (!s || !*s) return RUN_UNKNOWN;
  if (eqi(s, "CREATING")) return RUN_CREATING;
  if (eqi(s, "RUNNING")) return RUN_RUNNING;
  if (eqi(s, "WAITING_FOR_BACKGROUND_WORK")) return RUN_WAITING;
  if (eqi(s, "FINISHED")) return RUN_FINISHED;
  if (eqi(s, "ERROR")) return RUN_ERROR;
  if (eqi(s, "CANCELLED") || eqi(s, "CANCELED")) return RUN_CANCELLED;
  if (eqi(s, "EXPIRED")) return RUN_EXPIRED;
  return RUN_UNKNOWN;
}

AgentStatus parseAgentStatus(const char *s) {
  if (!s || !*s) return AGENT_UNKNOWN;
  if (eqi(s, "ACTIVE")) return AGENT_ACTIVE;
  if (eqi(s, "IDLE")) return AGENT_IDLE;
  if (eqi(s, "ARCHIVED")) return AGENT_ARCHIVED;
  return AGENT_UNKNOWN;
}

UiScreen uiScreenFromRun(RunStatus st) {
  switch (st) {
    case RUN_CREATING: return UI_CREATING;
    case RUN_RUNNING: return UI_RUNNING;
    case RUN_WAITING: return UI_WAITING;
    case RUN_FINISHED: return UI_FINISHED;
    case RUN_ERROR: return UI_ERROR;
    case RUN_CANCELLED: return UI_CANCELLED;
    case RUN_EXPIRED: return UI_EXPIRED;
    default: return UI_IDLE;
  }
}

const char *runStatusLabel(RunStatus st) {
  switch (st) {
    case RUN_CREATING: return "CREATING";
    case RUN_RUNNING: return "RUNNING";
    case RUN_WAITING: return "WAITING";
    case RUN_FINISHED: return "FINISHED";
    case RUN_ERROR: return "ERROR";
    case RUN_CANCELLED: return "CANCELLED";
    case RUN_EXPIRED: return "EXPIRED";
    default: return "IDLE";
  }
}

const char *runStatusShort(RunStatus st) {
  switch (st) {
    case RUN_CREATING: return "Creating";
    case RUN_RUNNING: return "Running";
    case RUN_WAITING: return "Waiting";
    case RUN_FINISHED: return "Finished";
    case RUN_ERROR: return "Error";
    case RUN_CANCELLED: return "Cancelled";
    case RUN_EXPIRED: return "Expired";
    default: return "Idle";
  }
}

bool runIsActive(RunStatus st) {
  return st == RUN_CREATING || st == RUN_RUNNING || st == RUN_WAITING;
}

bool runIsTerminal(RunStatus st) {
  return st == RUN_FINISHED || st == RUN_ERROR || st == RUN_CANCELLED ||
         st == RUN_EXPIRED;
}

bool runIsFailure(RunStatus st) { return st == RUN_ERROR; }

static int parseFixed(const char *s, int n) {
  int v = 0;
  for (int i = 0; i < n; ++i) {
    if (!isdigit((unsigned char)s[i])) return -1;
    v = v * 10 + (s[i] - '0');
  }
  return v;
}

/* Days from civil date, Howard Hinnant algorithm. */
static int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

bool parseIso8601Utc(const char *s, int64_t *unixOut) {
  if (!s || !unixOut) return false;
  /* YYYY-MM-DDTHH:MM:SS */
  if (strlen(s) < 19) return false;
  int year = parseFixed(s, 4);
  int month = parseFixed(s + 5, 2);
  int day = parseFixed(s + 8, 2);
  int hour = parseFixed(s + 11, 2);
  int min = parseFixed(s + 14, 2);
  int sec = parseFixed(s + 17, 2);
  if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31) return false;
  if (hour < 0 || hour > 23 || min < 0 || min > 59 || sec < 0 || sec > 60) return false;
  if (s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != 't') || s[13] != ':' ||
      s[16] != ':')
    return false;
  int64_t days = daysFromCivil(year, (unsigned)month, (unsigned)day);
  *unixOut = days * 86400 + hour * 3600 + min * 60 + sec;
  return true;
}

void formatElapsed(int seconds, char *buf, size_t n) {
  if (!buf || n == 0) return;
  if (seconds < 0) seconds = 0;
  int h = seconds / 3600;
  int m = (seconds % 3600) / 60;
  int s = seconds % 60;
  if (h > 0) {
    snprintf(buf, n, "%d:%02d:%02d", h, m, s);
  } else {
    snprintf(buf, n, "%02d:%02d", m, s);
  }
}

int elapsedSeconds(const AgentView *a, int64_t nowUnix) {
  if (!a) return 0;
  if (a->hasRun && runIsTerminal(a->runStatus) && a->durationMs > 0) {
    return (int)(a->durationMs / 1000);
  }
  int64_t start = a->hasRun && a->runCreatedAt > 0 ? a->runCreatedAt : a->createdAt;
  int64_t end = nowUnix;
  if (a->hasRun && runIsTerminal(a->runStatus) && a->runUpdatedAt > 0) {
    end = a->runUpdatedAt;
  }
  if (start <= 0 || end < start) return 0;
  int64_t d = end - start;
  if (d > 86400 * 7) d = 86400 * 7;
  return (int)d;
}

void shortRepo(const char *url, char *out, size_t n) {
  if (!out || n == 0) return;
  out[0] = 0;
  if (!url || !*url) return;
  const char *p = url;
  if (strncmp(p, "https://", 8) == 0) p += 8;
  else if (strncmp(p, "http://", 7) == 0) p += 7;
  /* Drop host, keep owner/repo when present. */
  const char *slash = strchr(p, '/');
  if (slash && slash[1]) p = slash + 1;
  /* Trim trailing .git */
  size_t len = strlen(p);
  if (len > 4 && strcmp(p + len - 4, ".git") == 0) len -= 4;
  if (len >= n) len = n - 1;
  memcpy(out, p, len);
  out[len] = 0;
}

static void copyClip(char *dst, size_t n, const char *src) {
  if (!dst || n == 0) return;
  if (!src) {
    dst[0] = 0;
    return;
  }
  strncpy(dst, src, n - 1);
  dst[n - 1] = 0;
}

void splitAgentName(const char *name, char *line1, size_t n1, char *line2, size_t n2) {
  if (line1 && n1) line1[0] = 0;
  if (line2 && n2) line2[0] = 0;
  if (!name) return;

  const char *sep = strstr(name, " · ");
  size_t sepLen = strlen(" · ");
  if (!sep) {
    sep = strstr(name, " - ");
    sepLen = 3;
  }
  if (sep) {
    size_t left = (size_t)(sep - name);
    if (line1 && n1) {
      size_t c = left < n1 - 1 ? left : n1 - 1;
      memcpy(line1, name, c);
      line1[c] = 0;
      /* Keep the middot on the first line when it fits, matching the preview. */
      if (c + 3 < n1) {
        strcat(line1, " ·");
      }
    }
    copyClip(line2, n2, sep + sepLen);
    return;
  }

  /* Wrap near 16 characters on a space. */
  size_t len = strlen(name);
  if (len <= 18) {
    copyClip(line1, n1, name);
    return;
  }
  size_t cut = 16;
  for (size_t i = 16; i > 8; --i) {
    if (name[i] == ' ') {
      cut = i;
      break;
    }
  }
  if (line1 && n1) {
    size_t c = cut < n1 - 1 ? cut : n1 - 1;
    memcpy(line1, name, c);
    line1[c] = 0;
  }
  const char *rest = name + cut;
  while (*rest == ' ') ++rest;
  copyClip(line2, n2, rest);
}

int countActive(const AgentView *agents, int n) {
  int c = 0;
  for (int i = 0; i < n; ++i) {
    if (runIsActive(agents[i].runStatus) ||
        (agents[i].agentStatus == AGENT_ACTIVE && !runIsTerminal(agents[i].runStatus)))
      ++c;
  }
  return c;
}

int countErrors(const AgentView *agents, int n) {
  int c = 0;
  for (int i = 0; i < n; ++i) {
    if (agents[i].runStatus == RUN_ERROR) ++c;
  }
  return c;
}

int chooseAutoFocus(const AgentView *agents, int n, int64_t nowUnix, int spotlightIdx,
                    int64_t spotlightUntil) {
  if (spotlightIdx >= 0 && spotlightIdx < n && nowUnix < spotlightUntil) {
    return spotlightIdx;
  }
  for (int i = 0; i < n; ++i) {
    if (runIsActive(agents[i].runStatus) || agents[i].agentStatus == AGENT_ACTIVE) {
      return i;
    }
  }
  return -1;
}

bool shouldSpotlight(RunStatus previous, RunStatus current) {
  if (current != RUN_FINISHED && current != RUN_ERROR) return false;
  return previous != current;
}
