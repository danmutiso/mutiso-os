#include "shell.h"
#include "../drivers/console.h"
#include "../tasks/task_manager.h"
#include <stdint.h>
#include "../drivers/intel/intel_backlight.h"

/* Identify whitespace characters. */
static int shell_is_space(char c)
{
    return c == ' ' || c == '\t';
}

/* Skip leading whitespace. */
static const char *shell_skip_spaces(const char *text)
{
    while (*text && shell_is_space(*text))
        text++;

    return text;
}

/* Compare a command word with an expected word. */
static int shell_word_equals(
    const char *start,
    const char *end,
    const char *word
)
{
    while (start < end && *word) {
        if (*start != *word)
            return 0;

        start++;
        word++;
    }

    return start == end && *word == '\0';
}

/* Convert an unsigned integer to decimal text. */
static void shell_format_number(uint32_t number, char *buffer)
{
    char temporary[11];
    uint32_t length = 0;

    do {
        temporary[length++] = '0' + (number % 10);
        number /= 10;
    } while (number > 0);

    for (uint32_t i = 0; i < length; i++)
        buffer[i] = temporary[length - i - 1];

    buffer[length] = '\0';
}

/* Parse an unsigned decimal number safely. */
static int shell_parse_uint32(
    const char *start,
    const char *end,
    uint32_t *result
)
{
    if (start == end || result == 0)
        return -1;

    uint32_t value = 0;

    while (start < end) {

        if (*start < '0' || *start > '9')
            return -1;

        uint32_t digit = (uint32_t)(*start - '0');

        if (value > (0xFFFFFFFFu - digit) / 10u)
            return -1;

        value = value * 10u + digit;
        start++;
    }

    *result = value;
    return 0;
}

/* Return a readable task state. */
static const char *shell_task_state_name(managed_task_state_t state)
{
    switch (state) {
        case MANAGED_TASK_AVAILABLE:
            return "AVAILABLE";

        case MANAGED_TASK_RUNNING:
            return "RUNNING";

        case MANAGED_TASK_TERMINATED:
            return "TERMINATED";

        default:
            return "UNKNOWN";
    }
}

/* List all registered tasks. */
static void shell_task_list(void)
{
    uint32_t count = task_manager_get_count();

    if (count == 0) {
        console_write("No registered tasks.\n");
        return;
    }

    console_write("Registered tasks:\n");

    for (uint32_t i = 0; i < count; i++) {

        managed_task_info_t info;

        if (task_manager_get_info(i, &info) != 0)
            continue;

        console_write("  ");
        console_write(info.name);
        console_write(" [");
        console_write(shell_task_state_name(info.state));
        console_write("]");

        if (info.scheduler_id != 0) {
            char id_buffer[11];

            shell_format_number(info.scheduler_id, id_buffer);

            console_write(" ID: ");
            console_write(id_buffer);
        }

        console_write("\n    ");
        console_write(info.description);
        console_write("\n");
    }
}

/* Display detailed information about one registered task. */
static void shell_task_info(
    const char *name_start,
    const char *name_end
)
{
    uint32_t count = task_manager_get_count();

    for (uint32_t i = 0; i < count; i++) {

        managed_task_info_t info;

        if (task_manager_get_info(i, &info) != 0)
            continue;

        if (!shell_word_equals(name_start, name_end, info.name))
            continue;

        console_write("Task: ");
        console_write(info.name);
        console_write("\nDescription: ");
        console_write(info.description);
        console_write("\nState: ");
        console_write(shell_task_state_name(info.state));

        console_write("\nScheduler ID: ");

        if (info.scheduler_id != 0) {
            char id_buffer[11];

            shell_format_number(
                info.scheduler_id,
                id_buffer
            );

            console_write(id_buffer);
        } else {
            console_write("Not assigned");
        }

        console_write("\n");
        return;
    }

    console_write("No registered task matches that name.\n");
}

/* Stop a registered task by its name. */
static void shell_task_stop(
    const char *name_start,
    const char *name_end
)
{
    uint32_t count = task_manager_get_count();

    for (uint32_t i = 0; i < count; i++) {

        managed_task_info_t info;

        if (task_manager_get_info(i, &info) != 0)
            continue;

        if (!shell_word_equals(name_start, name_end, info.name))
            continue;

        if (info.scheduler_id == 0) {
            console_write("Task is not running.\n");
            return;
        }

        if (task_manager_stop(info.scheduler_id) != 0) {
            console_write("Could not stop task.\n");
            return;
        }

        console_write("Termination requested: ");
        console_write(info.name);
        console_write("\n");

        return;
    }

    console_write("No registered task matches that name.\n");
}

