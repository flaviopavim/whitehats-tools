@echo off
rem Requer MSYS2 (ucrt64): pacman -S mingw-w64-ucrt-x86_64-gcc
rem Builds the C++ tools into build\, runs the tests and assembles the installer into dist\.
cd /d "%~dp0"
set PATH=C:\msys64\ucrt64\bin;%PATH%
set W=-Wno-unused-function -Wno-deprecated-declarations -Wno-misleading-indentation -Wno-missing-template-keyword
set INC=-Icommon\src -Idisk-repair\src -Idata-repair\src -Ifile-manager\src -Imemory\src -Icrypt\src -Ishredder\src -Iconverter\src -Idevices\src
set GUI=-std=c++17 -O2 -static -s -mwindows -municode %W% %INC%
set LIBS=-lcomctl32 -lcomdlg32 -lshell32 -lole32 -loleaut32 -luuid -ladvapi32 -lpropsys -lgdi32 -lpsapi -lbcrypt -lnormaliz -lz -lmfplat -lmfreadwrite -lmfuuid -lmf -lwindowscodecs -lvirtdisk -liphlpapi -lws2_32 -lwinhttp -lcrypt32
if not exist build mkdir build
if not exist build\obj mkdir build\obj
if not exist dist mkdir dist

windres -I. disk-repair\res\cli.rc -O coff -o build\obj\cli.res.o || exit /b 1
g++ -std=c++17 -O2 -static -s %W% %INC% -o build\recover.exe disk-repair\src\cli.cpp tests\selftest.cpp build\obj\cli.res.o %LIBS% || exit /b 1
build\recover.exe selftest || exit /b 1

for %%T in (disk-repair file-manager memory devices remote) do windres -I. %%T\res\app.rc -O coff -o build\obj\%%T.res.o || exit /b 1
g++ %GUI% -o build\WhiteHatsDiskRepair.exe disk-repair\src\gui.cpp build\obj\disk-repair.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsFileManager.exe file-manager\src\gui.cpp build\obj\file-manager.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsMemory.exe memory\src\gui.cpp build\obj\memory.res.o %LIBS% || exit /b 1
g++ %GUI% -o build\WhiteHatsDevices.exe devices\src\gui.cpp build\obj\devices.res.o %LIBS% || exit /b 1
rem Remote needs Direct3D, Media Foundation and GDI+ on top of the common libraries
g++ %GUI% -Wno-unknown-pragmas -Iremote\src -o build\WhiteHatsRemote.exe remote\src\gui.cpp build\obj\remote.res.o %LIBS% -ld3d11 -ldxgi -lwmcodecdspuuid -lstrmiids -lgdiplus -lwinmm || exit /b 1
rem ---- WhiteHats Shield (Electron): packaged and zipped into build\shield.zip. Needs Node.js.
pushd shield
if not exist node_modules call npm install || exit /b 1
rem Electron no longer downloads itself during npm install
if not exist node_modules\electron\dist\electron.exe call node node_modules\electron\install.js || exit /b 1
call npm test || exit /b 1
call npm run pack || exit /b 1
popd
if exist build\shield.zip del build\shield.zip
"%SystemRoot%\System32\tar.exe" -a -c -f build\shield.zip -C "shield\dist\win-unpacked" . || exit /b 1
rem ---- single installer, with every tool inside
cd /d "%~dp0"
windres -I. installer\setup.rc -O coff -o build\obj\setup.res.o || exit /b 1
g++ %GUI% -o dist\WhiteHatsTools-Setup.exe installer\setup.cpp build\obj\setup.res.o %LIBS% || exit /b 1
echo OK - programas em build\ e instalador em dist\WhiteHatsTools-Setup.exe
