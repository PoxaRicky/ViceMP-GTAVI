@echo off
rem Compila ViceMP_Server.exe (Servidor Autoritativo UDP) e ViceMP.asi (Plugin Cliente Kerosene/ViceHook).
setlocal
cd /d "%~dp0"
echo %CMDCMDLINE% | findstr /I /C:"/c " >nul && set "PAUSE_AT_END=1"

where cl >nul 2>&1 && goto have_cl
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vswhere
setlocal EnableDelayedExpansion
for /f "usebackq delims=" %%I in (`""!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath"`) do if exist "%%I\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
endlocal & set "VCVARS=%VCVARS%"
:no_vswhere
if not defined VCVARS (echo Compilador C++ do Visual Studio nao encontrado. & goto fail)
call "%VCVARS%" >nul
where cl >nul 2>&1 || (echo cl.exe indisponivel. & goto fail)
:have_cl

if "%VICEHOOK_SDK%"=="" set "VICEHOOK_SDK=%~dp0..\..\sdk\vicehook"
if not exist "%VICEHOOK_SDK%\inc\natives.h" (echo Nao foi possivel encontrar %VICEHOOK_SDK%\inc\natives.h & goto fail)

set "VHLIBDIR="
if exist "%VICEHOOK_SDK%\ViceHook.lib" set "VHLIBDIR=%VICEHOOK_SDK%"
if exist "%VICEHOOK_SDK%\lib\ViceHook.lib" set "VHLIBDIR=%VICEHOOK_SDK%\lib"
if defined VHLIBDIR goto have_lib
lib /nologo /machine:x64 /def:"%VICEHOOK_SDK%\ViceHook.def" /out:ViceHook.lib >nul || goto fail
set "VHLIBDIR=%CD%"
:have_lib

echo [1/2] Compilando ViceMP_Server.exe...
cl /nologo /std:c++17 /O2 /EHsc /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS vicemp_server.cpp /Fe:ViceMP_Server.exe /link /NOLOGO ws2_32.lib
if errorlevel 1 goto fail

echo [2/2] Compilando ViceMP.asi...
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /D_CRT_SECURE_NO_WARNINGS /I..\..\include /I..\coop-local /I"%VICEHOOK_SDK%\inc" vicemp_client.cpp /Fe:ViceMP.asi /link /NOLOGO /LIBPATH:"%VHLIBDIR%" ViceHook.lib user32.lib ws2_32.lib
if errorlevel 1 goto fail

del vicemp_server.obj vicemp_client.obj ViceMP.exp ViceMP.lib ViceHook.lib 2>nul
echo [SUCESSO] ViceMP_Server.exe e ViceMP.asi compilados com sucesso!
goto done
:fail
echo [ERRO] Falha na compilacao.
set "FAILED=1"
:done
if defined PAUSE_AT_END pause
if defined FAILED exit /b 1
exit /b 0
