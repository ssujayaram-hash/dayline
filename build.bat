@echo off
setlocal
if not exist build mkdir build
g++ -std=c++17 -O2 -Wall -Wextra -Isrc src/main.cpp src/models.cpp src/categorizer.cpp src/storage.cpp src/analytics.cpp src/simulator.cpp src/ui.cpp src/server.cpp -lws2_32 -o build\dayline.exe
if %errorlevel% neq 0 (
    echo Build failed.
    exit /b %errorlevel%
)
echo Build succeeded: build\dayline.exe
