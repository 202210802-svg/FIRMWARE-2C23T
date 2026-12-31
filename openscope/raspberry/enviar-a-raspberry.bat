@echo off
rem Copia esta carpeta a la Raspberry por la red y ejecuta el instalador.
rem La clave la pide ssh en esta ventana; no se guarda en ningun sitio.
setlocal
title Osciloscopio 2C23T en la Raspberry
cd /d "%~dp0"
where ssh >nul 2>nul || (echo Falta el cliente OpenSSH de Windows. & goto fin)

set "IP="
set /p "IP=Direccion IP de la Raspberry (por ejemplo 192.168.1.50): "
if not defined IP goto fin
set "USUARIO="
set /p "USUARIO=Usuario de la Raspberry: "
if not defined USUARIO goto fin

echo.
echo Paso 1 de 2: copiar los archivos. Escribe la clave cuando la pida (no se ve al escribir).
tar -cf - instalar.sh desinstalar.sh server.py link.py measure.py demo.py web | ssh "%USUARIO%@%IP%" "mkdir -p osciloscopio-2c23t && tar -xf - -C osciloscopio-2c23t"
if errorlevel 1 goto error

echo.
echo Paso 2 de 2: instalar. Puede pedir la clave otra vez.
ssh -t "%USUARIO%@%IP%" "bash osciloscopio-2c23t/instalar.sh"
if errorlevel 1 goto error
goto fin

:error
echo.
echo No se pudo. Comprueba el usuario, la clave y que SSH este activado en la Raspberry.
:fin
echo.
pause
