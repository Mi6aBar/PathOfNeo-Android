@echo off
setlocal
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat" || exit /b 1
pushd "%~dp0"
cl.exe /nologo /LD /MT /O2 /EHsc /std:c++17 /utf-8 movies.cpp user32.lib /Fe:zzz_MatrixSFDFrameRateFix.asi
if errorlevel 1 exit /b 1
if not exist assets mkdir assets
copy /y zzz_MatrixSFDFrameRateFix.asi assets\neo-timing.asi >nul || exit /b 1
popd
