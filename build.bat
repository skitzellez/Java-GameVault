@echo off
rem Copyright (c) 2026 Skitzelles - part of Game Vault, https://github.com/skitzellez/xbox-game-vault
rem PolyForm Noncommercial License 1.0.0: not for sale, and this notice stays in every copy.
rem Builds the signed private test package dist\JavaProbe_x64.appx (run build_java.sh first).
setlocal
set SDK=C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64
cd /d "%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
if not exist out mkdir out
cl /nologo /std:c++20 /EHsc /O2 /W3 /MD /DNOMINMAX /DUNICODE /D_UNICODE /DWINAPI_FAMILY=WINAPI_FAMILY_APP /D__WRL_NO_DEFAULT_LIB__ /Iinclude /I..\..\WebBrowser\deps\cppwinrt /Fo:out\ /Fe:pkg\JavaProbe.exe src\host.cpp /link /APPCONTAINER /SUBSYSTEM:WINDOWS /LIBPATH:"%VCToolsInstallDir%lib\x64\store" WindowsApp.lib kernel32.lib || exit /b 1
if not exist dist mkdir dist
if exist dist\JavaProbe_x64.appx del dist\JavaProbe_x64.appx
"%SDK%\makeappx.exe" pack /o /d pkg /p dist\JavaProbe_x64.appx >nul || exit /b 1
if not defined PFX_PASSWORD for /f "usebackq delims=" %%p in (`powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\GameVault\pfx_password.ps1"`) do set "PFX_PASSWORD=%%p"
"%SDK%\signtool.exe" sign /fd SHA256 /a /f ..\..\GameVault\cert\GameVault.pfx /p %PFX_PASSWORD% dist\JavaProbe_x64.appx >nul || exit /b 1
echo Package ready
