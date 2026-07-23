@echo off
rem Clone rms80/stable-diffusion.cpp (Gradientspace fork). Run once before
rem build.bat / install.bat. Upstream is leejet/stable-diffusion.cpp; the fork
rem carries local changes needed for GSMLToolkit integration.

where cmake >nul 2>&1
if errorlevel 1 (
    echo [setup] ERROR: cmake not found on PATH. Install CMake 3.14+ and re-run.
    exit /b 1
)

if not exist stable-diffusion.cpp (
    git clone --recursive https://github.com/rms80/stable-diffusion.cpp.git
    if errorlevel 1 (
        echo [setup] ERROR: git clone failed.
        exit /b 1
    )
) else (
    echo [setup] stable-diffusion.cpp clone already present; fetching latest.
    cd stable-diffusion.cpp
    git pull --recurse-submodules
    cd ..
)

echo [setup] done. Next: run build.bat then install.bat.
echo                Make sure Plugins\GSMLToolkit\_build_ggml\install.bat has been run first
echo                ^(stable-diffusion.cpp's configure consumes that ggml install via SD_USE_SYSTEM_GGML=ON^).
exit /b 0
