@echo off
rem GX-01 launcher: serves this folder on http://localhost:8137 (no caching) and opens it in your browser.
rem Close the minimised "GX-01 server" window to stop it. If one is already running, it is reused.
cd /d "%~dp0"
where python >nul 2>nul && (set "PY=python") || (set "PY=py")
netstat -ano | findstr /r /c:"127.0.0.1:8137 .*LISTENING" >nul || start "GX-01 server" /min %PY% serve.py
timeout /t 1 /nobreak >nul
start "" http://localhost:8137/
