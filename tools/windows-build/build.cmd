@echo off
setlocal enabledelayedexpansion
mkdir C:\out 2>nul
rem One build of the source that vm.sh copied to C:\src: the ci preset with the Windows backends,
rem the agent's zip (updraftd, updraftctl and their DLLs, and the tray app when Qt is there) on C:\out\, then everything
rem else and the test suites. C:\updraft-build\qt.cmd, written when Qt was installed, sets QT_ROOT_DIR, QT_HOST_PATH and
rem WINDEPLOYQT (an .exe or a .cmd wrapper, hence call).
echo %date% %time% build
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" arm64 || exit /b 1
set VCPKG_INSTALLATION_ROOT=C:\vcpkg
set QT_ROOT_DIR=
set WINDEPLOYQT=
if exist C:\updraft-build\qt.cmd call C:\updraft-build\qt.cmd
cd /d C:\src
cmake --preset ci -DUPDRAFT_WINDOWS_SUPPORT=ON || exit /b 2
cmake --build --preset ci --target updraftd updraftctl || exit /b 3
echo %date% %time% agent built
rem the tray app before anything is copied, so its updraft_*.dll files are this build's
if defined QT_ROOT_DIR cmake --build --preset ci --target updraft || exit /b 5
set Z=%TEMP%\updraft-agent
rmdir /s /q %Z% 2>nul
mkdir %Z%
rem every executable and DLL, vcpkg's included, is in build\ci\bin on Windows
copy /y build\ci\bin\updraftd.exe %Z%\ >nul
copy /y build\ci\bin\updraftctl.exe %Z%\ >nul
copy /y build\ci\bin\*.dll %Z%\ >nul
if not exist %Z%\msvcp140.dll (echo the MSVC runtime is not beside updraftd.exe & exit /b 4)
if defined QT_ROOT_DIR (
  copy /y build\ci\bin\updraft.exe %Z%\ >nul
  cmake -DBIN=%Z% -DAPP=updraft.exe -P cmake\DeployQt.cmake -- cmd /c "%WINDEPLOYQT%" --release --no-translations --no-compiler-runtime || exit /b 6
)
del /q C:\out\updraft-agent-windows-arm64.zip 2>nul
tar -a -c -f C:\out\updraft-agent-windows-arm64.zip -C %Z% *
echo %date% %time% packaged
cmake --build --preset ci -- -k 0
echo build: %errorlevel%
rem the installers for the agent, the console and the server, when Qt is there: the .exe files always, the .msi files when
rem C:\updraft-build\wix\wix.exe is (see bootstrap.cmd); both copied to C:\out\
if defined QT_ROOT_DIR (
  set "DOTNET_ROOT=C:\updraft-build\dotnet"
  cmake --preset ci -DUPDRAFT_WINDOWS_SUPPORT=ON -DUPDRAFT_WINDOWS_INSTALLER=ON -DUPDRAFT_WIX=C:/updraft-build/wix/wix.exe "-DUPDRAFT_WINDEPLOYQT=%WINDEPLOYQT%" >nul
  cmake --build --preset ci --target updraft_windows_installer updraft_fleet_installer updraft_fleet_server_installer
  echo installers: !errorlevel!
  if exist C:\updraft-build\wix\wix.exe cmake --build --preset ci --target updraft_agent_msi updraft_fleet_msi updraft_fleet_server_msi
  if exist C:\updraft-build\wix\wix.exe echo msi: !errorlevel!
  copy /y build\ci\Updraft*Setup-*.exe C:\out\ >nul 2>&1
  copy /y build\ci\Updraft*.msi C:\out\ >nul 2>&1
)
rem the Qt suites and the programs they start find Qt's DLLs and plugins (build\ci\bin has a copy of Qt's DLLs
rem but not its plugins), and run without a desktop
if defined QT_ROOT_DIR set "PATH=%QT_ROOT_DIR%\bin;%PATH%"
if defined QT_ROOT_DIR set "QT_PLUGIN_PATH=%QT_ROOT_DIR%\plugins"
set QT_QPA_PLATFORM=offscreen
rem without a desktop Qt looks for fonts beside itself, and has none
set QT_QPA_FONTDIR=C:\Windows\Fonts
ctest --preset ci -j4 -E native --timeout 600
set RESULT=%errorlevel%
echo ctest: %RESULT%
exit /b %RESULT%
