@echo off
setlocal
cd /d "%~dp0"
where node >nul 2>nul
if errorlevel 1 (
  echo 未找到 node，请安装 Node.js，或改用：python -m http.server 5173 --bind 127.0.0.1
  pause
  exit /b 1
)
start "" http://127.0.0.1:5173/
node server.mjs %*
