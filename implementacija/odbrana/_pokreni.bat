@echo off
rem Zajednicki dio za .bat fajlove odbrane: pokrece fluid_app iz foldera implementacija (tu su models/).
rem Upotreba: call _pokreni.bat S7 [N] [dodatne opcije]
setlocal
cd /d "%~dp0.."
if not exist "build\Release\fluid_app.exe" (
    echo Nema build\Release\fluid_app.exe.
    echo Prvo prevedi iz foldera implementacija:
    echo     cmake --preset vs2022-render
    echo     cmake --build --preset render
    pause
    exit /b 1
)
set "SC=%~1"
set "N=%~2"
if "%N%"=="" set "N=64"
shift
shift
set "EXTRA="
:args
if "%~1"=="" goto run
set "EXTRA=%EXTRA% %1"
shift
goto args
:run
echo fluid_app %SC% %N% --impl omp%EXTRA%
echo U prozoru: H pomoc, Space play/pauza, R kamera, F vatra, B okvir, S slika, Q izlaz
"build\Release\fluid_app.exe" %SC% %N% --impl omp%EXTRA%
if errorlevel 1 pause
endlocal
