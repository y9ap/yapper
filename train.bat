@echo off
set D=%USERPROFILE%\yapper-training
if not exist "%D%" mkdir "%D%"
tasklist /fi "imagename eq trainer.exe" | find /i "trainer.exe" >nul && echo training is already running && pause && exit /b
copy /y "%~dp0yapper.exe" "%D%\trainer.exe" >nul
"%D%\trainer.exe" learn dir "%D%\run" net "%~dp0yapper.nnue" hours 1000 positions 5000000 nodes 3000
pause
