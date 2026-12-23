[BITS 32]

section .text

global inb
global outb
global inl
global outl
global io_wait

; uint8_t inb(uint16_t port)
inb:
    push ebp
    mov ebp, esp

    mov edx, [ebp + 8]
    in al, dx

    pop ebp
    ret

; void outb(uint16_t port, uint8_t data)
outb:
    push ebp
    mov ebp, esp

    mov edx, [ebp + 8]
    mov eax, [ebp + 12]

    out dx, al

    pop ebp
    ret

; uint32_t inl(uint16_t port)
inl:
    mov edx, [esp + 4]
    in eax, dx
    ret

; void outl(uint16_t port, uint32_t data)
outl:
    mov edx, [esp + 4]
    mov eax, [esp + 8]

    out dx, eax
    ret

; Small I/O delay.
io_wait:
    mov al, 0
    out 0x80, al
    ret
