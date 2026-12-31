@echo off
setlocal
rem Use an x64 Native Tools prompt. Arguments: compiled DLL, scratch directory.
if "%~2"=="" exit /b 2
if not exist "%~f1" exit /b 2
set "dll=%~f1"
set "out=%~f2"
if not exist "%out%" mkdir "%out%"
pushd "%out%" || exit /b 1
cl.exe /nologo /std:c++17 /utf-8 /EHsc /W4 /MT /permissive- /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE ^
 /I"%~dp0..\..\include" /I"%~dp0..\..\nova-ui\include" "%~dp0StageTest.cpp" ^
 /Fe:StageTest.exe /link d2d1.lib windowscodecs.lib ole32.lib /MACHINE:X64
if errorlevel 1 (popd & exit /b 1)
StageTest.exe "%dll%"
set "status=%errorlevel%"
popd
exit /b %status%
