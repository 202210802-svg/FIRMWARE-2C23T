# Lanzador de Doom de la r9

La r9 es la r7 sin mover nada: los mismos bytes en las mismas direcciones, con este lanzador añadido al final. De la r7 solo cambian el número de versión y dos saltos del menú.

Se hizo así porque la r8, el mismo código compilado junto con la r7, quedaba con la pantalla en negro en el equipo real. La causa exacta no se encontró.

## Compilar

Con clang y lld 18. Primero la r7 y después el añadido:

```sh
cd openscope && make release-hw4
cd ../doom/lanzador-r9
O=../../openscope
python3 tools/addon.py $O/build/hw4.0/f2c23t_hello.elf \
  $O/dist/F2C23T-v2026.12.10-r7-HW4.0-08007000.bin r9.bin \
  $O/build/hw4.0/compile.flags $O/src
```

El resultado es idéntico al archivo de `firmware/r9/`. Licencia GPL-3.0, como OpenScope-2C23T.
