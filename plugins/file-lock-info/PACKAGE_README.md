# Who Is Locking This File? Control

Inspects which applications, background services, or system processes are currently holding or locking the selected file, and can forcibly close them on request.

## Options & Arguments

| Option | Values | Default | Purpose / Description |
|---|---|---|---|
| `--input <file>` | an existing regular file | required | The file to inspect. Populated automatically by Seer via `${input_file}`. |
| `--admin` | flag | absent | Query and shut down with administrator rights via Windows UAC consent prompt for privileged or other-user processes. |

The report has two buttons: OK only closes it without changing anything; Kill All Processes (disabled when no application is reported) uses the Windows Restart Manager to forcibly close every application and service holding the file, which may discard unsaved work. Critical and protected processes may remain, and services may be restarted by the system. The shutdown can take up to about 30 seconds, and no window is shown until it finishes.
