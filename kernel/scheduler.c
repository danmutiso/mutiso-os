#include "scheduler.h"
#include "../memory/heap.h"
#include "../memory/cpu.h"

#define STACK_SIZE          4096u
#define TASK_MEMORY_BUDGET  8192u

/* Permanent idle task resources. */
static task_t idle_task_tcb;

static uint8_t idle_stack[STACK_SIZE]
    __attribute__((aligned(16)));

/* Active ordinary tasks. */
static task_t *task_head = 0;
static task_t *task_tail = 0;

/* Currently executing task. */
static task_t *current_task = 0;

static task_t *retired_tasks[MAX_TASK_SLOTS] = {0};

/* Configurable ordinary-task capacity. */
static uint32_t task_limit = DEFAULT_TASK_LIMIT;

/* Active, retired and currently reserved task slots. */
static uint32_t task_count = 0;

static uint32_t next_task_id = 1;


/* ---------------------------------------------------------
   IDLE TASK
   --------------------------------------------------------- */

static void idle_task(void)
{
    for (;;) {
        __asm__ volatile("hlt");
    }
}


/* ---------------------------------------------------------
   TASK RETURN HANDLER
   --------------------------------------------------------- */

static __attribute__((noreturn))
void task_returned(void)
{
    scheduler_exit_current();
}


/* ---------------------------------------------------------
   INITIAL TASK STACK
   --------------------------------------------------------- */

/*
 * Construct the stack layout expected by:
 *
 *     popa
 *     iret
 *
 * The task begins executing at its entry function.
 * If that function returns, task_returned() runs.
 */

static uint32_t prepare_task_stack(void *stack_base, void (*entry)(void)){

    uintptr_t top = (uintptr_t)stack_base + STACK_SIZE;

    /*
     * Align the stack top to 16 bytes.
     * The 12-word context frame is 48 bytes.
     * After popa and iret, ESP points to the
     * return address at ESP % 16 == 12.
     */
    top &= ~(uintptr_t)0x0F;

    uint32_t *stack = (uint32_t *)top;

    /* iret frame */
    *--stack = (uint32_t)task_returned;
    *--stack = 0x202;             /* EFLAGS */
    *--stack = 0x08;              /* CS */
    *--stack = (uint32_t)entry;   /* EIP */

    /* popa frame */
    *--stack = 0;                 /* EAX */
    *--stack = 0;                 /* ECX */
    *--stack = 0;                 /* EDX */
    *--stack = 0;                 /* EBX */
    *--stack = 0;                 /* Original ESP, ignored */
    *--stack = 0;                 /* EBP */
    *--stack = 0;                 /* ESI */
    *--stack = 0;                 /* EDI */

    return (uint32_t)(uintptr_t)stack;
}

/* ---------------------------------------------------------
   TASK LIST HELPERS
   --------------------------------------------------------- */

static void task_list_append(task_t *task)
{
    task->prev = task_tail;
    task->next = 0;

    if (task_tail != 0) {
        task_tail->next = task;
    } else {
        task_head = task;
    }

    task_tail = task;
}


static void task_list_remove(task_t *task)
{
    if (task->prev != 0) {
        task->prev->next = task->next;
    } else {
        task_head = task->next;
    }

    if (task->next != 0) {
        task->next->prev = task->prev;
    } else {
        task_tail = task->prev;
    }

    task->prev = 0;
    task->next = 0;
}


/* ---------------------------------------------------------
   TASK ID MANAGEMENT
   --------------------------------------------------------- */

static int task_id_in_use(uint32_t id){

    if (id == 0) {
        return 1;
    }

    /* Check tasks waiting for reclamation. */
    for (uint32_t i = 0; i < MAX_TASK_SLOTS; i++) {
        if (retired_tasks[i] != 0 &&
            retired_tasks[i]->id == id) {
            return 1;
        }
    }

    /* Check active tasks. */
    task_t *task = task_head;

    while (task != 0) {
        if (task->id == id) {
            return 1;
        }

        task = task->next;
    }

    return 0;
}

/*
 * Must be called with interrupts disabled.
 * Zero is reserved for the idle task.
 */

static uint32_t allocate_task_id(void)
{
    for (uint32_t attempt = 0; attempt < MAX_TASK_SLOTS + 2u; attempt++) {

        uint32_t id = next_task_id++;

        if (next_task_id == 0) {
            next_task_id = 1;
        }

        if (id != 0 && !task_id_in_use(id)) {
            return id;
        }
    }

    return 0;
}


