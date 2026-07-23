@echo off
setlocal EnableDelayedExpansion

rem Copy llama.cpp build artifacts into the LlamaCppLibrary ThirdParty layout.
rem
rem Source : llama.cpp\build\...
rem Target : ..\Source\LlamaCppLibrary\{include,lib\Win64,bin\Win64}
rem
rem We stage only llama.h + llama.dll/.lib here; ggml headers + DLLs live in
rem the sibling GgmlLibrary module (LlamaCppLibrary.Build.cs declares it as a
rem public dependency so consumers see ggml.h via include propagation).

set "SCRIPT_DIR=%~dp0"
set "SRC_ROOT=%SCRIPT_DIR%llama.cpp"
set "BUILD_DIR=%SRC_ROOT%\build"
set "TP_DIR=%SCRIPT_DIR%..\Source\LlamaCppLibrary"
set "INC_DST=%TP_DIR%\include"
set "LIB_DST=%TP_DIR%\lib\Win64"
set "BIN_DST=%TP_DIR%\bin\Win64"

set /a ISSUE_COUNT=0

if not exist "%BUILD_DIR%\bin\Release\llama.dll" (
    echo [install] ERROR: llama.dll not found:
    echo            "%BUILD_DIR%\bin\Release\llama.dll"
    echo            Run build.bat first.
    set /a ISSUE_COUNT+=1
    goto :end
)

if not exist "%INC_DST%" mkdir "%INC_DST%"
if not exist "%LIB_DST%" mkdir "%LIB_DST%"
if not exist "%BIN_DST%" mkdir "%BIN_DST%"

rem ----- Wipe stale -----
rem Old layout had ggml-*.lib + ggml-*.dll staged here too; drop them so a
rem leftover ggml-base.lib from the static-link era doesn't get linked in
rem alongside the GgmlLibrary one (would cause LNK2005 multiply-defined).
echo [install] clearing stale staged artifacts...
del /q "%LIB_DST%\*.lib" >nul 2>&1
del /q "%BIN_DST%\*.dll" >nul 2>&1

rem ----- Header --------------------------------------------------------------
echo [install] copying llama.h...
copy /y "%SRC_ROOT%\include\llama.h" "%INC_DST%\" >nul
if errorlevel 1 (
    echo [install] ERROR: failed to copy llama.h
    set /a ISSUE_COUNT+=1
)

rem ----- Import lib + DLL ----------------------------------------------------
echo [install] copying llama.lib...
rem llama.lib lives under build\src\Release\ (per-target output dir, not under
rem build\Release\). Use `dir /s /b` to find it — `for /r ... in (literal-name)`
rem iterates every subdir without filtering for existence, so it would emit
rem one bogus path per build-tree subdir even when the file is only in one.
set /a FOUND_LIB=0
for /f "delims=" %%F in ('dir /s /b "%BUILD_DIR%\llama.lib" 2^>nul') do (
    copy /y "%%F" "%LIB_DST%\" >nul
    if errorlevel 1 (
        echo [install] ERROR: failed to copy %%~nxF
        set /a ISSUE_COUNT+=1
    ) else (
        set /a FOUND_LIB+=1
    )
)
if !FOUND_LIB! EQU 0 (
    echo [install] ERROR: llama.lib not found under %BUILD_DIR%
    set /a ISSUE_COUNT+=1
)

echo [install] copying llama.dll...
copy /y "%BUILD_DIR%\bin\Release\llama.dll" "%BIN_DST%\" >nul
if errorlevel 1 (
    echo [install] ERROR: failed to copy llama.dll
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
