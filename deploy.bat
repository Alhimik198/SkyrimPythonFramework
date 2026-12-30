@echo off
setlocal

rem ---------------------------------------------------------------------------
rem One command for a test and for a release: builds SPF, packs the archive for players and puts the
rem very same files into a mod folder of Mod Organizer 2. Close the game first.
rem   SPF_MOD_DIR   the mod folder; may be set in deploy.local.bat, which is not in git
rem Usage: deploy.bat [nobuild]     nobuild: the DLLs of the last build
rem Result: dist\TheElderPythonScrolls-VERSION.zip. No scripts in it, all documents in it.
rem The SkyrimPythonFramework.ini of the mod folder is kept, and what differs is listed.
rem ---------------------------------------------------------------------------

cd /d "%~dp0"
if exist "%~dp0deploy.local.bat" call "%~dp0deploy.local.bat"
if not defined SPF_MOD_DIR (
    echo [ERROR] Set SPF_MOD_DIR to the folder of the mod, for example in deploy.local.bat
    exit /b 1
)
tasklist /FI "IMAGENAME eq SkyrimSE.exe" 2>nul | find /I "SkyrimSE.exe" >nul
if not errorlevel 1 (
    echo [ERROR] Skyrim is running: close it first.
    exit /b 1
)

if /I not "%~1"=="nobuild" (
    call "%~dp0build.bat"
    if errorlevel 1 exit /b 1
)
python -m tools.package_release --download-python --deploy-mod-dir "%SPF_MOD_DIR%"
if errorlevel 1 exit /b 1
echo [SUCCESS] The archive and the mod folder hold the same version.
