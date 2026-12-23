#include <stdint.h>

#include "console.h"
#include "framebuffer.h"
#include "font.h"
#include "../memory/heap.h"

/*
 * One character cell in the terminal's RAM buffer.
 *
 * Each cell stores its character and foreground colour.
 * The background remains black.
 */
typedef struct {
    char character;
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} terminal_cell_t;

/* Console cursor position */
static uint32_t cursor_x = 0;
static uint32_t cursor_y = 0;
static uint8_t console_ready = 0;

/* RAM-backed terminal buffer */
static terminal_cell_t *terminal_buffer = 0;
static uint32_t terminal_columns = 0;
static uint32_t terminal_rows = 0;

/* Terminal layout */
static uint32_t console_x = 32;
static uint32_t console_y = 112;

static uint32_t console_width;
static uint32_t console_height;

/* Default text colour */
static uint8_t text_red   = 220;
static uint8_t text_green = 220;
static uint8_t text_blue  = 220;

/* Editable input-line state */
static uint32_t input_rendered_length = 0;
static uint32_t input_rendered_cursor = 0;

static void console_render_cell_unlocked(uint32_t column, uint32_t row);
static void console_draw_cursor_unlocked(void);

static uint8_t cursor_visible = 0;

/* Save CPU flags and disable interrupts */
static inline uint32_t irq_save(void) {
    uint32_t flags;

    __asm__ volatile(
        "pushfl\n"
        "popl %0\n"
        "cli"
        : "=r"(flags)
        :
        : "memory"
    );

    return flags;
}

/* Restore the previous interrupt state */
static inline void irq_restore(uint32_t flags) {
    __asm__ volatile(
        "pushl %0\n"
        "popfl"
        :
        : "r"(flags)
        : "memory", "cc"
    );
}

/* Internal functions: caller must protect against preemption */

static void console_scroll_unlocked(void)
{
    if (!console_ready ||
    terminal_buffer == 0 ||
    terminal_columns == 0 ||
    terminal_rows == 0)
    return;

    /*
     * Move every row up by one character row.
     * Copy forward because the source is always the next row.
     */
    for (uint32_t row = 0; row < terminal_rows - 1; row++) {
        for (uint32_t column = 0;
             column < terminal_columns;
             column++) {

            uint32_t destination =
                row * terminal_columns + column;

            uint32_t source =
                (row + 1) * terminal_columns + column;

            terminal_buffer[destination] =
                terminal_buffer[source];
        }
    }

    /* Clear the newly exposed bottom row. */
    uint32_t last_row = terminal_rows - 1;

    for (uint32_t column = 0;
         column < terminal_columns;
         column++) {

        uint32_t index =
            last_row * terminal_columns + column;

        terminal_buffer[index].character = ' ';
        terminal_buffer[index].red = text_red;
        terminal_buffer[index].green = text_green;
        terminal_buffer[index].blue = text_blue;
    }

    /* Render the updated terminal contents. */
    for (uint32_t row = 0; row < terminal_rows; row++) {
        for (uint32_t column = 0;
             column < terminal_columns;
             column++) {

            console_render_cell_unlocked(column, row);
        }
    }

    /* Keep the cursor on the bottom row. */
    if (cursor_y >= FONT_HEIGHT)
        cursor_y -= FONT_HEIGHT;
    else
        cursor_y = 0;

    /* Restore the cursor after the framebuffer redraw. */
    console_draw_cursor_unlocked();
}

static void console_newline_unlocked(void)
{
    if (!console_ready)
        return;

    cursor_x = 0;
    cursor_y += FONT_HEIGHT;

    if (cursor_y + FONT_HEIGHT > console_height)
        console_scroll_unlocked();
}

static void console_backspace_unlocked(void) {
    if (!console_ready ||
    terminal_buffer == 0 ||
    terminal_columns == 0 ||
    terminal_rows == 0)
    return;

    /* Nothing to erase at the beginning of the terminal. */
    if (cursor_x == 0 && cursor_y == 0)
        return;

    /* Move to the previous character on this line. */
    if (cursor_x >= FONT_WIDTH) {
        cursor_x -= FONT_WIDTH;
    }
    else {
        /* Move to the end of the previous line. */
        if (cursor_y < FONT_HEIGHT)
            return;

        cursor_y -= FONT_HEIGHT;
        cursor_x = (terminal_columns - 1) * FONT_WIDTH;
    }

    /* Find the character cell being erased. */
    uint32_t column = cursor_x / FONT_WIDTH;
    uint32_t row = cursor_y / FONT_HEIGHT;

    if (column >= terminal_columns || row >= terminal_rows)
        return;

    /* Replace the stored character with a blank cell. */
    uint32_t index = row * terminal_columns + column;

    terminal_buffer[index].character = ' ';
    terminal_buffer[index].red = text_red;
    terminal_buffer[index].green = text_green;
    terminal_buffer[index].blue = text_blue;

    /* Redraw the cell from RAM. */
    console_render_cell_unlocked(column, row);
}

