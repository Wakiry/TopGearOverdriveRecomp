@echo off
rem Build hors source de l'outil N64Recomp (sous-module external/N64Recomp, non modifie).
rem Compilateur : MSVC x64 (Visual Studio, via vcvars64.bat) + Ninja. Sortie : build\tools\N64Recomp\
rem Usage : decomp\tools\build_n64recomp.bat [Release|Debug]
setlocal
set CONFIG=%1
if "%CONFIG%"=="" set CONFIG=Release
set ROOT=%~dp0..\..
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VSDIR=%%i
if not defined VSDIR (echo ERREUR : Visual Studio avec outils C++ x64 introuvable & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cmake -S "%ROOT%\external\N64Recomp" -B "%ROOT%\build\tools\N64Recomp" -G Ninja -DCMAKE_BUILD_TYPE=%CONFIG% -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl || exit /b 1
cmake --build "%ROOT%\build\tools\N64Recomp" --target N64RecompCLI RSPRecomp || exit /b 1
echo OK : %ROOT%\build\tools\N64Recomp\N64Recomp.exe
