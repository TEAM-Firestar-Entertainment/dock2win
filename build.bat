@echo off
setlocal EnableExtensions
cd /d "%~dp0"

set "ACTION=%~1"

if /i "%ACTION%"=="clean" (
    if exist build rmdir /s /q build
    echo Build folder deleted.
    goto :eof
)

if not defined QT_DIR (
    for /d %%D in ("C:\Qt\6.*") do if exist "%%~D\mingw_64\bin\Qt6Core.dll" set "QT_DIR=%%~D\mingw_64"
)
if not defined QT_DIR goto :noqt
if not exist "%QT_DIR%\bin\Qt6Core.dll" goto :noqt

if not defined MINGW_DIR (
    for /d %%D in ("C:\Qt\Tools\mingw*_64") do if exist "%%~D\bin\g++.exe" set "MINGW_DIR=%%~D"
)
if not defined MINGW_DIR goto :nomingw
if not exist "%MINGW_DIR%\bin\g++.exe" goto :nomingw

set "TOOLS_PATH="
if exist "C:\Program Files\CMake\bin\cmake.exe" set "TOOLS_PATH=C:\Program Files\CMake\bin;"
if exist "C:\Qt\Tools\CMake_64\bin\cmake.exe" set "TOOLS_PATH=C:\Qt\Tools\CMake_64\bin;"
if exist "C:\Qt\Tools\Ninja\ninja.exe" set "TOOLS_PATH=%TOOLS_PATH%C:\Qt\Tools\Ninja;"

set "PATH=%TOOLS_PATH%%MINGW_DIR%\bin;%QT_DIR%\bin;%PATH%"

where cmake >nul 2>nul
if errorlevel 1 goto :nocmake
where ninja >nul 2>nul
if errorlevel 1 goto :noninja

echo.
echo  Qt     : %QT_DIR%
echo  MinGW  : %MINGW_DIR%
for /f "delims=" %%C in ('where cmake') do if not defined CMAKE_SHOWN (set "CMAKE_SHOWN=1" & echo  CMake  : %%C)
echo.

tasklist /fi "imagename eq Dock2Win.exe" 2>nul | find /i "Dock2Win.exe" >nul
if not errorlevel 1 (
    echo Closing the running Dock2Win ^(Windows' own taskbar comes back^)...
    taskkill /f /im Dock2Win.exe >nul 2>nul
    timeout /t 2 /nobreak >nul
)

set "QT_FWD=%QT_DIR:\=/%"
set "MINGW_FWD=%MINGW_DIR:\=/%"

if not exist build\build.ninja (
    echo [1/3] Configuring...
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%QT_FWD%" "-DCMAKE_CXX_COMPILER=%MINGW_FWD%/bin/g++.exe"
    if errorlevel 1 goto :failed
) else (
    echo [1/3] Already configured. ^(build.bat clean starts from scratch^)
)

echo [2/3] Building...
cmake --build build
if errorlevel 1 goto :failed

echo [3/3] Copying the Qt DLLs next to the exe...
"%QT_DIR%\bin\windeployqt.exe" --release build\Dock2Win.exe
if errorlevel 1 goto :failed

echo.
echo  Done:  %CD%\build\Dock2Win.exe
echo.

if /i "%ACTION%"=="run"     start "" "%CD%\build\Dock2Win.exe"
if /i "%ACTION%"=="keep"    start "" "%CD%\build\Dock2Win.exe" --keep-taskbar
if /i "%ACTION%"=="preview" start "" "%CD%\build\Dock2Win.exe" --preview
if "%ACTION%"=="" pause
goto :eof

:noqt
echo.
echo  Could not find Qt. Install it to C:\Qt ^(with the "MinGW 64-bit" kit^),
echo  or set QT_DIR, for example:  set QT_DIR=C:\Qt\6.12.0\mingw_64
echo.
pause
exit /b 1

:nomingw
echo.
echo  Could not find Qt's MinGW compiler under C:\Qt\Tools ^(e.g. mingw1310_64^).
echo  Add it in the Qt Maintenance Tool, or set MINGW_DIR.
echo.
pause
exit /b 1

:nocmake
echo.
echo  cmake was not found. Install it ^(winget install Kitware.CMake^) or add "CMake" in the Qt installer.
echo.
pause
exit /b 1

:noninja
echo.
echo  ninja was not found. Install it ^(winget install Ninja-build.Ninja^) or add "Ninja" in the Qt installer.
echo.
pause
exit /b 1

:failed
echo.
echo  The build failed. Scroll up for the first line that says "error".
echo  If you changed compilers or Qt versions, run:  build.bat clean
echo.
pause
exit /b 1
