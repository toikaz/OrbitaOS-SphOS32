; =============================================================================
;  ST2UPDATE.INC - In-OS Stage 2 Bootloader Updater for OrbitaOS / SpheraOS/32
;  Finds the exact starting LBA of Stage 2 on <drive> and writes the new
;  STAGE2.BIN starting at that exact same sector.
;
;  Usage:
;    ST2UPDATE <drive> -find                 - locate Stage 2 start LBA (read-only)
;    ST2UPDATE <drive> <stage2.bin> [-full]  - verify & flash Stage 2 in place
;                                              (default max 3584 B preserves CFG_LBA)
; =============================================================================

ST2U_BUF        equ 0x1B800000      ; 440 MiB (safe temp buffer)
ST2U_MAX        equ 4096            ; 8 sectors max (LBA 8..15)
ST2U_SAFE_MAX   equ 3584            ; 7 sectors max (preserves CFG_LBA at LBA+7)
ST2U_SCAN_MAX   equ 4096            ; scan LBA 1..4095 for Stage 2 start

; Compare SECTOR_BUF (512 B) with BOOT_SNAP_BASE + 0x1000
st2u_match_snap:
    push esi
    push edi
    push ecx
    mov esi, SECTOR_BUF
    mov edi, BOOT_SNAP_BASE + 0x1000
    mov ecx, 128
    repe cmpsd
    pop ecx
    pop edi
    pop esi
    ret

; Match exact STAGE2.ASM prologue:
;   FA FC 31 C0 8E D8 8E C0 8E E0 8E E8 8E D0 BC 00 7C FB
; Returns CF=0 if matched, CF=1 otherwise.
st2u_match_sig:
    cmp dword [SECTOR_BUF + 0], 0xC031FCFA
    jne .no
    cmp dword [SECTOR_BUF + 4], 0xC08ED88E
    jne .no
    cmp dword [SECTOR_BUF + 8], 0xE88EE08E
    jne .no
    cmp dword [SECTOR_BUF + 12], 0x00BCD08E
    jne .no
    cmp word  [SECTOR_BUF + 16], 0xFB7C
    jne .no
    clc
    ret
.no:
    stc
    ret

; Locate Stage 2 start LBA on drive EBX
; Output: CF=0, EAX=start_lba, EDX=method (1=exact snap, 2=sig match)
;         CF=1 if not found
st2u_find_lba:
    push ebx
    push ecx
    push esi
    push edi
    mov [st2u_drv], ebx

    ; Pass 1: exact 512-byte match against running Stage 2 snapshot (if valid)
    cmp dword [BOOT_SNAP_BASE + 0x0200], 0x504E5342   ; 'BSNP'
    jne .pass2

    ; Fast path: check LBA 8 first
    mov eax, 8
    mov ebx, [st2u_drv]
    mov edi, SECTOR_BUF
    call disk_read_sector_raw
    jc .pass2
    call st2u_match_snap
    je .found_exact_8

    mov ecx, 1
.scan_exact:
    cmp ecx, ST2U_SCAN_MAX
    jae .pass2
    cmp ecx, 8
    je .next_exact
    mov eax, ecx
    mov ebx, [st2u_drv]
    mov edi, SECTOR_BUF
    call disk_read_sector_raw
    jc .next_exact
    call st2u_match_snap
    je .found_exact_ecx
.next_exact:
    inc ecx
    jmp .scan_exact

.found_exact_8:
    mov eax, 8
    mov edx, 1
    clc
    jmp .out
.found_exact_ecx:
    mov eax, ecx
    mov edx, 1
    clc
    jmp .out

    ; Pass 2: STAGE2.ASM prologue signature match
.pass2:
    mov eax, 8
    mov ebx, [st2u_drv]
    mov edi, SECTOR_BUF
    call disk_read_sector_raw
    jc .p2_loop_init
    call st2u_match_sig
    jnc .found_sig_8

.p2_loop_init:
    mov ecx, 1
.scan_sig:
    cmp ecx, ST2U_SCAN_MAX
    jae .not_found
    cmp ecx, 8
    je .next_sig
    mov eax, ecx
    mov ebx, [st2u_drv]
    mov edi, SECTOR_BUF
    call disk_read_sector_raw
    jc .next_sig
    call st2u_match_sig
    jnc .found_sig_ecx
.next_sig:
    inc ecx
    jmp .scan_sig

.found_sig_8:
    mov eax, 8
    mov edx, 2
    clc
    jmp .out
.found_sig_ecx:
    mov eax, ecx
    mov edx, 2
    clc
    jmp .out

.not_found:
    stc
.out:
    pop edi
    pop esi
    pop ecx
    pop ebx
    ret

; cmd_st2update - shell command handler
cmd_st2update:
    pushad
    cmp dword [argc], 3
    jb .usage

    ; Parse destination drive
    mov esi, [argv + 4]
    call parse_drive_arg
    jc .usage
    mov [st2u_drv], eax

    mov ebx, eax
    cmp byte [drv_type + ebx], DRV_TYPE_NONE
    je .no_drive

    ; Check optional -full flag (argv[3])
    mov dword [st2u_full], 0
    cmp dword [argc], 4
    jb .no_full
    mov esi, [argv + 12]
    cmp byte [esi + 0], '-'
    jne .no_full
    mov al, [esi + 1]
    or al, 0x20
    cmp al, 'f'
    jne .no_full
    mov dword [st2u_full], 1
