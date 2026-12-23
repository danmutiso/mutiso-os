[BITS 32]

section .text
global cpu_cpuid
global cpu_enable_pse
global cpu_load_cr3
global cpu_enable_paging
global cpu_invalidate_page
global cpu_enable_write_protect
global cpu_read_cr2
global cpu_save_interrupt_state
global cpu_restore_interrupt_state
global cpu_read_msr
global cpu_write_msr

cpu_cpuid:
    push ebp
    mov ebp, esp

    push ebx
    push esi

    mov eax, [ebp + 8]
    cpuid

    mov esi, [ebp + 12]
    mov [esi], eax

    mov esi, [ebp + 16]
    mov [esi], ebx

    mov esi, [ebp + 20]
    mov [esi], ecx

    mov esi, [ebp + 24]
    mov [esi], edx

    pop esi
    pop ebx
    pop ebp
    ret

; void cpu_enable_pse(void)
cpu_enable_pse:
    mov eax, cr4
    or eax, 0x10
    mov cr4, eax
    ret

; void cpu_load_cr3(uint32_t page_directory_address)
cpu_load_cr3:
    mov eax, [esp + 4]
    mov cr3, eax
    ret

; void cpu_enable_paging(void)
cpu_enable_paging:
    mov eax, cr0
    or eax, 0x80000000
    mov cr0, eax
    ret
    
; void cpu_invalidate_page(uint32_t virtual_address)
cpu_invalidate_page:
    mov eax, [esp + 4]
    invlpg [eax]
    ret

; void cpu_enable_write_protect(void)
cpu_enable_write_protect:
    mov eax, cr0
    or eax, 0x00010000
    mov cr0, eax
    ret

; uint32_t cpu_read_cr2(void)
cpu_read_cr2:
    mov eax, cr2
    ret

; uint32_t cpu_save_interrupt_state(void)
; Save the current EFLAGS, then disable interrupts.
cpu_save_interrupt_state:
    pushfd
    cli
    pop eax
    ret


; void cpu_restore_interrupt_state(uint32_t flags)
; Restore the previous interrupt-enabled/disabled state.
cpu_restore_interrupt_state:
    mov eax, [esp + 4]
    test eax, 0x200
    jz .keep_disabled

    sti
    ret

.keep_disabled:
    cli
    ret

; void cpu_read_msr(uint32_t msr, uint32_t *low, uint32_t *high)
;
; Read a Model-Specific Register.
; EDX:EAX contains the 64-bit result from RDMSR.
;
; The caller must verify that the requested MSR is supported.

cpu_read_msr:
    push ebp
    mov ebp, esp

    push ebx
    push esi

    ; MSR index.
    mov ecx, [ebp + 8]

    ; Read the MSR.
    rdmsr

    ; Store the lower 32 bits.
    mov esi, [ebp + 12]
    mov [esi], eax

    ; Store the upper 32 bits.
    mov esi, [ebp + 16]
    mov [esi], edx

    pop esi
    pop ebx
    pop ebp
    ret

; void cpu_write_msr(uint32_t msr, uint32_t low, uint32_t high)
;
; Write a 64-bit value to a Model-Specific Register.
; ECX = MSR index
; EDX:EAX = value to write
;
; The caller must verify that the requested MSR is supported.

cpu_write_msr:
    push ebp
    mov ebp, esp

    ; MSR index.
    mov ecx, [ebp + 8]

    ; Lower 32 bits.
    mov eax, [ebp + 12]

    ; Upper 32 bits.
    mov edx, [ebp + 16]

    ; Write the MSR.
    wrmsr

    pop ebp
    ret
