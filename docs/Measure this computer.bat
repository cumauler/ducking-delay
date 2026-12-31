@echo off
cd /d "%~dp0"
echo Measuring, this takes about a minute...
tools\dd_bench.exe > my_computer.txt
tools\dd_tests.exe >> my_computer.txt
type my_computer.txt
echo.
echo Saved to my_computer.txt in this folder.
pause