static void console_move_left_unlocked(void)
{
    if (!console_ready)
        return;

    if (cursor_x >= FONT_WIDTH) {
        cursor_x -= FONT_WIDTH;
    }
    else if (cursor_y >= FONT_HEIGHT) {
        cursor_y -= FONT_HEIGHT;
        cursor_x = (terminal_columns - 1) * FONT_WIDTH;
    }
}

static void console_move_right_unlocked(void)
{
    if (!console_ready ||
        terminal_columns == 0 ||
        terminal_rows == 0)
        return;

    uint32_t column = cursor_x / FONT_WIDTH;

    if (column + 1 >= terminal_columns) {
        console_newline_unlocked();
    }
    else {
        cursor_x += FONT_WIDTH;
    }
}

/*
 * Render one terminal cell from the RAM buffer.
 */
static void console_render_cell_unlocked(uint32_t column, uint32_t row)
{
    if (!console_ready || terminal_buffer == 0 || terminal_columns == 0 || terminal_rows == 0)
        return;

    if (column >= terminal_columns || row >= terminal_rows)
        return;

    uint32_t index = row * terminal_columns + column;

    terminal_cell_t *cell = &terminal_buffer[index];

    framebuffer_draw_char(
        console_x + column * FONT_WIDTH,
        console_y + row * FONT_HEIGHT,
        cell->character,
        cell->red,
        cell->green,
        cell->blue
    );
}

/*
 * Draw the cursor as a display-only overlay.
 */
static void console_draw_cursor_unlocked(void)
{
    if (!console_ready || !cursor_visible)
        return;

    uint32_t column = cursor_x / FONT_WIDTH;
    uint32_t row = cursor_y / FONT_HEIGHT;

    if (column >= terminal_columns || row >= terminal_rows)
        return;

    framebuffer_fill_rect(
        console_x + cursor_x,
        console_y + cursor_y + FONT_HEIGHT - 2,
        FONT_WIDTH,
        2,
        80,
        180,
        120
    );
}

static void console_putc_unlocked(char c)
{
    if (!console_ready)
        return;

    if (c == '\n') {
        console_newline_unlocked();
        return;
    }

    if (cursor_x + FONT_WIDTH > console_width)
        console_newline_unlocked();

    uint32_t column = cursor_x / FONT_WIDTH;
    uint32_t row = cursor_y / FONT_HEIGHT;

    if (column >= terminal_columns || row >= terminal_rows)
        return;

    uint32_t index = row * terminal_columns + column;

    terminal_buffer[index].character = c;
    terminal_buffer[index].red = text_red;
    terminal_buffer[index].green = text_green;
    terminal_buffer[index].blue = text_blue;

    console_render_cell_unlocked(column, row);

    cursor_x += FONT_WIDTH;
}

static void console_write_unlocked(const char *text) {
    if (text == 0)
        return;

    while (*text) {
        console_putc_unlocked(*text);
        text++;
    }
}

void console_init(void) {
    console_ready = 0;

    if (framebuffer.address == 0)
        return;

    if (framebuffer.width <= console_x ||
        framebuffer.height <= console_y)
        return;

    console_width = framebuffer.width - console_x;
    console_height = framebuffer.height - console_y;

        /* Calculate the terminal's character-cell dimensions. */
    terminal_columns = console_width / FONT_WIDTH;
    terminal_rows = console_height / FONT_HEIGHT;

    /* Validate the allocation size against integer overflow. */
    if (terminal_rows == 0 ||
        terminal_columns == 0 ||
        terminal_columns > 0xFFFFFFFFu / terminal_rows) {
        return;
    }

    uint32_t cell_count = terminal_columns * terminal_rows;

    if (cell_count > 0xFFFFFFFFu / sizeof(terminal_cell_t)) {
        return;
    }

    /* Allocate RAM for every terminal cell. */
    terminal_buffer = kmalloc(
        cell_count * sizeof(terminal_cell_t)
    );

    if (terminal_buffer == 0) {
        return;
    }

    /* Initialize every cell as a blank character. */
    for (uint32_t i = 0; i < cell_count; i++) {
        terminal_buffer[i].character = ' ';
        terminal_buffer[i].red = text_red;
        terminal_buffer[i].green = text_green;
        terminal_buffer[i].blue = text_blue;
    }

    cursor_x = 0;
    cursor_y = 0;

    framebuffer_fill_rect(
        console_x,
        console_y,
        console_width,
        console_height,
        0, 0, 0
    );

    console_ready = 1;
}

