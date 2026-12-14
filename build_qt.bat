@echo off
setlocal enabledelayedexpansion
chcp 65001 >nul

REM Supports both MSVC (when run in VS Developer Prompt or with "build_qt.bat msvc")
REM and MSYS2 UCRT64 (auto-detected via MSYS2_DIR -> D:\msys64 -> C:\msys64).

set "USE_MSVC=0"
if /I "%~1"=="msvc" set "USE_MSVC=1"
if "%USE_MSVC%"=="0" (
    where cl.exe >nul 2>nul
    if !errorlevel! equ 0 (
        if defined QT6_DIR set "USE_MSVC=1"
    )
)

if "%USE_MSVC%"=="1" goto :build_msvc

REM Auto-detect MSYS2 UCRT64 installation
if defined MSYS2_DIR if exist "%MSYS2_DIR%\ucrt64\bin\cmake.exe" goto :found_msys2
if exist "D:\msys64\ucrt64\bin\cmake.exe" (
    set "MSYS2_DIR=D:\msys64"
    goto :found_msys2
)
if exist "C:\msys64\ucrt64\bin\cmake.exe" (
    set "MSYS2_DIR=C:\msys64"
    goto :found_msys2
)

echo [ERROR] Could not find MSYS2 UCRT64 toolchain (cmake.exe) or MSVC + QT6_DIR.
echo         Install MSYS2 UCRT64 Qt6 packages, set MSYS2_DIR, or run from VS Developer Prompt with QT6_DIR set.
exit /b 1

:found_msys2
echo [PianoStudio] Using MSYS2 UCRT64 at: %MSYS2_DIR%
set "PATH=%MSYS2_DIR%\ucrt64\bin;%PATH%"

echo [PianoStudio] Configuring CMake + Ninja (MSYS2 UCRT64)...
cmake -S . -B build_qt -G Ninja -DCMAKE_BUILD_TYPE=Release
if %errorlevel% neq 0 exit /b %errorlevel%

echo [PianoStudio] Building PianoStudio.exe + Core Tests...
cmake --build build_qt --parallel
if %errorlevel% neq 0 exit /b %errorlevel%

echo [PianoStudio] Running CTest unit test suite...
ctest --test-dir build_qt --output-on-failure
if %errorlevel% neq 0 exit /b %errorlevel%

echo [PianoStudio] Deploying Qt6 and UCRT64 runtime DLLs to dist_qt...
windeployqt6 --no-translations --no-opengl-sw dist_qt\PianoStudio.exe
if %errorlevel% neq 0 exit /b %errorlevel%

"%MSYS2_DIR%\usr\bin\bash.exe" -c "export PATH=/ucrt64/bin:/usr/bin; ldd dist_qt/PianoStudio.exe | awk '/\/ucrt64\/bin\//{print $3}' | xargs -r -I{} cp -u '{}' dist_qt/"
if %errorlevel% neq 0 exit /b %errorlevel%

echo [OK] MSYS2 build, tests, and deploy complete: dist_qt\PianoStudio.exe
endlocal
exit /b 0

:build_msvc
echo [PianoStudio] Configuring CMake + Ninja (MSVC)...
cmake -S . -B build_msvc -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="%QT6_DIR%"
if %errorlevel% neq 0 exit /b %errorlevel%

echo [PianoStudio] Building PianoStudio.exe + Core Tests (MSVC)...
cmake --build build_msvc --parallel
if %errorlevel% neq 0 exit /b %errorlevel%

echo [PianoStudio] Running CTest unit test suite (MSVC)...
ctest --test-dir build_msvc --output-on-failure
if %errorlevel% neq 0 exit /b %errorlevel%

echo [PianoStudio] Deploying Qt6 runtime DLLs (MSVC)...
windeployqt --no-translations --no-opengl-sw dist_qt\PianoStudio.exe
if %errorlevel% neq 0 exit /b %errorlevel%

echo [OK] MSVC build, tests, and deploy complete: dist_qt\PianoStudio.exe
endlocal
