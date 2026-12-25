@echo off
rem build_offline_bundle.cmd - assemble the offline classroom bundle (goal D7).
rem
rem Usage:
rem   scripts\build_offline_bundle.cmd --build-dir <dir> [--out <dir>] [--version <v>]
rem                                    [--max-mb <n>] [--schema {1,2}] [--skip-samples]
rem                                    [--check-runtime] [--verify <bundle>]
rem
rem Windows twin of build_offline_bundle.sh (same steps, same manifest contract,
rem see packaging/OFFLINE_BUNDLE.md). Schema /2 default: --schema 1 for legacy
rem writers. --check-runtime additionally runs the bundled CLI's env-doctor
rem (fail-closed) so a broken DLL/plugin/PROJ closure is caught at build time.
rem Fully local; never touches the network.
setlocal enabledelayedexpansion
set "SCRIPT_DIR=%~dp0"
set "REPO_ROOT=%SCRIPT_DIR%..\"
for %%I in ("%REPO_ROOT%") do set "REPO_ROOT=%%~fI"

set "BUILD_DIR="
set "OUT_DIR="
set "VERSION="
set "MAX_MB=250"
set "SKIP_SAMPLES=0"
set "SCHEMA=2"
set "CHECK_RUNTIME=0"
set "VERIFY_PATH="

:parse
if "%~1"=="" goto :parsed
if /I "%~1"=="--build-dir"    ( set "BUILD_DIR=%~2"   & shift & shift & goto :parse )
if /I "%~1"=="--out"          ( set "OUT_DIR=%~2"     & shift & shift & goto :parse )
if /I "%~1"=="--version"      ( set "VERSION=%~2"     & shift & shift & goto :parse )
if /I "%~1"=="--max-mb"       ( set "MAX_MB=%~2"      & shift & shift & goto :parse )
if /I "%~1"=="--skip-samples" ( set "SKIP_SAMPLES=1"  & shift & goto :parse )
if /I "%~1"=="--schema"       ( set "SCHEMA=%~2"      & shift & shift & goto :parse )
if /I "%~1"=="--check-runtime" ( set "CHECK_RUNTIME=1" & shift & goto :parse )
if /I "%~1"=="--verify"       ( set "VERIFY_PATH=%~2" & shift & shift & goto :parse )
if /I "%~1"=="-h"             ( goto :usage )
if /I "%~1"=="--help"         ( goto :usage )
echo build_offline_bundle: unknown option "%~1" & exit /b 2

:usage
findstr /B /R "^rem" "%~f0"
exit /b 2

:parsed
if not "%VERIFY_PATH%"=="" goto :verify

rem #1697: an explicit --version is concatenated into BUNDLE, which the
rem rmdir /S /Q below deletes recursively. Reject anything that is not one
rem safe path component (alnum first char; then letters, digits, dot,
rem underscore, hyphen only) right at parse time, before build-dir probing
rem or anything else, so the dangerous input never gets further. The final
rem value (git-describe fallback included) is validated again after the
rem defaults resolve. See :check_version for why the match runs in PowerShell.
if not "%VERSION%"=="" (
  call :check_version
  if errorlevel 1 exit /b 2
)

if "%BUILD_DIR%"=="" ( echo build_offline_bundle: --build-dir is required & exit /b 2 )
if not exist "%BUILD_DIR%\" ( echo build_offline_bundle: build dir not found: %BUILD_DIR% & exit /b 1 )

set "CLI_BIN="
set "GEN_BIN="
for %%C in ("%BUILD_DIR%\sicnu_geo_rs_cli.exe" "%BUILD_DIR%\bin\sicnu_geo_rs_cli.exe" "%BUILD_DIR%\src\cli\sicnu_geo_rs_cli.exe") do (
  if exist %%C if "!CLI_BIN!"=="" set "CLI_BIN=%%~fC"
)
for %%G in ("%BUILD_DIR%\tools\sicnu_generate_samples.exe" "%BUILD_DIR%\sicnu_generate_samples.exe" "%BUILD_DIR%\bin\sicnu_generate_samples.exe") do (
  if exist %%G if "!GEN_BIN!"=="" set "GEN_BIN=%%~fG"
)
if "!CLI_BIN!"=="" ( echo build_offline_bundle: sicnu_geo_rs_cli.exe not found under %BUILD_DIR% & exit /b 1 )
if "!GEN_BIN!"=="" ( echo build_offline_bundle: sicnu_generate_samples.exe not found under %BUILD_DIR% & exit /b 1 )

