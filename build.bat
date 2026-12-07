@echo off
setlocal
cd /d "%~dp0"
if not "%~1"=="" (echo Usage: build.bat & exit /b 2)
if not defined VTYPE_ARCH set "VTYPE_ARCH=native"
gcc -O3 -march=%VTYPE_ARCH% -flto -s -mwindows -nostdlib -fno-ident -fno-unwind-tables -fno-asynchronous-unwind-tables -Wl,-e,entry src\main.c src\engine.c src\hook.c src\input.c src\ui.c src\runtime.c -o vtype.exe -lkernel32 -luser32 -lshell32
exit /b %errorlevel%
