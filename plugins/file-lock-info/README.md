# Who Is Locking This File?

## Host execution model

Seer starts Control helpers with `QProcess::startDetached`. A launch counts as
successful as soon as the operating system accepts it; the host does not wait
for the process, does not read its exit code, does not capture stdout or stderr,
applies no `timeout_ms`, and never kills the helper's process tree. Success is
silent: only a launch-time failure produces a host toast.

This helper therefore presents every failure it raises in its own system-owned
message box. The stderr write is kept as a test-observable diagnostic channel;
CTest sets `SEER_TEST_NO_UI=1` so refusals stay on stderr instead of opening a
modal dialog. `timeout_ms` and `success_exit_codes` remain in the manifest for
schema completeness and the manifest test, and `appMinVersion` is `4.8.0`, the
first host with this execution model. `close_after_success` is `false` so the
preview window stays open after the launch.


This independently downloadable Seer Canonical v1 Control package shows which
applications and services are currently using the selected file, and lets the
user forcibly close them from the report. The report is shown in a system-owned
modal task dialog with two buttons; the plugin draws no window of its own.
Closing the report with OK or the window's close button changes nothing;
only the explicit Kill All Processes button shuts anything down.

The package interface in `plugin.json` is fixed:

- backend: `process`
- capability: `control`
- file matcher: `${type_file}`
- command: package-relative `file_lock_info.exe`
- arguments: `--input ${input_file}`
- `timeout_ms`: 120000
- `success_exit_codes`: `[0]`

## Options

| Option | Values | Default | Meaning |
|---|---|---|---|
| `--input <file>` | an existing regular file | required | The file to inspect. |
| `--admin` | flag | absent | Query and shut down with administrator rights, after an explicit consent prompt. |

There is no `admin` property in `plugin.json`. `--admin` is an argument a user
adds in Seer's Arguments editor, and it is the only way to run elevated: the
report dialog cannot raise privileges itself, so elevation happens only through
this argument. Elevation is always explicit and consent-driven, and nothing is
ever elevated automatically.

## What the report shows

The dialog shows plain text: the file, up to three holders in full (to keep the
modal report dialog within standard display bounds, with an omitted count note
when more holders exist), and the standing limitation note. For every user the
Restart Manager reports:

- the kind of holder (application, service, Windows Explorer, console, or
  critical system process) and its registered name,
- the process identifier,
- the process start time when it can be read,
- the executable path when it is readable at the current privilege level.

Nothing is written to the inspected file by the query itself. The dialog has
nothing to refresh or configure: run the control again for a fresh query.

## How the result is presented

The report is built in memory in full and then shown in one system-owned task
dialog (`TaskDialogIndirect`) with two buttons: **OK** and **Kill All
Processes** (disabled when no application is reported). OK is the default
button, so Enter or Escape closes the report without changing anything. The plugin draws no window of its own and copies
nothing to the clipboard. The dialog is modal: the helper exits only once the
user dismisses it. The host applies no `timeout_ms` to a detached Control
action, so the report can stay open as long as the user needs. A query that
failed is not a report: it opens the helper's own error message box and also
writes the reason to stderr for tests, so an error can never read like a
result.

If the task dialog cannot be created, the helper fails with its own error
dialog instead of falling back to a plain message box that would silently
drop the kill action.

## Wording of the result

An empty result reads:

```
No application reported.
A driver, a protected process or another user session may still be using this file.
```

The second line appears only in that case. A populated report lists the
applications and adds nothing else, because the caveat is only useful to
somebody looking at an empty result.

`Executable: not accessible` means the process could not be opened at the current
privilege level. A report with at least one such line ends with `Some details need
administrator rights.`; when the query already ran elevated it says those details
are not readable even with administrator rights, instead of suggesting another
elevation.

## Process identity

The query reports each holder's identifier together with the process start time
it observed. Before showing a name or path, the helper reads the process's own
start time and compares it. When they differ, the identifier was recycled, so the
details are withheld and the entry says the process identifier changed while the
list was read; run the control again to query again. This prevents attributes of
an unrelated process from being presented as the holder.

## Bounded query

`RmGetList` is called with a growing buffer: it starts at 16 entries and grows to
the reported requirement, capped at 4096 entries and six attempts. The reported
entry count is validated against the allocated capacity before it is used, and a
count larger than the buffer is clamped rather than trusted. If the list keeps
growing past the cap, the first 4096 entries are reported together with a note
saying more were available; if the list changes without the buffer ever being
large enough, the query fails with an instruction to run the control again. The
session is ended on every exit path, including the failure paths.

## Success and failure

| Exit code | Meaning |
|---|---|
| `0` | the report was shown and any requested shutdown completed |
| `1` | the query failed, the shutdown failed, or elevation failed |
| `2` | invalid arguments |
| `4` | the consent prompt was cancelled |
| `5` | the Restart Manager is not available on this system |
| `6` | the selection is not an existing regular file |
| `7` | the elevation request did not complete in time |

The helper runs the query, shows the modal report dialog and exits once the
user dismisses it without requesting a shutdown, or once the outcome of a
requested shutdown has been shown. Every failure is shown by the helper in its
own system message box and also written to stderr for tests; Seer shows no
failure toast because it stopped observing the helper at launch. The exit codes
above are the helper's own contract; the host does not read them.

