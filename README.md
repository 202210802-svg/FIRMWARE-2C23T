# Firmware para el FNIRSI 2C23T

Firmware modificado para el osciloscopio, multímetro y generador FNIRSI 2C23T, basado en [OpenScope-2C23T](https://github.com/rosenrot00/OpenScope-2C23T). Trae pantallas rediseñadas, trazos finos, control por USB y, en la r9, Doom desde el menú.

![Osciloscopio con la r7](capturas/osciloscopio-r7.png)

## Qué archivo cargar

| Versión | Qué tiene | En un equipo HW4.0 real |
| --- | --- | --- |
| [**r9**](firmware/r9) | La r7 más Doom en el menú | Arranca |
| [**r7**](firmware/r7) | Trazos de 1 píxel con borde suave | Arranca. Sirve para volver atrás |
| [r6](firmware/anteriores) | Órdenes USB para la app web | Arranca |
| [r3](firmware/anteriores) | Primer rediseño completo | Arranca |
| [r1 y r2](firmware/anteriores) | Primeras versiones | Sin probar |

> [!WARNING]
> - Estos archivos son solo para equipos **HW4.0 que traían el firmware 2.1.0** (dirección `08007000`). En otro modelo o versión de hardware no los cargues.
> - Las versiones r4, r5 y r8 no están aquí a propósito: la r5 y la r8 dejan la pantalla en negro, y la r4 tiene el mismo defecto que la r5. No compiles ni cargues la r4 ni la r5 del historial.
> - No es un firmware oficial de FNIRSI. Lo cargas bajo tu responsabilidad.

## Cómo cargarlo

1. Con el equipo apagado, mantén **MENU** y pulsa **encendido**. Si no responde, pulsa además RESET con un clip, en el agujerito del lado derecho.
2. Conecta el USB. En la PC aparece una unidad llamada **FNIRSI IAP**.
3. Copia ahí el `.bin` y no desconectes nada. El equipo se reinicia solo en menos de un minuto.

**Si la pantalla queda en negro**, repite los mismos pasos y carga la r7. Para comprobar una descarga, compara con [`firmware/SHA256SUMS.txt`](firmware/SHA256SUMS.txt).

## Doom

![Teclas de Doom](doom/teclas-doom.png)

Se abre con **MENU** y luego **SAVE**. Los controles, la instalación y cómo crear los archivos del juego están en [`doom/`](doom). Los datos del juego no se incluyen porque son de id Software.

## App web y versión para PC

![App web](capturas/app-raspberry-osciloscopio.png)

- **En la PC:** descarga [`app-pc/osciloscopio-pc.html`](app-pc), ábrelo en Chrome o Edge y pulsa **Conectar**. No instala nada.
- **En una Raspberry Pi:** la misma pantalla para el celular o la PC. Está en [`openscope/raspberry/`](openscope/raspberry).

Necesitan la r6 o posterior.

## Carpetas

| Carpeta | Contenido |
| --- | --- |
| [`firmware/`](firmware) | Los `.bin` para cargar |
| [`openscope/`](openscope) | Código de la r7. El historial de Git guarda cada versión, de la r1 a la r7 |
| [`doom/`](doom) | Código de Doom, lanzador de la r9 y simulador |
| [`app-pc/`](app-pc) | Osciloscopio en un archivo HTML |
| [`capturas/`](capturas) | Imágenes de las pantallas |
| [`documentos/`](documentos) | Análisis inicial de OpenScope-2C23T |

Para compilar la r7: `cd openscope && make release-hw4`, con clang y lld 18. Sale el mismo archivo que está en `firmware/r7/`.

## Estado

- La exactitud de las medidas no se ha comparado con un instrumento de referencia.
- En Doom, falta confirmar en el equipo real que las teclas abren puertas. En el simulador funcionan.
- No midas la red eléctrica con el USB conectado: no se ha comprobado que el equipo esté aislado.

## Licencias y créditos

- `openscope/`, `app-pc/`, `doom/lanzador-r9/` y los `.bin`: GPL-3.0. Basado en [OpenScope-2C23T](https://github.com/rosenrot00/OpenScope-2C23T), de rosenrot00.
- `doom/codigo/`: GPL-2.0 o posterior. Basado en [DMC100-Doom](https://github.com/ArturBieniek4/DMC100-Doom), de Artur Bieniek. Detalle en [`CREDITS.md`](doom/codigo/CREDITS.md).
- DOOM es una marca de id Software. FNIRSI es una marca de su dueño. Este proyecto no tiene relación con ellos.
