@echo off
rem Requer MSYS2 (ucrt64): pacman -S mingw-w64-ucrt-x86_64-gcc
rem Builds the C++ tools into build\, runs the tests and assembles the installer into dist\.
cd /d "%~dp0"
set PATH=C:\msys64\ucrt64\bin;%PATH%
set W=-Wno-unused-function -Wno-deprecated-declarations -Wno-misleading-indentation -Wno-missing-template-keyword
set INC=-Icommon\src -Idisk-repair\src -Idata-repair\src -Ifile-manager\src -Imemory\src -Icrypt\src -Ishredder\src -Iconverter\src -Inetwork\src
set GUI=-std=c++17 -O2 -static -s -mwindows -municode %W% %INC%
set LIBS=-lcomctl32 -lcomdlg32 -lshell32 -lole32 -loleaut32 -luuid -ladvapi32 -lpropsys -lgdi32 -lpsapi -lbcrypt -lnormaliz -lz -lmfplat -lmfreadwrite -lmfuuid -lmf -lwindowscodecs -lvirtdisk -liphlpapi -lws2_32
if not exist build mkdir build
if not exist build\obj mkdir build\obj
if not exist dist mkdir dist

g++ -std=c++17 -O2 -static -s %W% %INC% -o build\recover.exe disk-repair\src\cli.cpp tests\selftest.cpp %LIBS% || exit /b 1
build\recover.exe selftest || exit /b 1

for %%T in (disk-repair data-repair file-manager memory crypt shredder converter network) do windres -I. %%T\res\app.rc -O coff -o build\obj\%%T.res.o || exit /b 1
g++ %GUI% -o build\WhiteHatsDiskRepair.exe disk-repair\src\gui.cpp build\obj\disk-repair.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsDataRepair.exe data-repair\src\gui.cpp build\obj\data-repair.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsFileManager.exe file-manager\src\gui.cpp build\obj\file-manager.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsMemory.exe memory\src\gui.cpp build\obj\memory.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsCrypt.exe crypt\src\gui.cpp build\obj\crypt.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsShredder.exe shredder\src\gui.cpp build\obj\shredder.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsConverter.exe converter\src\gui.cpp build\obj\converter.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsNetwork.exe network\src\gui.cpp build\obj\network.res.o %LIBS% || exit /b 1
windres -I. file-manager\res\backup.rc -O coff -o build\obj\backup.res.o || exit /b 1
g++ %GUI% -o build\WhiteHatsBackup.exe file-manager\src\backup_gui.cpp build\obj\backup.res.o %LIBS% || exit /b 1
rem ---- WhiteHats Shield (Electron): packaged and zipped into build\shield.zip. Needs Node.js.
pushd shield
if not exist node_modules call npm install || exit /b 1
call npm test || exit /b 1
call npm run pack || exit /b 1
popd
if exist build\shield.zip del build\shield.zip
"%SystemRoot%\System32\tar.exe" -a -c -f build\shield.zip -C "shield\dist\win-unpacked" . || exit /b 1
rem ---- single installer, with every tool inside
call shellext\build.bat || exit /b 1
cd /d "%~dp0"
set SX=
if exist build\shellext\WhiteHats.msix set SX=-DHAVE_SHELLEXT
windres -I. %SX% installer\setup.rc -O coff -o build\obj\setup.res.o || exit /b 1
g++ %GUI% -o dist\WhiteHatsTools-Setup.exe installer\setup.cpp build\obj\setup.res.o %LIBS% || exit /b 1
echo OK - programas em build\ e instalador em dist\WhiteHatsTools-Setup.exe
