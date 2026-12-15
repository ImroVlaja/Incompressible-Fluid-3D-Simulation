@echo off
rem Pravi docs\P10_Izvjestaj.pdf iz izvjestaj.html (Microsoft Edge, bez dodatnih programa).
rem Pokretanje: dvoklik na ovaj fajl, ili iz konzole:  docs\izvjestaj\napravi_pdf.bat
setlocal
set "EDGE=%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe"
if not exist "%EDGE%" set "EDGE=%ProgramFiles%\Microsoft\Edge\Application\msedge.exe"
if not exist "%EDGE%" (
    echo Nije pronadjen Microsoft Edge. Otvori izvjestaj.html u browseru i odaberi Print - Save as PDF.
    pause
    exit /b 1
)
set "HTML=%~dp0izvjestaj.html"
set "PDF=%~dp0..\P10_Izvjestaj.pdf"
"%EDGE%" --headless --disable-gpu --no-pdf-header-footer --user-data-dir="%TEMP%\p10_edge_pdf" --print-to-pdf="%PDF%" "%HTML%"
if errorlevel 1 (
    echo Greska pri pravljenju PDF-a.
    pause
    exit /b 1
)
echo Napravljen: %PDF%
endlocal
