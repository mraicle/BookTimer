@echo off
setlocal
"%~dp0booktimer-launcher.exe"
set "booktimer_result=%errorlevel%"
if not "%booktimer_result%"=="0" pause
exit /b %booktimer_result%
