#pragma once

namespace HAL::Terminal {

// Hooks run inside signal handlers, so they MUST be async-signal-safe:
// no malloc, no stdio, no mutexes, no STL containers. Use write(), tcsetattr()
// and atomics only.
using Hook = void (*)();

// Registers cleanup/restore hooks and installs handlers on first call:
//   SIGTSTP (Ctrl+Z)       -> onSuspend, then really stop; SIGCONT -> onResume
//   SIGINT/SIGTERM/SIGHUP  -> onSuspend, then die with the default action
//                             (only if the application has not installed its own handler)
// Suspend hooks run in reverse registration order.
// Call from the main thread during startup.
void AddHooks(Hook onSuspend, Hook onResume);

} // namespace HAL::Terminal
