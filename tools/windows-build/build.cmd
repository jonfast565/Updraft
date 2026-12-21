@echo off
rem One build of the source watch.cmd copied to C:\src: the ci preset with the Windows backends,
rem the agent's zip (updraftd, updraftctl and their DLLs, and the tray app when Qt is there) on O:\, then everything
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
  call "%WINDEPLOYQT%" --release --no-translations --no-compiler-runtime --dir %Z% %Z%\updraft.exe || exit /b 6
)
del /q O:\updraft-agent-windows-arm64.zip 2>nul
tar -a -c -f O:\updraft-agent-windows-arm64.zip -C %Z% *
echo %date% %time% packaged
cmake --build --preset ci -- -k 0
echo build: %errorlevel%
rem the Qt suites and the programs they start find Qt's DLLs and plugins (build\ci\bin has a copy of Qt's DLLs
rem but not its plugins), and run without a desktop
if defined QT_ROOT_DIR set "PATH=%QT_ROOT_DIR%\bin;%PATH%"
if defined QT_ROOT_DIR set "QT_PLUGIN_PATH=%QT_ROOT_DIR%\plugins"
set QT_QPA_PLATFORM=offscreen
ctest --preset ci -E native --timeout 600
echo ctest: %errorlevel%
exit /b 0
