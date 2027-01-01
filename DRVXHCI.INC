; SPDX-License-Identifier: Proprietary
; drivers/usb/drvxhci.inc - Runtime loader & keyboard bridge for USB 3.0 xHCI driver
;
; Command:
;   drvxhci <file> <0|1>
;     1 = load <file> (USBMS.BIN @ 0x01800000), validate USBM+3DBK, init xHCI mouse+kbd
;     0 = disable kernel xHCI keyboard polling and call fn_shutdown() if present

DRVXHCI_BASE     equ 0x01800000
DRVXHCI_MAX      equ 0x00100000
DRVXHCI_MAGIC    equ 0x4D425355    ; "USBM"
DRVXHCI_EXT_KBD  equ 0x4B424433    ; "3DBK"

; -----------------------------------------------------------------------------
; cmd_drvxhci - shell command: drvxhci <file> <0|1>
; -----------------------------------------------------------------------------
cmd_drvxhci:
    pushad
    cmp dword [argc], 3
    jb .usage

    ; Parse mode argument argv[2]: '0' or '1'
    mov esi, [argv + 8]
    mov al, [esi]
    cmp al, '0'
    je .do_disable
    cmp al, '1'
    je .do_enable
    jmp .usage

.do_disable:
    cmp byte [esi + 1], 0
    jne .usage
    mov byte [xhci_drv_active], 0
    cmp dword [DRVXHCI_BASE + 0], DRVXHCI_MAGIC
    jne .dis_done
    cmp dword [DRVXHCI_BASE + 20], DRVXHCI_EXT_KBD
    jne .dis_done
    mov eax, [DRVXHCI_BASE + 16]   ; fn_shutdown()
    test eax, eax
    jz .dis_done
    call eax
.dis_done:
    mov esi, msg_drvxhci_off
    call print_string
    popad
    ret

.do_enable:
    cmp byte [esi + 1], 0
    jne .usage

    ; Disable polling while reloading
    mov byte [xhci_drv_active], 0

    ; Load driver file from argv[1] into 0x01800000
    mov ebx, [argv + 4]
    mov ecx, DRVXHCI_BASE
    mov edx, DRVXHCI_MAX
    call api_read_file
    cmp eax, 24
    jl .err_read

    ; Validate USBM + 3DBK header
    cmp dword [DRVXHCI_BASE + 0], DRVXHCI_MAGIC
    jne .err_magic
    cmp dword [DRVXHCI_BASE + 20], DRVXHCI_EXT_KBD
    jne .err_magic
    mov eax, [DRVXHCI_BASE + 4]    ; fn_init()
    test eax, eax
    jz .err_magic
    cmp dword [DRVXHCI_BASE + 12], 0 ; fn_poll_kbd()
    je .err_magic

    ; Initialize xHCI controller
    call eax
    test eax, eax
    jz .err_init

    ; Clear previous HID state & enable kernel polling
    mov dword [xhci_kbd_prev + 0], 0
    mov dword [xhci_kbd_prev + 4], 0
    mov byte [xhci_drv_active], 1

    mov esi, msg_drvxhci_on
    call print_string
    popad
    ret

.err_read:
    mov esi, msg_drvxhci_read
    call print_string
    popad
    ret
.err_magic:
    mov esi, msg_drvxhci_magic
    call print_string
    popad
    ret
.err_init:
    mov esi, msg_drvxhci_init
    call print_string
    popad
    ret
.usage:
    mov esi, msg_drvxhci_usage
    call print_string
    popad
    ret

; -----------------------------------------------------------------------------
; xhci_kbd_poll - poll USB 3.0 HID Boot Keyboard and push keys into kbd_queue
;   Safe to call from PS2.INC kbd_try .empty branch.
;   Preserves all registers.
; -----------------------------------------------------------------------------
xhci_kbd_poll:
    cmp byte [xhci_drv_active], 0
    je .ret
    cmp byte [xhci_in_poll], 0
    jne .ret
    pushad
    mov byte [xhci_in_poll], 1

    push xhci_kbd_rep
    mov eax, [DRVXHCI_BASE + 12]   ; fn_poll_kbd(unsigned char *report8)
    call eax
    add esp, 4
    test eax, eax
    jz .done

    ; Ignore HID ErrorRollOver (0x01)
    cmp byte [xhci_kbd_rep + 2], 0x01
    je .done

    ; Modifiers: Shift (0x02/0x20), Ctrl (0x01/0x10)
    mov al, [xhci_kbd_rep]
    xor edx, edx
    test al, 0x22
    jz .no_shift
    mov edx, 1
.no_shift:
    xor ebp, ebp
    test al, 0x11
    jz .no_ctrl
    mov ebp, 1
.no_ctrl:

    mov ecx, 2
.loop:
    cmp ecx, 8
    jge .save_prev
    movzx eax, byte [xhci_kbd_rep + ecx]
    test al, al
    jz .next

    ; Skip key if already held in xhci_kbd_prev[2..7]
    push ecx
    mov esi, 2
