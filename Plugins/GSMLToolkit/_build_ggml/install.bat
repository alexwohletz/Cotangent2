@echo off
setlocal EnableDelayedExpansion

rem Stage the cmake-install output (_install\) into the UE ThirdParty layout
rem at ..\Source\GgmlLibrary\{include,lib\Win64,bin\Win64}\.
rem
rem Each build_*.bat already ran `cmake --install` into _install\, so this
rem script just translates from the cmake install layout into the layout that
rem GgmlLibrary.Build.cs expects. ggmlConfig.cmake stays in _install\lib\cmake\ggml\
rem — the _build_llamacpp / _build_sam3cpp / _build_stablediffusioncpp scripts
rem point ggml_DIR there at configure time.

set "SCRIPT_DIR=%~dp0"
set "INSTALL_SRC=%SCRIPT_DIR%_install"
set "TP_DIR=%SCRIPT_DIR%..\Source\GgmlLibrary"
set "INC_DST=%TP_DIR%\include"
set "LIB_DST=%TP_DIR%\lib\Win64"
set "BIN_DST=%TP_DIR%\bin\Win64"

set /a ISSUE_COUNT=0

if not exist "%INSTALL_SRC%" (
    echo [install] ERROR: cmake install output not found: "%INSTALL_SRC%"
    echo            Run build_cpu.bat / build_cuda.bat / build_vulkan.bat first.
    set /a ISSUE_COUNT+=1
    goto :end
)

if not exist "%INC_DST%" mkdir "%INC_DST%"
if not exist "%LIB_DST%" mkdir "%LIB_DST%"
if not exist "%BIN_DST%" mkdir "%BIN_DST%"

rem ----- Wipe stale artifacts ------------------------------------------------
rem Keep the staged set in sync with what we just built. A leftover ggml-cuda.dll
rem from a previous run would otherwise persist after switching to a CPU-only
rem build and silently get loaded by the BACKEND_DL discovery.
echo [install] clearing stale staged artifacts...
del /q "%LIB_DST%\*.lib" >nul 2>&1
del /q "%BIN_DST%\*.dll" >nul 2>&1

rem ----- Headers -------------------------------------------------------------
echo [install] copying ggml headers from _install\include...
set /a HDR_COUNT=0
for %%F in ("%INSTALL_SRC%\include\ggml*.h" "%INSTALL_SRC%\include\gguf.h") do (
    if exist "%%F" (
        copy /y "%%F" "%INC_DST%\" >nul
        if errorlevel 1 (
            echo [install] ERROR: failed to copy %%~nxF
            set /a ISSUE_COUNT+=1
        ) else (
            set /a HDR_COUNT+=1
        )
    )
)
if !HDR_COUNT! EQU 0 (
    echo [install] ERROR: no ggml headers found in _install\include
    set /a ISSUE_COUNT+=1
)

rem ----- Import libs ---------------------------------------------------------
rem BACKEND_DL ships only ggml-base.lib as a link-time import lib (consumers
rem link this and only this). Backend plugins are loaded at runtime by
rem ggml_backend_load_all() — no link-time import lib needed for them. CMake
rem still emits .lib files for backend DLLs though; copy them all for
rem completeness (and so a downstream change to link against a specific
rem backend still works).
echo [install] copying import libs from _install\lib...
set /a LIB_COUNT=0
for %%F in ("%INSTALL_SRC%\lib\*.lib") do (
    if exist "%%F" (
        copy /y "%%F" "%LIB_DST%\" >nul
        if errorlevel 1 (
            echo [install] ERROR: failed to copy %%~nxF
            set /a ISSUE_COUNT+=1
        ) else (
            set /a LIB_COUNT+=1
        )
    )
)
if !LIB_COUNT! EQU 0 (
    echo [install] ERROR: no .lib files found in _install\lib
    set /a ISSUE_COUNT+=1
)

rem ----- Runtime DLLs --------------------------------------------------------
echo [install] copying runtime DLLs from _install\bin...
set /a DLL_COUNT=0
for %%F in ("%INSTALL_SRC%\bin\*.dll") do (
    if exist "%%F" (
        copy /y "%%F" "%BIN_DST%\" >nul
        if errorlevel 1 (
            echo [install] ERROR: failed to copy %%~nxF
            set /a ISSUE_COUNT+=1
        ) else (
            set /a DLL_COUNT+=1
        )
    )
)
if !DLL_COUNT! EQU 0 (
    echo [install] ERROR: no .dll files found in _install\bin
    set /a ISSUE_COUNT+=1
)

rem ----- CUDA runtime DLLs ---------------------------------------------------
rem ggml-cuda.dll links against the dynamic CUDA runtime (cudart, cublas,
rem cublasLt) and Driver API. Stage cudart/cublas/cublasLt so the plugin runs
rem without CUDA on the system PATH. nvcuda.dll ships with the NVIDIA driver
rem so no stub needed for that.
if exist "%INSTALL_SRC%\bin\ggml-cuda.dll" (
    set "CUDA_BIN=%CUDA_PATH%\bin"
    if not defined CUDA_PATH (
        echo [install] WARNING: CUDA_PATH not set; ggml-cuda.dll built but CUDA runtime DLLs not staged.
        set /a ISSUE_COUNT+=1
    ) else (
        if not exist "!CUDA_BIN!" (
            echo [install] WARNING: %%CUDA_PATH%%\bin not found ^(!CUDA_BIN!^); skipping CUDA runtime DLLs.
            set /a ISSUE_COUNT+=1
        ) else (
            echo [install] copying CUDA runtime DLLs from !CUDA_BIN!...
            call :copy_glob "!CUDA_BIN!" "cudart64_*.dll"
            call :copy_glob "!CUDA_BIN!" "cublas64_*.dll"
            call :copy_glob "!CUDA_BIN!" "cublasLt64_*.dll"
        )
    )
)

:end
echo.
if !ISSUE_COUNT! GTR 0 (
    echo [install] completed with !ISSUE_COUNT! issue^(s^) - see messages above.
    echo Press any key to close...
    pause >nul
    exit /b 1
)
echo [install] done.
echo Staged into:
echo   %INC_DST%
echo   %LIB_DST%
echo   %BIN_DST%
echo Consumer builds: pass -Dggml_DIR="%INSTALL_SRC%\lib\cmake\ggml" to cmake.
exit /b 0

:copy_glob
set "DIR=%~1"
set "PATTERN=%~2"
set /a MATCH_COUNT=0
for %%F in ("%DIR%\%PATTERN%") do (
    if exist "%%F" (
        copy /y "%%F" "%BIN_DST%\" >nul
        if errorlevel 1 (
            echo [install] ERROR: copy failed for %%~nxF
            set /a ISSUE_COUNT+=1
        ) else (
            set /a MATCH_COUNT+=1
        )
    )
)
if !MATCH_COUNT! EQU 0 (
    echo [install] WARNING: no match for %PATTERN% in %DIR%
    set /a ISSUE_COUNT+=1
) else (
    echo [install]   %PATTERN% ^(!MATCH_COUNT! file^(s^)^)
)
exit /b 0
