import struct

SECTOR = 512
IMAGE_SECTORS = 262144  # 128 MiB

with open("sphera.img", "wb") as f:
    f.truncate(IMAGE_SECTORS * SECTOR)

def put(name, lba):
    with open(name, "rb") as src:
        data = src.read()
    with open("sphera.img", "r+b") as img:
        img.seek(lba * SECTOR)
        img.write(data)
    print(f"{name} -> LBA {lba} ({len(data)} bytes)")

put("BOOT.BIN", 0)
put("STAGE2.BIN", 8)
put("KERNEL.BIN", 16)

with open("sphera.img", "r+b") as f:
    f.seek(0x1BE)
    f.write(struct.pack("<BBBBBBBBII", 0x80, 0, 33, 0, 0x0C, 254, 255, 255, 2048, 260096))

print("Done: sphera.img (128 MiB)")
