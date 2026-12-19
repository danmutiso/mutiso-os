#ifndef DASHBOARD_H
#define DASHBOARD_H

#include <stdint.h>

/* Status colours for dashboard metric values. */
typedef enum {
    DASHBOARD_NEUTRAL,
    DASHBOARD_READY,
    DASHBOARD_DATA,
    DASHBOARD_WARNING,
    DASHBOARD_ERROR
} dashboard_status_t;

/* One independently displayed system metric. */
typedef struct {
    const char *label;
    const char *value;
    dashboard_status_t status;
} dashboard_metric_t;

/* Draw the supplied metrics in the dashboard area. */
void dashboard_draw(
    const dashboard_metric_t *metrics,
    uint32_t metric_count
);

#endif
