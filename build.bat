@echo off
rem Builds wrapper\build\ddraw\Release\ddraw.dll (32-bit) and the launcher NethergateRevived.exe. Needs Visual Studio 2022 with the C++ desktop tools.
setlocal
set "CMAKE=%ProgramFiles%\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%CMAKE%" set CMAKE=cmake
cd /d "%~dp0"
if not exist wrapper\build\CMakeCache.txt (
    "%CMAKE%" -S wrapper -B wrapper\build -A Win32 || exit /b 1
)
"%CMAKE%" --build wrapper\build --config Release -- /m /v:minimal || exit /b 1
if exist game\Nethergate.exe (
    copy /y wrapper\build\ddraw\Release\ddraw.dll game\ >nul
    copy /y wrapper\build\launcher\Release\NethergateRevived.exe game\ >nul
    echo Copied ddraw.dll and NethergateRevived.exe into game\
)
echo wrapper\build\ddraw\Release\ddraw.dll