.chk_prev:
    cmp esi, 8
    jge .is_new
    cmp al, [xhci_kbd_prev + esi]
    je .was_held
    inc esi
    jmp .chk_prev
.was_held:
    pop ecx
    jmp .next
.is_new:
    pop ecx
    push ecx
    push edx
    call xhci_hid_to_key
    pop edx
    pop ecx
    test eax, eax
    jz .next

    ; Ctrl+A..Z -> 1..26
    test ebp, ebp
    jz .push_q
    cmp eax, 'a'
    jb .chk_uc
    cmp eax, 'z'
    ja .push_q
    sub eax, 'a' - 1
    jmp .push_q
.chk_uc:
    cmp eax, 'A'
    jb .push_q
    cmp eax, 'Z'
    ja .push_q
    sub eax, 'A' - 1

.push_q:
    mov edi, [kbd_tail]
    mov [kbd_queue + edi*4], eax
    inc edi
    and edi, 31
    cmp edi, [kbd_head]
    je .next
    mov [kbd_tail], edi
.next:
    inc ecx
    jmp .loop

.save_prev:
    mov eax, [xhci_kbd_rep + 0]
    mov [xhci_kbd_prev + 0], eax
    mov eax, [xhci_kbd_rep + 4]
    mov [xhci_kbd_prev + 4], eax
.done:
    mov byte [xhci_in_poll], 0
    popad
.ret:
    ret

; Input: AL = HID usage, EDX = shift (0/1). Output: EAX = OrbitaOS key (0=ignore)
xhci_hid_to_key:
    and eax, 0xFF
    cmp eax, 0x04
    jb .zero
    cmp eax, 0x38
    ja .special
    test edx, edx
    jz .plain
    movzx eax, byte [xhci_hid_shift + eax]
    ret
.plain:
    movzx eax, byte [xhci_hid_plain + eax]
    ret
.special:
    cmp eax, 0x3A
    jb .zero
    cmp eax, 0x43
    ja .chk_nav
    add eax, 0x13B - 0x3A          ; F1..F10
    ret
.chk_nav:
    cmp eax, 0x44
    je .f11
    cmp eax, 0x45
    je .f12
    cmp eax, 0x49
    je .ins
    cmp eax, 0x4A
    je .home
    cmp eax, 0x4B
    je .pgup
    cmp eax, 0x4C
    je .del
    cmp eax, 0x4D
    je .end
    cmp eax, 0x4E
    je .pgdn
    cmp eax, 0x4F
    je .right
    cmp eax, 0x50
    je .left
    cmp eax, 0x51
    je .down
    cmp eax, 0x52
    je .up
.zero:
    xor eax, eax
    ret
.f11:   mov eax, 0x185
    ret
.f12:   mov eax, 0x186
    ret
.ins:   mov eax, 0x152
    ret
.home:  mov eax, 0x147
    ret
.pgup:  mov eax, 0x149
    ret
.del:   mov eax, 0x153
    ret
.end:   mov eax, 0x14F
    ret
.pgdn:  mov eax, 0x151
    ret
.right: mov eax, 0x14D
    ret
.left:  mov eax, 0x14B
    ret
.down:  mov eax, 0x150
    ret
.up:    mov eax, 0x148
    ret

; --- Data ---
xhci_drv_active db 0
xhci_in_poll    db 0
align 4
xhci_kbd_rep    times 8 db 0
xhci_kbd_prev   times 8 db 0

xhci_hid_plain:
    db 0, 0, 0, 0
    db 'a','b','c','d','e','f','g','h','i','j','k','l','m'
    db 'n','o','p','q','r','s','t','u','v','w','x','y','z'
    db '1','2','3','4','5','6','7','8','9','0'
    db 0x0D, 0x1B, 0x08, 0x09, ' '
    db '-', '=', '[', ']', '\', '#', ';', "'", '`', ',', '.', '/'

xhci_hid_shift:
    db 0, 0, 0, 0
    db 'A','B','C','D','E','F','G','H','I','J','K','L','M'
    db 'N','O','P','Q','R','S','T','U','V','W','X','Y','Z'
    db '!','@','#','$','%','^','&','*','(',')'
    db 0x0D, 0x1B, 0x08, 0x09, ' '
    db '_', '+', '{', '}', '|', '~', ':', '"', '~', '<', '>', '?'

msg_drvxhci_usage db 'Usage: drvxhci <file> <0|1>', 13, 10, 0
msg_drvxhci_on    db 'DRVXHCI: enabled (USB 3.0 mouse + keyboard)', 13, 10, 0
msg_drvxhci_off   db 'DRVXHCI: disabled', 13, 10, 0
msg_drvxhci_read  db 'DRVXHCI: failed to read driver file', 13, 10, 0
msg_drvxhci_magic db 'DRVXHCI: bad header (need USBM + 3DBK)', 13, 10, 0
msg_drvxhci_init  db 'DRVXHCI: xHCI init failed', 13, 10, 0