/* Display or configure task capacity. */
static void shell_task_limit(const char *parameters)
{
    uint32_t current_limit = task_manager_get_limit();
    uint32_t active_count = task_manager_get_active_count();

    /* Display current capacity. */
    if (*parameters == '\0') {

        console_write("Task capacity\n");
        console_write("-----------------------------\n");

        console_write("Configured limit: ");
        char buffer[11];

        shell_format_number(current_limit, buffer);
        console_write(buffer);

        console_write("\nOccupied slots:   ");
        shell_format_number(active_count, buffer);
        console_write(buffer);

        console_write("\nCompiled maximum: ");
        shell_format_number(MAX_TASK_SLOTS, buffer);
        console_write(buffer);

        console_write("\nAvailable slots:  ");
        shell_format_number(
            current_limit - active_count,
            buffer
        );
        console_write(buffer);

        console_write("\n");
        return;
    }

    /* Parse the requested limit. */
    const char *end = parameters;

    while (*end && !shell_is_space(*end))
        end++;

    if (*shell_skip_spaces(end) != '\0') {
        console_write("Usage: tsk limit [number]\n");
        return;
    }

    uint32_t requested_limit;

    if (shell_parse_uint32(parameters, end, &requested_limit) != 0) {
        console_write("Invalid task limit.\n");
        return;
    }

    if (task_manager_set_limit(requested_limit) != 0) {
        console_write("Unable to set task limit.\n");
        console_write("Check the range, active tasks and available memory.\n");
        return;
    }

    char buffer[11];

    console_write("Task limit updated: ");

    shell_format_number(current_limit, buffer);
    console_write(buffer);

    console_write(" -> ");

    shell_format_number(task_manager_get_limit(), buffer);
    console_write(buffer);

    console_write("\n");
}

/* Handle the tsk command and its subcommands. */
static void shell_execute_task_command(const char *arguments)
{
    const char *operation = shell_skip_spaces(arguments);

    if (*operation == '\0') {
        console_write(
            "Usage: tsk list | tsk info <name> | tsk start <name>\n"
        );
        return;
    }

    const char *operation_end = operation;

    while (*operation_end && !shell_is_space(*operation_end))
        operation_end++;

    const char *parameters = shell_skip_spaces(operation_end);

    /* tsk list */
    if (shell_word_equals(operation, operation_end, "list")) {

        if (*parameters != '\0') {
            console_write("Usage: tsk list\n");
            return;
        }

        shell_task_list();
    }

    /* tsk info <name> */
    else if (shell_word_equals(operation, operation_end, "info")) {

        if (*parameters == '\0') {
            console_write("Usage: tsk info <name>\n");
            return;
        }

        const char *name_end = parameters;

        while (*name_end && !shell_is_space(*name_end))
            name_end++;

        if (*shell_skip_spaces(name_end) != '\0') {
            console_write("Please provide one task name.\n");
            return;
        }

        uint32_t name_length = (uint32_t)(name_end - parameters);

        if (name_length == 0 || name_length > 31) {
            console_write("Invalid task name.\n");
            return;
        }

        shell_task_info(parameters, name_end);
    }

    /* tsk start <name> */
    else if (shell_word_equals(operation, operation_end, "start")) {

        if (*parameters == '\0') {
            console_write("Usage: tsk start <name>\n");
            return;
        }

        const char *name_end = parameters;

        while (*name_end && !shell_is_space(*name_end))
            name_end++;

        if (*shell_skip_spaces(name_end) != '\0') {
            console_write("Please provide one task name.\n");
            return;
        }

        uint32_t name_length = (uint32_t)(name_end - parameters);

        if (name_length == 0 || name_length > 31) {
            console_write("Invalid task name.\n");
            return;
        }

        char task_name[32];

        for (uint32_t i = 0; i < name_length; i++)
            task_name[i] = parameters[i];

        task_name[name_length] = '\0';

        int id = task_manager_start(task_name);

        if (id <= 0) {
            console_write("Unable to start task: ");
            console_write(task_name);
            console_write("\n");
            return;
        }

        char id_buffer[11];

        shell_format_number((uint32_t)id, id_buffer);

        console_write("Task started: ");
        console_write(task_name);
        console_write(" (ID: ");
        console_write(id_buffer);
        console_write(")\n");
    }
        /* tsk stop <name> */
    else if (shell_word_equals(operation, operation_end, "stop")) {

        if (*parameters == '\0') {
            console_write("Usage: tsk stop <name>\n");
            return;
        }

        const char *name_end = parameters;

        while (*name_end && !shell_is_space(*name_end))
            name_end++;

        if (*shell_skip_spaces(name_end) != '\0') {
            console_write("Please provide one task name.\n");
            return;
        }

        uint32_t name_length = (uint32_t)(name_end - parameters);

        if (name_length == 0 || name_length > 31) {
            console_write("Invalid task name.\n");
            return;
        }

        shell_task_stop(parameters, name_end);
    }
        /* tsk limit [number] */
    else if (shell_word_equals(operation, operation_end, "limit")) {

        shell_task_limit(parameters);
    }
    else {
        console_write("Unknown tsk command.\n");
        console_write(
            "tsk list | tsk info <name> | tsk start <name> | tsk stop <name> | tsk limit [number]"
        );
    }
}

