@echo off
setlocal
cd /d "%~dp0"
set "SDK=%CD%\.deps\AsaApi\AsaApi\Core\Public"
set "MARIA=%CD%\.deps\connector\MariaDB\MariaDB Connector C 64-bit"
set "API_LIB=%CD%\.deps\asa-release\Lib\AsaApi.lib"
for /f "usebackq tokens=*" %%v in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%v"
if not defined VS (echo Install Visual Studio C++ x64 build tools. & exit /b 1)
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo || exit /b 1
if not exist "%MARIA%\include\mysql.h" (echo Run setup.ps1 first. & exit /b 1)
if not exist build mkdir build
if not exist dist\CrossServerChat mkdir dist\CrossServerChat
set "OUT=%CD%\dist\CrossServerChat"
set "INCLUDE=%SDK%\API\UE;%SDK%;%MARIA%\include;%CD%\src;%INCLUDE%"
rem Plugin_Init propagates config errors to the API loader across extern "C".
set "CFLAGS=/nologo /std:c++20 /EHs /MD /utf-8 /bigobj /O2 /W3 /DUNICODE /D_UNICODE /DNOMINMAX /D_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR /D_SILENCE_ALL_CXX17_DEPRECATION_WARNINGS"
set "LIB=%MARIA%\lib;%LIB%"
set "COMMON=Chat.obj Database.obj Relay.obj Discord.obj libmariadb.lib ole32.lib"
pushd build
cl %CFLAGS% /MP /c ..\src\*.cpp || exit /b 1
link /nologo /DLL /OUT:"%OUT%\CrossServerChat.dll" Plugin.obj %COMMON% "%API_LIB%" /IMPLIB:CrossServerChat.lib || exit /b 1
copy /y "%MARIA%\lib\libmariadb.dll" . >nul || exit /b 1
copy /y libmariadb.dll "%OUT%" >nul || exit /b 1
copy /y ..\.deps\COPYING.LIB "%OUT%" >nul || exit /b 1
copy /y ..\.deps\AsaApi\LICENSE "%OUT%\AsaApi-LICENSE.txt" >nul || exit /b 1
copy /y ..\THIRD-PARTY.txt "%OUT%" >nul || exit /b 1
copy /y ..\PluginInfo.json "%OUT%" >nul || exit /b 1
if not exist "%OUT%\config.json" copy ..\config.example.json "%OUT%\config.json" >nul
cl %CFLAGS% ..\tests\Tests.cpp %COMMON% /Fe:Tests.exe || exit /b 1
Tests.exe ..\config.example.json || exit /b 1
popd
echo Built %OUT%\CrossServerChat.dll
