@echo off
setlocal
rem Run from an x64 Native Tools prompt. Arguments: output directory,
rem optional grid-lamp fixture root and unpacked static export.
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
  echo Use the x64 Native Tools Command Prompt for Visual Studio.
  exit /b 1
)
set "out=%~dp0..\output"
set "build=%~dp0..\.verify\static-renderer"
if not "%~1"=="" set "out=%~f1"
if not "%~1"=="" set "build=%~f1"
set "fixture=%~f2"
set "exported=%~f3"
if not exist "%out%" mkdir "%out%"
if not exist "%build%" mkdir "%build%"
pushd "%build%" || exit /b 1
set "flags=/nologo /std:c++17 /utf-8 /W4 /EHsc /permissive- /MT /O2 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE"
cl.exe %flags% /I"%~dp0..\include" /LD "%~dp0Renderer.cpp" /Fe:"%out%\NovaSkinRenderer.dll" /link /IMPLIB:NovaSkinRenderer.lib /MACHINE:X64 /OPT:REF /OPT:ICF || goto failed
if not defined fixture goto done
cl.exe %flags% /I"%~dp0..\include" "%~dp0RendererTest.cpp" /Fe:RendererTest.exe /link /MACHINE:X64 || goto failed
RendererTest.exe "%out%\NovaSkinRenderer.dll" "%fixture%" "%exported%" || goto failed
:done
popd
exit /b 0
:failed
popd
exit /b 1
