#ifndef TASKS_H
#define TASKS_H

/* Register all built-in MUTISO OS tasks. */
int tasks_register_builtins(void);

/* Automatically running system dashboard. */
void dashboard_task(void);

#endif