/* ---------------------------------------------------------
   TASK RECLAMATION
   --------------------------------------------------------- */

/*
 * A task cannot free the stack it is currently executing on.
 *
 * scheduler_schedule() calls this on a later timer interrupt,
 * after execution has moved to another stack.
 */


/*
 * Place a terminated task in the retired-task array.
 * Returns 1 on success and 0 if no slot is available.
 */
static int scheduler_retire_task(task_t *task)
{
    for (uint32_t i = 0; i < MAX_TASK_SLOTS; i++) {

        if (retired_tasks[i] == 0) {
            retired_tasks[i] = task;
            return 1;
        }
    }

    return 0;
}

/*
 * Remove terminated tasks that are not currently executing.
 *
 * Their stacks are safe to reclaim because execution
 * is already running on another task's stack.
 */
static void scheduler_collect_terminated(void)
{
    task_t *task = task_head;

    while (task != 0) {

        task_t *next = task->next;

        if (task != current_task &&
            task->state == TASK_TERMINATED) {

            if (scheduler_retire_task(task)) {
                task_list_remove(task);
            }
        }

        task = next;
    }
}

/*
 * Reclaim retired tasks after execution has moved
 * away from their stacks.
 *
 * If either free operation fails, retain the task
 * so that reclamation can be retried later.
 */
static void scheduler_reap_retired(void)
{
    for (uint32_t i = 0; i < MAX_TASK_SLOTS; i++) {

        task_t *dead = retired_tasks[i];

        if (dead == 0) {
            continue;
        }

        /* Release the task's stack first. */
        if (dead->stack_base != 0) {

            if (kfree(dead->stack_base) != 0) {
                continue;
            }

            dead->stack_base = 0;
        }

        /*
         * Release the TCB last.
         * Do not access dead after successful kfree().
         */
        if (kfree(dead) == 0) {

            retired_tasks[i] = 0;

            if (task_count > 0) {
                task_count--;
            }
        }
    }
}


/* ---------------------------------------------------------
   SCHEDULER INITIALIZATION
   --------------------------------------------------------- */

void scheduler_init(void)
{
    uint32_t flags = cpu_save_interrupt_state();

    task_head = 0;
    task_tail = 0;
    current_task = 0;

	for (uint32_t i = 0; i < MAX_TASK_SLOTS; i++) {
	    retired_tasks[i] = 0;
	}

    task_count = 0;
    task_limit = DEFAULT_TASK_LIMIT;
    next_task_id = 1;

    idle_task_tcb.id = 0;
    idle_task_tcb.state = TASK_READY;
    idle_task_tcb.entry = idle_task;

    idle_task_tcb.stack_base = idle_stack;
    idle_task_tcb.stack_size = STACK_SIZE;

    idle_task_tcb.prev = 0;
    idle_task_tcb.next = 0;

    idle_task_tcb.esp = prepare_task_stack(
        idle_stack,
        idle_task
    );

    cpu_restore_interrupt_state(flags);
}


/* ---------------------------------------------------------
   TASK CAPACITY MANAGEMENT
   --------------------------------------------------------- */

/*
 * Change the maximum number of ordinary tasks permitted.
 *
 * The resource check is an estimate, not a reservation.
 * Actual task creation must still allocate its TCB and stack.
 */
int scheduler_set_task_limit(uint32_t limit){

    uint32_t flags = cpu_save_interrupt_state();

    /* Reject zero and values above the compiled maximum. */
    if (limit == 0 || limit > MAX_TASK_SLOTS) {
        cpu_restore_interrupt_state(flags);
        return -1;
    }

    /* Never configure fewer slots than currently occupied. */
    if (limit < task_count) {
        cpu_restore_interrupt_state(flags);
        return -1;
    }

    /*
     * Increasing capacity requires a resource estimate.
     * Do not perform heap traversal while holding the
     * scheduler's interrupt-disabled critical section.
     */
    uint32_t previous_limit = task_limit;

    cpu_restore_interrupt_state(flags);

    if (limit > previous_limit) {

        heap_stats_t stats;

        if (heap_get_stats(&stats) != 0) {
            return -1;
        }

        uint64_t available_bytes = (uint64_t)stats.free_bytes + (uint64_t)stats.expandable_bytes;
        uint64_t required_bytes = (uint64_t)(limit - previous_limit) *TASK_MEMORY_BUDGET;

        if (available_bytes < required_bytes) {
            return -1;
        }
    }

    /*
     * Re-enter the critical section because another task
     * may have changed the count or limit meanwhile.
     */
    flags = cpu_save_interrupt_state();

    if (task_limit != previous_limit || limit < task_count) {
        cpu_restore_interrupt_state(flags);
        return -1;
    }

    task_limit = limit;

    cpu_restore_interrupt_state(flags);

    return 0;
}


