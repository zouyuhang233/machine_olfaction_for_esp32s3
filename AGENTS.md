# Agent Instructions - Windows Shell Rules

This repository runs on Windows. These rules are mandatory for every agent and every future session.

## Default shell

- Use PowerShell for all file inspection, search, Git, Python, and one-off commands.
- In `functions.exec_command`, pass `shell: "powershell"`.
- Do not use `cmd`, `bash`, WSL, or `cmd.exe /c` for read-only inspection.
- Do not mix PowerShell cmdlets with `cmd.exe`.

PowerShell-native commands include `Get-ChildItem`, `Get-Content`, `Select-String`, `Select-Object`, `[Convert]::ToInt64(...)`, and PowerShell here-strings.

Never pass those through `cmd.exe`, because `cmd.exe` will treat them as unknown programs.

## Forbidden patterns

These are invalid in this repository unless a batch file genuinely requires them:

```text
cmd.exe /c "Get-Content ... | Select-Object ..."
cmd.exe /c "[Convert]::ToInt64(...)"
cmd.exe /c "@' ... '@"
cmd /c "powershell syntax here"
```

If a command must call a PowerShell script, call it directly:

```powershell
& .\tools\idf.ps1 -Action build
```

If a batch file truly must run, isolate it in one `cmd.exe /d /s /c` call and do not mix PowerShell syntax inside that string.

## Expected nonzero exit codes

Some tools use nonzero exit codes for normal findings:

- `git diff --check` returns 1 or 2 when whitespace issues exist.
- `rg` returns 1 when no match is found.

Use the repository wrapper for whitespace checks:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\check-diff.ps1
```

The wrapper exits 0 for whitespace findings and only fails on a real Git fatal error. Do not retry the same command under a different shell just to hide the exit code.

## ESP-IDF build and flash

Use the repository wrapper instead of copy-pasting the long `cmd /c` command:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\idf.ps1 -Action build
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\idf.ps1 -Action flash -Port COM12
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\idf.ps1 -Action monitor -Port COM12
```

The wrapper is the only place allowed to contain the batch-environment setup.

## Verification rule

After a failed command, inspect the actual error first. A failed exploratory command is not a project failure. Final status must be based on a successful build/test or an explicitly reported blocker.
