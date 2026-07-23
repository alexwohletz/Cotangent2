@echo off
rem Configure + build sam3.cpp as a shared library against the external ggml
rem produced by Plugins\GSMLToolkit\_build_ggml. Output: sam3.dll + sam3.lib
rem (no ggml*.dll — those live in GgmlLibrary). Output goes to
rem sam3.cpp\build\... ; install.bat then stages into Sam3CppLibrary.
rem
rem SAM3_USE_EXTERNAL_GGML=ON: skip sam3.cpp's bundled ggml subdir, use
rem find_package(ggml CONFIG). Requires the rms80/sam3.cpp fork (upstream
rem PABannier/sam3.cpp lacks this option). ggml_DIR points at the
rem ggmlConfig.cmake produced by _build_ggml\install.bat.
rem
rem BUILD_SHARED_LIBS=ON + SAM3_API dllexport: sam3.cpp's public symbols are
rem exported as a DLL so the runtime UE module can resolve them at delay-load
rem time. (Also a rms80/sam3.cpp patch — see SAM3_SHARED/SAM3_BUILD in sam3.h.)

for /f "usebackq tokens=*" %%i in ("%~dp0MSVCTOOLSET_VERSION.txt") do set "MSVC_TOOLSET=%%i"
for /f "usebackq tokens=*" %%i in ("%~dp0WINPLATFORM_VERSION.txt") do set "WIN_SDK=%%i"

set "GGML_INSTALL=%~dp0..\_build_ggml\_install"
set "GGML_DIR=%GGML_INSTALL%\lib\cmake\ggml"

rem ggml's cmake install writes ggml-config.cmake (lowercase-hyphenated, the
rem older cmake convention). find_package(ggml CONFIG) below picks up either
rem form, but the pre-flight check has to match what cmake actually wrote.
if not exist "%GGML_DIR%\ggml-config.cmake" (
    echo [build] ERROR: ggml-config.cmake not found:
    echo               "%GGML_DIR%\ggml-config.cmake"
    echo         Run Plugins\GSMLToolkit\_build_ggml\build_*.bat first.
    exit /b 1
)

rem Workaround for ggml-config.cmake's missing INTERFACE_INCLUDE_DIRECTORIES
rem when BACKEND_DL=ON — see _build_llamacpp/build.bat for the explanation.
set "GGML_INCLUDE=%GGML_INSTALL%\include"

rem Activate sam3.cpp's CUDA/Vulkan op workarounds (sam3_win_part / win_unpart /
rem attn_ext / global_mean_dim0). With GGML_BACKEND_DL=ON the install ggml-config
rem doesn't attach a GGML_USE_<backend> compile def to ggml::ggml, so we set them
rem here unconditionally to match the shared GgmlLibrary's plugin set.
rem
rem Both are safe to leave on permanently: each guards #if defined(A) || defined(B)
rem so the workaround compiles once whether one or both backends are present at
rem runtime, and the optional `#include "ggml-cuda.h"` / `"ggml-vulkan.h"` headers
rem are header-only declarations sam3.cpp itself never calls into (it goes through
rem the generic ggml_backend_dev_by_type registry path). Both headers are present
rem in the GgmlLibrary install dir because ggml installs them all regardless of
rem which backend plugin DLLs were actually built.
rem
rem Without these defines, the native GGML_OP_WIN_PART path gets compiled into
rem sam3 and hits a missing-kernel assert (`GGML_ASSERT(ok)` in ggml-cuda.cu /
rem ggml-vulkan.cpp) the first time SAM's ViT runs window-partitioned attention.
set "SAM3_BACKEND_DEFS=/DGGML_USE_CUDA /DGGML_USE_VULKAN"

cd sam3.cpp
cmake -B build -G "Visual Studio 17 2022" -A x64 ^
    -T "v143,version=%MSVC_TOOLSET%" ^
    -DCMAKE_SYSTEM_VERSION=%WIN_SDK% ^
    -DBUILD_SHARED_LIBS=ON ^
    -DSAM3_USE_EXTERNAL_GGML=ON ^
    "-Dggml_DIR=%GGML_DIR%" ^
    -DSAM3_BUILD_EXAMPLES=OFF ^
    -DSAM3_BUILD_TESTS=OFF ^
    -DSAM3_METAL=OFF ^
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL ^
    -DCMAKE_BUILD_TYPE=Release ^
    "-DCMAKE_C_FLAGS=/I\"%GGML_INCLUDE%\" %SAM3_BACKEND_DEFS%" ^
    "-DCMAKE_CXX_FLAGS=/EHsc /GR /D_USE_STD_VECTOR_ALGORITHMS=0 /I\"%GGML_INCLUDE%\" %SAM3_BACKEND_DEFS%"
if errorlevel 1 (
    echo [build] ERROR: cmake configure failed.
    exit /b 1
)
cmake --build build --config Release -j
if errorlevel 1 (
    echo [build] ERROR: cmake build failed.
    exit /b 1
)

echo [build] done. Next: run install.bat to stage into Sam3CppLibrary.
exit /b 0
