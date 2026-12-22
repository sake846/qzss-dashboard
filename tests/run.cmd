@echo off
setlocal
cd /d "%~dp0.."
if not exist .pio mkdir .pio
cl /nologo /EHsc /std:c++20 /utf-8 /Isrc /Fo.pio\ /Fe.pio\test.exe tests\test.cpp src\QzssDcrMessageFormat.cpp || exit /b 1
.pio\test.exe