if "%VERSION%"=="" for /F "delims=" %%V in ('git -C "%REPO_ROOT%" describe --tags --always 2^>nul') do set "VERSION=%%V"
if "%VERSION%"=="" set "VERSION=dev"
call :check_version
if errorlevel 1 exit /b 2

if "%OUT_DIR%"=="" set "OUT_DIR=%REPO_ROOT%\dist"
set "BUNDLE=%OUT_DIR%\sicnu-lab-%VERSION%"
if exist "%BUNDLE%\" rmdir /S /Q "%BUNDLE%"
mkdir "%BUNDLE%\bin" "%BUNDLE%\data" "%BUNDLE%\labs" || exit /b 1

echo == copying binaries ==
copy /Y "%CLI_BIN%" "%BUNDLE%\bin\" >nul || exit /b 1
copy /Y "%GEN_BIN%" "%BUNDLE%\bin\" >nul || exit /b 1

rem windeployqt below intentionally skips its translation deployment. Stage
rem the product and configured-kit Qt standard-widget catalogs explicitly;
rem this lightweight target does not rebuild the native application.
cmake --build "%BUILD_DIR%" --target sicnu_i18n --parallel 2
if errorlevel 1 exit /b 1
cmake --install "%BUILD_DIR%" --prefix "%BUNDLE%" --component Translations
if errorlevel 1 exit /b 1
if not exist "%BUNDLE%\bin\resources\translations\sicnu_zh_CN.qm" exit /b 1
if not exist "%BUNDLE%\bin\resources\translations\qtbase_zh_CN.qm" exit /b 1

rem The Python component lives outside bin/. Never silently drop it from a
rem build configured to ship it, including this hand-copied Windows bundle.
findstr /X /C:"SICNU_BUNDLE_PYTHON:BOOL=ON" "%BUILD_DIR%\CMakeCache.txt" >nul 2>nul
if not errorlevel 1 (
  cmake --install "%BUILD_DIR%" --prefix "%BUNDLE%" --component PythonRuntime
  if errorlevel 1 exit /b 1
)

rem Pi uses two disjoint components. Install SDK first; PiProduct checks the
rem combined installed prefix and refuses a missing or modified SDK payload.
findstr /X /C:"SICNU_BUNDLE_PI:BOOL=ON" "%BUILD_DIR%\CMakeCache.txt" >nul 2>nul
if not errorlevel 1 (
  cmake --install "%BUILD_DIR%" --prefix "%BUNDLE%" --component PiRuntime
  if errorlevel 1 exit /b 1
  cmake --install "%BUILD_DIR%" --prefix "%BUNDLE%" --component PiProduct
  if errorlevel 1 exit /b 1
)

