@echo off
setlocal

set "ROOT=%~dp0.."
pushd "%ROOT%" >nul

git pull --rebase 1>nul 2>nul

set "BUILD_DIR=%ROOT%\build_win"
set "TARGET=%1"
if "%TARGET%"=="" set "TARGET=all"
set "CONFIG=Debug"

cmake -S "%ROOT%" -B "%BUILD_DIR%"
if errorlevel 1 goto :fail

if "%TARGET%"=="all" (
  cmake --build "%BUILD_DIR%" --config %CONFIG%
) else if "%TARGET%"=="lab1" (
  cmake --build "%BUILD_DIR%" --target lab1_hello --config %CONFIG%
) else if "%TARGET%"=="lab2" (
  cmake --build "%BUILD_DIR%" --target lab2_process_runner_test --config %CONFIG%
) else (
  echo Unknown target: %TARGET% (use: all ^| lab1 ^| lab2)
  popd >nul
  exit /b 2
)

echo Binaries: %BUILD_DIR%\bin
popd >nul
exit /b 0

:fail
popd >nul
exit /b 1