/* Return the currently configured task limit. */
uint32_t scheduler_get_task_limit(void)
{
    uint32_t flags = cpu_save_interrupt_state();

    uint32_t limit = task_limit;

    cpu_restore_interrupt_state(flags);

    return limit;
}


/* Return occupied and reserved ordinary task slots. */
uint32_t scheduler_get_task_count(void)
{
    uint32_t flags = cpu_save_interrupt_state();

    uint32_t count = task_count;

    cpu_restore_interrupt_state(flags);

    return count;
}


/* ---------------------------------------------------------
   ADD A TASK
   --------------------------------------------------------- */


int scheduler_add_task(void (*entry)(void))
{
    if (entry == 0) {
        return -1;
    }

    uint32_t flags = cpu_save_interrupt_state();

    /* Reserve one ordinary task position. */
    if (task_count >= task_limit) {
        cpu_restore_interrupt_state(flags);
        return -1;
    }

    task_count++;

    cpu_restore_interrupt_state(flags);

    /* Allocate the TCB. */
    task_t *task = (task_t *)kmalloc(sizeof(task_t));

    if (task == 0) {
        goto allocation_failed;
    }

    /* Allocate the task's private stack. */
    void *stack = kmalloc(STACK_SIZE);

    if (stack == 0) {
        kfree(task);
        goto allocation_failed;
    }

    /* Initialize the task before publishing it. */
    task->id = 0;
    task->state = TASK_READY;
    task->entry = entry;

    task->stack_base = stack;
    task->stack_size = STACK_SIZE;

    task->prev = 0;
    task->next = 0;

    task->esp = prepare_task_stack(stack, entry);

    /*
     * Assign the ID and publish the task atomically.
     * Interrupts remain disabled while the list changes.
     */
    flags = cpu_save_interrupt_state();

    uint32_t id = allocate_task_id();

    if (id == 0) {
        cpu_restore_interrupt_state(flags);

        kfree(stack);
        kfree(task);

        goto allocation_failed;
    }

    task->id = id;

    task_list_append(task);

    cpu_restore_interrupt_state(flags);

    return (int)id;


allocation_failed:

    flags = cpu_save_interrupt_state();

    if (task_count > 0) {
        task_count--;
    }

    cpu_restore_interrupt_state(flags);

    return -1;
}


/* ---------------------------------------------------------
   GET TASK STATE
   --------------------------------------------------------- */

task_state_t scheduler_get_task_state(uint32_t id)
{
    uint32_t flags = cpu_save_interrupt_state();

    if (id == 0) {
        task_state_t state = idle_task_tcb.state;

        cpu_restore_interrupt_state(flags);
        return state;
    }

	/* Check tasks waiting for reclamation. */
	for (uint32_t i = 0; i < MAX_TASK_SLOTS; i++) {
	
	    if (retired_tasks[i] != 0 &&
	        retired_tasks[i]->id == id) {
	
	        cpu_restore_interrupt_state(flags);
	        return TASK_TERMINATED;
	    }
	}
	
    task_t *task = task_head;

    while (task != 0) {

        if (task->id == id) {
            task_state_t state = task->state;

            cpu_restore_interrupt_state(flags);
            return state;
        }

        task = task->next;
    }

    cpu_restore_interrupt_state(flags);

    return TASK_UNUSED;
}

/* ---------------------------------------------------------
   TERMINATE TASK BY ID
   --------------------------------------------------------- */

