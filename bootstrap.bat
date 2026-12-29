@echo off
rem Build munti with only gcc (MinGW). One command makes a first munti, and this
rem one builds ilaro. All files go to build\bootstrap, so the files of a normal
rem build in build\ stay as they are. The arguments are the ones of munti:
rem
rem	bootstrap.bat munti
setlocal enabledelayedexpansion
cd /d "%~dp0"
if not exist build\bootstrap mkdir build\bootstrap
set files=
for %%f in (munti\*.c libs\munti\*.c libs\arbo\*.c) do set files=!files! %%f
for /d %%d in (libs\bazo\*) do for %%f in (%%d\*.c) do (
	set f=%%f
	if "!f:_posix.c=!"=="!f!" set files=!files! %%f
)
gcc -std=c99 -municode -Ilibs -o build\bootstrap\first.exe %files% || exit /b 1
build\bootstrap\first.exe SYS=win O=build/bootstrap %*
