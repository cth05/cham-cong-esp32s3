@echo off
chcp 65001 >nul
title Demo FaceID ESP32-S3
set PYTHONUTF8=1
"D:\esp\espressif\python_env\idf5.5_py3.12_env\Scripts\python.exe" "%~dp0demo_faceid.py" %*
pause
