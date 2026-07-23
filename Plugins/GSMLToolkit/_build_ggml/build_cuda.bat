@echo off
rem Configure + build ggml's CUDA backend as a shared library plugin.
rem
rem Output goes to ggml\build-cuda\... ; install.bat then stages the DLLs +
rem import libs into ..\Source\GgmlLibrary\.
rem
rem CPU backend is also built here (sibling DLL) so a single GGML_BACKEND_DL
rem build dir is enough to run on CPU when CUDA is unavailable. Vulkan is left
rem off — run build_vulkan.bat separately if you also want that backend.

where nvcc >nul 2>&1
if errorlevel 1 (
    echo [build_cuda] ERROR: nvcc not found on PATH. Install the CUDA Toolkit ^(12.x^) and re-run.
    exit /b 1
)
nvcc --version
if errorlevel 1 (
    echo [build_cuda] ERROR: 'nvcc --version' failed.
    exit /b 1
)

rem MSVC toolset + Windows SDK pinned via sibling text files (must match the UE
rem engine build environment). Without pinning, cmake picks the newest installed
rem versions whose <filesystem> impl emits calls to vectorized STL helpers
rem (__std_search_2, __std_find_last_trivial_2 in msvcp140_2.dll) that aren't
rem exported by older msvcprt.lib — so the UE link can't resolve them.
for /f "usebackq tokens=*" %%i in ("%~dp0MSVCTOOLSET_VERSION.txt") do set "MSVC_TOOLSET=%%i"
for /f "usebackq tokens=*" %%i in ("%~dp0WINPLATFORM_VERSION.txt") do set "WIN_SDK=%%i"

cd ggml
cmake -B build-cuda -G "Visual Studio 17 2022" -A x64 ^
    -T "v143,version=%MSVC_TOOLSET%" ^
    -DCMAKE_SYSTEM_VERSION=%WIN_SDK% ^
    -DBUILD_SHARED_LIBS=ON ^
    -DGGML_BACKEND_DL=ON ^
    -DGGML_CPU=ON ^
    -DGGML_NATIVE=OFF ^
    -DGGML_CPU_ALL_VARIANTS=ON ^
    -DGGML_CUDA=ON ^
    -DGGML_VULKAN=OFF ^
    -DGGML_BUILD_EXAMPLES=OFF ^
    -DGGML_BUILD_TESTS=OFF ^
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL ^
    -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 (
    echo [build_cuda] ERROR: cmake configure failed.
    exit /b 1
)
cmake --build build-cuda --config Release -j
if errorlevel 1 (
    echo [build_cuda] ERROR: cmake build failed.
    exit /b 1
)
cmake --install build-cuda --config Release --prefix "%~dp0_install"
if errorlevel 1 (
    echo [build_cuda] ERROR: cmake install failed.
    exit /b 1
)

echo [build_cuda] done. Installed into "%~dp0_install".
echo                 Run install.bat next to stage into GgmlLibrary.
exit /b 0
