@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" >nul
cmake --build Y:\TLKR\build --config Release > Y:\TLKR\ref\tlkr_build6.log 2>&1
if exist "Y:\TLKR\build\TalkerLPC_artefacts\Release\VST3\TAWKR.vst3\Contents\x86_64-win\TAWKR.vst3" (
  rmdir /S /Q "C:\Program Files\Common Files\VST3\TAWKR.vst3"
  xcopy /E /I /Y "Y:\TLKR\build\TalkerLPC_artefacts\Release\VST3\TAWKR.vst3" "C:\Program Files\Common Files\VST3\TAWKR.vst3" >> Y:\TLKR\ref\tlkr_build6.log 2>&1
  echo INSTALL_OK >> Y:\TLKR\ref\tlkr_build6.log
) else (
  echo INSTALL_SKIPPED_NO_BINARY >> Y:\TLKR\ref\tlkr_build6.log
)
echo BUILD_FINISHED >> Y:\TLKR\ref\tlkr_build6.log
