@echo off
rem Build a first munti with only gcc (MinGW), and then ilaro with it. The
rem arguments are the ones of munti:
rem
rem	bootstrap.bat munti
setlocal enabledelayedexpansion
cd /d "%~dp0"
if not exist build mkdir build
set files=
for %%f in (munti\*.c libs\munti\*.c libs\arbo\*.c) do set files=!files! %%f
for /d %%d in (libs\bazo\*) do for %%f in (%%d\*.c) do (
	set f=%%f
	if "!f:_posix.c=!"=="!f!" set files=!files! %%f
)
gcc -std=c99 -municode -Ilibs -o build\bootstrap.exe %files% || exit /b 1
build\bootstrap.exe SYS=win %*
