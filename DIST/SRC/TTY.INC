; SPDX-License-Identifier: Proprietary
; kernel/tty.inc - getchar / getkey / getline interactive line input
;
; Features:
;   - Full extended key codes in EAX (PS/2 0x100|scancode & COM1 ESC [ ... / ESC O ...)
;   - Command history (last 16 non-empty, non-consecutive-duplicate lines) in memory
;   - Draft preservation when navigating Up into history and Down back to the end
;   - Line editing in the middle of a line: Left, Right, Home, End, Delete, Backspace
;   - Non-destructive VGA cursor movement (works in both 80x25 text and 1024x768 modes)

TTY_HIST_MAX    equ 16
TTY_LINE_SIZE   equ 256
TTY_LINE_MAX    equ 254

TTY_KEY_HOME    equ 0x147
TTY_KEY_UP      equ 0x148
TTY_KEY_LEFT    equ 0x14B
TTY_KEY_RIGHT   equ 0x14D
TTY_KEY_END     equ 0x14F
TTY_KEY_DOWN    equ 0x150
TTY_KEY_DEL     equ 0x153

; -----------------------------------------------------------------------------
; tty_serial_wait - wait briefly for the next COM1 byte (for ESC sequences)
;   Out: CF=0, EAX=zero-extended byte; CF=1 on timeout
; -----------------------------------------------------------------------------
tty_serial_wait:
    push ecx
    mov ecx, 200000
.wait:
    call serial_try
    jnc .got
    pause
    loop .wait
    pop ecx
    stc
    ret
.got:
    movzx eax, al
    pop ecx
    clc
    ret

; -----------------------------------------------------------------------------
; tty_parse_serial_esc - parse COM1 ANSI CSI (ESC [ ...) or SS3 (ESC O ...)
;   Out: CF=0, EAX=TTY_KEY_*; CF=1 if unknown / incomplete / ignored
; -----------------------------------------------------------------------------
tty_parse_serial_esc:
    push ebx
    call tty_serial_wait
    jc .none
    cmp al, '['
    je .csi
    cmp al, 'O'
    je .ss3
    jmp .none

.ss3:
    call tty_serial_wait
    jc .none
    jmp .final_letter

.csi:
    xor ebx, ebx                 ; EBX = numeric parameter (e.g. 3 for ESC [ 3 ~)
.csi_loop:
    call tty_serial_wait
    jc .none
    cmp al, '0'
    jb .csi_not_digit
    cmp al, '9'
    ja .csi_not_digit
    sub al, '0'
    imul ebx, 10
    add ebx, eax
    jmp .csi_loop
.csi_not_digit:
    cmp al, ';'
    je .csi_skip_more
    cmp al, '~'
    je .csi_tilde
    jmp .final_letter

.csi_skip_more:
    ; Skip modifier params like ESC [ 1 ; 5 C until final byte (0x40..0x7E)
    call tty_serial_wait
    jc .none
    cmp al, 0x40
    jb .csi_skip_more
    cmp al, 0x7E
    ja .csi_skip_more
    cmp al, '~'
    je .csi_tilde
    jmp .final_letter

.csi_tilde:
    cmp ebx, 1
    je .ret_home
    cmp ebx, 7
    je .ret_home
    cmp ebx, 3
    je .ret_del
    cmp ebx, 4
    je .ret_end
    cmp ebx, 8
    je .ret_end
    jmp .none

.final_letter:
    cmp al, 'A'
    je .ret_up
    cmp al, 'B'
    je .ret_down
    cmp al, 'C'
    je .ret_right
    cmp al, 'D'
    je .ret_left
    cmp al, 'H'
    je .ret_home
    cmp al, 'F'
    je .ret_end
    jmp .none

.ret_up:
    mov eax, TTY_KEY_UP
    jmp .ok
.ret_down:
    mov eax, TTY_KEY_DOWN
    jmp .ok
.ret_right:
    mov eax, TTY_KEY_RIGHT
    jmp .ok
.ret_left:
    mov eax, TTY_KEY_LEFT
    jmp .ok
.ret_home:
    mov eax, TTY_KEY_HOME
    jmp .ok
.ret_end:
    mov eax, TTY_KEY_END
    jmp .ok
.ret_del:
    mov eax, TTY_KEY_DEL
.ok:
    pop ebx
    clc
    ret
.none:
    pop ebx
    stc
    ret

; -----------------------------------------------------------------------------
; getkey - blocking read from COM1 or PS/2 returning full key code in EAX
; -----------------------------------------------------------------------------
getkey:
.loop:
    call serial_try
    jnc .from_serial
    call kbd_try
    jnc .from_kbd
    pause
    jmp .loop
.from_serial:
    movzx eax, al
    test al, al
    jz .loop
    cmp al, 0x1B
    jne .done
    call tty_parse_serial_esc
    jc .loop
    ret
.from_kbd:
    test eax, eax
    jz .loop
.done:
    ret

; -----------------------------------------------------------------------------
; getchar - blocking read of a single 8-bit character in AL (skips ext keys)
; -----------------------------------------------------------------------------
getchar:
.loop:
    call getkey
    cmp eax, 0x100
    jae .loop
    test al, al
    jz .loop
    ret

; -----------------------------------------------------------------------------
; tty_cursor_left - move cursor left by ECX columns without erasing on VGA
; -----------------------------------------------------------------------------
tty_cursor_left:
    pushad
    test ecx, ecx
    jz .done
    cmp dword [shell_cap_ptr], 0
    jne .done
    mov ebx, 80
    cmp byte [con_1024_active], 1
    jne .loop
    mov ebx, CON_COLS
.loop:
    mov al, 8
    call serial_putc_raw
    cmp dword [vga_col], 0
    jg .dec_col
    cmp dword [vga_row], 0
    je .next
    dec dword [vga_row]
    lea eax, [ebx-1]
    mov [vga_col], eax
    jmp .next
.dec_col:
    dec dword [vga_col]
.next:
    dec ecx
    jnz .loop
    call vga_update_cursor
.done:
    popad
    ret

; -----------------------------------------------------------------------------
; tty_cursor_right - move cursor right by ECX columns without erasing on VGA
; -----------------------------------------------------------------------------
tty_cursor_right:
    pushad
    test ecx, ecx
    jz .done
    cmp dword [shell_cap_ptr], 0
    jne .done
    mov ebx, 80
    cmp byte [con_1024_active], 1
    jne .loop
    mov ebx, CON_COLS
.loop:
    mov al, 0x1B
    call serial_putc_raw
    mov al, '['
    call serial_putc_raw
    mov al, 'C'
    call serial_putc_raw
    mov eax, [vga_col]
    inc eax
    cmp eax, ebx
    jb .set_col
    xor eax, eax
    mov [vga_col], eax
    mov eax, 25
    cmp byte [con_1024_active], 1
    jne .row_chk
    mov eax, CON_ROWS
.row_chk:
    dec eax
    cmp dword [vga_row], eax
    jae .next
    inc dword [vga_row]
    jmp .next
.set_col:
    mov [vga_col], eax
.next:
    dec ecx
    jnz .loop
    call vga_update_cursor
.done:
    popad
    ret

; -----------------------------------------------------------------------------
; tty_print_slice - print ECX bytes starting at ESI
; -----------------------------------------------------------------------------
tty_print_slice:
    push eax
    push ecx
    push esi
    test ecx, ecx
    jz .done
.loop:
    lodsb
    call print_char
    dec ecx
    jnz .loop
.done:
    pop esi
    pop ecx
    pop eax
    ret

; -----------------------------------------------------------------------------
; tty_copy_cstr - copy up to TTY_LINE_MAX bytes from ESI to EDI, null-terminate
;   Out: ECX = length copied
; -----------------------------------------------------------------------------
tty_copy_cstr:
    push eax
    push esi
    push edi
    xor ecx, ecx
.loop:
    cmp ecx, TTY_LINE_MAX
    jae .done
    mov al, [esi+ecx]
    test al, al
    jz .done
    mov [edi+ecx], al
    inc ecx
    jmp .loop
.done:
    mov byte [edi+ecx], 0
    pop edi
    pop esi
    pop eax
    ret

; -----------------------------------------------------------------------------
; tty_str_eq - compare null-terminated strings at ESI and EDI
;   Out: ZF=1 if equal, ZF=0 if different
; -----------------------------------------------------------------------------
tty_str_eq:
    push eax
    push ecx
    xor ecx, ecx
.loop:
    mov al, [esi+ecx]
    cmp al, [edi+ecx]
    jne .ne
    test al, al
    jz .eq
    inc ecx
    jmp .loop
.eq:
    cmp eax, eax                 ; ZF=1
    pop ecx
    pop eax
    ret
.ne:
    or ecx, 1                    ; ensure ZF=0 (test won't be 0)
    pop ecx
    pop eax
    ret

; -----------------------------------------------------------------------------
; tty_hist_save - push null-terminated string at ESI into history ring
;   Ignores empty strings and consecutive duplicates.
; -----------------------------------------------------------------------------
tty_hist_save:
    pushad
    cmp byte [esi], 0
    je .done

    mov eax, [tty_hist_count]
    test eax, eax
    jz .store
    dec eax
    shl eax, 8                   ; * TTY_LINE_SIZE (256)
    lea edi, [tty_hist + eax]
    call tty_str_eq
    je .done

.store:
    mov eax, [tty_hist_count]
    cmp eax, TTY_HIST_MAX
    jb .append

    ; History full: shift slots 1..15 down to 0..14
    cld
    push esi
    mov esi, tty_hist + TTY_LINE_SIZE
    mov edi, tty_hist
    mov ecx, ((TTY_HIST_MAX - 1) * TTY_LINE_SIZE) / 4
    rep movsd
    pop esi
    mov eax, TTY_HIST_MAX - 1
    jmp .copy_in

.append:
    inc dword [tty_hist_count]

.copy_in:
    shl eax, 8
    lea edi, [tty_hist + eax]
    call tty_copy_cstr
.done:
    popad
    ret

; -----------------------------------------------------------------------------
; getline - interactive line input into EDI (up to 254 chars + null terminator)
;   Registers inside loop:
;     ESI = buffer (caller's EDI)
;     EBX = cursor position (0..EDX)
;     EDX = current line length (0..TTY_LINE_MAX)
;     EBP = history index (0..tty_hist_count; == count means draft)
; -----------------------------------------------------------------------------
getline:
    pushad
    mov esi, edi
    xor ebx, ebx                 ; cur = 0
    xor edx, edx                 ; len = 0
    mov ebp, [tty_hist_count]    ; hist_idx = count (draft)
    mov byte [esi], 0
    mov byte [tty_draft], 0
    mov dword [tty_draft_len], 0

.loop:
    call getkey
    cmp eax, 10
    je .enter
    cmp eax, 13
    je .enter
    cmp eax, 8
    je .backspace
    cmp eax, TTY_KEY_DEL
    je .delete
    cmp eax, TTY_KEY_LEFT
    je .left
    cmp eax, TTY_KEY_RIGHT
    je .right
    cmp eax, TTY_KEY_HOME
    je .home
    cmp eax, TTY_KEY_END
    je .end
    cmp eax, TTY_KEY_UP
    je .hist_up
    cmp eax, TTY_KEY_DOWN
    je .hist_down
    cmp eax, 0x20
    jb .loop
    cmp eax, 0x7E
    ja .loop

    ; Insert printable ASCII char (AL) at cursor EBX
    cmp edx, TTY_LINE_MAX
    jae .loop
    mov ecx, edx
.ins_shift:
    cmp ecx, ebx
    jbe .ins_put
    mov ah, [esi+ecx-1]
    mov [esi+ecx], ah
    dec ecx
    jmp .ins_shift
.ins_put:
    mov [esi+ebx], al
    inc edx
    ; Redraw from cursor EBX to new end EDX
    push esi
    add esi, ebx
    mov ecx, edx
    sub ecx, ebx
    call tty_print_slice
    pop esi
    inc ebx
    ; Move cursor back from EDX to EBX
    mov ecx, edx
    sub ecx, ebx
    call tty_cursor_left
    jmp .loop

.backspace:
    test ebx, ebx
    jz .loop
    dec ebx
    mov ecx, 1
    call tty_cursor_left
    jmp .del_at_cur

.delete:
    cmp ebx, edx
    jae .loop
.del_at_cur:
    dec edx
    mov ecx, ebx
.del_shift:
    cmp ecx, edx
    jae .del_redraw
    mov al, [esi+ecx+1]
    mov [esi+ecx], al
    inc ecx
    jmp .del_shift
.del_redraw:
    ; Print tail [EBX..EDX) plus trailing space to clear old last char
    push esi
    add esi, ebx
    mov ecx, edx
    sub ecx, ebx
    call tty_print_slice
    pop esi
    mov al, ' '
    call print_char
    ; Move cursor back by (EDX - EBX) + 1
    mov ecx, edx
    sub ecx, ebx
    inc ecx
    call tty_cursor_left
    jmp .loop

.left:
    test ebx, ebx
    jz .loop
    dec ebx
    mov ecx, 1
    call tty_cursor_left
    jmp .loop

.right:
    cmp ebx, edx
    jae .loop
    inc ebx
    mov ecx, 1
    call tty_cursor_right
    jmp .loop

.home:
    test ebx, ebx
    jz .loop
    mov ecx, ebx
    call tty_cursor_left
    xor ebx, ebx
    jmp .loop

.end:
    cmp ebx, edx
    jae .loop
    mov ecx, edx
    sub ecx, ebx
    call tty_cursor_right
    mov ebx, edx
    jmp .loop

.hist_up:
    mov eax, [tty_hist_count]
    test eax, eax
    jz .loop
    test ebp, ebp
    jz .loop
    cmp ebp, eax
    jne .hist_up_go
    ; Leaving draft -> save current line into tty_draft
    mov byte [esi+edx], 0
    mov edi, tty_draft
    call tty_copy_cstr
    mov [tty_draft_len], ecx
.hist_up_go:
    dec ebp
    mov eax, ebp
    shl eax, 8
    lea eax, [tty_hist + eax]
    jmp .replace_line

.hist_down:
    mov eax, [tty_hist_count]
    cmp ebp, eax
    jae .loop
    inc ebp
    cmp ebp, eax
    je .hist_down_draft
    mov eax, ebp
    shl eax, 8
    lea eax, [tty_hist + eax]
    jmp .replace_line
.hist_down_draft:
    mov eax, tty_draft

.replace_line:
    ; EAX = source null-terminated string to load into ESI
    ; Save old cursor (EBX) and old len (EDX)
    push edx                     ; old_len
    push ebx                     ; old_cur

    ; Copy new string into caller's buffer ESI
    push esi
    mov edi, esi
    mov esi, eax
    call tty_copy_cstr           ; ECX = new_len
    pop esi

    pop ebx                      ; old_cur
    push ecx                     ; new_len
    mov ecx, ebx
    call tty_cursor_left         ; return cursor to column 0 of input
    pop ecx                      ; new_len

    call tty_print_slice         ; print new line [ESI..ESI+new_len)

    pop edx                      ; old_len
    mov ebx, ecx                 ; new_cur = new_len
    cmp ecx, edx
    jae .replace_done
    ; Clear leftover characters from longer previous line
    sub edx, ecx                 ; extra = old_len - new_len
    push ecx
    mov ecx, edx
.clr_loop:
    mov al, ' '
    call print_char
    dec ecx
    jnz .clr_loop
    mov ecx, edx
    call tty_cursor_left
    pop ecx
.replace_done:
    mov edx, ecx                 ; len = new_len
    jmp .loop

.enter:
    mov byte [esi+edx], 0
    call tty_hist_save
    mov al, 10
    call print_char
    popad
    ret

; -----------------------------------------------------------------------------
; Static TTY state & command history (lives in RAM, reset on reboot)
; -----------------------------------------------------------------------------
align 4
tty_hist_count  dd 0
tty_draft_len   dd 0
tty_draft       times TTY_LINE_SIZE db 0
tty_hist        times (TTY_HIST_MAX * TTY_LINE_SIZE) db 0
