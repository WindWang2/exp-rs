@echo off
REM Build targets in the verification-12 worktree. Usage: build_v12.cmd [target...]
REM Compile concurrency is clamped to the track ceiling (-j1, at most -j2).
REM The worktree root derives from this script's own location, so the checkout
REM can live anywhere; no machine-specific worktree path is hardcoded.
setlocal
set "ROOT=%~dp0..\.."
pushd "%ROOT%" || exit /b 1

set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
  echo build_v12: vcvars64.bat not found at "%VCVARS%" 1>&2
  popd
  exit /b 1
)
call "%VCVARS%" || (popd & exit /b 1)
set PATH=C:\Qt\Tools\Ninja;C:\deps\winflexbison;%PATH%
set CMAKE_BUILD_PARALLEL_LEVEL=1
set CTEST_PARALLEL_LEVEL=1
if "%~1"=="" (
  C:\Qt\Tools\CMake_64\bin\cmake.exe --build build-v12 --parallel 1
) else (
  C:\Qt\Tools\CMake_64\bin\cmake.exe --build build-v12 --parallel 1 --target %*
)
if errorlevel 1 (popd & exit /b 1)
popd
