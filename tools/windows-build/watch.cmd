@echo off
rem Runs as SYSTEM: maps the shares; for each new number the Mac writes to \\HOST\out\request.txt it copies the
rem source to C:\src and runs that copy's build.cmd.
rem The log goes to \\HOST\out\build-N.log, then done-N.txt says it finished.
setlocal enabledelayedexpansion
call C:\updraft-build\env.cmd
set PORTARG=
if not "%SHARE_PORT%"=="445" set PORTARG=/TCPPORT:%SHARE_PORT%
set LAST=
:loop
if not exist S:\ net use S: \\%SHARE_HOST%\src /user:%SHARE_USER% %SHARE_PASS% %PORTARG% /persistent:no >nul 2>&1
if not exist O:\ net use O: \\%SHARE_HOST%\out /user:%SHARE_USER% %SHARE_PASS% %PORTARG% /persistent:no >nul 2>&1
if exist O:\request.txt (
  set /p REQ=<O:\request.txt
  if not "!REQ!"=="!LAST!" (
    copy /y C:\updraft-build\bootstrap.log O:\bootstrap.log >nul 2>&1
    robocopy S:\ C:\src /MIR /XD .git build /NFL /NDL /NJH /NP /R:1 /W:1 >nul
    rem a child cmd, so vcvarsall's PATH does not grow with each build
    cmd /c C:\src\tools\windows-build\build.cmd > O:\build-!REQ!.log 2>&1
    echo !errorlevel! > O:\done-!REQ!.txt
    set LAST=!REQ!
  )
)
ping -n 16 127.0.0.1 >nul
goto loop
