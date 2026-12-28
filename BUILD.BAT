@echo off
set NASM=C:\msys64\usr\bin\nasm.exe
set QEMU=C:\msys64\ucrt64\bin\qemu-system-i386.exe
cd /d "%~dp0"
"%NASM%" -f bin BOOT.ASM -o BOOT.BIN || exit /b 1
"%NASM%" -f bin STAGE2.ASM -o STAGE2.BIN || exit /b 1
python PACK_BASEFS.PY DIST BASEFS.BIN || exit /b 1
"%NASM%" -f bin KERNEL.ASM -o KERNEL.BIN || exit /b 1
python mkimage.py || exit /b 1
if "%1"=="run" "%QEMU%" -drive file=sphera.img,format=raw,if=ide,index=0,media=disk -netdev user,id=n0 -device rtl8139,netdev=n0 -m 1536 -boot c
