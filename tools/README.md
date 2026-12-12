# 开发脚本

## ESP-IDF

在项目根目录运行：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\idf.ps1 -Action build
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\idf.ps1 -Action flash -Port COM12
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\idf.ps1 -Action monitor -Port COM12
```

支持 `build`、`flash`、`monitor`、`clean`、`fullclean`。

## Git whitespace check

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\check-diff.ps1
```

`git diff --check` 查到尾随空格时会返回 1 或 2；该脚本把这类“发现问题”视为非致命并返回 0，只在 Git 真正报错时失败。

## Shell 规则

Windows 上统一使用 PowerShell，不要把 `Get-Content`、`Select-Object`、`[Convert]` 或 PowerShell here-string 放进 `cmd.exe /c`。完整规则见仓库根目录 `AGENTS.md`。
