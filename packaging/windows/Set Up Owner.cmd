@echo off
setlocal
echo Create the first Owner for this copy of BookTimer.
echo Enter the password when prompted. Windows will hide it while you type.
echo.
"%~dp0booktimer-launcher.exe" provision-owner
set "booktimer_result=%errorlevel%"
if "%booktimer_result%"=="0" echo Run Start BookTimer.cmd to open the sign-in page.
pause
exit /b %booktimer_result%
