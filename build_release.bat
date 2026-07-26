@echo off
setlocal
set "VSLANG=1033"

set "QT_DIR=C:\Qt\Qt5.9.9\5.9.9\msvc2015_64"
set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio 14.0\VC\vcvarsall.bat"

if exist "%QT_DIR%\bin\qmake.exe" goto qt_found
echo Qt not found.
exit /b 1

:qt_found
if exist "%VCVARS%" goto vcvars_found
echo MSVC environment script not found.
exit /b 1

:vcvars_found

call "%VCVARS%" amd64
if errorlevel 1 exit /b %errorlevel%

"%QT_DIR%\bin\qmake.exe" IPSwitcher.pro -spec win32-msvc "CONFIG+=release"
if errorlevel 1 exit /b %errorlevel%

nmake %*
if errorlevel 1 exit /b %errorlevel%

echo.
echo Build complete: release\IPSwitcher.exe
endlocal
