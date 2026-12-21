#include "task_manager.h"

#define TASK_NAME_MAX_LENGTH 31u

typedef struct {
    const char *name;
    const char *description;
    void (*entry)(void);
    uint32_t scheduler_id;
    managed_task_state_t state;
} task_definition_t;

/* Fixed-size built-in task registry. */
static task_definition_t task_registry[TASK_MANAGER_MAX_TASKS];

static uint32_t registered_task_count = 0;


/* Compare two strings. */
static int task_manager_string_equals(
    const char *first,
    const char *second
)
{
    if (first == 0 || second == 0) {
        return 0;
    }

    while (*first && *second) {
        if (*first != *second) {
            return 0;
        }

        first++;
        second++;
    }

    return *first == '\0' && *second == '\0';
}


/* Validate a task name. */
static int task_manager_valid_name(const char *name)
{
    if (name == 0 || *name == '\0') {
        return 0;
    }

    uint32_t length = 0;

    while (*name) {
        if (length >= TASK_NAME_MAX_LENGTH) {
            return 0;
        }

        if (*name <= 32 || *name > 126) {
            return 0;
        }

        name++;
        length++;
    }

    return 1;
}


/* Find a registered task by name. */
static int task_manager_find(const char *name)
{
    for (uint32_t i = 0; i < registered_task_count; i++) {

        if (task_manager_string_equals(
                task_registry[i].name,
                name)) {

            return (int)i;
        }
    }

    return -1;
}


/* Refresh a task's state from the scheduler. */
static void task_manager_refresh(uint32_t index)
{
    task_definition_t *task = &task_registry[index];

    if (task->scheduler_id == 0) {
        task->state = MANAGED_TASK_AVAILABLE;
        return;
    }

    task_state_t scheduler_state =
        scheduler_get_task_state(task->scheduler_id);

    if (scheduler_state == TASK_UNUSED) {

        /* The scheduler has reclaimed the task. */
        task->scheduler_id = 0;
        task->state = MANAGED_TASK_AVAILABLE;
    }
    else if (scheduler_state == TASK_TERMINATED) {

        task->state = MANAGED_TASK_TERMINATED;
    }
    else {

        task->state = MANAGED_TASK_RUNNING;
    }
}


/* ---------------------------------------------------------
   INITIALIZATION
   --------------------------------------------------------- */

void task_manager_init(void)
{
    registered_task_count = 0;

    for (uint32_t i = 0; i < TASK_MANAGER_MAX_TASKS; i++) {

        task_registry[i].name = 0;
        task_registry[i].description = 0;
        task_registry[i].entry = 0;
        task_registry[i].scheduler_id = 0;
        task_registry[i].state = MANAGED_TASK_AVAILABLE;
    }
}


/* ---------------------------------------------------------
   TASK REGISTRATION
   --------------------------------------------------------- */

int task_manager_register(
    const char *name,
    const char *description,
    void (*entry)(void)
)
{
    if (!task_manager_valid_name(name) ||
        description == 0 ||
        entry == 0) {

        return -1;
    }

    if (registered_task_count >= TASK_MANAGER_MAX_TASKS) {
        return -1;
    }

    if (task_manager_find(name) >= 0) {
        return -1;
    }

    uint32_t index = registered_task_count;

    task_registry[index].name = name;
    task_registry[index].description = description;
    task_registry[index].entry = entry;
    task_registry[index].scheduler_id = 0;
    task_registry[index].state = MANAGED_TASK_AVAILABLE;

    registered_task_count++;

    return 0;
}


/* ---------------------------------------------------------
   TASK START
   --------------------------------------------------------- */

int task_manager_start(const char *name)
{
    int index = task_manager_find(name);

    if (index < 0) {
        return -1;
    }

    task_definition_t *task = &task_registry[index];

    task_manager_refresh((uint32_t)index);

    if (task->state != MANAGED_TASK_AVAILABLE) {
        return -1;
    }

    int id = scheduler_add_task(task->entry);

    if (id <= 0) {
        return -1;
    }

    task->scheduler_id = (uint32_t)id;
    task->state = MANAGED_TASK_RUNNING;

    return id;
}

/* ---------------------------------------------------------
   TASK STOP
   --------------------------------------------------------- */

int task_manager_stop(uint32_t scheduler_id)
{
    if (scheduler_id == 0) {
        return -1;
    }

    for (uint32_t i = 0; i < registered_task_count; i++) {

        task_definition_t *task = &task_registry[i];

        if (task->scheduler_id != scheduler_id) {
            continue;
        }

        task_manager_refresh(i);

        if (task->state != MANAGED_TASK_RUNNING) {
            return -1;
        }

        if (scheduler_terminate_task(scheduler_id) != 0) {
            return -1;
        }

        task->state = MANAGED_TASK_TERMINATED;

        return 0;
    }

    /* The ID does not belong to a registered task. */
    return -1;
}

/* ---------------------------------------------------------
   TASK INFORMATION
   --------------------------------------------------------- */

uint32_t task_manager_get_count(void)
{
    return registered_task_count;
}


int task_manager_get_info(
    uint32_t index,
    managed_task_info_t *info
)
{
    if (info == 0 || index >= registered_task_count) {
        return -1;
    }

    task_manager_refresh(index);

    task_definition_t *task = &task_registry[index];

    info->name = task->name;
    info->description = task->description;
    info->scheduler_id = task->scheduler_id;
    info->state = task->state;

    return 0;
}

/* ---------------------------------------------------------
   TASK CAPACITY MANAGEMENT
   --------------------------------------------------------- */

int task_manager_set_limit(uint32_t limit)
{
    return scheduler_set_task_limit(limit);
}


uint32_t task_manager_get_limit(void)
{
    return scheduler_get_task_limit();
}


uint32_t task_manager_get_active_count(void)
{
    return scheduler_get_task_count();
}