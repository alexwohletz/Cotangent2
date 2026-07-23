@echo off
rem Clone the rms80/sam3.cpp fork. The fork carries the SAM3_USE_EXTERNAL_GGML
rem + BUILD_SHARED_LIBS + SAM3_API patch needed for shared-ggml consumption
rem (upstream PABannier/sam3.cpp is static + bundled-ggml only).
rem
rem Run once before build.bat / install.bat.

where cmake >nul 2>&1
if errorlevel 1 (
    echo [setup] ERROR: cmake not found on PATH. Install CMake 3.14+ and re-run.
    exit /b 1
)

if not exist sam3.cpp (
    git clone --recursive https://github.com/rms80/sam3.cpp.git
    if errorlevel 1 (
        echo [setup] ERROR: git clone failed.
        exit /b 1
    )
) else (
    echo [setup] sam3.cpp clone already present; fetching latest.
    cd sam3.cpp
    git pull --recurse-submodules
    cd ..
)

echo [setup] done. Next: run build.bat then install.bat.
echo                Make sure Plugins\GSMLToolkit\_build_ggml\install.bat has been run first
echo                ^(sam3.cpp's configure consumes that ggml install via SAM3_USE_EXTERNAL_GGML=ON^).
exit /b 0
