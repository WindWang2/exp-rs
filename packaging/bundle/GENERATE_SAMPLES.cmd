@echo off
rem GENERATE_SAMPLES.cmd - regenerate the bundle's sample rasters offline (D7).
rem ASCII-only text: classroom consoles are not guaranteed to be UTF-8.
rem
rem With no arguments it (re)generates the default data\samples set and then
rem verifies it against the foundry manifest, so an interrupted disk can never
rem look healthy. Extra arguments are forwarded to sicnu_generate_samples
rem verbatim (e.g. GENERATE_SAMPLES.cmd --seed=7 --out=data\samples_demo);
rem the post-generate verify pass only runs for the default target.
rem Unattended runs: set SICNU_NO_PAUSE=1 to skip the interactive pause.
setlocal
set "BUNDLE=%~dp0"
for %%I in ("%BUNDLE:~0,-1%") do set "BUNDLE=%%~fI"
cd /d "%BUNDLE%"
set "SICNU_OFFLINE=1"
set "PROJ_DATA=%BUNDLE%\data\runtime\proj"
set "GDAL_DATA=%BUNDLE%\data\runtime\gdal"

if not exist "bin\sicnu_generate_samples.exe" (
  echo ERROR: bin\sicnu_generate_samples.exe missing - bundle incomplete.
  call :Pause
  exit /b 1
)
set "GEN_ARGS=%*"
if "%~1"=="" set "GEN_ARGS=--out=data\samples"
echo Generating deterministic sample rasters ...
echo     bin\sicnu_generate_samples.exe %GEN_ARGS%
bin\sicnu_generate_samples.exe %GEN_ARGS%
set "RC=%errorlevel%"
if not "%RC%"=="0" (
  echo Generation FAILED ^(exit %RC%^).
  call :Pause
  exit /b %RC%
)
rem classroom-safety 13.0: the verify pass used to be gated on an exact string
rem match against one spelling, so an explicit quoted --out silently skipped
rem verification. Strip token quotes, canonicalize the directory and compare
rem it with the bundle default before deciding; the final message must state
rem what actually happened.
set "GEN_OUT="
set "NEXT_IS_OUT="
for %%A in (%GEN_ARGS%) do (
  if "%%~A"=="--out" set "NEXT_IS_OUT=1"
  if defined NEXT_IS_OUT (
    if not "%%~A"=="--out" (
      set "GEN_OUT=%%~A"
      set "NEXT_IS_OUT="
    )
  )
  set "CURRENT=%%~A"
  if defined CURRENT (
    for /f "tokens=1,2 delims==" %%K in ("%%~A") do (
      if "%%~K"=="--out" set "GEN_OUT=%%~L"
    )
  )
)
if not defined GEN_OUT set "GEN_OUT=data\samples"
set "GEN_OUT_ABS="
for %%I in ("%GEN_OUT%") do set "GEN_OUT_ABS=%%~fI"
if defined GEN_OUT_ABS if "%GEN_OUT_ABS:~-1%"=="\" set "GEN_OUT_ABS=%GEN_OUT_ABS:~0,-1%"
set "VERIFY_STATUS=not run (output directory is not the bundle default)"
if not defined GEN_OUT_ABS goto :verify_decided
if /i not "%GEN_OUT_ABS%"=="%BUNDLE%\data\samples" goto :verify_decided
echo Verifying generated samples against the manifest ...
bin\sicnu_generate_samples.exe --verify "--out=%GEN_OUT_ABS%"
set "RC=%errorlevel%"
if not "%RC%"=="0" (
  echo VERIFY FAILED ^(exit %RC%^) - the sample directory is not intact.
  call :Pause
  exit /b %RC%
)
set "VERIFY_STATUS=verified"
:verify_decided
echo Done. Sample data is in place; verify status: %VERIFY_STATUS%.
call :Pause
exit /b %RC%

:Pause
if not defined SICNU_NO_PAUSE pause
exit /b
