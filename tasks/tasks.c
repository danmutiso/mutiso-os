#include "tasks.h"
#include "task_manager.h"

int tasks_register_builtins(void)
{
    return task_manager_register(
        "dashboard",
        "Live system resource dashboard",
        dashboard_task
    );
}
