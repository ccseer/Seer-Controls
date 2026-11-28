# Seer Control Plugin Development Specification & Reference Guide

This guide instructs AI Agents on how to develop and package custom **Control Plugins** for Seer, the Windows Quick Look tool.

> Shared Canonical v1 sections (Placeholders, File Matcher Tokens, `PACKAGE_README.md`, Flat ZIP packaging, and Optional Package Extras) are kept aligned with [`Seer-Properties/plugin_development_guide.md`](https://github.com/ccseer/Seer-Properties/blob/main/plugin_development_guide.md).

---

## 🔗 Reference Links

- **Official Documentation & AI Agent Prompt**: [https://1218.io/docs/seer/create-plugin.html#controls](https://1218.io/docs/seer/create-plugin.html#controls)
- **Control Plugins Repository**: [https://github.com/ccseer/Seer-Controls](https://github.com/ccseer/Seer-Controls)
- **Official Plugin Downloads**: [https://1218.io/docs/seer/download.html#controls](https://1218.io/docs/seer/download.html#controls)

---

## 🛠️ Control Plugin Architecture Overview

Control plugins add custom action buttons to the **left section of the bottom Control Bar** in the Seer preview window. They enable file-level external tool integrations, system dialogs, automation scripts, and clipboard operations.

### Execution Workflow

1. **Trigger**: When a file or folder is previewed, Seer matches its extension/type against installed control plugins. Matching plugins appear as buttons on the Control Bar.
2. **User Action**: The user clicks the control button.
3. **Launch**: Seer resolves the package-relative command, expands the placeholders, and starts the helper with `QProcess::startDetached`. The call returns immediately and the host keeps no process handle.
4. **Execution & UI**:
   - The helper performs its task (e.g. launches a terminal, copies file info to the clipboard, opens a Windows system dialog, or executes a background script).
   - The helper does **not** draw its own persistent custom window; if it opens a Windows system dialog, it uses the two-process UI handoff pattern described below.
5. **Completion & Error Reporting**:
   - **Success**: The operating system accepted the launch. This is the only outcome the host observes. It stays silent: no success toast, no exit-code check, no stdout or stderr capture, no timeout, and no cancellation of the helper's process tree. The helper may therefore keep running after the preview window is hidden or after Seer exits.
   - **Failure**: Only a launch-time failure is reported to the user: an empty or unresolvable command, a start refused by the operating system, a rejected argument, or a `${screenshot}` capture that could not be prepared. Seer shows the reason in an in-app toast and shakes the preview window, which stays open. Anything the helper writes to stderr after it has started is not seen by Seer.
   - **Close after success**: If `close_after_success` is `true`, Seer hides the preview window as soon as the launch succeeds, but only while the originating preview container is still visible and the previewed path has not changed.

### Two-Process UI Handoff (`shelluiworker.h`)

When a Control helper opens a system-owned dialog (such as Windows **Properties**, **Open With**, or **Share**), a single-process helper that returns immediately would destroy the dialog's owner/COM apartment, while a synchronous helper would hold diagnostics or launchers until the user closes the dialog. To keep the dialog alive cleanly:
1. The **launcher** process validates `--input`, creates a named readiness event (`CreateEventW`) and a named shared-memory reason buffer (`<event>-reason`), and spawns a detached copy of itself with `--ui-ready-event <name>`.
2. The **worker** process initializes COM/dialog state, opens the system dialog, pumps its Win32 message loop until the dialog/UI is visible, and signals the readiness event (or writes a failure reason into `<event>-reason` and exits non-zero).
3. As soon as readiness is signaled, the **launcher** exits `0` while the **worker** stays alive owning the dialog until the user dismisses it. See [`plugins/common/shelluiworker.h`](https://github.com/ccseer/Seer-Controls/blob/main/plugins/common/shelluiworker.h) in the `Seer-Controls` repository for the shared implementation (not part of the Windows SDK or `Seer-sdk`).

> [!IMPORTANT]
> **Script Execution and Runtimes:**
> - Canonical v1 manifests require `command` to resolve to a Windows executable (`.exe`, `.com`, `.bat`, or `.cmd`). Setting `"command": "my_control.ps1"` is **rejected at manifest load time** (automatic `.ps1` wrapping only applies to Legacy / `user_control_v1` records).
> - To run a PowerShell script in Canonical v1, set `"command": "powershell.exe"` with `"arguments": ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "my_control.ps1", ...]` and **do not** use `interpreter` (which prepends `entry` at `argv[1]` ahead of `-ExecutionPolicy`).
> - Use `interpreter: { "kind": "<name>", "entry": "<relative-script>" }` alongside `command` only for runtimes that take the script path as `argv[1]` (such as `python.exe` or `node.exe`).
> - When `command` is a `.cmd` or `.bat` script, the host rejects launch if `command`, `interpreter.entry`, or any argument contains shell metacharacters (`&`, `|`, `<`, `>`, `"`, `\r`, `\n`).
> - Prefer delivering a standalone `.exe` (e.g. compiled C++17 with static CRT) so end users do not need external runtimes.

> [!IMPORTANT]
> **Helpers own their own failure UI.** Because the host stops observing a Control helper once the launch succeeds, a helper that starts and then fails (a missing runtime, a denied operation, an empty result) must present that failure itself, for example in a system-owned `MessageBoxW`. Writing to stderr is useful for tests/diagnostics but reaches no Seer UI. In a Control manifest, `timeout_ms` and `success_exit_codes` are accepted but ignored by the host.

---

## 📄 Command-Line Placeholders & Matchers

### Command-Line Placeholders

| Placeholder | Description | Example |
| :--- | :--- | :--- |
| `${input_file}` | Absolute path of the previewed file or folder. | `C:\Users\Name\Desktop\report.pdf` |
| `${use_backslash}` | Optional standalone directive to format path separators using Windows backslashes (`\`). Stripped before launch. | `${use_backslash}` |
| `${seer_dir}` | Directory containing `Seer.exe`, expanded with forward slashes and a trailing separator (`C:/Program Files/Seer/`, or `C:\Program Files\Seer\` when `${use_backslash}` is present). Append the relative path directly. | `C:/Program Files/Seer/` |
| `${seer_exe}` | Absolute path to `Seer.exe`. | `C:\Program Files\Seer\Seer.exe` |
| `${7z}` | Absolute path to `7z.exe` bundled with Seer. | `C:\Program Files\Seer\plugins\7z.exe` |
| `${screenshot}` | Absolute path of a temporary PNG captured from the current view. Captured only when an argument uses this token; a failed or blocked capture prevents the launch and shows a toast. | `C:\...\screenshot\capture.png` |
| `${seerviewer_exe}` | Absolute path to `SeerViewer.exe`, for controls that present results in a standalone viewer window. | `C:\Program Files\Seer\SeerViewer.exe` |
| `${theme}` | Current Seer theme (`dark` or `light`). | `dark` |
| `${lang}` | Current UI language as a BCP-47 tag. | `zh-CN` |

> [!WARNING]
> A control helper receives the target path only. `${output_dir}`, `${output_file}`, and `${no_cache}` are **rejected** in a control manifest at load time, and `${use_backslash}` must be a standalone argument. A control that needs a scratch location must resolve one itself at runtime: its own executable directory first (`GetModuleFileNameW`), then `<temp>\SeerControlPlugins\<packageName>` (`GetTempPathW`).

### File Matcher Tokens in `extensions`

In addition to standard file extensions (e.g. `"png"`, `"zip"`), control plugins can match broad categories using special tokens:

| Token | Description |
| :--- | :--- |
| `${type_folder}` | Matches directories and folders. |
| `${type_file}` | Matches all files (including extensionless files). |
| `${type_all}` | Matches everything (files and folders). |
| `${type_pdf}` | Matches PDF documents. |
| `${type_image}` | Matches images supported by Seer's native image viewer. |
| `${type_media}` | Matches audio and video formats. |
| `${type_web}` | Matches HTML and Markdown web files. |
| `${type_text}` | Matches text, code, and config files. |
| `${type_none}` | Matches files outside the categories above (e.g. archives, executables). |

---

## 📋 `plugin.json` Schema Specification

Every Seer control plugin must place a strictly valid `plugin.json` in its root directory. **Comments (`//` or `/* */`) and trailing commas are strictly forbidden.**

### Field Definitions

| Field Name | Type | Presence | Description |
| :--- | :--- | :--- | :--- |
| `schema_version` | Integer | **Required** | Must be `1`. |
| `id` | String | **Required** | Unique reverse domain ID (e.g. `"io.1218.seer.terminal-here"`). |
| `name` | String | **Required** | Display name shown in tooltips and settings. |
| `description` | String | Optional | Concise description of the action. |
| `version` | String | **Required** | Semver string (e.g. `"1.0.0"`). |
| `appMinVersion` | String | **Required** | Three-segment minimum Seer version (e.g. `"4.8.0"`). |
| `backend` | String | **Required** | Must be `"process"`. |
| `capabilities` | Array | **Required** | Must contain `["control"]`. |
| `extensions` | Array | **Required** | Supported extensions (lowercase, no leading dot) or matcher tokens (e.g. `["${type_folder}"]`). |
| `command` | String | **Required** | Executable or script filename relative to the package root (or placed under `invocations.control`). |
| `arguments` | Array | **Required** | Array of CLI arguments (e.g. `["--input", "${input_file}"]`, or placed under `invocations.control`). |
| `interpreter` | Object | Optional | `{ "kind": "<runtime>", "entry": "<relative-path>" }`. `entry` must exist inside package root and is prepended before `arguments`. |
| `close_after_success` | Boolean | Optional | **Root-only**: if `true`, hides the preview window as soon as the detached launch succeeds (**Default: `true`**). Must sit at the manifest root (ignored with a warning if placed inside `invocations.control`). Only valid for Control. |
| `timeout_ms` | Integer | Optional | Ignored for Control. Still used by Preview/Property process invocations. |
| `success_exit_codes` | Array | Optional | Ignored for Control: the host never observes a Control helper's exit code. Still used by Preview/Property process invocations (default: `[0]`). |

> [!NOTE]
> Single-capability Control packages in `Seer-Controls` conventionally place `command` and `arguments` at top level, while `Seer-Properties` uses `"invocations": { "property": { ... } }`. The host accepts both forms for `command`, `arguments`, and `interpreter` (multi-capability manifests require `"invocations": { "control": { ... } }`), **except `close_after_success`, which is read only at the manifest root**.

---

## 📋 `plugin.json` Examples

### Example 1: Folder Action (`terminal-here`)
```json
{
  "schema_version": 1,
  "id": "io.1218.seer.terminal-here",
  "name": "Terminal Here",
  "description": "Opens a terminal window in the current folder.",
  "version": "1.1.0",
  "appMinVersion": "4.8.0",
  "backend": "process",
  "capabilities": [
    "control"
  ],
  "extensions": [
    "${type_folder}"
  ],
  "command": "terminal_here.exe",
  "arguments": [
    "--input",
    "${input_file}"
  ],
  "close_after_success": false,
  "timeout_ms": 150000,
  "success_exit_codes": [
    0
  ]
}
```

### Example 2: File Action (`explorer-open-with`)
```json
{
  "schema_version": 1,
  "id": "io.1218.seer.explorer-open-with",
  "name": "Open With",
  "description": "Opens the Windows Open With dialog for the current file.",
  "version": "1.2.0",
  "appMinVersion": "4.8.0",
  "backend": "process",
  "capabilities": [
    "control"
  ],
  "extensions": [
    "${type_file}"
  ],
  "command": "shellopenwith.exe",
  "arguments": [
    "--input",
    "${input_file}",
    "${use_backslash}"
  ],
  "close_after_success": false,
  "timeout_ms": 30000,
  "success_exit_codes": [
    0
  ]
}
```

> [!TIP]
> - The host default for `close_after_success` is `true` (hides the preview window after launch). Explicitly set `"close_after_success": false` when the user should stay in the preview window (e.g. opening a terminal, dialog, or copying to clipboard).
> - `timeout_ms` and `success_exit_codes` are included in the examples above solely to match the existing manifests in `Seer-Controls`; the host ignores both fields for Control actions.

---

## 💻 Minimal Runnable C++17 Helper Skeleton

The standalone `wWinMain` skeleton below is for external/standalone developers; packages inside `Seer-Controls` must use the shared `plugins/common/controlentry.h` entry point (`ControlEntry::run`) per `AGENTS.md`. Control helpers compile as GUI-subsystem Windows binaries (static CRT `/MT`, no flashing console window):

```cpp
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 2;

    std::wstring inputPath;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::wstring(argv[i]) == L"--input") inputPath = argv[++i];
    }
    LocalFree(argv);

    if (inputPath.empty() || GetFileAttributesW(inputPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(nullptr, L"Missing or invalid --input path.", L"My Control", MB_ICONERROR | MB_OK);
        return 1;
    }

    // Perform action (clipboard, ShellExecuteW, or ShellUiWorker::run for dialogs)...
    return 0;
}
```

---

## 🤖 AI Agent Delivery Requirements

When building a Control Plugin from a user requirement:

1. **Verify the Requirement**:
   - Check what trigger (file extensions or `${type_folder}`/`${type_file}`) is needed and confirm the exact behavior. If ambiguous, ask one clarifying question before writing code.
2. **Implement the Helper**:
   - Write clean, standalone code (C++17 with static CRT `/MT` and Win32 API, or standalone `.exe`/`.ps1`).
   - Return exit code `0` on success and non-zero on failure, with diagnostic details on `stderr` for tests.
   - Present any user-visible failure inside the helper (e.g. `MessageBoxW`). Avoid persistent custom windows; use `ShellUiWorker` for system dialogs.
3. **Provide `PACKAGE_README.md`**:
   - Include `PACKAGE_README.md`: one short paragraph describing what the control does, followed by an `## Options & Arguments` Markdown table (`Option`, `Values`, `Default`, `Purpose / Description`).
   - `seer_control_package_staging` stages and installs `PACKAGE_README.md` as `README.md` into the package ZIP, and manifest tests assert it exists and is non-empty.
   - State any external runtime in `PACKAGE_README.md` and bundle it (prefer a single self-contained `.exe`).
4. **Verify Locally**:
   - Parse `plugin.json` with strict JSON (`json.loads`); confirm no comments or trailing commas.
   - Confirm `command` matches the packaged binary/script filename **exactly** and `extensions` entries are lowercase without leading dots.
   - Run the helper in PowerShell with a real path. **Important**: GUI-subsystem (`wWinMain`) executables return control to PowerShell immediately without updating `$LASTEXITCODE`, so use `Start-Process -Wait -PassThru` (and quote the path inside `-ArgumentList` so paths with spaces are not split):
     ```powershell
     # GUI-subsystem executable helpers (wWinMain):
     $path = "C:\Path\To\Test File.ext"
     $proc = Start-Process -FilePath .\my_control.exe -ArgumentList "--input `"$path`"" -Wait -PassThru
     $proc.ExitCode  # Must be 0 (for two-process UI handoff, 0 means the worker signaled readiness)

     # PowerShell script helpers:
     powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\my_control.ps1 --input "$path"
     $LASTEXITCODE   # Must be 0
     ```
5. **Package into Flat ZIP**:
   - Refresh a clean staging directory (`dist/`) containing **only** `plugin.json`, the helper binary/script, `README.md` (staged from `PACKAGE_README.md`), and required runtime assets (never pack directly from a source or build directory).
   - Run `7z` from **inside** `dist/` with an absolute destination path and verify entries and hashes:
     ```powershell
     Push-Location dist
     7z a -tzip -mx=9 "C:\Output\my-control-plugin-1.0.0.zip" *
     # If 7z is unavailable, use PowerShell's highest Deflate level:
     # Compress-Archive -Path * -DestinationPath "C:\Output\my-control-plugin-1.0.0.zip" -CompressionLevel Optimal -Force
     Pop-Location
     7z l "C:\Output\my-control-plugin-1.0.0.zip"
     ```
   - Canonical v1 packages require a **flat** root (unlike Legacy Convert online-catalog archives). Never mix flat and nested entries — the host rejects archives with an ambiguous package root.
   - Verify by importing via **Seer Settings > Controls > +**.

---

## 📦 Optional Package Extras

- **Custom syntax highlighting (`syntax/*.xml`)**: Any Canonical v1 package may optionally include `syntax/*.xml` KSyntaxHighlighting definitions (`kateversion <= 6.30`, positive integer `priority`, non-empty `name`, whitespace-free `*.ext` patterns, max 512 KB per file). See [Highlighting Rules](https://1218.io/docs/seer/create-plugin.html#syntax-packages).
