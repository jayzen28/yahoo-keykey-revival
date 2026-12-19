@echo off
rem Builds build\x64\kktsf.dll and build\x86\kktsf.dll with the Visual Studio C++ build tools.
setlocal
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VCVARS="
if exist "%VSWHERE%" (
  for /f "usebackq delims=" %%i in (`"%VSWHERE%" -products * -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VCVARS=%%i\VC\Auxiliary\Build\vcvarsall.bat"
)
if not defined VCVARS (
  echo Visual Studio C++ build tools not found. Install "Desktop development with C++" or the Build Tools for Visual Studio.
  exit /b 1
)
call :one x64 x64 || exit /b 1
call :one amd64_x86 x86 || exit /b 1
echo BUILD-OK
exit /b 0

:one
setlocal
call "%VCVARS%" %1 >nul || exit /b 1
if not exist "build\%2" mkdir "build\%2"
pushd src
rc /nologo /fo "..\build\%2\kktsf.res" kktsf.rc || (popd & exit /b 1)
cl /nologo /O2 /EHsc /std:c++17 /utf-8 /MT /LD /W3 /DUNICODE /D_UNICODE tsf.cpp engine.cpp "..\build\%2\kktsf.res" /Fo"..\build\%2\\" /Fe"..\build\%2\kktsf.dll" /link /DEF:kktsf.def user32.lib gdi32.lib ole32.lib oleaut32.lib advapi32.lib uuid.lib || (popd & exit /b 1)
popd
endlocal
exit /b 0
