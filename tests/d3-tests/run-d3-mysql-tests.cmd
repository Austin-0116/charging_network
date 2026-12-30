@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"
"%~dp0charging_data_d3_mysql_tests.exe" "%~dp0config\tariff.json"
set "rc=%ERRORLEVEL%"
echo.
echo exit_code=%rc%
pause
exit /b %rc%