Cancellation: there is nothing for the host to cancel. It neither waits for nor
terminates the helper's process tree. The inspection holds no child process and
never modifies the file.

## What the kill action does and does not do

Pressing **Kill All Processes** (available whenever at least one holder is
reported) closes the report and then calls `RmShutdown` with `RmForceShutdown`
in a fresh Restart Manager session that registers only the selected file. Every
holder that the Restart Manager can close is shut down. The shutdown can take up
to roughly 30 seconds because the Restart Manager waits for holders to stop
before forcing them; the helper shows no window while that wait runs, so the
outcome message can take that long to appear. Critical system processes and
protected processes cannot be stopped by the Restart Manager and may remain;
services may be restarted by the system. When `RmShutdown` fails (for example
`ERROR_FAIL_NOACTION_REBOOT` or `ERROR_FAIL_SHUTDOWN`), the helper reports the
error (including any verified partial closure counts or whether no holders
remain afterwards) and suggests `--admin` only when not already elevated and
not blocked by a non-permission reboot reason. On completion, the outcome names how many
holders disappeared (and how many remain if any are still reported) or says
that the remaining holders could not be checked afterwards, states both limits,
and is shown in a second system message box. The helper then exits. The file is
never written by the helper, and no handle owned by another process is closed
directly.

The helper never calls `RmRestart`, never suspends a process, never injects
into one, and never installs a driver. Query-time process handles are opened
only for `PROCESS_QUERY_LIMITED_INFORMATION`. Closing with OK is a pure no-op.
The plugin draws no UI of its own: the report is one system task dialog and
every failure message comes from the helper's own error dialog.

## Dependencies

No third-party dependency. The non-default system imports are `Rstrtmgr.dll`
(the Windows Restart Manager) and `comctl32.dll` version 6 (the system task
dialog, declared through an assembly dependency in the executable manifest).
The package contains only `plugin.json` and `file_lock_info.exe`, and the VC++
runtime is linked statically.

## Build and test

```powershell
cd plugins/file-lock-info
cmake --preset default            # Ninja, Release; binaryDir outside the working tree (machine-local CMakeUserPresets.json)
cmake --build --preset default
ctest --preset default
```

Without the machine-local preset file, configure with an explicit
out-of-repo `-B` directory instead.

`filelock_test` covers argument parsing and every rejected value, the report
wording for the empty, populated, truncated, identity-changed, elevated and
failed cases, the real Restart Manager backend against a file nobody holds and
against a file held exclusively by a controlled process, and the failed-query
contract of the presentation: a query that failed opens no result dialog, exits
with the query's own code and explains itself in the helper's error dialog.

The two button paths are covered through injected presenter and killer: OK never
invokes the shutdown backend; an empty report never invokes the shutdown backend;
Kill invokes it exactly once, reports its own failure code on the helper's error
channel when it fails, and fails when the task dialog is unavailable. Outcome
wording covers verified closed counts, remaining holder counts, unverified
outcomes, and elevated versus non-elevated shutdown failure messages. The real
shutdown backend is exercised against a missing file, an unheld file, and a
controlled process holding a file: the process is gone afterwards and a fresh
query finds no holder. The task dialog itself is modal, so its appearance and
button focus are covered by the manual acceptance list below.

## Install and acceptance

```powershell
cmake --build --preset default --target filelock_package
```

The package target runs the manifest contract test first and then writes
`dist/file-lock-info-1.2.0.zip`, whose root holds `plugin.json`, the helper and
`README.md`. `cmake --install "<your-build-dir>" --prefix dist` still produces
the same tree when an installed layout is what you need.

Verified in this repository:

- The real Restart Manager reported the controlled process that opened the test
  file exclusively, with its identifier, in the generated report.
- A file nobody holds produced the exact documented empty wording, and a failed
  query was never presented as a result: it exits with the query's own code and
  its reason goes to the failure channel.
- The real shutdown backend closed a controlled process that held the test file
  exclusively; a fresh query afterwards found no holder.

Manual acceptance still required on a real Seer installation:

- Enable the package, open a document in another application, and confirm the
  report dialog names that application and its executable path.
- Query a file that no one holds and confirm the exact "No application reported."
  wording and the single limitation line below it appear in the dialog, the main
  instruction reads "No application reported", **Kill All Processes** is
  disabled, and OK / Escape / Close dismiss the dialog cleanly.
- Run the control again after opening the file in a second application and
  confirm the new holder appears in the dialog.
- Confirm every holder is listed with its name, identifier, executable path and
  start time, and that an unreadable path adds nothing beyond the single
  administrator line at the end.
- Add `--admin` in Seer's Arguments editor and confirm the UAC prompt appears,
  that cancelling it leaves Seer open and produces the helper's own error dialog
  explaining that nothing was queried, and
  that accepting it shows a report resolved at the elevated privilege level.
- Confirm the helper exits as soon as the report is dismissed with OK, and that
  the report can stay open as long as the user needs: the host applies no
  timeout.
- Confirm OK is the default button: Enter and Escape close the report and leave
  the holding application running.
- With a document open in another application, click **Kill All Processes** and
  confirm that application closes, the report closes before the shutdown starts,
  the outcome message states the number closed and both limits, and the helper
  exits after that message is dismissed.
- Re-run the control after a kill and confirm the closed holder is gone.
- Confirm disabling the package removes the control and uninstalling removes the
  files.
