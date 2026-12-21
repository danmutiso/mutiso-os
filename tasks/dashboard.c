#include "tasks.h"
#include "task_manager.h"

#include "../kernel/dashboard.h"
#include "../kernel/scheduler.h"
#include "../memory/pmm.h"
#include "../memory/heap.h"
#include "../interrupts/pit.h"
#include "../drivers/framebuffer.h"

/* Dashboard display area. */
#define DASHBOARD_CLEAR_X       400u
#define DASHBOARD_CLEAR_Y       16u
#define DASHBOARD_CLEAR_HEIGHT  84u

static void dashboard_format_number(uint32_t number, char *buffer)
{
    char digits[10];
    uint32_t count = 0;
    uint32_t position = 0;

    do {
        digits[count++] = '0' + (number % 10u);
        number /= 10u;
    } while (number > 0);

    while (count > 0)
        buffer[position++] = digits[--count];

    buffer[position] = '\0';
}

static void dashboard_format_memory(uint32_t frames, char *buffer)
{
    uint32_t whole = frames / 256u;
    uint32_t decimal = ((frames % 256u) * 10u) / 256u;

    dashboard_format_number(whole, buffer);

    uint32_t position = 0;
    while (buffer[position] != '\0')
        position++;

    buffer[position++] = '.';
    buffer[position++] = '0' + decimal;
    buffer[position++] = ' ';
    buffer[position++] = 'M';
    buffer[position++] = 'i';
    buffer[position++] = 'B';
    buffer[position] = '\0';
}

static void dashboard_format_frames(uint32_t frames, char *buffer)
{
    dashboard_format_number(frames, buffer);

    uint32_t position = 0;
    while (buffer[position] != '\0')
        position++;

    buffer[position++] = ' ';
    buffer[position++] = 'F';
    buffer[position++] = 'R';
    buffer[position] = '\0';
}

static void dashboard_format_uptime(char *buffer)
{
    uint32_t hours = pit_get_hours();
    uint32_t minutes = pit_get_minutes() % 60u;
    uint32_t seconds = pit_get_seconds() % 60u;

    buffer[0] = '0' + ((hours / 10u) % 10u);
    buffer[1] = '0' + (hours % 10u);
    buffer[2] = ':';
    buffer[3] = '0' + (minutes / 10u);
    buffer[4] = '0' + (minutes % 10u);
    buffer[5] = ':';
    buffer[6] = '0' + (seconds / 10u);
    buffer[7] = '0' + (seconds % 10u);
    buffer[8] = '\0';
}

static void dashboard_refresh(void)
{
    char available_memory[16];
    char free_memory[16];
    char available_frames[16];
    char free_frames[16];
    char uptime[16];

    char heap_free[16];
    char task_count[16];
    char task_limit[16];

    heap_stats_t heap;

    uint32_t available = pmm_get_available_frames();
    uint32_t free = pmm_get_free_frames();

    dashboard_format_memory(available, available_memory);
    dashboard_format_memory(free, free_memory);

    dashboard_format_frames(available, available_frames);
    dashboard_format_frames(free, free_frames);

    dashboard_format_uptime(uptime);

    dashboard_format_number(
        scheduler_get_task_count(),
        task_count
    );

    dashboard_format_number(
        scheduler_get_task_limit(),
        task_limit
    );

    if (heap_get_stats(&heap) == 0) {
        dashboard_format_number(
            heap.free_bytes / 1024u,
            heap_free
        );
    } else {
        heap_free[0] = '?';
        heap_free[1] = '\0';
    }

    dashboard_metric_t metrics[] = {
        {
            "PMM",
            pmm_get_total_frames() > 0 ? "READY" : "FAILED",
            pmm_get_total_frames() > 0
                ? DASHBOARD_READY : DASHBOARD_ERROR
        },
        {
            "UPTIME",
            uptime,
            DASHBOARD_DATA
        },
        {
            "AVAIL",
            available_memory,
            DASHBOARD_DATA
        },
        {
            "AVAIL FR",
            available_frames,
            DASHBOARD_DATA
        },
        {
            "FREE",
            free_memory,
            DASHBOARD_DATA
        },
        {
            "FREE FR",
            free_frames,
            DASHBOARD_DATA
        },
        {
            "CONSOLE",
            "0",
            DASHBOARD_DATA
        },
        {
            "HEAP FREE",
            heap_free,
            DASHBOARD_DATA
        },
        {
            "TASKS",
            task_count,
            DASHBOARD_READY
        },
        {
            "LIMIT",
            task_limit,
            DASHBOARD_NEUTRAL
        }
    };

    /*
     * The initial diagnostics dashboard is replaced once,
     * when this system task first runs.
     */
    static int first_refresh = 1;

    if (first_refresh) {
        framebuffer_fill_rect(
            DASHBOARD_CLEAR_X,
            DASHBOARD_CLEAR_Y,
            framebuffer.width - DASHBOARD_CLEAR_X,
            DASHBOARD_CLEAR_HEIGHT,
            0, 0, 0
        );

        first_refresh = 0;
    }

    dashboard_draw(
        metrics,
        sizeof(metrics) / sizeof(metrics[0])
    );
}

/* Automatically running core dashboard task. */
void dashboard_task(void)
{
    while (1) {
        dashboard_refresh();
        pit_sleep_ms(1000);
    }
}
