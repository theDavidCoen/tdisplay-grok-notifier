#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
g++ -std=c++17 -O0 -g -I "$ROOT/lib/notifier_core" \
  "$ROOT/lib/notifier_core/agent_state.cpp" \
  "$ROOT/test/test_agent_state.cpp" \
  -o /tmp/test_agent_state
/tmp/test_agent_state

g++ -std=c++17 -O0 -g -I "$ROOT/lib/notifier_core" \
  "$ROOT/lib/notifier_core/serial_cmd.cpp" \
  "$ROOT/test/test_serial_cmd.cpp" \
  -o /tmp/test_serial_cmd
/tmp/test_serial_cmd
