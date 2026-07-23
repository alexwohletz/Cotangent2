@echo off
rem Configure + build llama.cpp as a shared library against the external ggml
rem produced by Plugins\GSMLToolkit\_build_ggml. Output: llama.dll + llama.lib
rem (no ggml*.dll — those live in GgmlLibrary). Output goes to
rem llama.cpp\build\... ; install.bat then stages into LlamaCppLibrary.
rem
rem LLAMA_USE_SYSTEM_GGML=ON: skip llama.cpp's bundled ggml, find_package the
rem one we built in _build_ggml. ggml_DIR points at the ggmlConfig.cmake
rem produced by _build_ggml\install.bat (in _build_ggml\_install\lib\cmake\ggml).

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

rem ggml-config.cmake (when configured with GGML_BACKEND_DL=ON) creates the
rem ggml::ggml-base / ggml::ggml imported targets but never sets
rem INTERFACE_INCLUDE_DIRECTORIES on them — the include-dir attach is inside
rem the per-backend foreach which the BACKEND_DL branch skips entirely. So
rem llama.cpp's target_link_libraries(ggml::ggml) doesn't carry over the
rem include path, and llama.h's `#include "ggml.h"` fails to find it.
rem
rem Workaround: stuff the ggml include dir into CMAKE_{C,CXX}_FLAGS so MSVC
rem sees it on /I for every TU. Same for sam3 / stable-diffusion builds.
set "GGML_INCLUDE=%GGML_INSTALL%\include"

cd llama.cpp
cmake -B build -G "Visual Studio 17 2022" -A x64 ^
    -T "v143,version=%MSVC_TOOLSET%" ^
    -DCMAKE_SYSTEM_VERSION=%WIN_SDK% ^
    -DBUILD_SHARED_LIBS=ON ^
    -DLLAMA_USE_SYSTEM_GGML=ON ^
    "-Dggml_DIR=%GGML_DIR%" ^
    -DLLAMA_BUILD_COMMON=OFF ^
    -DLLAMA_BUILD_TESTS=OFF ^
    -DLLAMA_BUILD_EXAMPLES=OFF ^
    -DLLAMA_BUILD_TOOLS=OFF ^
    -DLLAMA_BUILD_SERVER=OFF ^
    -DLLAMA_BUILD_APP=OFF ^
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL ^
    -DCMAKE_BUILD_TYPE=Release ^
    "-DCMAKE_C_FLAGS=/I\"%GGML_INCLUDE%\"" ^
    "-DCMAKE_CXX_FLAGS=/EHsc /GR /D_USE_STD_VECTOR_ALGORITHMS=0 /I\"%GGML_INCLUDE%\""
if errorlevel 1 (
    echo [build] ERROR: cmake configure failed.
    exit /b 1
)
cmake --build build --config Release -j
if errorlevel 1 (
    echo [build] ERROR: cmake build failed.
    exit /b 1
)

echo [build] done. Next: run install.bat to stage into LlamaCppLibrary.
exit /b 0
