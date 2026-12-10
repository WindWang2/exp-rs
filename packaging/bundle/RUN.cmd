@echo off
rem RUN.cmd - offline lab 1, end to end (goal D7). Must stay network-free.
rem Run from the bundle root (or double-click in Explorer; it relocates itself).
rem ASCII-only text: classroom consoles are not guaranteed to be UTF-8.
rem
rem Unattended runs: set SICNU_NO_PAUSE=1 (or run under a scheduler) to skip
rem the interactive pauses. The real child exit codes are always preserved -
rem this wrapper never coalesces a failure to a generic 1.
setlocal
set "BUNDLE=%~dp0"
for %%I in ("%BUNDLE:~0,-1%") do set "BUNDLE=%%~fI"
cd /d "%BUNDLE%"

set "SICNU_OFFLINE=1"
rem The bundle's grading rules live in data\labs\grading; point the grader at
rem them explicitly - a clean classroom machine has no source tree to walk.
set "SICNU_LAB_RULES_DIR=%BUNDLE%\data\labs\grading"
rem Projection/GDAL databases shipped with the bundle (proj.db identifies the
rem EPSG authorities the grading rules compare against).
set "PROJ_DATA=%BUNDLE%\data\runtime\proj"
set "GDAL_DATA=%BUNDLE%\data\runtime\gdal"
if not defined QT_QPA_PLATFORM set "QT_QPA_PLATFORM=offscreen"
rem Runtime DLLs live next to the CLI (windeployqt + QGIS runtime in bin\).
set "PATH=%BUNDLE%\bin;%PATH%"

echo === [1/3] sample data ===
rem Skip only when the foundry verifier proves the manifest contents are
rem complete; a manifest left by an interrupted or corrupted run must not
rem skip regeneration.
if not exist "data\samples\manifest.json" goto :generate_samples
if not exist "bin\sicnu_generate_samples.exe" goto :missing_generator
echo     data\samples manifest found - verifying completeness.
bin\sicnu_generate_samples.exe --verify "--out=data\samples"
set "RC=%errorlevel%"
if "%RC%"=="0" goto :samples_verified
echo     sample verification reported drift/missing files ^(exit %RC%^) - regenerating.
goto :generate_samples

:samples_verified
echo     data\samples verified - skipping generation.
goto :pipeline

:generate_samples
if not exist "bin\sicnu_generate_samples.exe" goto :missing_generator
bin\sicnu_generate_samples.exe --out=data\samples
set "RC=%errorlevel%"
if not "%RC%"=="0" (
  echo ERROR: sample generation failed ^(exit %RC%^).
  call :Pause
  exit /b %RC%
)
goto :pipeline

:missing_generator
echo ERROR: bin\sicnu_generate_samples.exe missing - bundle incomplete.
call :Pause
exit /b 1

:pipeline
echo === [2/3] lab 1 pipeline ^(NDVI, offline^) ===
if not exist "bin\sicnu_geo_rs_cli.exe" (
  echo ERROR: bin\sicnu_geo_rs_cli.exe missing - bundle incomplete.
  call :Pause
  exit /b 1
)
if not exist "output" mkdir "output"
bin\sicnu_geo_rs_cli.exe --offline --pipeline "labs\lab1\lab1_ndvi.pipeline.json"
set "RC=%errorlevel%"
if not "%RC%"=="0" (
  echo ERROR: pipeline failed ^(exit %RC%^) - see messages above.
  call :Pause
  exit /b %RC%
)

echo === [3/3] grading lab 1 ===
bin\sicnu_geo_rs_cli.exe --offline lab --lab ndvi_basics --grade "output\lab1_ndvi.tif" --out "output\lab1_report.json"
set "RC=%errorlevel%"
echo.
if "%RC%"=="0" (
  echo RESULT: lab 1 PASSED. Report: output\lab1_report.json
) else if "%RC%"=="1" (
  echo RESULT: lab 1 graded BELOW the pass line. See output\lab1_report.json
) else (
  echo RESULT: lab 1 could not be graded ^(exit %RC%^). See messages above.
)
call :Pause
exit /b %RC%

:Pause
if not defined SICNU_NO_PAUSE pause
exit /b
