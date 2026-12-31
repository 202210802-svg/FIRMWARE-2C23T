# mkimg.sh out size_kb sector fat : USB drive like the oscilloscope's, with other files on it
set -e
D=${JUEGO:?carpeta con DOOM.APP, DOOM.DAT y SAVE.DAT}
rm -f $1; truncate -s $2K $1; mkfs.fat -S $3 -F $4 -s ${5:-1} -r 512 $1 >/dev/null
export MTOOLS_SKIP_CHECK=1
head -c 153000 /dev/urandom > /tmp/a.bmp; mcopy -i $1 /tmp/a.bmp ::CAP1.BMP
mcopy -i $1 $D/DOOM.APP ::; mcopy -i $1 $D/DOOM.DAT ::; mcopy -i $1 $D/SAVE.DAT ::; mcopy -i $1 /tmp/a.bmp ::CAP2.BMP; mdir -i $1 ::