.no_full:

    ; Locate Stage 2 start sector on drive
    mov esi, msg_st2u_scan
    call print_string
    mov ebx, [st2u_drv]
    call st2u_find_lba
    jc .not_found

    mov [st2u_lba], eax
    mov [st2u_match_mode], edx

    mov esi, msg_st2u_found
    call print_string
    mov eax, [st2u_lba]
    call print_u32
    cmp dword [st2u_match_mode], 1
    jne .print_sig_tag
    mov esi, msg_st2u_exact
    call print_string
    jmp .check_find
.print_sig_tag:
    mov esi, msg_st2u_sig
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
    ; Zero temp buffer (4096 B) so trailing bytes in last sector are clean
    mov edi, ST2U_BUF
    xor eax, eax
    mov ecx, ST2U_MAX / 4
    cld
    rep stosd

    ; Load new stage2.bin into ST2U_BUF
    mov ebx, [argv + 8]
    mov ecx, ST2U_BUF
    mov edx, ST2U_MAX
    call api_read_file
    cmp eax, -1
    je .err_open
    mov [st2u_size], eax

    ; Validate size
    cmp eax, 512
    jb .err_bad_st2
    cmp dword [st2u_full], 0
    jne .chk_max_full
    cmp eax, ST2U_SAFE_MAX
    ja .err_too_big
    jmp .chk_sig
.chk_max_full:
    cmp eax, ST2U_MAX
    ja .err_bad_st2

.chk_sig:
    ; Validate STAGE2.ASM prologue in loaded file
    cmp dword [ST2U_BUF + 0], 0xC031FCFA
    jne .err_bad_st2
    cmp dword [ST2U_BUF + 4], 0xC08ED88E
    jne .err_bad_st2

    ; Compute sector count (ceil(size / 512))
    mov eax, [st2u_size]
    add eax, 511
    shr eax, 9
    mov [st2u_secs], eax

    mov esi, msg_st2u_write
    call print_string
    mov eax, [st2u_secs]
    call print_u32
    mov esi, msg_st2u_at_lba
    call print_string
    mov eax, [st2u_lba]
    call print_u32
    mov al, 10
    call print_char

    ; Write sectors
    xor ecx, ecx
.wr_loop:
    cmp ecx, [st2u_secs]
    jae .wr_done

    mov esi, ecx
    shl esi, 9
    add esi, ST2U_BUF
    mov edi, SECTOR_BUF
    push ecx
    mov ecx, 128
    rep movsd
    pop ecx

    mov eax, [st2u_lba]
    add eax, ecx
    mov ebx, [st2u_drv]
    mov edi, SECTOR_BUF
    call disk_write_sector_raw
    jc .io_err

    inc ecx
    jmp .wr_loop

.wr_done:
    mov ebx, [st2u_drv]
    call disk_flush_drive

    ; Readback verify all written sectors
    xor ecx, ecx
.ver_loop:
    cmp ecx, [st2u_secs]
    jae .ver_ok

    mov eax, [st2u_lba]
    add eax, ecx
    mov ebx, [st2u_drv]
    mov edi, SECTOR_BUF
    call disk_read_sector_raw
    jc .io_err

    mov esi, ecx
    shl esi, 9
    add esi, ST2U_BUF
    mov edi, SECTOR_BUF
    push ecx
    mov ecx, 128
    repe cmpsd
    pop ecx
    jne .err_verify

    inc ecx
    jmp .ver_loop

.ver_ok:
    mov esi, msg_st2u_done
    call print_string
    jmp .done

.usage:
    mov esi, msg_st2u_usage
    call print_string
    jmp .done
.no_drive:
    mov esi, msg_drive_missing
    call print_string
    jmp .done
.not_found:
    mov esi, msg_st2u_notfound
    call print_string
    jmp .done
.err_open:
    mov esi, msg_st2u_open_err
    call print_string
    jmp .done
.err_bad_st2:
    mov esi, msg_st2u_bad
    call print_string
    jmp .done
.err_too_big:
    mov esi, msg_st2u_toobig
    call print_string
    jmp .done
.err_verify:
    mov esi, msg_st2u_ver_err
    call print_string
    jmp .done
.io_err:
    mov esi, msg_io_error
    call print_string
.done:
    popad
    ret

; --- Data ---
st2u_drv:        dd 0
st2u_lba:        dd 0
st2u_match_mode: dd 0
st2u_size:       dd 0
st2u_secs:       dd 0
st2u_full:       dd 0

msg_st2u_usage:    db 'Usage: ST2UPDATE <drive> <stage2.bin | -find> [-full]', 10, 0
msg_st2u_scan:     db 'Scanning drive for Stage 2 sector...', 10, 0
msg_st2u_found:    db 'Stage 2 found at LBA ', 0
msg_st2u_exact:    db ' (exact snap match)', 10, 0
msg_st2u_sig:      db ' (signature match)', 10, 0
msg_st2u_notfound: db 'ERR: Stage 2 sector not found (scanned LBA 1..4095)', 10, 0
msg_st2u_open_err: db 'ERR: cannot read stage2 file', 10, 0
msg_st2u_bad:      db 'ERR: invalid stage2.bin (bad prologue or size)', 10, 0
msg_st2u_toobig:   db 'ERR: stage2.bin > 3584 B (would overwrite CFG_LBA; pass -full)', 10, 0
msg_st2u_write:    db 'Writing ', 0
msg_st2u_at_lba:   db ' sectors at LBA ', 0
msg_st2u_ver_err:  db 'ERR: readback verify failed!', 10, 0
msg_st2u_done:     db 'OK: Stage 2 updated & verified. Reboot to apply.', 10, 0
