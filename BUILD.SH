#!/usr/bin/env bash
set -e

NASM="/c/msys64/usr/bin/nasm.exe"
QEMU="/c/msys64/ucrt64/bin/qemu-system-i386.exe"
EXTRA_DISK="disk300.img"

cd "$(dirname "$0")"

"$NASM" -f bin BOOT.ASM -o BOOT.BIN
"$NASM" -f bin STAGE2.ASM -o STAGE2.BIN
python3 PACK_BASEFS.PY DIST BASEFS.BIN
"$NASM" -f bin KERNEL.ASM -o KERNEL.BIN
python3 mkimage.py

if [ "${1:-}" = "run" ]; then
    if [ ! -f "$EXTRA_DISK" ]; then
        dd if=/dev/zero of="$EXTRA_DISK" bs=1M count=300 status=progress
    fi
    "$QEMU" -drive file=sphera.img,format=raw,if=ide,index=0,media=disk \
            -drive file="$EXTRA_DISK",format=raw,if=ide,index=1,media=disk \
            -netdev user,id=n0 -device rtl8139,netdev=n0 -m 1536 -boot c
fi
