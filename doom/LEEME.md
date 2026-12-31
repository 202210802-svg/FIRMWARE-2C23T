# Doom en el 2C23T

Necesita la [r9](../firmware/r9) en un equipo HW4.0. El juego son tres archivos normales en la unidad USB del equipo; el firmware solo los abre.

## Crear los archivos del juego

`DOOM.DAT` y una parte de `DOOM.APP` salen de los datos de Doom, que son de id Software, así que no están en este repositorio. Se crean con tu copia de `doom1.wad` (el Doom shareware 1.9, episodio 1; en Ubuntu está en el paquete `doom-wad-shareware`):

```sh
sudo apt install make clang-20 lld-20 llvm-20 libclang-rt-20-dev python3
export PATH=/usr/lib/llvm-20/bin:$PATH
cd codigo
make app IWAD=/ruta/doom1.wad BUILD=build/sw
```

Quedan en `build/sw/2c23t/`: `DOOM.APP`, `DOOM.DAT` y `SAVE.DAT`. Ocupan 3,1 MB. Usa la versión 20 de clang: con la 18 el juego no cabe.

## Instalar

1. Enciende el equipo **normal**, sin MENU, y conéctalo por USB.
2. Copia los tres archivos a la raíz de su unidad, sin cambiarles el nombre. Nunca los copies a la unidad "FNIRSI IAP".
3. Expulsa la unidad y desconecta el USB.

## Jugar

Quita las puntas de prueba: mientras juegas el equipo no mide. Pulsa **MENU** hasta ver el menú y luego **SAVE**.

| Tecla | En el juego |
| --- | --- |
| Flechas | Avanzar, retroceder y girar |
| II► | Disparar, elegir, sí |
| AUTO, CURSOR, TRIGGER o PRM | Abrir puertas y usar interruptores |
| CH1 y CH2 | Paso a la izquierda y a la derecha |
| SAVE y MOVE | Arma anterior y siguiente |
| MENU | Menú del juego, volver, no |
| POWER, 1,5 segundos | Apagar |

- Para abrir una puerta, pégate a ella, mírala de frente y pulsa una vez. Sale "USE: OK" si había algo que usar y "USE: NOTHING HERE" si no.
- El ascensor del primer nivel no usa botón: baja solo al pasar cerca.
- Para volver al osciloscopio: MENU, Quit Game, II►, II►.

## Carpetas

- [`codigo/`](codigo): el juego. Empieza por `README-2C23T.md`.
- [`lanzador-r9/`](lanzador-r9): lo que la r9 añade a la r7.
- [`simulador/`](simulador): ejecuta el firmware y el juego en la PC.
