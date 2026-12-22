@echo off
rem Windows 11 context menu: shell extension DLL plus a signed sparse MSIX package, written to build\shellext\.
rem Signing needs the private key (WhiteHats.pfx + pass.txt), which is NOT in Git: set WH_SIGNDIR to its folder.
rem Without the key or the Windows SDK this step is skipped and the installer registers the classic submenu instead.
cd /d "%~dp0"
set OUT=..\build\shellext
if exist "%OUT%" rmdir /s /q "%OUT%"
if not defined WH_SIGNDIR set "WH_SIGNDIR=..\..\whitehats\desktop\build\signing"
set "SDK="
for /d %%D in ("%ProgramFiles(x86)%\Windows Kits\10\bin\10.*") do if exist "%%D\x64\makeappx.exe" set "SDK=%%D\x64"
if not exist "%WH_SIGNDIR%\WhiteHats.pfx" (echo shellext: no signing key, skipped & exit /b 0)
if not defined SDK (echo shellext: no Windows SDK, skipped & exit /b 0)
mkdir "%OUT%"
g++ -std=c++17 -O2 -s -shared -static -DUNICODE -D_UNICODE -o "%OUT%\WhiteHatsShell.dll" WhiteHatsShell.cpp WhiteHatsShell.def -lole32 -lshell32 -lshlwapi -luuid -luser32 -ladvapi32 || exit /b 1
"%SDK%\makeappx.exe" pack /d pkg /p "%OUT%\WhiteHats.msix" /nv /o >nul || exit /b 1
set /p PASS=<"%WH_SIGNDIR%\pass.txt"
"%SDK%\signtool.exe" sign /fd SHA256 /f "%WH_SIGNDIR%\WhiteHats.pfx" /p %PASS% "%OUT%\WhiteHats.msix" >nul || exit /b 1
copy /y WhiteHats.cer "%OUT%\" >nul
echo shellext: ok
