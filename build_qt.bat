@echo off
setlocal enabledelayedexpansion
chcp 65001 >nul

REM Auto-detect MSYS2 installation (MSYS2_DIR env var -> D:\msys64 -> C:\msys64)
if defined MSYS2_DIR if exist "%MSYS2_DIR%\ucrt64\bin\cmake.exe" goto :found_msys2
if exist "D:\msys64\ucrt64\bin\cmake.exe" (
    set "MSYS2_DIR=D:\msys64"
    goto :found_msys2
)
if exist "C:\msys64\ucrt64\bin\cmake.exe" (
    set "MSYS2_DIR=C:\msys64"
    goto :found_msys2
)

echo [ERROR] Could not find MSYS2 UCRT64 toolchain (cmake.exe).
echo         Please install MSYS2 + UCRT64 Qt6 packages, or set MSYS2_DIR=^<your-msys64-path^>.
exit /b 1

:found_msys2
echo [PianoStudio Qt6] Using MSYS2 at: %MSYS2_DIR%
set "PATH=%MSYS2_DIR%\ucrt64\bin;%PATH%"

echo [PianoStudio Qt6] Configuring CMake + Ninja...
cmake -S . -B build_qt -G Ninja -DCMAKE_BUILD_TYPE=Release -DQT_NO_PRIVATE_MODULE_WARNING=ON
if %errorlevel% neq 0 exit /b %errorlevel%

echo [PianoStudio Qt6] Building PianoStudio.exe + ElaWidgetTools...
cmake --build build_qt --parallel
if %errorlevel% neq 0 exit /b %errorlevel%

echo [PianoStudio Qt6] Deploying Qt6 and UCRT64 runtime DLLs to dist_qt...
windeployqt6 --no-translations --no-opengl-sw dist_qt\PianoStudio.exe
if %errorlevel% neq 0 exit /b %errorlevel%

"%MSYS2_DIR%\usr\bin\bash.exe" -c "export PATH=/ucrt64/bin:/usr/bin; ldd dist_qt/PianoStudio.exe | awk '/\/ucrt64\/bin\//{print $3}' | xargs -r -I{} cp -u '{}' dist_qt/"
if %errorlevel% neq 0 exit /b %errorlevel%

echo [OK] Build and deploy complete: dist_qt\PianoStudio.exe
endlocal
