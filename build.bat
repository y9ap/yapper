@echo off
setlocal
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set VS=%%i
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%~dp0obj" mkdir "%~dp0obj"
cd /d "%~dp0"
cl /nologo /std:c++20 /O2 /Ob3 /GL /Gw /arch:AVX2 /fp:fast /EHsc /MT /W3 /DNDEBUG /D_CRT_SECURE_NO_WARNINGS /MP /Foobj\ src\*.cpp /Fe:yapper.exe /link /LTCG /STACK:16777216
exit /b %errorlevel%
