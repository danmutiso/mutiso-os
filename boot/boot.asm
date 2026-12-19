section .multiboot
align 4

dd 0x1BADB002					;multiboot magic number
dd 0x00000006					;set flag -> asking for video mode information and memory information too. (video mode is 4 and memory is 2 both equal to 6)
dd - (0x1BADB002 + 0x00000006)	;checksum that satisfies the multiboot header

;reserved address fields (flag 16 is not used)
dd 0
dd 0
dd 0
dd 0
dd 0

;graphics fields (flag 2 must be set)
dd 0 		;requesting linear graphics mode
dd 1024		;requesting width
dd 768		;requesting height
dd 32		;requesting color depth

section .text
    global _start
    extern kernel_main

_start:
    mov esp, stack_top		;stack to work with

	sub esp, 8				;reserve 8bytes of stack before pushing ebx, eax
	push ebx				;push the register ebx which contains multiboot information structure
	push eax				;push the register eax which contains bootloader magic
    
    call kernel_main		;pass control to our kernel

.returned:
    cli
    hlt
    jmp .returned

section .bss
align 16

stack_bottom:
    resb 16384

stack_top:
