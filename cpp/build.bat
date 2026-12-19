@echo off
rem PicSaveComp (C++) - forditas es kiadas a dist\PicSaveComp mappaba.
rem Hasznalat:  build.bat            (kiadas)
rem             build.bat uishot     (fejlesztoi valtozat ablak-kepernyokepekhez, build\uishot)
rem EN: PicSaveComp (C++) - build and release into the dist\PicSaveComp folder.
rem     Usage:  build.bat            (release)
rem             build.bat uishot     (developer build for window screenshots, build\uishot)
setlocal
cd /d "%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VS="
for /f "usebackq delims=" %%i in (`call "%VSWHERE%" -latest -products * -property installationPath`) do set "VS=%%i"
if not defined VS ( echo Visual Studio C++ eszkozok nem talalhatok & exit /b 1 )
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1

set "OUT=build\release"
set "DEFS="
if /i "%~1"=="uishot" ( set "OUT=build\uishot" & set "DEFS=/DPSC_UISHOT" )
if not exist "%OUT%" mkdir "%OUT%"

rc /nologo /c 65001 /fo "%OUT%\app.res" res\app.rc || exit /b 1
cl /nologo /O2 /GL /Oi /EHsc /std:c++20 /utf-8 /MT /W3 /permissive- /DUNICODE /D_UNICODE /DNDEBUG %DEFS% ^
   /Fo"%OUT%\\" src\*.cpp "%OUT%\app.res" ^
   /link /LTCG /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /OUT:"%OUT%\PicSaveComp.exe" ^
   user32.lib gdi32.lib comctl32.lib comdlg32.lib shell32.lib ole32.lib windowscodecs.lib uxtheme.lib advapi32.lib uuid.lib msimg32.lib || exit /b 1

if /i "%~1"=="uishot" ( xcopy /y /q /i bin_tools "%OUT%\bin" >nul & exit /b 0 )

rem --- kiadas: a dist mappat nem toroljuk (Intezo zarolhatja), csak a tartalmat csereljuk
rem EN: release: the dist folder is not deleted (Explorer may lock it), only its contents are replaced
set "DIST=dist\PicSaveComp"
if not exist "%DIST%" mkdir "%DIST%"
del /q "%DIST%\*" 2>nul
if exist "%DIST%\bin" rmdir /s /q "%DIST%\bin"
copy /y "%OUT%\PicSaveComp.exe" "%DIST%\" >nul || exit /b 1
xcopy /y /q /i bin_tools "%DIST%\bin" >nul || exit /b 1
copy /y README_kiadas.md "%DIST%\README.md" >nul || exit /b 1
echo Kesz: %CD%\%DIST%
dir /b "%DIST%"
