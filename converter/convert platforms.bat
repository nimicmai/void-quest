@echo off
setlocal
set "HERE=%~dp0"
cd /d "%HERE%"
set "PACKAGES=UnityPy==1.25.4 numpy==2.5.3 scipy==1.18.1 pyfqmr==0.5.0"

set "PY="
py -3 --version >nul 2>nul && set "PY=py -3"
if not defined PY python --version >nul 2>nul && set "PY=python"
if not defined PY (
  echo Python 3 is not installed.
  echo Install it from https://www.python.org/downloads/ ^(tick "Add python.exe to PATH"^), then run this again.
  pause
  exit /b 1
)

if not exist ".venv\ready" (
  echo First run: setting up the converter. This takes a minute or two.
  call :setup || goto :fail
  echo ok> ".venv\ready"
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

:setup
if exist ".venv" rmdir /s /q ".venv"
if exist ".tools" rmdir /s /q ".tools"
%PY% -m venv .tools || goto :plain
".tools\Scripts\python.exe" -m pip install --quiet uv || goto :plain
".tools\Scripts\python.exe" -m uv venv --quiet --python 3.13 .venv || goto :plain
".tools\Scripts\python.exe" -m uv pip install --quiet --python ".venv\Scripts\python.exe" %PACKAGES% || goto :plain
exit /b 0

:plain
echo uv setup didn't work, trying plain pip with your Python instead.
if exist ".venv" rmdir /s /q ".venv"
%PY% -m venv .venv || exit /b 1
".venv\Scripts\python.exe" -m pip install --quiet --upgrade pip
".venv\Scripts\python.exe" -m pip install --quiet %PACKAGES% || exit /b 1
exit /b 0

:fail
if exist ".venv" rmdir /s /q ".venv"
echo.
echo Setup failed. Check your internet connection and run it again.
echo If it keeps failing, screenshot the error above and send it over.
pause
exit /b 1
