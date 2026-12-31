# probar.sh firmware.bin unidad.img guion.txt carpeta
mkdir -p "$4"
F=$(realpath "$1") U=$(realpath "$2") T=$(realpath "$3") S=$(realpath ./sim)
cd "$4" && timeout 110 "$S" "$U" "$F" scope "$T" out.img | tee log