rem Deploy the Qt/QGIS/GDAL runtime next to the CLI so bin/ is self-contained.
rem QGIS_BIN (the QGIS/vcpkg install's bin directory from the configure step)
rem is a HARD requirement: the CLI links qgis_core, and windeployqt cannot
rem supply QGIS/GDAL DLLs. A teacher shipping a non-self-contained bundle
rem would only discover the missing DLLs on the offline classroom machine.
if "%QGIS_BIN%"=="" if not "%SICNU_QGIS_BIN%"=="" set "QGIS_BIN=%SICNU_QGIS_BIN%"
if "%QGIS_BIN%"=="" (
  echo build_offline_bundle: QGIS_BIN is required ^(or set SICNU_QGIS_BIN^) -
  echo   point it at the QGIS build's bin directory, e.g. the vcpkg_installed
  echo   x64-windows\bin or qgis install used at configure time.
  exit /b 1
)
if not exist "%QGIS_BIN%\qgis_core.dll" (
  echo build_offline_bundle: QGIS_BIN does not contain qgis_core.dll: %QGIS_BIN%
  exit /b 1
)
rem windeployqt: prefer the Qt kit used at configure time, fall back to PATH.
set "WINDEPLOYQT="
if not "%SICNU_QT_DIR%"=="" if exist "%SICNU_QT_DIR%\bin\windeployqt.exe" set "WINDEPLOYQT=%SICNU_QT_DIR%\bin\windeployqt.exe"
if "%WINDEPLOYQT%"=="" for %%W in (windeployqt.exe) do set "WINDEPLOYQT=%%~$PATH:W"
if "%WINDEPLOYQT%"=="" (
  echo build_offline_bundle: windeployqt.exe not found ^(set SICNU_QT_DIR or add Qt bin to PATH^)
  exit /b 1
)
echo == deploying runtime (windeployqt) ==
"%WINDEPLOYQT%" --no-translations --no-system-d3d-compiler --no-opengl-sw --compiler-runtime "%BUNDLE%\bin\sicnu_geo_rs_cli.exe" || exit /b 1
echo == copying QGIS/GDAL runtime from %QGIS_BIN% ==
for %%F in ("%QGIS_BIN%\*.dll") do copy /Y "%%~fF" "%BUNDLE%\bin\" >nul
if not exist "%BUNDLE%\bin\qgis_core.dll" (
  echo build_offline_bundle: qgis_core.dll missing after copy - QGIS_BIN DLL set incomplete
  exit /b 1
)
rem proj.db is what lets offline grading identify EPSG authorities - without
rem it the CRS assertion fails every submission. Copied next to the DLLs' data.
set "QGIS_SHARE="
if not "%SICNU_QGIS_SHARE%"=="" set "QGIS_SHARE=%SICNU_QGIS_SHARE%"
if "%QGIS_SHARE%"=="" for %%I in ("%QGIS_BIN%\..") do set "QGIS_SHARE=%%~fI\share"
if not exist "%QGIS_SHARE%\proj\proj.db" (
  echo build_offline_bundle: proj.db not found under %QGIS_SHARE%\proj ^(set SICNU_QGIS_SHARE^)
  exit /b 1
)
echo == copying PROJ/GDAL data from %QGIS_SHARE% ==
mkdir "%BUNDLE%\data\runtime"
robocopy "%QGIS_SHARE%\proj" "%BUNDLE%\data\runtime\proj" /E /NFL /NDL /NJH /NJS >nul
if errorlevel 8 exit /b 1
if exist "%QGIS_SHARE%\gdal" (
  robocopy "%QGIS_SHARE%\gdal" "%BUNDLE%\data\runtime\gdal" /E /NFL /NDL /NJH /NJS >nul
  if errorlevel 8 exit /b 1
)
if not exist "%BUNDLE%\data\runtime\proj\proj.db" (
  echo build_offline_bundle: proj.db missing after copy
  exit /b 1
)

echo == generating sample data (deterministic, offline) ==
mkdir "%BUNDLE%\data\samples"
if not "%SKIP_SAMPLES%"=="1" (
  pushd "%BUNDLE%"
  "%GEN_BIN%" "--out=%BUNDLE%\data\samples" || ( popd & exit /b 1 )
  popd
) else (
  echo Sample data was intentionally omitted by build_offline_bundle.cmd --skip-samples.>"%BUNDLE%\data\samples\.skip-samples"
  echo Run GENERATE_SAMPLES.cmd or sicnu_generate_samples --out=data/samples inside the bundle to materialize the deterministic seed-42 sample tree before grading.>>"%BUNDLE%\data\samples\.skip-samples"
)

echo == copying data tree ==
rem robocopy exit codes: 0-7 are success flavors, >=8 is a real failure.
for %%E in (labs pipelines schemas help plugins processing cartography agent tools) do (
  if exist "%REPO_ROOT%\data\%%E\" robocopy "%REPO_ROOT%\data\%%E" "%BUNDLE%\data\%%E" /E /NFL /NDL /NJH /NJS >nul
  if errorlevel 8 (
    echo build_offline_bundle: robocopy failed for data\%%E
    exit /b 1
  )
)
mkdir "%BUNDLE%\data\fonts"
copy /Y "%REPO_ROOT%\resources\fonts\*.ttf" "%BUNDLE%\data\fonts\" >nul || exit /b 1

echo == applying D7 grading overlay ^(calibrated to the shipped scene^) ==
rem The repo rules track D4/D1's fixture; the bundle ships the calibrated copy.
copy /Y "%REPO_ROOT%\packaging\bundle\labs\grading-overlay\*.rules.json" "%BUNDLE%\data\labs\grading\" >nul || exit /b 1

echo == copying lab 1 ==
mkdir "%BUNDLE%\labs\lab1"
copy /Y "%REPO_ROOT%\packaging\bundle\labs\lab1\lab1_ndvi.pipeline.json" "%BUNDLE%\labs\lab1\" >nul || exit /b 1
copy /Y "%REPO_ROOT%\packaging\bundle\labs\lab1\INSTRUCTIONS-zh.md" "%BUNDLE%\labs\lab1\" >nul || exit /b 1

echo == copying one-click scripts and docs ==
rem VERIFY.sh + tools/verify_bundle_manifest.py ship on Windows bundles too:
rem schema /2 requires them and a Linux grader machine may verify the same
rem bundle (the in-bundle Linux check reuses the shipped python verifier).
for %%F in (RUN.cmd GENERATE_SAMPLES.cmd GRADE_ALL.cmd GRADE_ALL.sh VERIFY.cmd VERIFY.ps1 VERIFY.sh README-zh.md) do (
  copy /Y "%REPO_ROOT%\packaging\bundle\%%F" "%BUNDLE%\%%F" >nul || exit /b 1
)
mkdir "%BUNDLE%\tools" 2>nul
copy /Y "%SCRIPT_DIR%verify_bundle_manifest.py" "%BUNDLE%\tools\verify_bundle_manifest.py" >nul || exit /b 1

echo == dependency inventory ^(dumpbin optional; best-effort^) ==
rem Written before the manifest so it is hashed like any other payload file.
powershell -NoProfile -ExecutionPolicy Bypass -File "%SCRIPT_DIR%windows\bundle_dependency_report.ps1" -Bundle "%BUNDLE%" || echo note: dependency report failed ^(dependencies.json absent^)

echo == writing manifest ==
powershell -NoProfile -ExecutionPolicy Bypass -File "%SCRIPT_DIR%bundle_manifest.ps1" -Bundle "%BUNDLE%" -Version "%VERSION%" -MaxMb %MAX_MB% -Schema %SCHEMA% -ComponentsFromBin "%BUNDLE%\bin" || exit /b 1

rem F19: optional first-run environment self-check through the SHIPPED CLI —
rem proves the bundle's own runtime (DLL closure, plugins, PROJ data) on this
rem machine before it leaves the build machine. Fail-closed when requested.
if "%CHECK_RUNTIME%"=="1" (
  echo == runtime self-check ^(bundled env-doctor^) ==
  rem Bundle-local runtime data, mirroring RUN.cmd, so the doctor judges the
  rem bundle's own closure. Gate is fail-closed on "broken" only; "degraded"
  rem is reported but does not block shipping.
  rem X-EN-03-F02: %BUNDLE% used to be percent-expanded straight into the
  rem PowerShell -Command single-quoted literals — a ' in the bundle path
  rem (a legal Windows directory character) broke out of the literal and
  rem injected script. The value now travels through the environment, the
  rem same pattern as :check_version; PowerShell reads it as data, and no
  rem character in it can alter the command line.
  set "R22_BUNDLE_DIR=%BUNDLE%"
  powershell -NoProfile -ExecutionPolicy Bypass -Command "$b = $env:R22_BUNDLE_DIR; $env:PROJ_DATA = (Join-Path $b 'data\runtime\proj'); $env:GDAL_DATA = (Join-Path $b 'data\runtime\gdal'); $exe = Join-Path $b 'bin\sicnu_geo_rs_cli.exe'; $r = & $exe env-doctor --json | ConvertFrom-Json; Write-Output ('RUNTIME CHECK: ' + $r.data.verdict); if ($r.data.verdict -eq 'broken') { exit 1 }"
  if errorlevel 1 (
    echo build_offline_bundle: --check-runtime failed ^(env-doctor verdict broken^)
    exit /b 1
  )
)

call "%SCRIPT_DIR%build_offline_bundle.cmd" --verify "%BUNDLE%"
exit /b %errorlevel%

:verify
if not exist "%VERIFY_PATH%\manifest.json" ( echo build_offline_bundle: no manifest.json under %VERIFY_PATH% & exit /b 1 )
powershell -NoProfile -ExecutionPolicy Bypass -File "%SCRIPT_DIR%bundle_manifest.ps1" -Verify "%VERIFY_PATH%"
exit /b %errorlevel%

:check_version
rem #1697 subroutine: refuses an unsafe VERSION (see the :parsed comment).
rem The regex match runs in PowerShell with the value passed through the
rem environment (never percent-expanded into the command line), so quotes,
rem ampersands, pipes and other special characters in the value cannot
rem alter or bypass the check; the error path echoes through delayed
rem expansion for the same reason.
set "R22_VERSION_PROBE=%VERSION%"
powershell -NoProfile -Command "exit ([int](-not ($env:R22_VERSION_PROBE -match '^[A-Za-z0-9][A-Za-z0-9._-]*$')))"
if errorlevel 1 (
  echo build_offline_bundle: refusing unsafe --version "!VERSION!" - must be one path component ^(letters, digits, . _ -^)
  exit /b 2
)
goto :eof
