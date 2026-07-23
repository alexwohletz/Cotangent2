@echo off
rem Clone ggml-org/llama.cpp. Run once before build.bat / install.bat.

where cmake >nul 2>&1
if errorlevel 1 (
    echo [setup] ERROR: cmake not found on PATH. Install CMake 3.14+ and re-run.
    exit /b 1
)

if not exist llama.cpp (
    git clone --recursive https://github.com/ggml-org/llama.cpp.git
    if errorlevel 1 (
        echo [setup] ERROR: git clone failed.
        exit /b 1
    )
) else (
    echo [setup] llama.cpp clone already present; fetching latest.
    cd llama.cpp
    git pull --recurse-submodules
    cd ..
)

echo [setup] done. Next: run build.bat then install.bat.
echo                Make sure Plugins\GSMLToolkit\_build_ggml\install.bat has been run first
echo                ^(llama.cpp's configure consumes that ggml install via LLAMA_USE_SYSTEM_GGML=ON^).
exit /b 0
