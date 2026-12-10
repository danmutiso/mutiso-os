#include <stdint.h>
#include "scheduler.h"

#define MAX_USER_TASKS 4
#define IDLE_TASK_SLOT MAX_USER_TASKS
#define TOTAL_TASKS (MAX_USER_TASKS + 1)
#define STACK_SIZE 4096

static uint8_t task_stacks[TOTAL_TASKS][STACK_SIZE] __attribute__((aligned(16)));
static uint32_t *prepare_task_stack(uint32_t slot, void(*entry)(void));

static task_t tasks[TOTAL_TASKS];
static task_t *current_task = 0;
static uint32_t task_count = 0;

/* function to be called when no tasks are ready or when no tasks can be run -> an idle task*/
static void idle_task(void){
	for(;;){
		__asm__ volatile("hlt");
	}
}

/* initialize the scheduler tcb by setting the values for the slots inside the task control block. keeping into consideration idle task slot .*/
void scheduler_init(void){

	task_count = 0;
	current_task = 0;

	/* initialize all the five slots */
	for(uint32_t i = 0 ; i < TOTAL_TASKS; i++){
		tasks[i].id = 0;
		tasks[i].esp = 0;
		tasks[i].state = TASK_UNUSED;
		tasks[i].entry = 0;
	}

	/* initiate the idle tasks to the 4th slot specifically */
	tasks[IDLE_TASK_SLOT].id = 0;
	tasks[IDLE_TASK_SLOT].entry = idle_task;
	tasks[IDLE_TASK_SLOT].state = TASK_READY;
	tasks[IDLE_TASK_SLOT].esp = (uint32_t)prepare_task_stack(IDLE_TASK_SLOT, idle_task);
}

/* add a task inside the task control block slots if the slots status is task_unused else all slots are in use. */
int scheduler_add_task(void (*entry)(void)){

	if (entry == 0){
		return -1;
	}

	/* we use MAX_USER_TASKS because we only want to work with the first 4 slots as the 5th slot is binded to the idle task */
	for (uint32_t i = 0; i < MAX_USER_TASKS; i++){
		if(tasks[i].state == TASK_UNUSED){

			tasks[i].id = task_count + 1;
			tasks[i].state = TASK_READY;
			tasks[i].entry = entry;
			tasks[i].esp = (uint32_t)prepare_task_stack(i, entry);

			task_count++;
			return tasks[i].id;
		}	
	}
	return -1;
}

/* fetch the state of a task by passing out its id as our argument */
task_state_t scheduler_get_task_state(uint32_t id){

    /* Check the idle task */
    if(id == 0){
        return tasks[IDLE_TASK_SLOT].state;
    }

    /* Check ordinary tasks */
    for(uint32_t i = 0; i < MAX_USER_TASKS; i++){

        if(tasks[i].id == id &&
           tasks[i].state != TASK_UNUSED){
            return tasks[i].state;
        }
    }

    return TASK_UNUSED;
}

/* mark a task that has finished executing or running terminated in our task control block. */
__attribute__((noreturn)) void scheduler_exit_current(void){

    /* Idle is not allowed to terminate */
    if(current_task == 0 ||
       current_task == &tasks[IDLE_TASK_SLOT]){
        for(;;){
            __asm__ volatile("cli;hlt");
        }
    }

    /* Mark the current task as permanently terminated */
    current_task->state = TASK_TERMINATED;

    /* Wait for the PIT to switch us away */
    for(;;){
        __asm__ volatile("hlt");
    }
}

void scheduler_yield(void){

    if(current_task == 0 ||
       current_task == &tasks[IDLE_TASK_SLOT]){
        return;
    }

    /* Keep this task eligible for future execution */
    current_task->state = TASK_READY;

    /* Wait for the PIT to schedule another task */
    __asm__ volatile("hlt" ::: "memory");
}

/* if there arent any tasks to run then we call this function which calls the task termination function which will ready idle task too.*/
static __attribute__((noreturn)) void task_returned(void){
    scheduler_exit_current();
}

static uint32_t *prepare_task_stack(uint32_t slot, void (*entry) (void)){
	uint32_t *stack = (uint32_t *)(task_stacks[slot] + STACK_SIZE);

	/* fake c function return address */
	*--stack = (uint32_t)task_returned;

	/* interrupt return frame */
	*--stack = 0x202;			//EFLAGS
	*--stack = 0x08;			//code segment
	*--stack = (uint32_t)entry; //EIP

	/* general purpose registers pushed by pusha */
	*--stack = 0; //EAX
	*--stack = 0; //ECX
	*--stack = 0; //EDX	
	*--stack = 0; //EBX	
	*--stack = 0; //ESP (ignored by popa)
	*--stack = 0; //EBP
	*--stack = 0; //ESI	
	*--stack = 0; //EDI

	return stack;	
}

/* function responsile for scheduling tasks or calling tasks */
uint32_t scheduler_schedule(uint32_t current_esp){

    /* First scheduling decision */
    if(current_task == 0){

        for(uint32_t i = 0; i < MAX_USER_TASKS; i++){

            if(tasks[i].state == TASK_READY){

                current_task = &tasks[i];
                current_task->state = TASK_RUNNING;

                return current_task->esp;
            }
        }

        /* No ordinary task is ready: run idle */
        current_task = &tasks[IDLE_TASK_SLOT];
        current_task->state = TASK_RUNNING;

        return current_task->esp;
    }

    /* Save the interrupted task's stack */
    current_task->esp = current_esp;

    /* Only a running task becomes ready again */
    if(current_task->state == TASK_RUNNING){
        current_task->state = TASK_READY;
    }

    /* Search ordinary tasks only */
    uint32_t current_index = current_task - tasks;

    uint32_t limit;
    
    if(current_index == IDLE_TASK_SLOT){
        limit = MAX_USER_TASKS;
    } else {
        limit = MAX_USER_TASKS - 1;
    }
    
    for(uint32_t offset = 1; offset <= limit; offset++){
    
        uint32_t next_index;
    
        if(current_index == IDLE_TASK_SLOT){
            next_index = offset - 1;
        } else {
            next_index = (current_index + offset) % MAX_USER_TASKS;
        }
    
        if(tasks[next_index].state == TASK_READY){
    
            current_task = &tasks[next_index];
            current_task->state = TASK_RUNNING;
    
            return current_task->esp;
        }
    }

    /* No ordinary task is ready: select idle */
    current_task = &tasks[IDLE_TASK_SLOT];
    current_task->state = TASK_RUNNING;

    return current_task->esp;
}
