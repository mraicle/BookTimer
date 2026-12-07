@echo off
setlocal
"%~dp0booktimer-launcher.exe" maintenance
set "booktimer_result=%errorlevel%"
pause
exit /b %booktimer_result%