int scheduler_terminate_task(uint32_t id)
{
    if (id == 0) {
        return -1;
    }

    uint32_t flags = cpu_save_interrupt_state();

    task_t *task = task_head;

    while (task != 0) {

        if (task->id == id) {

            /*
             * Never terminate the currently executing task
             * through this API.
             */
            if (task == current_task ||
                task->state == TASK_TERMINATED) {

                cpu_restore_interrupt_state(flags);
                return -1;
            }

            task->state = TASK_TERMINATED;

            cpu_restore_interrupt_state(flags);
            return 0;
        }

        task = task->next;
    }

    cpu_restore_interrupt_state(flags);

    return -1;
}

/* ---------------------------------------------------------
   TERMINATE CURRENT TASK
   --------------------------------------------------------- */

__attribute__((noreturn)) void scheduler_exit_current(void){

    uint32_t flags = cpu_save_interrupt_state();

    if (current_task == 0 ||
        current_task == &idle_task_tcb) {

        cpu_restore_interrupt_state(flags);

        for (;;) {
            __asm__ volatile("cli; hlt");
        }
    }

    current_task->state = TASK_TERMINATED;

    cpu_restore_interrupt_state(flags);

    /*
     * The PIT interrupt will switch us away.
     * Never free this task's stack here.
     */

    for (;;) {
        __asm__ volatile("hlt" ::: "memory");
    }
}


/* ---------------------------------------------------------
   YIELD CURRENT TASK
   --------------------------------------------------------- */

void scheduler_yield(void)
{
    uint32_t flags = cpu_save_interrupt_state();

    if (current_task == 0 ||
        current_task == &idle_task_tcb) {

        cpu_restore_interrupt_state(flags);
        return;
    }

    current_task->state = TASK_READY;

    cpu_restore_interrupt_state(flags);

    /*
     * Wait for the next timer interrupt.
     * The scheduler will select another ready task.
     */

    __asm__ volatile("hlt" ::: "memory");
}


/* ---------------------------------------------------------
   FIND NEXT READY TASK
   --------------------------------------------------------- */

static task_t *find_ready_task(task_t *start)
{
    if (task_head == 0) {
        return 0;
    }

    task_t *candidate = start;

    if (candidate == 0) {
        candidate = task_head;
    }

    task_t *first = candidate;

    do {

        if (candidate->state == TASK_READY) {
            return candidate;
        }

        candidate = candidate->next;

        if (candidate == 0) {
            candidate = task_head;
        }

    } while (candidate != first);

    return 0;
}


/* ---------------------------------------------------------
   ROUND-ROBIN SCHEDULER
   --------------------------------------------------------- */

uint32_t scheduler_schedule(uint32_t current_esp)
{
    /*
     * This function runs from the PIT interrupt path.
     * The interrupt gate has already disabled interrupts.
     *
     * First, reclaim a task retired during an earlier
     * scheduling operation.
     */

    scheduler_reap_retired();
    scheduler_collect_terminated();

    task_t *start = 0;


    /*
     * First scheduling decision.
     * The kernel's original main-loop stack is not a task.
     */

    if (current_task == 0) {

        start = task_head;

    } else if (current_task == &idle_task_tcb) {

        idle_task_tcb.esp = current_esp;

        if (idle_task_tcb.state == TASK_RUNNING) {
            idle_task_tcb.state = TASK_READY;
        }

        start = task_head;

    } else {

        /*
         * Save the interrupted task's current stack.
         */

        current_task->esp = current_esp;

        if (current_task->state == TASK_TERMINATED) {
        
            task_t *dead = current_task;
        
            /*
             * Retire the task before removing it from
             * the active list.
             */
            if (!scheduler_retire_task(dead)) {
        
                /*
                 * No retired slot is available.
                 * Keep this task on its existing stack
                 * and retry at the next timer interrupt.
                 */
                return current_esp;
            }
        
            start = dead->next;
        
            task_list_remove(dead);
        
            current_task = 0;
        
            if (start == 0) {
                start = task_head;
            }
        }
        else {

            if (current_task->state == TASK_RUNNING) {
                current_task->state = TASK_READY;
            }

            start = current_task->next;

            if (start == 0) {
                start = task_head;
            }
        }
    }


    /*
     * Select the next READY ordinary task.
     */

    task_t *next = find_ready_task(start);

    if (next != 0) {

        current_task = next;
        current_task->state = TASK_RUNNING;

        return current_task->esp;
    }


    /*
     * No ordinary task is ready.
     * Switch to the permanent idle task.
     */

    current_task = &idle_task_tcb;
    current_task->state = TASK_RUNNING;

    return idle_task_tcb.esp;
}
