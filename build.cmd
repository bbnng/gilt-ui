@echo off
rem Builds giltui.dll (32-bit x86 BLSE plugin), runs offline tests, and stages mod\giltui\blse\plugins\giltui.dll.
rem
rem Usage:
rem   build.cmd                  Build giltui.dll and run offline unit tests
rem   build.cmd notest           Build giltui.dll only
rem   build.cmd "<game folder>"  Build, test, and install into <game folder>\Bin\loader\blse\mods\giltui\
setlocal EnableExtensions
cd /d "%~dp0"
call :ensure_x86_cl || exit /b 1

if not exist build mkdir build
if not exist mod\giltui\blse\plugins mkdir mod\giltui\blse\plugins

rc /nologo /Isrc /fo build\giltui.res src\giltui.rc || exit /b 1

set "SRCS=src\giltui.cpp src\ui_primitives.cpp src\world_state.cpp src\hud_screen.cpp src\menu_data.cpp src\quest_objectives.cpp src\menu_suite.cpp src\rose_sheet.cpp src\barter_screen.cpp src\ui_kit.cpp src\lang.cpp src\dialog_box.cpp src\front_end.cpp src\screen_transition.cpp src\creation.cpp src\mcm.cpp src\console_screen.cpp src\layout_config.cpp src\layout_editor.cpp"
cl /nologo /MP /std:c++17 /permissive- /utf-8 /D_CRT_SECURE_NO_WARNINGS /W4 /WX /EHsc /MT /O2 /arch:SSE2 /Iinclude /Isrc /LD %SRCS% build\giltui.res /Fobuild\ /Febuild\giltui.dll /link gdi32.lib /INCREMENTAL:NO /IMPLIB:build\giltui.lib || exit /b 1
copy /y build\giltui.dll mod\giltui\blse\plugins\giltui.dll >nul || exit /b 1
echo == built build\giltui.dll and mod\giltui\blse\plugins\giltui.dll

if /i "%~1"=="notest" exit /b 0

if not exist build\test mkdir build\test
set "TEST_SRCS=tests\giltui_test.cpp src\ui_primitives.cpp src\world_state.cpp src\hud_screen.cpp src\menu_data.cpp src\quest_objectives.cpp src\menu_suite.cpp src\rose_sheet.cpp src\barter_screen.cpp src\ui_kit.cpp src\lang.cpp src\dialog_box.cpp src\front_end.cpp src\screen_transition.cpp src\creation.cpp src\mcm.cpp src\console_screen.cpp src\layout_config.cpp src\layout_editor.cpp"
cl /nologo /MP /std:c++17 /permissive- /utf-8 /D_CRT_SECURE_NO_WARNINGS /W4 /WX /EHsc /MT /O2 /arch:SSE2 /Iinclude /Isrc %TEST_SRCS% /Fobuild\test\ /Febuild\giltui_test.exe || exit /b 1
build\giltui_test.exe || exit /b 1

if "%~1"=="" exit /b 0
if not exist "%~1\Vampire.exe" (echo error: "%~1" is not a game folder ^(no Vampire.exe^) & exit /b 1)
set "MODDIR=%~1\Bin\loader\blse\mods\giltui"
if not exist "%MODDIR%\blse\plugins" mkdir "%MODDIR%\blse\plugins"
copy /y mod\giltui\mod.ini "%MODDIR%\mod.ini" >nul || exit /b 1
if exist mod\giltui\mcm.json copy /y mod\giltui\mcm.json "%MODDIR%\mcm.json" >nul || exit /b 1
copy /y mod\giltui\blse\plugins\giltui.dll "%MODDIR%\blse\plugins\giltui.dll" >nul || (echo error: could not copy giltui.dll ^(is the game running?^) & exit /b 1)
if exist mod\giltui\fonts xcopy /e /i /y /q mod\giltui\fonts "%MODDIR%\fonts" >nul || exit /b 1
if exist mod\giltui\materials xcopy /e /i /y /q mod\giltui\materials "%MODDIR%\materials" >nul || exit /b 1
if exist mod\giltui\particles xcopy /e /i /y /q mod\giltui\particles "%MODDIR%\particles" >nul || exit /b 1
if exist mod\giltui\vdata xcopy /e /i /y /q mod\giltui\vdata "%MODDIR%\vdata" >nul || exit /b 1
if exist mod\giltui\blse\merge xcopy /e /i /y /q mod\giltui\blse\merge "%MODDIR%\blse\merge" >nul || exit /b 1
echo == installed %MODDIR%
exit /b 0

:ensure_x86_cl
where cl >nul 2>&1 && (cl 2>&1 | findstr /c:"for x86" >nul) && exit /b 0
set "VSINSTALL="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
if not defined VSINSTALL for %%v in (18 2022) do for %%e in (Community Professional Enterprise BuildTools) do if exist "%ProgramFiles%\Microsoft Visual Studio\%%v\%%e\Common7\Tools\VsDevCmd.bat" set "VSINSTALL=%ProgramFiles%\Microsoft Visual Studio\%%v\%%e"
if not defined VSINSTALL (echo error: Visual Studio with C++ x86 tools not found & exit /b 1)
set "VSCMD_SKIP_SENDTELEMETRY=1"
call "%VSINSTALL%\Common7\Tools\VsDevCmd.bat" -arch=x86 -host_arch=x64 >nul 2>&1
cd /d "%~dp0"
where cl >nul 2>&1 || (echo error: VsDevCmd did not provide cl.exe & exit /b 1)
exit /b 0
