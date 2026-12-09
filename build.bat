@echo off
rem Compila o Simple Video Editor (Release) usando o Visual Studio + vcpkg embutido.
rem A primeira compilacao demora (o vcpkg compila o FFmpeg); as seguintes sao rapidas.
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VS=%%i"
if not defined VS (
  echo Visual Studio nao encontrado.
  exit /b 1
)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

cmake -S "%~dp0." -B "%~dp0build" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_TOOLCHAIN_FILE="%VS%\VC\vcpkg\scripts\buildsystems\vcpkg.cmake" ^
  -DVCPKG_TARGET_TRIPLET=x64-windows-static || exit /b 1
cmake --build "%~dp0build" || exit /b 1

echo.
echo Pronto: %~dp0build\SimpleVideoEditor.exe
