[BITS 32]

section .text

    extern keyboard_handler
    extern pit_handler
    extern scheduler_schedule
    extern page_fault_handler
    extern general_protection_handler

    global keyboard_stub
    global enable_interrupts
    global halt_cpu
    global pit_stub
    global page_fault_stub
    global test_protected_write
    global page_fault_test_recovery
    global test_protected_write_fault_instruction
    global general_protection_stub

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

general_protection_stub:
    pusha
    cld

    ; Preserve the saved register-frame address.
    mov ebp, esp

    ; Retrieve the CPU-pushed error code.
    mov eax, [ebp + 32]

    ; Prepare an aligned C call with two arguments.
    and esp, 0xfffffff0
    sub esp, 8

    ; Second argument: saved register frame.
    push ebp

    ; First argument: general-protection error code.
    push eax

    call general_protection_handler

    ; Restore the original register frame.
    mov esp, ebp
    popa

    ; Remove the CPU-pushed error code.
    add esp, 4

    ; The handler is fatal, but retain a safe fallback.
    cli

.general_protection_halt:
    hlt
    jmp .general_protection_halt

page_fault_stub:
    pusha
    cld

    ; Preserve the saved register-frame address.
    mov ebp, esp

    ; Retrieve the CPU error code.
    mov eax, [ebp + 32]

    ; Prepare an aligned C call with two arguments.
    and esp, 0xfffffff0
    sub esp, 8

    ; Second argument: saved register frame.
    push ebp

    ; First argument: page-fault error code.
    push eax

    call page_fault_handler

    ; Restore the original register frame.
    mov esp, ebp
    popa

    ; Remove the CPU-pushed page-fault error code.
    add esp, 4

    ; Resume at the original or recovery instruction.
    iret

.page_fault_halt:
    cli
    hlt
    jmp .page_fault_halt

; int test_protected_write(uint32_t address)
test_protected_write:
    ; Retrieve the address passed by C.
    mov edx, [esp + 4]

    ; Exact instruction expected to trigger the page fault.
test_protected_write_fault_instruction:
    mov dword [edx], 0x12345678

    ; Reaching here means the write was not blocked.
    xor eax, eax
    ret

; Recovery point used by the page-fault handler.
page_fault_test_recovery:
    ; Return 1 to indicate that the fault was recovered.
    mov eax, 1
    ret

enable_interrupts:
    sti
    ret

halt_cpu:
    hlt
    ret

