@echo off
rem Builds ECM + KSyntaxHighlighting (unpacked by deps-windows.ps1 -Step kf6) into C:\kf6.
rem   build-kf6.cmd <version, e.g. 6.13>
rem SPDX-License-Identifier: MPL-2.0
setlocal
set "V=%~1"
if "%MIDDEN_QT%"=="" set "MIDDEN_QT=C:\Qt\6.8.3\msvc2022_64"
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%MIDDEN_QT%\bin;C:\strawberry\perl\bin;%PATH%"
set "D=C:\midden-deps"
cmake -S %D%\extra-cmake-modules-%V%.0 -B %D%\b-ecm -G Ninja -DCMAKE_INSTALL_PREFIX=C:\kf6 -DBUILD_TESTING=OFF -DBUILD_DOC=OFF || exit /b 1
cmake --build %D%\b-ecm --target install || exit /b 1
cmake -S %D%\syntax-highlighting-%V%.0 -B %D%\b-ksh -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=C:\kf6 ^
  -DCMAKE_PREFIX_PATH="C:\kf6;%MIDDEN_QT%" -DBUILD_TESTING=OFF -DBUILD_QCH=OFF -DKSYNTAXHIGHLIGHTING_USE_GUI=ON || exit /b 1
cmake --build %D%\b-ksh --target install || exit /b 1
echo KF6 OK
