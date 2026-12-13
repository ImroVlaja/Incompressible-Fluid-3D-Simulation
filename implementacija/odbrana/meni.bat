@echo off
rem Meni za odbranu: izbor scenarija i velicine mreze, pa fluid_app (simulacija i prikaz uzivo).
setlocal
:meni
cls
echo ==============================================================
echo   Simulacija nestisljivog fluida 3D - izbor scenarija
echo ==============================================================
echo    1  Osnovni dim (specifikacija)
echo    2  Dim i prepreka - kugla (specifikacija)
echo    3  Topli zrak, hladjenje (specifikacija)
echo    4  Boja u vodi tone (specifikacija)
echo    5  Kap tinte u vodi, vrtlozni prsten
echo    6  Dim kroz dvije pregrade
echo    7  Logorska vatra na vjetru (noc)
echo    8  Logorska vatra tinja: gust, nizak dim
echo    9  Dim iz hodnika ulazi u sobu
echo   10  Zmaj izdise vatru
echo   11  Cajnik i para
echo   12  Zmaj u pokretu (animacija)
echo   13  Aerotunel: Karmanova vrtlozna staza
echo   14  Crtanje dimom: tipka D, pa lijevi klik i vuci
echo.
echo    0  izlaz
echo.
set "IZBOR="
set /p IZBOR=Scenarij (1-14): 
if "%IZBOR%"=="0" goto kraj
if "%IZBOR%"=="" goto meni
set "OK="
for %%i in (1 2 3 4 5 6 7 8 9 10 11 12 13 14) do if "%IZBOR%"=="%%i" set "OK=1"
if not defined OK goto meni
set "N="
set /p N=Velicina mreze N (Enter = 64; 32 brzo, 96 ljepse ali sporije): 
if "%N%"=="" set "N=64"
call "%~dp0_pokreni.bat" S%IZBOR% %N%
goto meni
:kraj
endlocal
