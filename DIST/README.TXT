OrbitaOS 0.1 - distribution based on SpheraOS/32 (SBF1)

Built-in bootloader & kernel update commands:
  BUPDATE <drive> -find                - inspect Stage 1 boot sector (LBA 0)
  BUPDATE <drive> BOOT.BIN             - update LBA 0 (preserves MBR partition table)
  ST2UPDATE <drive> -find              - locate Stage 2 start LBA (read-only)
  ST2UPDATE <drive> STAGE2.BIN [-full] - update Stage 2 in place (preserves CFG_LBA)
  KUPDATE <drive> -find                - locate kernel start LBA (read-only)
  KUPDATE <drive> KERNEL.BIN           - update kernel in place

Notes:
  - <drive> is ATA drive number 0..3 (not a drive letter).
  - Legacy BUPDATE.SPH and S2UPDATE.SPH were removed in favor of built-in commands.
  - Default ST2UPDATE limit is 3584 bytes (7 sectors) to keep CFG_LBA (LBA+7) intact.
