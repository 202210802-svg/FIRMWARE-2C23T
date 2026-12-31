# 2C23T en la Raspberry Pi

Osciloscopio y generador en grande, en el navegador. El 2C23T manda las medidas por USB como números y la Raspberry las dibuja. Se abre en la pantalla de la Raspberry, en el celular o en la PC.

## Instalar

Hace falta el firmware **r6** en el 2C23T. Con r3 la página funciona, pero solo con los controles básicos.

**Desde Windows, por la red:** activa SSH en la Raspberry (Preferencias, Configuración, Interfaces), haz doble clic en `enviar-a-raspberry.bat` y escribe tu usuario y tu clave de la Raspberry.

**Sin red:** copia esta carpeta a la Raspberry con una memoria USB, abre una terminal en ella y escribe:

```sh
bash instalar.sh
```

Al terminar, el instalador muestra la dirección de la página. Normalmente es:

- En la Raspberry: `http://localhost:8080`, o el icono **Osciloscopio 2C23T**.
- En el celular o la PC: `http://192.168.1.50:8080`

La página arranca sola cada vez que se enciende la Raspberry. No necesita internet.

## Usarla en la PC, sin Raspberry

Abre `osciloscopio-pc.html` con doble clic en Chrome o Edge, conecta el 2C23T encendido, pulsa **Conectar** y elígelo en la lista. Es la misma pantalla en un solo archivo y no instala nada. Arriba a la derecha cuenta los cortes del USB: si sube sin que toques el cable, prueba otro cable u otro puerto.

El archivo se crea con `python3 hacer_pc.py osciloscopio-pc.html`.

## Usar

1. Enciende el 2C23T y únelo a un puerto USB de la Raspberry con un cable de datos.
2. Abre la página. La onda aparece sola.

| Para | Haz esto |
| --- | --- |
| Mover un canal | Arrastra su etiqueta **1** o **2** |
| Mover el disparo | Arrastra la flecha naranja (nivel) o la blanca (tiempo) |
| Congelar la imagen | **Parar**, o la barra espaciadora |
| Ampliar lo congelado | Rueda del ratón o los botones **Ampliar**; arrastra para moverte |
| Medir con cursores | **Cursores**: una vez para tiempo, dos para voltaje |
| Elegir qué se mide | **Mediciones** |
| Cambiar el fondo | **Fondo**: negro, azul o ámbar |
| Guardar la imagen o la onda para Excel | **Guardar** |
| Anotar medidas durante horas | **Guardar**, **Empezar registro**. Sigue aunque cierres la página |

Con la Raspberry conectada solo se usan el osciloscopio y el generador. Si abres el multímetro en el equipo, vuelve solo al osciloscopio.

## Cuidado

El negativo de las puntas puede quedar unido a la tierra de la Raspberry por el cable USB. **No midas la red eléctrica ni circuitos conectados a ella con el USB puesto.**

## Límites

- Llegan hasta 15 imágenes por segundo, de 250 puntos por canal. Al parar se bajan los puntos completos de la captura, 2048 por canal.
- La página no tiene clave: la puede abrir y manejar cualquiera que esté en tu red.
- La Raspberry no abre el disco del 2C23T. Para cargar firmware usa la PC.

## Si algo falla

| La página dice | Qué hacer |
| --- | --- |
| Conecta el 2C23T | Prueba otro cable: algunos solo cargan |
| El equipo no responde | Comprueba que está encendido y con este firmware |
| Otro programa está usando el equipo | Cierra el otro programa que use el puerto USB |

Para ver el registro del programa: `journalctl -u osciloscopio-2c23t -n 30`. Para quitarlo todo: `bash desinstalar.sh`.

## Para programar

Solo usa Python 3 y su biblioteca estándar. `python3 server.py --demo` abre la página con un equipo simulado, y `python3 -m unittest discover -s pruebas` ejecuta las pruebas. La letra es Inter ([licencia](web/inter-LICENSE.txt)).
