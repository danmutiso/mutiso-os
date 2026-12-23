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

int cpu_supports_pat(void){

    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;

    cpu_cpuid(0, &eax, &ebx, &ecx, &edx);

    if (eax < 1) {
        return 0;
    }

    cpu_cpuid(1, &eax, &ebx, &ecx, &edx);

    /* EDX bit 16 indicates PAT support. */
    return (edx & (1u << 16)) != 0;
}

int cpu_supports_mtrr(void){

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

    /* EDX bit 12 indicates MTRR support. */
    return (edx & (1u << 12)) != 0;
}
