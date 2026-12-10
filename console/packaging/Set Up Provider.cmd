@echo off
setlocal DisableDelayedExpansion
"%~dp0booktimer-console.exe" --setup-provider
if errorlevel 1 pause
