@echo off
setlocal enabledelayedexpansion
rem On the Windows build VM: the installers and packages of a release, from the source in C:\src. windows.sh sends and runs it.
rem   windows-release.cmd arm64 or x64, the version, and "tests" or "-"
rem Unlike tools\windows-build\build.cmd it stops at the first fault, and C:\out\release-ARCH holds only what this run made.
set ARCH=%1
set VERSION=%2
set OUT=C:\out\release-%ARCH%
set B=C:\src\build\release-%ARCH%
rmdir /s /q %OUT% 2>nul
mkdir %OUT% || exit /b 1
set VCVARS=arm64
if %ARCH%==x64 set VCVARS=arm64_x64
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCVARS% || exit /b 1
set VCPKG_INSTALLATION_ROOT=C:\vcpkg
call C:\updraft-build\qt.cmd || exit /b 1
if %ARCH%==x64 set QT_ROOT_DIR=%QT_HOST_PATH%
if %ARCH%==x64 set WINDEPLOYQT=%QT_HOST_PATH%\bin\windeployqt.exe
set DOTNET_ROOT=C:\updraft-build\dotnet
if not exist C:\updraft-build\wix\wix.exe (echo WiX is missing: vm.sh tools gets it & exit /b 1)
if not exist C:\updraft-build\help\Updraft.chm (echo the help is missing: windows.sh sends it & exit /b 1)
cd /d C:\src
rem the one for old Windows: windows.sh sends its programs with the release for x64
set OLD=
if %ARCH%==x64 set OLD=C:/updraft-build/old-client
set TESTS=OFF
if "%3"=="tests" set TESTS=ON
cmake --preset ci -B %B% -DUPDRAFT_WINDOWS_SUPPORT=ON -DUPDRAFT_WINDOWS_INSTALLER=ON -DUPDRAFT_WIX=C:/updraft-build/wix/wix.exe -DUPDRAFT_BUILD_TESTS=%TESTS% "-DUPDRAFT_WINDEPLOYQT=%WINDEPLOYQT%" "-DUPDRAFT_OLD_WINDOWS_CLIENT=%OLD%" -DUPDRAFT_HELP_CHM=C:/updraft-build/help/Updraft.chm -DUPDRAFT_NEEDS_PLAIN_SETUP=ON -DUPDRAFT_PLAIN_SETUP=C:/updraft-build/plain/plain-setup.exe || exit /b 2
del /q %B%\Updraft*.msi 2>nul
rem everything first: the installers take all of our libraries, also those that no program asked for
cmake --build %B% || exit /b 3
cmake --build %B% --target updraft_windows_packages updraft_msi updraft_fleet_server_msi || exit /b 3
if defined OLD cmake --build %B% --target updraft_old_msi || exit /b 3
if defined OLD copy /y %B%\Updraft-%VERSION%-windows-2000-to-8.1.msi %OUT%\ || exit /b 4
for %%n in (Updraft UpdraftFleetServer) do copy /y %B%\%%n-%VERSION%-windows-%ARCH%.msi %OUT%\ || exit /b 4
copy /y %B%\installer\agent\agent.upkg %OUT%\updraft-%VERSION%-windows-%ARCH%.upkg || exit /b 4
copy /y %B%\installer\fleet\fleet.upkg %OUT%\updraft-fleet-%VERSION%-windows-%ARCH%.upkg || exit /b 4
copy /y %B%\installer\fleet_server\fleet_server.upkg %OUT%\updraft-fleet-server-%VERSION%-windows-%ARCH%.upkg || exit /b 4
rem for machines that Windows is installed on over the network (docs\windows.md): the files alone
tar -a -c -f %OUT%\updraft-agent-%VERSION%-windows-%ARCH%.zip -C %B%\installer\agent\payload\bin . || exit /b 4
if not "%3"=="tests" exit /b 0
set "PATH=%QT_ROOT_DIR%\bin;%PATH%"
set "QT_PLUGIN_PATH=%QT_ROOT_DIR%\plugins"
set QT_QPA_PLATFORM=offscreen
set QT_QPA_FONTDIR=C:\Windows\Fonts
ctest --test-dir %B% -j4 -E native --timeout 600 --output-on-failure || exit /b 6
exit /b 0
