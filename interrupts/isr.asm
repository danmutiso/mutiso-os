[BITS 32]

section .text

    extern keyboard_handler
    extern pit_handler
    extern scheduler_schedule

    global keyboard_stub
    global enable_interrupts
    global halt_cpu
    global pit_stub

keyboard_stub:
    pusha
	cld
	
    ;preserve the address of the saved register frame.
    mov ebp, esp

    ;align the stack before calling c
    and esp, 0xfffffff0
    call keyboard_handler

    ;return to the saved register frame
    mov esp, ebp
    
    popa
    iret

pit_stub:
    pusha
	cld

    ;EBP remembers where the interrupted task's saved register frame begins
    mov ebp, esp

    ;align the stack before calling c
    and esp, 0xfffffff0
    call pit_handler

    ;prepare an aligned call with one argument
    ;current task's saved ESP
    and esp, 0xfffffff0
    sub esp,12
    push ebp

    ;returns the ESP of the next task in EAX
    call scheduler_schedule

    ;switching to the next task's stack
    mov esp, eax

    ;restore its registers and interrupt state
    popa
    iret

enable_interrupts:
    sti
    ret

halt_cpu:
    hlt
    ret
