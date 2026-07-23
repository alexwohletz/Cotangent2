@echo off
setlocal
rem Configure + build ggml's Vulkan backend as a shared library plugin.
rem
rem Output goes to ggml\build-vulkan\... ; install.bat then stages the DLLs +
rem import libs into ..\Source\GgmlLibrary\.
rem
rem Requires the Vulkan SDK (VULKAN_SDK env var). CPU backend is also built
rem (sibling DLL) so the install dir is self-sufficient if Vulkan isn't usable
rem at deploy time.
rem
rem MAX_PATH workaround: the Vulkan backend builds vulkan-shaders-gen as a
rem nested ExternalProject (build-vulkan\src\ggml-vulkan\
rem vulkan-shaders-gen-prefix\src\vulkan-shaders-gen-build\...). Combined with
rem this repo's deep absolute prefix the intermediate paths blow past the
rem Windows 260-char MAX_PATH limit and the build fails. So we subst a drive
rem letter onto this directory and build from there, collapsing the ~69-char
rem prefix to 3 chars ("V:\"). The CUDA/CPU builds don't need this (no nested
rem shader-gen ExternalProject). Override the drive letter via arg 1 if V: is
rem taken (e.g. build_vulkan.bat W).

if not defined VULKAN_SDK (
    echo [build_vulkan] ERROR: VULKAN_SDK is not set. Install the LunarG Vulkan SDK and re-run.
    exit /b 1
)
if not exist "%VULKAN_SDK%\Include\vulkan\vulkan.h" (
    echo [build_vulkan] ERROR: %%VULKAN_SDK%%=%VULKAN_SDK%
    echo                       does not contain Include\vulkan\vulkan.h.
    exit /b 1
)
echo [build_vulkan] VULKAN_SDK=%VULKAN_SDK%

rem MSVC toolset + Windows SDK pinned (must match the UE engine build environment).
for /f "usebackq tokens=*" %%i in ("%~dp0MSVCTOOLSET_VERSION.txt") do set "MSVC_TOOLSET=%%i"
for /f "usebackq tokens=*" %%i in ("%~dp0WINPLATFORM_VERSION.txt") do set "WIN_SDK=%%i"

rem ----- subst onto a short drive letter (MAX_PATH workaround) ----------------
set "SUBST_DRIVE=%~1"
if "%SUBST_DRIVE%"=="" set "SUBST_DRIVE=V"
set "SUBST_DRIVE=%SUBST_DRIVE::=%"
set "HERE=%~dp0"
set "HERE=%HERE:~0,-1%"
echo [build_vulkan] mapping %SUBST_DRIVE%: -^> "%HERE%" to keep build paths under MAX_PATH
subst %SUBST_DRIVE%: /d >nul 2>&1
subst %SUBST_DRIVE%: "%HERE%"
if errorlevel 1 (
    echo [build_vulkan] ERROR: subst failed for %SUBST_DRIVE%:. Is the drive letter free?
    echo                       Pass a free letter as arg 1, e.g. build_vulkan.bat W
    exit /b 1
)
pushd %SUBST_DRIVE%:\

rem NOTE: install prefix uses the real %~dp0 path (not the subst drive) so no
rem V:\ paths leak into the staged _install tree. %~dp0 is fixed at the script's
rem invocation path and is unaffected by pushd/cd.
cd ggml
cmake -B build-vulkan -G "Visual Studio 17 2022" -A x64 ^
    -T "v143,version=%MSVC_TOOLSET%" ^
    -DCMAKE_SYSTEM_VERSION=%WIN_SDK% ^
    -DBUILD_SHARED_LIBS=ON ^
    -DGGML_BACKEND_DL=ON ^
    -DGGML_CPU=ON ^
    -DGGML_NATIVE=OFF ^
    -DGGML_CPU_ALL_VARIANTS=ON ^
    -DGGML_CUDA=OFF ^
    -DGGML_VULKAN=ON ^
    -DGGML_BUILD_EXAMPLES=OFF ^
    -DGGML_BUILD_TESTS=OFF ^
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL ^
    -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 (
    echo [build_vulkan] ERROR: cmake configure failed.
    set "RC=1"
    goto :cleanup
)
cmake --build build-vulkan --config Release -j
if errorlevel 1 (
    echo [build_vulkan] ERROR: cmake build failed.
    set "RC=1"
    goto :cleanup
)
cmake --install build-vulkan --config Release --prefix "%~dp0_install"
if errorlevel 1 (
    echo [build_vulkan] ERROR: cmake install failed.
    set "RC=1"
    goto :cleanup
)
set "RC=0"

:cleanup
popd
subst %SUBST_DRIVE%: /d >nul 2>&1
if "%RC%"=="0" (
    echo [build_vulkan] done. Installed into "%~dp0_install".
    echo                   Run install.bat next to stage into GgmlLibrary.
) else (
    echo [build_vulkan] FAILED ^(see errors above^). Removed %SUBST_DRIVE%: mapping.
)
exit /b %RC%
