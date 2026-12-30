#include "agent_state.h"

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
  expect(parseRunStatus("CREATING") == RUN_CREATING, "parse CREATING");
  expect(parseRunStatus("RUNNING") == RUN_RUNNING, "parse RUNNING");
  expect(parseRunStatus("WAITING_FOR_BACKGROUND_WORK") == RUN_WAITING, "parse WAITING");
  expect(parseRunStatus("FINISHED") == RUN_FINISHED, "parse FINISHED");
  expect(parseRunStatus("ERROR") == RUN_ERROR, "parse ERROR");
  expect(parseRunStatus("CANCELLED") == RUN_CANCELLED, "parse CANCELLED");
  expect(parseRunStatus("EXPIRED") == RUN_EXPIRED, "parse EXPIRED");
  expect(parseAgentStatus("ACTIVE") == AGENT_ACTIVE, "parse ACTIVE");
  expect(parseAgentStatus("IDLE") == AGENT_IDLE, "parse IDLE");

  expect(uiScreenFromRun(RUN_WAITING) == UI_WAITING, "ui waiting");
  expect(runIsActive(RUN_CREATING) && runIsActive(RUN_RUNNING) && runIsActive(RUN_WAITING),
         "active set");
  expect(runIsTerminal(RUN_FINISHED) && runIsTerminal(RUN_EXPIRED), "terminal set");
  expect(!runIsActive(RUN_ERROR), "error not active");

  int64_t ts = 0;
  expect(parseIso8601Utc("2026-04-13T18:30:00.000Z", &ts), "parse iso");
  expect(ts == 1776105000LL, "iso epoch");  // verified below if this fails

  char buf[16];
  formatElapsed(272, buf, sizeof(buf));
  expect(strcmp(buf, "04:32") == 0, "elapsed mm:ss");
  formatElapsed(3723, buf, sizeof(buf));
  expect(strcmp(buf, "1:02:03") == 0, "elapsed h:mm:ss");

  char repo[80];
  shortRepo("https://github.com/theDavidCoen/SensorLens", repo, sizeof(repo));
  expect(strcmp(repo, "theDavidCoen/SensorLens") == 0, "short repo https");
  shortRepo("github.com/theDavidCoen/BasicWallet", repo, sizeof(repo));
  expect(strcmp(repo, "theDavidCoen/BasicWallet") == 0, "short repo host");

  char l1[48], l2[48];
  splitAgentName("BasicWallet · QA round 2", l1, sizeof(l1), l2, sizeof(l2));
  expect(strcmp(l2, "QA round 2") == 0, "split detail");

  AgentView agents[3];
  memset(agents, 0, sizeof(agents));
  agents[0].runStatus = RUN_FINISHED;
  agents[0].agentStatus = AGENT_IDLE;
  agents[1].runStatus = RUN_RUNNING;
  agents[1].agentStatus = AGENT_ACTIVE;
  agents[2].runStatus = RUN_ERROR;
  agents[2].agentStatus = AGENT_IDLE;
  expect(countActive(agents, 3) == 1, "count active");
  expect(countErrors(agents, 3) == 1, "count errors");
  expect(chooseAutoFocus(agents, 3, 100, -1, 0) == 1, "focus running");
  expect(chooseAutoFocus(agents, 3, 100, 2, 120) == 2, "spotlight error");
  expect(chooseAutoFocus(agents, 3, 130, 2, 120) == 1, "spotlight expired");
  expect(shouldSpotlight(RUN_RUNNING, RUN_FINISHED), "spotlight finish");
  expect(shouldSpotlight(RUN_RUNNING, RUN_ERROR), "spotlight error");
  expect(!shouldSpotlight(RUN_FINISHED, RUN_FINISHED), "no repeat spotlight");

  AgentView idleOnly[1];
  memset(idleOnly, 0, sizeof(idleOnly));
  idleOnly[0].runStatus = RUN_FINISHED;
  idleOnly[0].agentStatus = AGENT_IDLE;
  expect(chooseAutoFocus(idleOnly, 1, 100, -1, 0) == -1, "idle when none active");

  if (gFails) {
    fprintf(stderr, "%d failures\n", gFails);
    return 1;
  }
  printf("all tests passed\n");
  return 0;
}
