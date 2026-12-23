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

/*
 * Retrieve the processor's physical address width.
 *
 * CPUID leaf 0x80000008:
 * EAX bits 7:0 = physical address width.
 */
int cpu_get_physical_address_width(uint8_t *width){

    if (width == 0) {
        return -1;
    }

    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;

    /* Check the highest supported extended CPUID leaf. */
    cpu_cpuid(
        0x80000000u,
        &eax,
        &ebx,
        &ecx,
        &edx
    );

    if (eax < 0x80000008u) {
        return -1;
    }

    /* Read physical and linear address widths. */
    cpu_cpuid(
        0x80000008u,
        &eax,
        &ebx,
        &ecx,
        &edx
    );

    uint8_t physical_width = (uint8_t)(eax & 0xFFu);

    /*
     * Our current implementation supports physical
     * address calculations from 32 through 52 bits.
     */
    if (physical_width < 32 || physical_width > 52) {
        return -1;
    }

    *width = physical_width;

    return 0;
}
