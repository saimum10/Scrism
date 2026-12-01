# Phase 8: Complete GUI and optimization

This page says what Phase 8 changed, where, and how to check it.

## Process cleanup

scrcpy must not outlive Scrism. Four layers, each covering what the one before cannot:

| Situation | What ends scrcpy |
| --- | --- |
| Normal close, Stop button | `ProcessRunner::stop()` (SIGTERM, then SIGKILL for the group after 3 s); `MainWindow::closeEvent` |
| Ctrl+C, `kill <pid>`, logout (SIGINT, SIGTERM, SIGHUP) | `TerminationSignals` closes the window, which runs the normal close. A second signal kills scrcpy and exits at once |
| Crash of Scrism (SIGSEGV, SIGABRT, ...) | `CrashGuard` handler calls `ChildRegistry::signalAll(SIGKILL)` |
| `kill -9` or the kernel's OOM killer | The kernel sends SIGTERM to scrcpy (`PR_SET_PDEATHSIG`). If that fails, the next start ends it from `data/run/children.txt` (`ChildRegistry::cleanupStale`) |

`cleanupStale` only touches a process whose pid, start time (from `/proc/<pid>/stat`) and
process group still match the line that was written when it was started.

Check it by hand: start screen mirroring, then `kill -9 $(pgrep -x scrism)`. scrcpy's window
closes at once, because the kernel ends it. The file based cleanup (`data/run/children.txt`) is the
fallback for systems where that does not work; `tst_childregistry` tests it with a real process.

## Crash handling

A fatal signal writes `data/logs/crash-<unix time>.txt`:

```
Scrism crash report
version: 0.8.0
signal: 11 SIGSEGV (invalid memory access)
time (unix): 1790000000

backtrace (innermost call first):
...
```

The handler uses only async-signal-safe calls (`open`, `write`, `backtrace_symbols_fd`,
`kill`), runs on its own stack (`sigaltstack`) and then re-raises the signal with the default
action, so core dumps and the exit status are as without it. An exception that nothing catches
is turned into the same report (with its text in a `note:` line). The next start shows a banner
and renames the report to `crash-*.txt.seen`; the five newest are kept.

For useful backtraces build with `-g` (`cmake --preset debug`) and do not strip the binary.

## Where the load goes

| Measure | How |
| --- | --- |
| Nothing polls | No timer was added. The only timers are one-shot (start-up fallback, stop timeout, retry back-off) |
| Hidden pages | `DashboardPage` and `LogPage` redraw only while shown (`isHidden()` test, catch-up on `Show`) |
| Style work | `StatusBadge`, `NoticeBox`, `ProblemBanner` and the page banner call `unpolish/polish` only when the kind changed. `Theme::setMode` does nothing when light/dark did not change, and reads `theme.qss` once |
| Memory | The log keeps 2000 entries in memory and the Logs view 5000 blocks; `ProcessRunner` keeps the last 40 output lines; the child table has 16 slots |
| Memory/CPU display | `ResourceMeter` reads `/proc/self` and the children's `/proc/<pid>/statm` when the Dashboard is shown or refreshed |

The Dashboard shows the result under System: "Memory" (Scrism, and scrcpy with the number of
processes) and "CPU" (percent since the last check).

## Interface

* `StatusDot` colors come from the style sheet (`qproperty-okColor` ...), so they follow the theme.
* Sidebar: compact below `MainWindow::kCompactBelow` (980 px). Dashboard: two columns from
  `DashboardPage::kTwoColumnsFrom` (760 px).
* Shortcuts: Ctrl+1 ... Ctrl+7 (page), Ctrl+Tab / Ctrl+PageDown, Ctrl+Shift+Tab / Ctrl+PageUp,
  F5 (refresh devices); Up/Down/Home/End in the sidebar.
* Combo boxes and spin boxes keep Fusion's native drawing on purpose: restyling them needs
  arrow images in two colors and was not worth it.

## Diagnostic report

"Copy report" (problem bar, Logs page) copies text like

```
Scrism diagnostic report
Generated: 2026-11-30 12:00:00

[System]
Scrism: 0.8.0
...
[Status]
Screen mirroring: Stopped
Selected phone: Pixel 7
...
[Recent log]
...
```

Phone serial numbers longer than 8 characters are written `R58M...4567`; `ip:port` addresses of
Wi-Fi phones are kept; the home folder is written as `~`. The pairing code is never logged.

## Not done in this phase

* No Windows build of `CrashGuard` backtraces (the handler is compiled out on non-Unix systems).
* The report is copied, not uploaded; nothing leaves the computer.
* Bundling scrcpy, adb and libraries is Phase 9; the CI workflow is Phase 10.
