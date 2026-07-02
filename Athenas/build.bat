@echo off
echo ========================================
echo    ATHENAS v3.0 - Build
echo ========================================
echo.

where g++ >nul 2>nul
if %ERRORLEVEL% NEQ 0 (
    echo [!] g++ not found. Install MinGW-w64.
    exit /b 1
)

echo [1/2] Server...
g++ -std=c++17 -O3 -march=native -flto -o bin\athenas-server.exe src\server.cpp -lws2_32 -pthread
if %ERRORLEVEL% NEQ 0 (echo [!] FAILED & exit /b 1)
echo [OK]

echo [2/2] CLI...
g++ -std=c++17 -O3 -march=native -flto -o bin\athenas.exe src\cli.cpp -lws2_32
if %ERRORLEVEL% NEQ 0 (echo [!] FAILED & exit /b 1)
echo [OK]

echo.
echo Done. bin\athenas-server.exe