void console_newline(void) {
    uint32_t flags = irq_save();

    console_newline_unlocked();

    irq_restore(flags);
}

void console_backspace(void) {
    uint32_t flags = irq_save();

    console_backspace_unlocked();

    irq_restore(flags);
}

void console_putc(char c) {
    uint32_t flags = irq_save();

    console_putc_unlocked(c);

    irq_restore(flags);
}

void console_write(const char *text) {
    uint32_t flags = irq_save();

    console_write_unlocked(text);

    irq_restore(flags);
}

void console_write_colored(
    const char *text,
    uint8_t red,
    uint8_t green,
    uint8_t blue
) {
    if (text == 0)
        return;

    uint32_t flags = irq_save();

    /* Preserve the current console colour. */
    uint8_t old_red = text_red;
    uint8_t old_green = text_green;
    uint8_t old_blue = text_blue;

    /* Apply the requested colour. */
    text_red = red;
    text_green = green;
    text_blue = blue;

    console_write_unlocked(text);

    /* Restore the default colour. */
    text_red = old_red;
    text_green = old_green;
    text_blue = old_blue;

    irq_restore(flags);
}

void console_clear(void)
{
    uint32_t flags = irq_save();

    if (console_ready) {
        if (terminal_buffer != 0) {
            uint32_t cell_count =
                terminal_columns * terminal_rows;

            for (uint32_t i = 0; i < cell_count; i++) {
                terminal_buffer[i].character = ' ';
                terminal_buffer[i].red = text_red;
                terminal_buffer[i].green = text_green;
                terminal_buffer[i].blue = text_blue;
            }
        }

        framebuffer_fill_rect(
            console_x,
            console_y,
            console_width,
            console_height,
            0, 0, 0
        );

        cursor_x = 0;
        cursor_y = 0;

        input_rendered_length = 0;
        input_rendered_cursor = 0;

        /* Restore the cursor if it was visible. */
        console_draw_cursor_unlocked();
    }

    irq_restore(flags);
}

void console_log(const char *message) {
    if (message == 0)
        return;

    uint32_t flags = irq_save();

    console_write_unlocked("[MUTISO] ");
    console_write_unlocked(message);
    console_newline_unlocked();

    irq_restore(flags);
}

void console_cursor_set_visible(int visible)
{
    uint32_t flags = irq_save();

    if (console_ready) {
        if (visible) {
            cursor_visible = 1;
            console_draw_cursor_unlocked();
        }
        else {
            cursor_visible = 0;

            uint32_t column = cursor_x / FONT_WIDTH;
            uint32_t row = cursor_y / FONT_HEIGHT;

            console_render_cell_unlocked(column, row);
        }
    }

    irq_restore(flags);
}

void console_input_begin(void)
{
    uint32_t flags = irq_save();

    input_rendered_length = 0;
    input_rendered_cursor = 0;

    irq_restore(flags);
}

void console_input_update(
    const char *text,
    uint32_t length,
    uint32_t cursor_position
)
{
    if (text == 0)
        return;

    if (cursor_position > length)
        cursor_position = length;

    uint32_t flags = irq_save();

    if (console_ready) {

        /* Move from the old cursor position to the old line's end. */
        for (uint32_t i = input_rendered_cursor;
             i < input_rendered_length; i++) {
            console_move_right_unlocked();
        }

        /* Erase the previous input line. */
        for (uint32_t i = 0; i < input_rendered_length; i++) {
            console_backspace_unlocked();
        }

        /* Draw the updated input buffer. */
        for (uint32_t i = 0; i < length; i++) {
            console_putc_unlocked(text[i]);
        }

        /* Position the cursor at the requested logical position. */
        for (uint32_t i = cursor_position; i < length; i++) {
            console_move_left_unlocked();
        }

        input_rendered_length = length;
        input_rendered_cursor = cursor_position;
    }

    irq_restore(flags);
}

void console_log_colored(const char *prefix,uint8_t red,uint8_t green,uint8_t blue,const char *message) {

    if (prefix == 0 || message == 0)
        return;

    uint32_t flags = irq_save();

    /* Write the system prefix in the normal console colour. */
    console_write_unlocked("[MUTISO] ");

    /* Save the current console colour. */
    uint8_t old_red = text_red;
    uint8_t old_green = text_green;
    uint8_t old_blue = text_blue;

    /* Apply the log-level colour. */
    text_red = red;
    text_green = green;
    text_blue = blue;

    console_write_unlocked(prefix);

    /* Restore the normal console colour for the message. */
    text_red = old_red;
    text_green = old_green;
    text_blue = old_blue;

    console_write_unlocked(message);
    console_newline_unlocked();

    irq_restore(flags);
}
