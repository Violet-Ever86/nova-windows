@echo off
setlocal
rem Run from the x64 MSVC developer prompt. First argument: nova-ui root.
set "ui=%~f1"
where dotnet.exe >nul 2>&1 || (echo [studio] Install the .NET 10 SDK x64. & exit /b 2)
if not defined NOVA_DOTNET_HOST (
  for %%I in (dotnet.exe) do for /d %%D in ("%%~dp$PATH:Ipacks\Microsoft.NETCore.App.Host.win-x64\10.*") do (
    if exist "%%D\runtimes\win-x64\native\libnethost.lib" set "NOVA_DOTNET_HOST=%%~fD\runtimes\win-x64\native"
  )
)
for %%F in (nethost.h hostfxr.h libnethost.lib) do if not exist "%NOVA_DOTNET_HOST%\%%F" (
  echo [studio] Missing %%F. Install the .NET 10 SDK x64 or set NOVA_DOTNET_HOST to its native host directory.
  exit /b 2
)
pushd "%~dp0.." || exit /b 1
if not defined ui set "ui=%CD%\nova-ui"
set "dest=build\market\studio-host"
if not exist "%dest%" mkdir "%dest%"
if not exist build\studio-obj mkdir build\studio-obj
cl /nologo /LD /MT /O2 /EHsc /std:c++17 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX ^
  /Iinclude /IWeaselUI /I"%ui%\include" /I"%NOVA_DOTNET_HOST%" /Fobuild\studio-obj\ ^
  NovaSkinStudio\Host.cpp NovaSkinStudio\Native.cpp WeaselUI\NovaRenderer.cpp WeaselUI\NovaSkin.cpp ^
  "%ui%\src\layout.cc" "%ui%\src\model.cc" "%ui%\src\theme.cc" ^
  /Fe"%dest%\NovaPreview.dll" /link /IMPLIB:build\studio-obj\NovaPreview.lib ^
  "%NOVA_DOTNET_HOST%\libnethost.lib" d2d1.lib dwrite.lib windowscodecs.lib ole32.lib advapi32.lib
if not errorlevel 1 dotnet publish NovaSkinStudio\NovaSkinStudio.csproj -c Release -o "%dest%"
set "result=%errorlevel%"
popd
exit /b %result%
