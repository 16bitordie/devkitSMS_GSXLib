@echo off
rem Build all the devkitSMS examples - Windows launcher for build_all.sh.
rem
rem The script rebuilds the libraries (SMSlib, PSGlib, GSLib, GSXLib) from
rem source with your local SDCC first, then builds every example against
rem them. Requirements: SDCC (with ihx2sms) and mingw32-make in PATH,
rem Python for the examples that convert assets at build time.
rem
rem It runs the .sh through Git Bash, which every Git for Windows install
rem provides (plain "bash" is avoided on purpose: on some systems it
rem resolves to WSL, where SDCC is not installed).

setlocal
cd /d "%~dp0"

if exist "%ProgramFiles%\Git\bin\bash.exe" (
  "%ProgramFiles%\Git\bin\bash.exe" ./build_all.sh %*
  exit /b %errorlevel%
)
if exist "%ProgramFiles(x86)%\Git\bin\bash.exe" (
  "%ProgramFiles(x86)%\Git\bin\bash.exe" ./build_all.sh %*
  exit /b %errorlevel%
)

echo error: Git Bash not found - run ./build_all.sh from a Git Bash shell instead
exit /b 1
