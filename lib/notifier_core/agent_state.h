#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  RUN_UNKNOWN = 0,
  RUN_CREATING,
  RUN_RUNNING,
  RUN_WAITING,
  RUN_FINISHED,
  RUN_ERROR,
  RUN_CANCELLED,
  RUN_EXPIRED
} RunStatus;

typedef enum {
  AGENT_UNKNOWN = 0,
  AGENT_ACTIVE,
  AGENT_IDLE,
  AGENT_ARCHIVED
} AgentStatus;

typedef enum {
  UI_IDLE = 0,
  UI_CREATING,
  UI_RUNNING,
  UI_WAITING,
  UI_FINISHED,
  UI_ERROR,
  UI_CANCELLED,
  UI_EXPIRED,
  UI_OVERVIEW
} UiScreen;

typedef struct {
  char id[48];
  char name[96];
  char repo[80];
  char latestRunId[48];
  AgentStatus agentStatus;
  RunStatus runStatus;
  int64_t createdAt;
  int64_t updatedAt;
  int64_t runCreatedAt;
  int64_t runUpdatedAt;
  int32_t durationMs;
  bool hasRun;
} AgentView;

RunStatus parseRunStatus(const char *s);
AgentStatus parseAgentStatus(const char *s);
UiScreen uiScreenFromRun(RunStatus st);
const char *runStatusLabel(RunStatus st);
const char *runStatusShort(RunStatus st);

bool runIsActive(RunStatus st);
bool runIsTerminal(RunStatus st);
bool runIsFailure(RunStatus st);

/* Parse ISO-8601 UTC timestamps such as 2026-04-13T18:30:00.000Z. */
bool parseIso8601Utc(const char *s, int64_t *unixOut);

void formatElapsed(int seconds, char *buf, size_t n);
int elapsedSeconds(const AgentView *a, int64_t nowUnix);

/* Strip scheme and host noise: https://github.com/owner/repo -> owner/repo */
void shortRepo(const char *url, char *out, size_t n);

/* Split "Name · detail" or wrap a long name into two lines. */
void splitAgentName(const char *name, char *line1, size_t n1, char *line2, size_t n2);

int countActive(const AgentView *agents, int n);
int countErrors(const AgentView *agents, int n);

/*
 * Auto-focus:
 *  - if spotlightIdx is valid and now < spotlightUntil, keep it
 *  - else the newest agent whose run is still active
 *  - else -1 (idle clock)
 */
int chooseAutoFocus(const AgentView *agents, int n, int64_t nowUnix,
                    int spotlightIdx, int64_t spotlightUntil);

/* True when a run just entered FINISHED or ERROR and should be spotlighted. */
bool shouldSpotlight(RunStatus previous, RunStatus current);

#ifdef __cplusplus
}
#endif
