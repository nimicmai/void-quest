@echo off
setlocal
set "HERE=%~dp0"
cd /d "%HERE%"

set "PY="
where py >nul 2>nul && set "PY=py -3"
if not defined PY where python >nul 2>nul && set "PY=python"
if not defined PY (
  echo Python 3 is not installed.
  echo Install it from https://www.python.org/downloads/ ^(tick "Add python.exe to PATH"^), then run this again.
  pause
  exit /b 1
)

if not exist ".venv\Scripts\python.exe" (
  echo First run: setting up the converter. This takes a minute.
  %PY% -m venv .venv || goto :fail
  ".venv\Scripts\python.exe" -m pip install --quiet --upgrade pip
  ".venv\Scripts\python.exe" -m pip install --quiet UnityPy numpy pyfqmr scipy || goto :fail
)

set "COUNT=0"
if "%~1"=="" (
  for %%F in ("%HERE%*.plat") do call :convert "%%~fF"
) else (
  for %%F in (%*) do call :convert "%%~fF"
)
if "%COUNT%"=="0" echo No .plat files found. Drag .plat files onto this file, or put them next to it.
echo.
echo Done. Upload the .qplat files with ModsBeforeFriday ^> Upload Files.
pause
exit /b 0

:convert
if /i not "%~x1"==".plat" (
  echo Skipping %~nx1 ^(not a .plat^)
  exit /b 0
)
echo.
"%HERE%.venv\Scripts\python.exe" "%HERE%plat2qplat.py" "%~1" "%~dpn1.qplat"
set /a COUNT+=1
exit /b 0

:fail
echo.
echo Setup failed. Check your internet connection and try again.
pause
exit /b 1
