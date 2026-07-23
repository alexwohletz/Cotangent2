@echo off
rem Configure + build stable-diffusion.cpp as a shared library against the
rem external ggml produced by Plugins\GSMLToolkit\_build_ggml. Output:
rem stable-diffusion.dll + stable-diffusion.lib (no ggml*.dll — those live
rem in GgmlLibrary). Output goes to stable-diffusion.cpp\build\... ;
rem install.bat then stages into StableDiffusionCppLibrary.
rem
rem Pre-consolidation, this dll had ggml linked statically *inside* it (the
rem default for SD_BUILD_SHARED_LIB=ON without SD_USE_SYSTEM_GGML). That made
rem SD isolated but bloated the binary and meant we couldn't share ggml's
rem GPU backend allocator with sam3 / llama. Now stable-diffusion.dll
rem dynamically links against ggml-base.dll out of GgmlLibrary like the
rem other two consumers.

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

cd stable-diffusion.cpp
cmake -B build -G "Visual Studio 17 2022" -A x64 ^
    -T "v143,version=%MSVC_TOOLSET%" ^
    -DCMAKE_SYSTEM_VERSION=%WIN_SDK% ^
    -DSD_BUILD_SHARED_LIBS=ON ^
    -DSD_USE_SYSTEM_GGML=ON ^
    "-Dggml_DIR=%GGML_DIR%" ^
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

echo [build] done. Next: run install.bat to stage into StableDiffusionCppLibrary.
exit /b 0
