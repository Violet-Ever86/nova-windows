@echo off
setlocal
rem Run from the x64 MSVC developer prompt. First argument: nova-ui root.
set "ui=%~f1"
pushd "%~dp0.." || exit /b 1
if not defined ui set "ui=%CD%\nova-ui"
if not defined NOVA_DOTNET_HOST for /d %%D in ("%ProgramFiles%\dotnet\packs\Microsoft.NETCore.App.Host.win-x64\10.*") do set "NOVA_DOTNET_HOST=%%~fD\runtimes\win-x64\native"
if not exist "%NOVA_DOTNET_HOST%\nethost.h" exit /b 2
set "dest=build\market\studio-host"
if not exist "%dest%" mkdir "%dest%"
if not exist build\studio-obj mkdir build\studio-obj
cl /nologo /LD /MT /O2 /EHsc /std:c++17 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX ^
  /Iinclude /IWeaselUI /I"%ui%\include" /I"%NOVA_DOTNET_HOST%" /Fobuild\studio-obj\ ^
  NovaSkinStudio\Host.cpp NovaSkinStudio\Native.cpp WeaselUI\NovaRenderer.cpp WeaselUI\NovaSkin.cpp ^
  "%ui%\src\layout.cc" "%ui%\src\model.cc" "%ui%\src\theme.cc" ^
  /Fe"%dest%\NovaPreview.dll" /link /IMPLIB:build\studio-obj\NovaPreview.lib ^
  "%NOVA_DOTNET_HOST%\libnethost.lib" d2d1.lib dwrite.lib windowscodecs.lib ole32.lib advapi32.lib
if errorlevel 1 exit /b 1
dotnet publish NovaSkinStudio\NovaSkinStudio.csproj -c Release -o "%dest%"
set "result=%errorlevel%"
popd
exit /b %result%
