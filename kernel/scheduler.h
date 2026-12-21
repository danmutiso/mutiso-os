#ifndef SCHEDULER_H
#define SCHEDULER_H
#include <stdint.h>

typedef enum {
    TASK_UNUSED,
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_TERMINATED
} task_state_t;

typedef struct task {
    uint32_t id;
    uint32_t esp;
    task_state_t state;
    void (*entry)(void);
    void *stack_base;
    uint32_t stack_size;
    struct task *prev;
    struct task *next;

} task_t;

void scheduler_init(void);
int scheduler_add_task(void (*entry)(void));
__attribute__((noreturn)) void scheduler_exit_current(void);
task_state_t scheduler_get_task_state(uint32_t id);
uint32_t scheduler_schedule(uint32_t current_esp);
void scheduler_yield(void);

#endif
