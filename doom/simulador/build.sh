# Hace falta: pip install unicorn
set -e
U=$(python3 -c 'import os,unicorn;print(os.path.dirname(unicorn.__file__))')
gcc -O2 -w -I"$U/include" sim.c -o sim "$U"/lib/libunicorn.so.2 -Wl,-rpath,"$U/lib"
