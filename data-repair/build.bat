@echo off
rem Requer MSYS2 (ucrt64): pacman -S mingw-w64-ucrt-x86_64-gcc
rem Gera: bin\WhiteHatsBackup.exe (backups agendados na bandeja), bin\WhiteHatsDataRepair.exe (interface), bin\recover.exe (linha de comando) e dist\WhiteHatsDataRepair-Setup.exe (instalador)
cd /d "%~dp0"
set PATH=C:\msys64\ucrt64\bin;%PATH%
set W=-Wno-unused-function -Wno-deprecated-declarations -Wno-misleading-indentation
if not exist bin mkdir bin
if not exist dist mkdir dist
windres -I. res\app.rc -O coff -o bin\app.res.o || exit /b 1
g++ -std=c++17 -O2 -static -s %W% -o bin\recover.exe src\cli.cpp tests\selftest.cpp -lshell32 -ladvapi32 -lole32 -luuid -lpropsys -lgdi32 || exit /b 1
bin\recover.exe selftest || exit /b 1
g++ -std=c++17 -O2 -static -s -mwindows -municode %W% -o bin\WhiteHatsDataRepair.exe src\gui.cpp bin\app.res.o -lcomctl32 -lcomdlg32 -lshell32 -lole32 -loleaut32 -luuid -ladvapi32 -lpropsys -lgdi32 || exit /b 1
windres -I. res\backup.rc -O coff -o bin\backup.res.o || exit /b 1
g++ -std=c++17 -O2 -static -s -mwindows -municode %W% -o bin\WhiteHatsBackup.exe src\backup_gui.cpp bin\backup.res.o -lcomctl32 -lcomdlg32 -lshell32 -lole32 -luuid -ladvapi32 -lgdi32 || exit /b 1
windres -I. installer\setup.rc -O coff -o bin\setup.res.o || exit /b 1
g++ -std=c++17 -Os -static -s -mwindows -municode -o dist\WhiteHatsDataRepair-Setup.exe installer\setup.cpp bin\setup.res.o -lcomctl32 -lshell32 -lole32 -luuid -ladvapi32 -lpropsys -lgdi32 || exit /b 1
echo OK - dist\WhiteHatsDataRepair-Setup.exe
