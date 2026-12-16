@echo off
rem Preuzima renderer (submodule renderer/) i prevodi FluidApp. Dvoklik ili iz konzole; ponovi poslije git pull.
rem
rem Renderer sa predmeta ima ~550 MB 3D modela za svoje demo scene (assets/models), koje FluidApp ne koristi, pa
rem se preuzima bez njih: samo potrebni fajlovi zadnje verzije (~50 MB umjesto ~1 GB, par sekundi umjesto minuta).
setlocal
cd /d "%~dp0"

rem SSL na nekim racunarima (vazi samo za ovaj prozor)
set GIT_CONFIG_COUNT=1
set GIT_CONFIG_KEY_0=http.sslBackend
set GIT_CONFIG_VALUE_0=schannel

rem commit renderera na koji pokazuje nas repo
set "SHA="
for /f "tokens=3" %%a in ('git ls-tree HEAD renderer') do set "SHA=%%a"
if "%SHA%"=="" (
    echo Greska: pokreni iz naseg repoa ^(folder renderer nije u gitu^).
    goto fail
)

git submodule init renderer
if not exist renderer\.git (
    echo Preuzimam renderer...
    git clone --filter=blob:none --no-checkout https://github.com/ImroVlaja/opengl-forward-renderer.git renderer
    if errorlevel 1 goto fail
) else (
    echo Renderer vec postoji, osvjezavam...
    git -C renderer fetch origin
    if errorlevel 1 goto fail
)
git -C renderer sparse-checkout set --no-cone "/*" "!/assets/models/"
if errorlevel 1 goto fail
git -C renderer checkout --detach %SHA%
if errorlevel 1 goto fail

echo.
echo Prevodim FluidApp (prvi put par minuta)...
if not exist renderer\build\CMakeCache.txt (
    cmake -S renderer -B renderer/build -G "Visual Studio 17 2022" -A x64
    if errorlevel 1 goto fail
)
cmake --build renderer/build --config Release --target FluidApp
if errorlevel 1 goto fail

echo.
echo Gotovo. Pokretanje:  renderer\fluid.bat S12
pause
exit /b 0

:fail
echo.
echo Nije uspjelo, pogledaj poruku iznad.
pause
exit /b 1
