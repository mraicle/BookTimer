@echo off
setlocal DisableDelayedExpansion
echo Start a fresh fictional demo. Normal data and earlier demo runs stay separate.
set "run=demo-%RANDOM%-%RANDOM%-%RANDOM%-%RANDOM%"
"%~dp0booktimer-console.exe" --prepare-demo "%run%"
if errorlevel 1 (
    echo Demo setup failed. Check that the extracted folder is writable and try again.
    pause
    exit /b 1
)
start "BookTimer Demo - Provider" "%~dp0booktimer-console.exe" --open-demo "%run%"
if errorlevel 1 goto launch_failed
start "BookTimer Demo - Student" "%~dp0booktimer-console.exe" --open-demo "%run%"
if errorlevel 1 goto launch_failed
echo.
echo Keep this window available while you sign in. You can reopen the same run using its ID.
pause
exit /b 0

:launch_failed
echo A demo window could not open. Reopen this run with the command shown above.
pause
exit /b 1
