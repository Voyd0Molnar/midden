@echo off
rem Builds and tests MIDDEN on Windows with MSVC (VS 2022 Build Tools), Qt 6.8 and vcpkg.
rem Sources are copied to a local folder first: CMake and Ninja do not work from a UNC share.
rem   MIDDEN_QT      Qt prefix        (default C:\Qt\6.8.3\msvc2022_64)
rem   MIDDEN_VCPKG   vcpkg root       (default C:\vcpkg)
rem   MIDDEN_KF6     KF6 prefix       (default C:\kf6: ECM + KSyntaxHighlighting)
rem SPDX-License-Identifier: MPL-2.0
setlocal
if "%MIDDEN_QT%"=="" set "MIDDEN_QT=C:\Qt\6.8.3\msvc2022_64"
if "%MIDDEN_VCPKG%"=="" set "MIDDEN_VCPKG=C:\vcpkg"
if "%MIDDEN_KF6%"=="" set "MIDDEN_KF6=C:\kf6"
set "SRC=%LOCALAPPDATA%\midden-ci-src"
set "BUILD=%LOCALAPPDATA%\midden-ci"
set "STAGE=%LOCALAPPDATA%\midden-ci-dist"

for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set "VS=%%i"
if not defined VS ( echo No Visual Studio found & exit /b 1 )
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

del "%TEMP%\midden-copied.txt" 2>nul
robocopy "%~dp0..\.." "%SRC%" /mir /njh /njs /ndl /nc /ns /np /fp /xd .git build .midden /unilog:"%TEMP%\midden-copied.txt" >nul
if errorlevel 8 ( echo robocopy failed & exit /b 1 )
rem Copied files keep the time they had on the share, which a clock that runs ahead (a VM's)
rem makes older than the last build: given the time of now, so that Ninja builds them again.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0touch-copied.ps1" -Log "%TEMP%\midden-copied.txt" -From "%~dp0..\.." -To "%SRC%"

set "PATH=%MIDDEN_QT%\bin;%MIDDEN_KF6%\bin;%MIDDEN_VCPKG%\installed\x64-windows\bin;%PATH%"
cmake -S "%SRC%" -B "%BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_TOOLCHAIN_FILE="%MIDDEN_VCPKG%\scripts\buildsystems\vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows ^
  -DCMAKE_PREFIX_PATH="%MIDDEN_QT%;%MIDDEN_KF6%" -DCMAKE_INSTALL_PREFIX="%STAGE%" || exit /b 1
cmake --build "%BUILD%" || exit /b 1
set "QT_QPA_PLATFORM=offscreen"
set "MIDDEN_MUTE=1"
rem The offscreen platform has no font list of its own on Windows: the system fonts.
set "QT_QPA_FONTDIR=%WINDIR%\Fonts"
ctest --test-dir "%BUILD%" --output-on-failure --timeout 600
set "TESTS=%ERRORLEVEL%"
rem A folder that runs with no Qt on PATH: windeployqt through Qt's deploy script.
if exist "%STAGE%" rmdir /s /q "%STAGE%"
cmake --install "%BUILD%" || exit /b 1
rem The installed program on its own (no Qt, KF6 or vcpkg on PATH) draws its window: a missing
rem DLL fails here instead of on a user's computer.
set "PATH=%SystemRoot%\system32;%SystemRoot%;%SystemRoot%\System32\WindowsPowerShell\v1.0"
del "%TEMP%\midden-smoke.png" 2>nul
rem Not /wait: a missing DLL shows a dialog that never closes on its own.
rem The real windows platform: windeployqt ships only that one.
set "QT_QPA_PLATFORM="
start "" "%STAGE%\bin\midden.exe" --screenshot "%TEMP%\midden-smoke.png"
timeout /t 30 /nobreak >nul
taskkill /f /im midden.exe >nul 2>&1
if exist "%TEMP%\midden-smoke.png" ( echo SMOKE OK ) else ( echo SMOKE FAILED & set "TESTS=9" )
echo TESTS EXIT %TESTS%
exit /b %TESTS%
