#include "shell.h"
#include "terminal.h"
#include "../interrupts/pit.h"
#include "../drivers/keyboard.h"
#include "../drivers/console.h"
#include "scheduler.h"
#include <stdint.h>

#define HISTORY_SIZE 8
#define INPUT_BUFFER_SIZE 128

static uint32_t history_next = 0;
static uint32_t history_count = 0;
/*
 * -1 means we are not browsing history.
 *  0 means the newest command.
 *  1 means the command before that, and so on.
 */
static int32_t history_position = -1;
static char command_history[HISTORY_SIZE][INPUT_BUFFER_SIZE];

static uint32_t input_length = 0;
static uint32_t input_cursor = 0;
static char input_buffer[INPUT_BUFFER_SIZE];

static void terminal_save_history(const char *command)
{
    if (command[0] == '\0')
        return;

    uint32_t i = 0;

    while (command[i] && i < INPUT_BUFFER_SIZE - 1) {
        command_history[history_next][i] = command[i];
        i++;
    }

    command_history[history_next][i] = '\0';

    history_next = (history_next + 1) % HISTORY_SIZE;

    if (history_count < HISTORY_SIZE)
        history_count++;
}

static void terminal_replace_input(const char *command)
{
    input_length = 0;

    while (*command && input_length < INPUT_BUFFER_SIZE - 1) {
        input_buffer[input_length++] = *command;
        command++;
    }

    input_buffer[input_length] = '\0';
    input_cursor = input_length;

    console_input_update(
        input_buffer,
        input_length,
        input_cursor
    );
}

static void terminal_cursor_left(void)
{
    if (input_cursor > 0) {
        input_cursor--;

        console_input_update(
            input_buffer,
            input_length,
            input_cursor
        );
    }
}

static void terminal_cursor_right(void)
{
    if (input_cursor < input_length) {
        input_cursor++;

        console_input_update(
            input_buffer,
            input_length,
            input_cursor
        );
    }
}

static void terminal_insert_char(char character)
{
    if (input_length >= INPUT_BUFFER_SIZE - 1)
        return;

    /* Shift existing characters to make room. */
    for (uint32_t i = input_length; i > input_cursor; i--) {
        input_buffer[i] = input_buffer[i - 1];
    }

    /* Insert at the current cursor position. */
    input_buffer[input_cursor] = character;

    input_length++;
    input_cursor++;

    input_buffer[input_length] = '\0';

    console_input_update(
        input_buffer,
        input_length,
        input_cursor
    );
}

static void terminal_delete_char(void)
{
    if (input_cursor >= input_length)
        return;

    for (uint32_t i = input_cursor; i < input_length - 1; i++) {
        input_buffer[i] = input_buffer[i + 1];
    }

    input_length--;
    input_buffer[input_length] = '\0';

    console_input_update(
        input_buffer,
        input_length,
        input_cursor
    );
}

static void terminal_history_up(void)
{
    if (history_count == 0)
        return;

    if (history_position < (int32_t)history_count - 1)
        history_position++;

    uint32_t index =
        (history_next + HISTORY_SIZE - 1 - history_position)
        % HISTORY_SIZE;

    terminal_replace_input(command_history[index]);
}

static void terminal_history_down(void)
{
    if (history_position < 0)
        return;

    if (history_position == 0) {
        history_position = -1;
        terminal_replace_input("");
        return;
    }

    history_position--;

    uint32_t index =
        (history_next + HISTORY_SIZE - 1 - history_position)
        % HISTORY_SIZE;

    terminal_replace_input(command_history[index]);
}

static void terminal_write_prompt(void)
{
    /* Username and hostname. */
    console_write_colored(
        "mutiso@kernel",
        80, 210, 130
    );

    /* Prompt separator. */
    console_write(":~$ ");
}

static void terminal_submit_line(void)
{
    input_cursor = input_length;

    console_input_update(
        input_buffer,
        input_length,
        input_cursor
    );

    input_buffer[input_length] = '\0';
    console_putc('\n');

    terminal_save_history(input_buffer);
    shell_execute(input_buffer);

    input_length = 0;
    input_cursor = 0;
    input_buffer[0] = '\0';

    history_position = -1;

    terminal_write_prompt();
    console_input_begin();
}

void terminal_task(void)
{
    keyboard_event_t event;

    uint32_t last_blink_tick = pit_get_ticks();
    int cursor_visible = 1;

    terminal_write_prompt();
    console_input_begin();
    console_cursor_set_visible(1);

    for (;;) {

        /* Check whether it is time to blink. */
        uint32_t now = pit_get_ticks();

        if ((uint32_t)(now - last_blink_tick) >= 50) {
            cursor_visible = !cursor_visible;

            console_cursor_set_visible(cursor_visible);

            last_blink_tick = now;
        }

        if (keyboard_get_event(&event)) {

            /* Hide the cursor while changing terminal contents. */
            console_cursor_set_visible(0);

            if (event.type == KEY_EVENT_CHARACTER) {
                int character = event.character;

                if (character == '\n') {
                    terminal_submit_line();
                }
                else if (character == '\b') {
                    history_position = -1;
                
                    if (input_cursor > 0) {
                
                        for (uint32_t i = input_cursor - 1;
                             i < input_length - 1; i++) {
                            input_buffer[i] = input_buffer[i + 1];
                        }
                
                        input_length--;
                        input_cursor--;
                
                        input_buffer[input_length] = '\0';
                
                        console_input_update(
                            input_buffer,
                            input_length,
                            input_cursor
                        );
                    }
                }
                else if (character >= 32 && character <= 126) {
                    history_position = -1;
                
                    terminal_insert_char((char)character);
                }
            }
            else if (event.type == KEY_EVENT_UP) {
                terminal_history_up();
            }
            else if (event.type == KEY_EVENT_DOWN) {
                terminal_history_down();
            }else if (event.type == KEY_EVENT_LEFT) {
                terminal_cursor_left();
            }
            else if (event.type == KEY_EVENT_RIGHT) {
                terminal_cursor_right();
            }
            else if (event.type == KEY_EVENT_DELETE) {
                history_position = -1;
                terminal_delete_char();
            }

            /* Show the cursor at its new position. */
            cursor_visible = 1;
            last_blink_tick = pit_get_ticks();
            console_cursor_set_visible(1);
        }
        else {
            scheduler_yield();
        }
    }
}
