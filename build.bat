@echo off
rem Compila Singer Loop en Release. Uso: build.bat [carpeta de compilacion]   (por defecto, build)
setlocal
set "VSDIR=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
set "CMAKE=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "OUT=%~1"
if "%OUT%"=="" set "OUT=%~dp0build"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
"%CMAKE%" -S "%~dp0." -B "%OUT%" -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
"%CMAKE%" --build "%OUT%" --target SingerLoop_VST3 SingerLoop_CLAP SingerLoopUiPreview singerloop_engine_tests SingerLoopCompat || exit /b 1
echo Compilado en %OUT%
