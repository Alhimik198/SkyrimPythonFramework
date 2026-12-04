@echo off
setlocal

rem ---------------------------------------------------------------------------
rem Skyrim Python Framework (SPF) build script. Overrides via environment:
rem   VCPKG_ROOT            vcpkg checkout            (default D:\vcpkg)
rem   COMMONLIB_SSE_FOLDER  CommonLibSSE-NG checkout  (default ..\donors\CommonLibSSE-NG-alandtse)
rem   PYTHON_ROOT_DIR       Python 3.13 SDK root      (default auto-detected via python)
rem   SPF_DEPLOY_DIR        Optional SKSE\Plugins dir (default empty = disabled)
rem   MSVC_TOOLSET          -T toolset spec           (default version=14.44)
rem Usage: build.bat [clean]
rem ---------------------------------------------------------------------------

set "SRC_DIR=%~dp0"
if "%SRC_DIR:~-1%"=="\" set "SRC_DIR=%SRC_DIR:~0,-1%"
set "BUILD_DIR=%SRC_DIR%\build"

if not defined VCPKG_ROOT set "VCPKG_ROOT=D:\vcpkg"
if not defined COMMONLIB_SSE_FOLDER set "COMMONLIB_SSE_FOLDER=%SRC_DIR%\..\donors\CommonLibSSE-NG-alandtse"
if not defined SPF_DEPLOY_DIR set "SPF_DEPLOY_DIR="
if not defined MSVC_TOOLSET set "MSVC_TOOLSET=version=14.44"

if not defined PYTHON_ROOT_DIR (
    for /f "delims=" %%i in ('python -c "import sys; print(sys.base_prefix)"') do set "PYTHON_ROOT_DIR=%%i"
)
for /f "delims=" %%i in ('python -c "import pybind11; print(pybind11.get_cmake_dir())"') do set "PYBIND11_CMAKE_DIR=%%i"

if /I "%1"=="clean" (
    if exist "%BUILD_DIR%" rd /s /q "%BUILD_DIR%"
)

if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"

echo === Configuring SkyrimPythonFramework (C++23 /MD, vcpkg x64-windows-static-md) ===
cmake -B "%BUILD_DIR%" -S "%SRC_DIR%" ^
    -G "Visual Studio 17 2022" -A x64 -T %MSVC_TOOLSET% ^
    -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
    -DVCPKG_TARGET_TRIPLET="x64-windows-static-md" ^
    -DVCPKG_MANIFEST_MODE=OFF ^
    -DCMAKE_PREFIX_PATH="%VCPKG_ROOT%\installed\x64-windows-static-md" ^
    -DPython_ROOT_DIR="%PYTHON_ROOT_DIR%" ^
    -Dpybind11_DIR="%PYBIND11_CMAKE_DIR%" ^
    -DCOMMONLIB_SSE_FOLDER="%COMMONLIB_SSE_FOLDER%" ^
    -DSPF_DEPLOY_DIR="%SPF_DEPLOY_DIR%"

if %ERRORLEVEL% NEQ 0 (
    echo [ERROR] CMake configuration failed.
    exit /b %ERRORLEVEL%
)

echo === Building SkyrimPythonFramework (Release) ===
cmake --build "%BUILD_DIR%" --config Release -- /m

if %ERRORLEVEL% EQU 0 (
    echo [SUCCESS] SkyrimPythonFramework compiled.
) else (
    echo [ERROR] Build failed.
    exit /b %ERRORLEVEL%
)
