#include "cpu.h"

int cpu_supports_pse(void){

    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;

    /* Check the highest supported basic CPUID leaf. */
    cpu_cpuid(0, &eax, &ebx, &ecx, &edx);

    if (eax < 1) {
        return 0;
    }

    /* Retrieve processor feature information. */
    cpu_cpuid(1, &eax, &ebx, &ecx, &edx);

    /* EDX bit 3 indicates Page Size Extension support. */
    return (edx & (1u << 3)) != 0;
}
