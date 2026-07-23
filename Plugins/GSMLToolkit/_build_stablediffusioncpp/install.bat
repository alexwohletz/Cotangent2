@echo off
setlocal EnableDelayedExpansion

rem Copy stable-diffusion.cpp build artifacts into the StableDiffusionCppLibrary
rem ThirdParty layout.
rem
rem Source : stable-diffusion.cpp\build\...
rem Target : ..\Source\StableDiffusionCppLibrary\{include,lib\Win64,bin\Win64}
rem
rem We stage only stable-diffusion.h + .dll/.lib here; ggml DLLs and CUDA
rem runtime DLLs come from GgmlLibrary (declared as a public dependency).

set "SCRIPT_DIR=%~dp0"
set "SRC_ROOT=%SCRIPT_DIR%stable-diffusion.cpp"
set "BUILD_DIR=%SRC_ROOT%\build"
set "TP_DIR=%SCRIPT_DIR%..\Source\StableDiffusionCppLibrary"
set "INC_DST=%TP_DIR%\include"
set "LIB_DST=%TP_DIR%\lib\Win64"
set "BIN_DST=%TP_DIR%\bin\Win64"

set /a ISSUE_COUNT=0

if not exist "%BUILD_DIR%\bin\Release\stable-diffusion.dll" (
    echo [install] ERROR: stable-diffusion.dll not found:
    echo            "%BUILD_DIR%\bin\Release\stable-diffusion.dll"
    echo            Run build.bat first.
    set /a ISSUE_COUNT+=1
    goto :end
)

if not exist "%INC_DST%" mkdir "%INC_DST%"
if not exist "%LIB_DST%" mkdir "%LIB_DST%"
if not exist "%BIN_DST%" mkdir "%BIN_DST%"

rem ----- Wipe stale -----
rem Old layout staged CUDA runtime DLLs here under bin\Win64\CUDA\ when SD
rem had embedded ggml. Drop the per-backend subdirs.
echo [install] clearing stale staged artifacts...
del /q "%LIB_DST%\*.lib" >nul 2>&1
del /q "%BIN_DST%\*.dll" >nul 2>&1
if exist "%LIB_DST%\CUDA"   rmdir /s /q "%LIB_DST%\CUDA"
if exist "%LIB_DST%\Vulkan" rmdir /s /q "%LIB_DST%\Vulkan"
if exist "%BIN_DST%\CUDA"   rmdir /s /q "%BIN_DST%\CUDA"
if exist "%BIN_DST%\Vulkan" rmdir /s /q "%BIN_DST%\Vulkan"

rem ----- Header --------------------------------------------------------------
echo [install] copying stable-diffusion.h...
copy /y "%SRC_ROOT%\include\stable-diffusion.h" "%INC_DST%\" >nul
if errorlevel 1 (
    echo [install] ERROR: failed to copy stable-diffusion.h
    set /a ISSUE_COUNT+=1
)

rem ----- Import lib + DLL ----------------------------------------------------
echo [install] copying stable-diffusion.lib...
rem `dir /s /b` finds the one real stable-diffusion.lib in the build tree;
rem `for /r ... in (literal-name)` would iterate every subdir of build\
rem unconditionally and emit ghost paths for ones without the file.
set /a FOUND_LIB=0
for /f "delims=" %%F in ('dir /s /b "%BUILD_DIR%\stable-diffusion.lib" 2^>nul') do (
    copy /y "%%F" "%LIB_DST%\" >nul
    if errorlevel 1 (
        echo [install] ERROR: failed to copy %%~nxF
        set /a ISSUE_COUNT+=1
    ) else (
        set /a FOUND_LIB+=1
    )
)
if !FOUND_LIB! EQU 0 (
    echo [install] ERROR: stable-diffusion.lib not found under %BUILD_DIR%
    set /a ISSUE_COUNT+=1
)

echo [install] copying stable-diffusion.dll...
copy /y "%BUILD_DIR%\bin\Release\stable-diffusion.dll" "%BIN_DST%\" >nul
if errorlevel 1 (
    echo [install] ERROR: failed to copy stable-diffusion.dll
    set /a ISSUE_COUNT+=1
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
exit /b 0
