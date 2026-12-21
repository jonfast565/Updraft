@echo off
rem Updraft's Windows build VM, first logon: the build tools, then a task that builds whenever the Mac asks.
rem   bootstrap.cmd HOST PORT USER PASSWORD   (the lab share: \\HOST\src read-only, \\HOST\out writable; PORT 445 or another)
rem Installs Visual Studio Build Tools 2022 (ARM64 and x64 C++, CMake, Ninja), Git and vcpkg. Lab use only: the share's
rem password is kept in C:\updraft-build\env.cmd, readable by Administrators and SYSTEM.
setlocal
set B=C:\updraft-build
mkdir %B% 2>nul
(
echo set SHARE_HOST=%1
echo set SHARE_PORT=%2
echo set SHARE_USER=%3
echo set SHARE_PASS=%4
) > %B%\env.cmd
icacls %B% /inheritance:r /grant:r Administrators:(OI)(CI)F SYSTEM:(OI)(CI)F >nul
copy /y "%~dp0watch.cmd" %B%\ >nul
call :main > %B%\bootstrap.log 2>&1
exit /b 0

:main
echo %date% %time% bootstrap
powershell -NoProfile -Command "Add-MpPreference -ExclusionPath C:\src,C:\vcpkg,C:\updraft-build" 
rem paths past 260 characters, for the programs that declare longPathAware (the package tests write 213-byte names)
reg add HKLM\SYSTEM\CurrentControlSet\Control\FileSystem /v LongPathsEnabled /t REG_DWORD /d 1 /f
curl.exe -fsSL -o %B%\vs_BuildTools.exe https://aka.ms/vs/17/release/vs_BuildTools.exe || exit /b 1
%B%\vs_BuildTools.exe --quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.ARM64 ^
  --add Microsoft.VisualStudio.Component.VC.CMake.Project --includeRecommended
echo vs_BuildTools: %errorlevel%
curl.exe -fsSL -o %B%\git.exe https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.2/Git-2.56.1.2-arm64.exe || exit /b 1
%B%\git.exe /VERYSILENT /NORESTART /NOCANCEL /SP- /SUPPRESSMSGBOXES
echo git: %errorlevel%
"C:\Program Files\Git\cmd\git.exe" clone --quiet https://github.com/microsoft/vcpkg C:\vcpkg && call C:\vcpkg\bootstrap-vcpkg.bat -disableMetrics
echo vcpkg: %errorlevel%
schtasks /create /f /tn UpdraftBuild /sc onstart /ru SYSTEM /rl HIGHEST /tr "cmd /c %B%\watch.cmd" >nul
schtasks /run /tn UpdraftBuild
echo %date% %time% bootstrap done
exit /b 0
