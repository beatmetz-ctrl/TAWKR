@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" >nul
cmake --build Y:\TLKR\build --config Release > Y:\TLKR\ref\tlkr_build5.log 2>&1
echo BUILD_FINISHED >> Y:\TLKR\ref\tlkr_build5.log
