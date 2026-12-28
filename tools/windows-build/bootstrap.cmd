@echo off
rem Updraft's Windows build VM: the tools to build with (vm.sh tools). What is there already is left alone.
rem Visual Studio Build Tools 2022 (ARM64 and x64 C++, CMake, Ninja), Git, vcpkg, and Qt for arm64 with the x64 one, whose tools build it.
rem WiX 5 with .NET 8 makes the .msi files: later versions of WiX have a licence to accept or to pay for (docs/windows.md).
setlocal
set B=C:\updraft-build
set QT=6.8.3
mkdir %B% C:\out 2>nul
powershell -NoProfile -Command "Add-MpPreference -ExclusionPath C:\src,C:\vcpkg,C:\Qt,C:\updraft-build"
rem paths past 260 characters, for the programs that declare longPathAware (the package tests write 213-byte names)
reg add HKLM\SYSTEM\CurrentControlSet\Control\FileSystem /v LongPathsEnabled /t REG_DWORD /d 1 /f >nul

if exist "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" goto git
curl.exe -fsSL -o %B%\vs_BuildTools.exe https://aka.ms/vs/17/release/vs_BuildTools.exe || exit /b 1
start /wait "" %B%\vs_BuildTools.exe --quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.ARM64 --add Microsoft.VisualStudio.Component.VC.CMake.Project --includeRecommended
echo Build Tools: %errorlevel%

:git
if exist "C:\Program Files\Git\cmd\git.exe" goto vcpkg
curl.exe -fsSL -o %B%\git.exe https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.2/Git-2.56.1.2-arm64.exe || exit /b 1
start /wait "" %B%\git.exe /VERYSILENT /NORESTART /NOCANCEL /SP- /SUPPRESSMSGBOXES
echo Git: %errorlevel%

:vcpkg
if exist C:\vcpkg\vcpkg.exe goto qt
"C:\Program Files\Git\cmd\git.exe" clone --quiet https://github.com/microsoft/vcpkg C:\vcpkg || exit /b 1
call C:\vcpkg\bootstrap-vcpkg.bat -disableMetrics
echo vcpkg: %errorlevel%

:qt
if exist C:\Qt\%QT%\msvc2022_arm64\bin\qtpaths.exe goto wix
curl.exe -fsSL -o %B%\aqt.exe https://github.com/miurahr/aqtinstall/releases/latest/download/aqt_x64.exe || exit /b 1
%B%\aqt.exe install-qt -O C:\Qt windows desktop %QT% win64_msvc2022_64 -m qtwebsockets qthttpserver || exit /b 1
%B%\aqt.exe install-qt -O C:\Qt windows_arm64 desktop %QT% win64_msvc2022_arm64 -m qtwebsockets qthttpserver || %B%\aqt.exe install-qt -O C:\Qt windows desktop %QT% win64_msvc2022_arm64 -m qtwebsockets qthttpserver || exit /b 1
echo Qt: %errorlevel%

:wix
if exist %B%\wix\wix.exe goto done
set DOTNET_ROOT=%B%\dotnet
set DOTNET_CLI_TELEMETRY_OPTOUT=1
set DOTNET_GENERATE_ASPNET_CERTIFICATE=false
curl.exe -fsSL -o %B%\dotnet-install.ps1 https://dot.net/v1/dotnet-install.ps1 || exit /b 1
powershell -NoProfile -ExecutionPolicy Bypass -File %B%\dotnet-install.ps1 -Channel 8.0 -InstallDir %B%\dotnet || exit /b 1
%B%\dotnet\dotnet.exe tool install wix --tool-path %B%\wix --version 5.0.2 || exit /b 1
%B%\wix\wix.exe extension add --global WixToolset.UI.wixext/5.0.2 || exit /b 1
echo WiX: %errorlevel%

:done
(
echo set QT_ROOT_DIR=C:\Qt\%QT%\msvc2022_arm64
echo set QT_HOST_PATH=C:\Qt\%QT%\msvc2022_64
echo set WINDEPLOYQT=C:\updraft-build\windeployqt.cmd
) > %B%\qt.cmd
echo @C:\Qt\%QT%\msvc2022_arm64\bin\windeployqt.exe %%*> %B%\windeployqt.cmd
echo The tools are there.
exit /b 0
