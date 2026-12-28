; =============================================================================
;  BUPDATE.INC - In-OS Stage 1 Boot Sector Updater for OrbitaOS / SpheraOS/32
;  Checks LBA 0 on <drive>, preserves MBR partition table (0x1BE..0x1FD),
;  writes new 512-byte BOOT.BIN, flushes cache, and verifies readback.
;
;  Usage:
;    BUPDATE <drive> -find           - inspect LBA 0 boot sector (read-only)
;    BUPDATE <drive> <boot.bin>      - verify & flash Stage 1 boot sector
; =============================================================================

BUPD_BUF        equ 0x1B801000      ; 512 B temp buffer for new boot.bin

cmd_bupdate:
    pushad
    cmp dword [argc], 3
    jb .usage

    ; Parse destination drive
    mov esi, [argv + 4]
    call parse_drive_arg
    jc .usage
    mov [bupd_drv], eax

    mov ebx, eax
    cmp byte [drv_type + ebx], DRV_TYPE_NONE
    je .no_drive

    ; Read current LBA 0 into SECTOR_BUF
    xor eax, eax
    mov ebx, [bupd_drv]
    mov edi, SECTOR_BUF
    call disk_read_sector_raw
    jc .io_err

    ; Check 0x55AA signature
    cmp word [SECTOR_BUF + 0x1FE], 0xAA55
    jne .not_found

    ; Save existing MBR partition table (0x1BE..0x1FD, 64 bytes)
    mov esi, SECTOR_BUF + 0x1BE
    mov edi, bupd_mbr_save
    mov ecx, 16
    cld
    rep movsd

    ; Check exact match with running Stage 1 snapshot (if BSNP valid)
    mov dword [bupd_match_mode], 2
    cmp dword [BOOT_SNAP_BASE + 0x0200], 0x504E5342   ; 'BSNP'
    jne .print_found
    mov esi, SECTOR_BUF
    mov edi, BOOT_SNAP_BASE
    mov ecx, 128
    repe cmpsd
    jne .print_found
    mov dword [bupd_match_mode], 1

.print_found:
    mov esi, msg_bupd_found
    call print_string
    cmp dword [bupd_match_mode], 1
    jne .print_sig
    mov esi, msg_bupd_exact
    call print_string
    jmp .check_find
.print_sig:
    mov esi, msg_bupd_sig
    call print_string

.check_find:
    mov esi, [argv + 8]
    cmp byte [esi + 0], '-'
    jne .do_flash
    mov al, [esi + 1]
    or al, 0x20
    cmp al, 'f'
    jne .do_flash
    jmp .done

.do_flash:
    ; Load new boot.bin into BUPD_BUF
    mov ebx, [argv + 8]
    mov ecx, BUPD_BUF
    mov edx, 512
    call api_read_file
    cmp eax, -1
    je .err_open
    cmp eax, 512
    jne .err_bad_boot

    ; Verify 0x55AA signature in new boot.bin
    cmp word [BUPD_BUF + 0x1FE], 0xAA55
    jne .err_bad_boot

    ; Preserve existing MBR partition table (0x1BE..0x1FD)
    mov esi, bupd_mbr_save
    mov edi, BUPD_BUF + 0x1BE
    mov ecx, 16
    cld
    rep movsd

    ; Copy to SECTOR_BUF and write to LBA 0
    mov esi, BUPD_BUF
    mov edi, SECTOR_BUF
    mov ecx, 128
    rep movsd

    xor eax, eax
    mov ebx, [bupd_drv]
    mov edi, SECTOR_BUF
    call disk_write_sector_raw
    jc .io_err

    mov ebx, [bupd_drv]
    call disk_flush_drive

    ; Readback verify LBA 0
    xor eax, eax
    mov ebx, [bupd_drv]
    mov edi, SECTOR_BUF
    call disk_read_sector_raw
    jc .io_err

    mov esi, BUPD_BUF
    mov edi, SECTOR_BUF
    mov ecx, 128
    repe cmpsd
    jne .err_verify

    mov esi, msg_bupd_done
    call print_string
    jmp .done

.usage:
    mov esi, msg_bupd_usage
    call print_string
    jmp .done
.no_drive:
    mov esi, msg_drive_missing
    call print_string
    jmp .done
.not_found:
    mov esi, msg_bupd_notfound
    call print_string
    jmp .done
.err_open:
    mov esi, msg_bupd_open_err
    call print_string
    jmp .done
.err_bad_boot:
    mov esi, msg_bupd_bad
    call print_string
    jmp .done
.err_verify:
    mov esi, msg_bupd_ver_err
    call print_string
    jmp .done
.io_err:
    mov esi, msg_io_error
    call print_string
.done:
    popad
    ret

; --- Data ---
bupd_drv:        dd 0
bupd_match_mode: dd 0
bupd_mbr_save:   times 64 db 0

msg_bupd_usage:    db 'Usage: BUPDATE <drive> <boot.bin | -find>', 10, 0
msg_bupd_found:    db 'Boot sector found at LBA 0 (0x55AA)', 0
msg_bupd_exact:    db ' [exact snap match]', 10, 0
msg_bupd_sig:      db ' [MBR preserved]', 10, 0
msg_bupd_notfound: db 'ERR: no valid boot sector (0x55AA) at LBA 0', 10, 0
msg_bupd_open_err: db 'ERR: cannot read boot.bin file', 10, 0
msg_bupd_bad:      db 'ERR: invalid boot.bin (need exact 512 B with 0x55AA)', 10, 0
msg_bupd_ver_err:  db 'ERR: readback verify failed!', 10, 0
msg_bupd_done:     db 'OK: boot sector updated & verified (MBR preserved). Reboot to apply.', 10, 0
