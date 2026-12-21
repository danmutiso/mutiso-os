#ifndef TASK_MANAGER_H
#define TASK_MANAGER_H

#include <stdint.h>
#include "../kernel/scheduler.h"

#define TASK_MANAGER_MAX_TASKS 16u

typedef enum {
    MANAGED_TASK_AVAILABLE,
    MANAGED_TASK_RUNNING,
    MANAGED_TASK_TERMINATED
} managed_task_state_t;

typedef struct {
    const char *name;
    const char *description;
    uint32_t scheduler_id;
    managed_task_state_t state;
} managed_task_info_t;

/* Initialize the task registry. */
void task_manager_init(void);

/* Register a built-in task. */
int task_manager_register(
    const char *name,
    const char *description,
    void (*entry)(void)
);

/* Start a registered task by name. */
int task_manager_start(const char *name);

/* Number of registered task definitions. */
uint32_t task_manager_get_count(void);

/* Retrieve task information by registry index. */
int task_manager_get_info(
    uint32_t index,
    managed_task_info_t *info
);

/* Stop a running managed task by scheduler ID. */
int task_manager_stop(uint32_t scheduler_id);

/* Configure the maximum number of ordinary tasks. */
int task_manager_set_limit(uint32_t limit);

/* Return the configured task limit. */
uint32_t task_manager_get_limit(void);

/* Return occupied and reserved task slots. */
uint32_t task_manager_get_active_count(void);

/* Return the maximum compiled task capacity. */
uint32_t task_manager_get_maximum(void);

#endif
