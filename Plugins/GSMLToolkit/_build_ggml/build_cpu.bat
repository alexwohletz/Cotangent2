@echo off
rem Configure + build ggml's CPU backend as a shared library plugin.
rem
rem Output goes to ggml\build-cpu\... ; install.bat then stages the DLLs +
rem import libs into ..\Source\GgmlLibrary\.
rem
rem GGML_BACKEND_DL=ON makes ggml-cpu a dynamically-loadable backend plugin
rem (sibling to ggml-base.dll). The runtime calls ggml_backend_load_all() to
rem discover and register whichever backend DLLs are present in the same
rem directory as ggml-base.dll — so building backends independently and
rem mix-and-matching them at deploy time is a first-class workflow.

rem MSVC toolset + Windows SDK pinned via sibling text files (must match the UE
rem engine build environment). Without pinning, cmake picks the newest installed
rem versions; the resulting DLL would reference vectorized STL helpers in newer
rem msvcp140_2.dll that an older UE link can't resolve.
for /f "usebackq tokens=*" %%i in ("%~dp0MSVCTOOLSET_VERSION.txt") do set "MSVC_TOOLSET=%%i"
for /f "usebackq tokens=*" %%i in ("%~dp0WINPLATFORM_VERSION.txt") do set "WIN_SDK=%%i"

cd ggml
cmake -B build-cpu -G "Visual Studio 17 2022" -A x64 ^
    -T "v143,version=%MSVC_TOOLSET%" ^
    -DCMAKE_SYSTEM_VERSION=%WIN_SDK% ^
    -DBUILD_SHARED_LIBS=ON ^
    -DGGML_BACKEND_DL=ON ^
    -DGGML_CPU=ON ^
    -DGGML_NATIVE=OFF ^
    -DGGML_CPU_ALL_VARIANTS=ON ^
    -DGGML_CUDA=OFF ^
    -DGGML_VULKAN=OFF ^
    -DGGML_BUILD_EXAMPLES=OFF ^
    -DGGML_BUILD_TESTS=OFF ^
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL ^
    -DCMAKE_BUILD_TYPE=Release ^
    "-DCMAKE_CXX_FLAGS=/EHsc /GR /D_USE_STD_VECTOR_ALGORITHMS=0"
if errorlevel 1 (
    echo [build_cpu] ERROR: cmake configure failed.
    exit /b 1
)
cmake --build build-cpu --config Release -j
if errorlevel 1 (
    echo [build_cpu] ERROR: cmake build failed.
    exit /b 1
)
cmake --install build-cpu --config Release --prefix "%~dp0_install"
if errorlevel 1 (
    echo [build_cpu] ERROR: cmake install failed.
    exit /b 1
)

echo [build_cpu] done. Installed into "%~dp0_install".
echo                Run install.bat next to stage into GgmlLibrary.
exit /b 0
