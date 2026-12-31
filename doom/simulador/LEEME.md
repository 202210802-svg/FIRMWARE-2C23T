# Simulador del 2C23T

Ejecuta el firmware completo y Doom en la PC con [Unicorn](https://www.unicorn-engine.org/): procesador, pantalla, memoria externa y teclas. No reproduce los fallos del chip real: la r5 y la r8 arrancan aquí y en el equipo no.

```sh
bash build.sh
JUEGO=/carpeta/del/juego bash mkimg.sh unidad.img 8192 4096 12
bash probar.sh ../../firmware/r9/*.bin unidad.img t_f.txt salida
```

Cada guion `t_*.txt` es una lista de tiempos en milisegundos y acciones: `down` y `up` (teclas), `shot` (captura .ppm), `peek`, `poke` y `end`. `t_f.txt` abre Doom, juega, sale y vuelve a entrar. `mkimg.sh` necesita `mtools` y `dosfstools`.
