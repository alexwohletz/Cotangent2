@echo off
setlocal EnableDelayedExpansion

rem Copy sam3.cpp build artifacts into the Sam3CppLibrary ThirdParty layout.
rem
rem Source : sam3.cpp\build\...
rem Target : ..\Source\Sam3CppLibrary\{include,lib\Win64,bin\Win64}
rem
rem We stage only sam3.h + sam3.dll/.lib here; ggml headers + DLLs + CUDA
rem runtime DLLs all come from GgmlLibrary (which Sam3CppLibrary.Build.cs
rem declares as a public dependency).

set "SCRIPT_DIR=%~dp0"
set "SRC_ROOT=%SCRIPT_DIR%sam3.cpp"
set "BUILD_DIR=%SRC_ROOT%\build"
set "TP_DIR=%SCRIPT_DIR%..\Source\Sam3CppLibrary"
set "INC_DST=%TP_DIR%\include"
set "LIB_DST=%TP_DIR%\lib\Win64"
set "BIN_DST=%TP_DIR%\bin\Win64"

rem sam3.cpp's CMakeLists.txt doesn't set CMAKE_RUNTIME_OUTPUT_DIRECTORY (unlike
rem llama.cpp / stable-diffusion.cpp which redirect to bin/), so MSVC drops
rem sam3.dll into the default build\Release\. We resolve both .dll and .lib via
rem `dir /s /b` below, so this is just an early-fail probe to tell the user
rem to run build.bat first.
set /a FOUND_PROBE=0
for /f "delims=" %%F in ('dir /s /b "%BUILD_DIR%\sam3.dll" 2^>nul') do set /a FOUND_PROBE+=1
if !FOUND_PROBE! EQU 0 (
    echo [install] ERROR: sam3.dll not found anywhere under "%BUILD_DIR%".
    echo            Run build.bat first. ^(Confirm the rms80/sam3.cpp fork is
    echo            checked out and BUILD_SHARED_LIBS=ON took effect.^)
    exit /b 1
)

if not exist "%INC_DST%" mkdir "%INC_DST%"
if not exist "%LIB_DST%" mkdir "%LIB_DST%"
if not exist "%BIN_DST%" mkdir "%BIN_DST%"

rem ----- Wipe stale -----
rem Old layout staged ggml-*.lib + CUDA runtime DLLs here. Drop them so they
rem don't multiply-define against GgmlLibrary's set (or, worse, sit on disk
rem with a different ggml ABI than llama+sd ended up linked against).
echo [install] clearing stale staged artifacts...
del /q "%LIB_DST%\*.lib" >nul 2>&1
del /q "%BIN_DST%\*.dll" >nul 2>&1
rem Also drop the per-backend subdirs the old Sam3Cpp/_build/install_cuda.bat
rem created (lib\Win64\CUDA\, bin\Win64\CUDA\, lib\Win64\Vulkan\, ...).
if exist "%LIB_DST%\CUDA"   rmdir /s /q "%LIB_DST%\CUDA"
if exist "%LIB_DST%\Vulkan" rmdir /s /q "%LIB_DST%\Vulkan"
if exist "%BIN_DST%\CUDA"   rmdir /s /q "%BIN_DST%\CUDA"
if exist "%BIN_DST%\Vulkan" rmdir /s /q "%BIN_DST%\Vulkan"

rem ----- Header --------------------------------------------------------------
echo [install] copying sam3.h...
copy /y "%SRC_ROOT%\sam3.h" "%INC_DST%\" >nul

rem ----- Import lib + DLL ----------------------------------------------------
echo [install] copying sam3.lib...
rem `dir /s /b` finds the one real sam3.lib in the build tree (under
rem build\Release\); `for /r ... in (sam3.lib)` would iterate every subdir
rem of build\ unconditionally and emit ghost paths for ones without the file.
for /f "delims=" %%F in ('dir /s /b "%BUILD_DIR%\sam3.lib" 2^>nul') do (
    copy /y "%%F" "%LIB_DST%\" >nul
)

echo [install] copying sam3.dll...
rem Same `dir /s /b` discovery as sam3.lib — sam3.cpp's CMakeLists leaves
rem CMAKE_RUNTIME_OUTPUT_DIRECTORY at its MSVC default (build\Release\),
rem not build\bin\Release\ like llama/sd do.
for /f "delims=" %%F in ('dir /s /b "%BUILD_DIR%\sam3.dll" 2^>nul') do (
    copy /y "%%F" "%BIN_DST%\" >nul
)

echo.
echo [install] done.
echo Staged into:
echo   %INC_DST%
echo   %LIB_DST%
echo   %BIN_DST%
exit /b 0
