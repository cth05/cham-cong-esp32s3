@echo off
chcp 65001 >nul
title Thiet bi cham cong gia lap
set PYTHONUTF8=1
"D:\esp\espressif\python_env\idf5.5_py3.12_env\Scripts\python.exe" -B "%~dp0gia_lap.py" %*
pause
