@echo off
setlocal
rem Run in a separate output directory from an x64 Native Tools prompt.
if "%~3"=="" goto usage
set "win=%~f2"
set "ui=%~f3"
set "tool=bench"
set "api=1"
set "shim=%~dp0."
if "%~1"=="old" (
  set "api=0"
) else if "%~1"=="race" (
  set "tool=race"
  set "shim=%win%\WeaselUI\tests"
) else if not "%~1"=="new" goto usage
cl.exe /nologo /MP /std:c++17 /utf-8 /EHsc /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DNEW_HOST=%api% ^
  /I"%shim%" /I"%win%\WeaselUI" /I"%win%\include" /I"%ui%\include" ^
  "%~dp0%tool%.cpp" "%win%\WeaselUI\NovaRenderer.cpp" ^
  "%ui%\src\layout.cc" "%ui%\src\model.cc" "%ui%\src\theme.cc" ^
  /Fe:"%~1.exe" /link d2d1.lib dwrite.lib windowscodecs.lib ole32.lib user32.lib psapi.lib advapi32.lib
exit /b %errorlevel%
:usage
echo Usage: build.cmd [old^|new^|race] nova-windows-root nova-ui-root
exit /b 2
