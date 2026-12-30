@echo off
setlocal
cd /d "%~dp0"
"%~dp0ui_order_tests.exe" --inmemory -platform offscreen
set "rc=%ERRORLEVEL%"
echo.
echo exit_code=%rc%
pause
exit /b %rc%
