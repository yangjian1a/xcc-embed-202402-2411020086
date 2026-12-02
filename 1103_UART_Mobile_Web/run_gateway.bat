@echo off
cd /d "%~dp0"
"%~dp0runtime\python.exe" -B gateway.py --port COM5 --baud 115200 --http-port 8765
pause
