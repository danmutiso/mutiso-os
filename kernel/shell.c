#include "shell.h"
#include "../drivers/console.h"

/* Identify whitespace characters. */
static int shell_is_space(char c) {
    return c == ' ' || c == '\t';
}

/* Skip leading whitespace. */
static const char *shell_skip_spaces(const char *text) {
    while (*text && shell_is_space(*text))
        text++;

    return text;
}

/* Compare a command name with an expected word. */
static int shell_word_equals(const char *start,
                             const char *end,
                             const char *word) {

    while (start < end && *word) {
        if (*start != *word)
            return 0;

        start++;
        word++;
    }

    return start == end && *word == '\0';
}

/* Execute a command. */
void shell_execute(const char *input) {

    if (input == 0)
        return;

    /* Remove leading whitespace. */
    const char *command = shell_skip_spaces(input);

    if (*command == '\0')
        return;

    /* Find the end of the command name. */
    const char *command_end = command;

    while (*command_end && !shell_is_space(*command_end))
        command_end++;

    /* Find the beginning of the arguments. */
    const char *arguments = shell_skip_spaces(command_end);

    if (shell_word_equals(command, command_end, "help")) {

        console_write("Available commands:\n");
        console_write("  help  - Show available commands\n");
        console_write("  clear - Clear the terminal\n");
        console_write("  about - Information about MUTISO OS\n");
        console_write("  echo  - Display text\n");

    }
    else if (shell_word_equals(command, command_end, "clear")) {

        console_clear();

    }
    else if (shell_word_equals(command, command_end, "about")) {

        console_write("MUTISO OS\n");
        console_write("Architecture: x86 32-bit\n");
        console_write("Kernel: Custom C/ASM kernel\n");
        console_write("Terminal: Framebuffer console\n");

    }
    else if (shell_word_equals(command, command_end, "echo")) {

        console_write(arguments);
        console_putc('\n');

    }
    else {

        console_write("Unknown command: ");
        console_write(command);
        console_putc('\n');

    }
}
