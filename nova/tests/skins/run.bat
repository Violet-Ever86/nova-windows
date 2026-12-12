@echo off
setlocal
rem Run in an x64 MSVC developer prompt. Optional argument: nova-ui root.
set "ui=%~f1"
pushd "%~dp0..\..\.." || exit /b 1
if not defined ui set "ui=%CD%\nova-ui"
if not exist build\skin-tests mkdir build\skin-tests
cl /nologo /std:c++17 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /UNDEBUG ^
  /Iinclude /IWeaselUI /I"%ui%\include" /Fobuild\skin-tests\ ^
  nova\tests\skins\skin_check.cpp WeaselUI\NovaRenderer.cpp WeaselUI\NovaSkin.cpp ^
  "%ui%\src\layout.cc" "%ui%\src\model.cc" "%ui%\src\theme.cc" ^
  /Febuild\skin-tests\skin_check.exe /link d2d1.lib dwrite.lib windowscodecs.lib ole32.lib
if not errorlevel 1 build\skin-tests\skin_check.exe
set "result=%errorlevel%"
popd
exit /b %result%