/* Display or configure Intel display brightness. */
static void shell_execute_brightness_command(const char *arguments)
{
    arguments = shell_skip_spaces(arguments);

    /* brt: display current brightness. */
    if (*arguments == '\0') {

        uint32_t percentage = 0;

        if (intel_backlight_get_brightness(&percentage) != 0) {
            console_write("Unable to read display brightness.\n");
            return;
        }

        char buffer[11];

        shell_format_number(percentage, buffer);

        console_write("Display brightness: ");
        console_write(buffer);
        console_write("%\n");

        return;
    }

    /* Read one requested percentage. */
    const char *end = arguments;

    while (*end && !shell_is_space(*end))
        end++;

    if (*shell_skip_spaces(end) != '\0') {
        console_write("Usage: brt [1-100]\n");
        return;
    }

    uint32_t requested = 0;

    if (shell_parse_uint32(arguments, end, &requested) != 0 ||
        requested < 1 ||
        requested > 100) {

        console_write("Brightness must be between 1 and 100.\n");
        return;
    }

    if (intel_backlight_set_brightness(requested) != 0) {
        console_write("Unable to set display brightness.\n");
        return;
    }

    uint32_t actual = 0;

    if (intel_backlight_get_brightness(&actual) != 0) {
        console_write("Brightness changed, but verification failed.\n");
        return;
    }

    char buffer[11];

    shell_format_number(actual, buffer);

    console_write("Display brightness set to: ");
    console_write(buffer);
    console_write("%\n");
}

/* Execute a shell command. */
void shell_execute(const char *input){

    if (input == 0)
        return;

    const char *command = shell_skip_spaces(input);

    if (*command == '\0')
        return;

    const char *command_end = command;

    while (*command_end && !shell_is_space(*command_end))
        command_end++;

    const char *arguments = shell_skip_spaces(command_end);

    if (shell_word_equals(command, command_end, "help")) {

        console_write("Available commands:\n");
        console_write("  help  - Show available commands\n");
        console_write("  clear - Clear the terminal\n");
        console_write("  about - Information about MUTISO OS\n");
        console_write("  echo  - Display text\n");
        console_write("  tsk   - Manage system tasks\n");
        console_write("          tsk list\n");
        console_write("          tsk info <name>\n");
        console_write("          tsk start <name>\n");
        console_write("          tsk stop <name>\n");
        console_write("          tsk limit [number]\n");
        console_write("  brt   - Display brightness control\n");
        console_write("          brt [1-100]\n");
    }
    else if (shell_word_equals(command, command_end, "clear")) {

        if (*arguments == '\0')
            console_clear();
        else
            console_write("Usage: clear\n");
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
    else if (shell_word_equals(command, command_end, "tsk")) {

        shell_execute_task_command(arguments);
    }
    else if (shell_word_equals(command, command_end, "brt")) {

        shell_execute_brightness_command(arguments);
    }
    else {

        console_write("Unknown command: ");
        console_write(command);
        console_putc('\n');
    }
}
