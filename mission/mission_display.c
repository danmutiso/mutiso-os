#include <stdint.h>

#include "mission_display.h"
#include "../drivers/framebuffer.h"
#include "../drivers/font.h"

#define SCREEN_MARGIN       32u
#define DISPLAY_TOP         116u
#define DISPLAY_BOTTOM      344u
#define PANEL_GAP           24u

#define COLOR_BACKGROUND_R  10u
#define COLOR_BACKGROUND_G  14u
#define COLOR_BACKGROUND_B  12u

#define COLOR_TEXT_R        190u
#define COLOR_TEXT_G        205u
#define COLOR_TEXT_B        195u

#define COLOR_MUTED_R        95u
#define COLOR_MUTED_G       115u
#define COLOR_MUTED_B       103u

#define COLOR_ACCENT_R       80u
#define COLOR_ACCENT_G      175u
#define COLOR_ACCENT_B      125u

#define COLOR_ROCKET_R      205u
#define COLOR_ROCKET_G      215u
#define COLOR_ROCKET_B      205u

#define ROW_HEIGHT           30u

static uint32_t left_x;
static uint32_t right_x;
static uint32_t panel_width;
static uint32_t panel_height;
static uint32_t layout_ready;

static void draw_text(
    uint32_t x,
    uint32_t y,
    const char *text,
    uint8_t r,
    uint8_t g,
    uint8_t b
)
{
    framebuffer_draw_string(x, y, text, r, g, b);
}

static void draw_line(
    uint32_t x,
    uint32_t y,
    uint32_t width,
    uint8_t r,
    uint8_t g,
    uint8_t b
)
{
    framebuffer_fill_rect(x, y, width, 1u, r, g, b);
}

static void draw_telemetry_row(
    uint32_t x,
    uint32_t y,
    const char *label,
    const char *value
)
{
    draw_text(
        x,
        y,
        label,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );

    draw_text(
        x + 112u,
        y,
        value,
        COLOR_TEXT_R,
        COLOR_TEXT_G,
        COLOR_TEXT_B
    );
}

static void draw_telemetry_panel(void)
{
    uint32_t x = left_x + 8u;
    uint32_t y = DISPLAY_TOP + 42u;

    draw_text(
        left_x,
        DISPLAY_TOP,
        "VEHICLE TELEMETRY",
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    draw_line(
        left_x,
        DISPLAY_TOP + 26u,
        panel_width,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );

    draw_telemetry_row(x, y, "STATE", "STANDBY");
    draw_telemetry_row(x, y + ROW_HEIGHT, "ALTITUDE", "--- m");
    draw_telemetry_row(x, y + ROW_HEIGHT * 2u, "MAX APOGEE", "--- m");
    draw_telemetry_row(x, y + ROW_HEIGHT * 3u, "VELOCITY", "--- m/s");
    draw_telemetry_row(x, y + ROW_HEIGHT * 4u, "ACCEL Z", "--- m/s2");
    draw_telemetry_row(x, y + ROW_HEIGHT * 5u, "PRESSURE", "---");

    x += panel_width / 2u;
    y = DISPLAY_TOP + 42u;

    draw_telemetry_row(x, y, "TEMP", "--- C");
    draw_telemetry_row(x, y + ROW_HEIGHT, "PYRO CH1", "UNKNOWN");
    draw_telemetry_row(x, y + ROW_HEIGHT * 2u, "PYRO CH2", "UNKNOWN");
    draw_telemetry_row(x, y + ROW_HEIGHT * 3u, "PKT RX/ERR", "0 / 0");
    draw_telemetry_row(x, y + ROW_HEIGHT * 4u, "LINK", "DISCONNECTED");
    draw_telemetry_row(x, y + ROW_HEIGHT * 5u, "SYS", "READY");
}

static void draw_rocket(void)
{
    uint32_t center_x = right_x + panel_width / 2u;
    uint32_t pad_y = DISPLAY_BOTTOM - 34u;

    /* Simple vertical trajectory guide. */
    draw_line(
        center_x,
        DISPLAY_TOP + 48u,
        1u,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );

    /* West and East reference markers. */
    draw_text(
        right_x + 24u,
        pad_y - 8u,
        "W",
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    draw_text(
        right_x + panel_width - 32u,
        pad_y - 8u,
        "E",
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    /* Rocket body. */
    framebuffer_fill_rect(
        center_x - 4u,
        pad_y - 62u,
        8u,
        27u,
        COLOR_ROCKET_R,
        COLOR_ROCKET_G,
        COLOR_ROCKET_B
    );

    /* Rocket nose. */
    framebuffer_fill_rect(
        center_x - 2u,
        pad_y - 68u,
        4u,
        6u,
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    /* Rocket fins. */
    framebuffer_fill_rect(
        center_x - 9u,
        pad_y - 40u,
        5u,
        12u,
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    framebuffer_fill_rect(
        center_x + 4u,
        pad_y - 40u,
        5u,
        12u,
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    /* Launch pad. */
    framebuffer_fill_rect(
        center_x - 28u,
        pad_y,
        56u,
        3u,
        COLOR_TEXT_R,
        COLOR_TEXT_G,
        COLOR_TEXT_B
    );

    framebuffer_fill_rect(
        center_x - 18u,
        pad_y + 3u,
        3u,
        8u,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );

    framebuffer_fill_rect(
        center_x + 15u,
        pad_y + 3u,
        3u,
        8u,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );
}

static void draw_trajectory_panel(void)
{
    uint32_t x = right_x;
    uint32_t y = DISPLAY_TOP + 42u;

    draw_text(
        x,
        DISPLAY_TOP,
        "TRAJECTORY & TILT",
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    draw_line(
        x,
        DISPLAY_TOP + 26u,
        panel_width,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );

    draw_rocket();

    draw_text(
        x + 8u,
        y + 145u,
        "ALTITUDE  --- m",
        COLOR_TEXT_R,
        COLOR_TEXT_G,
        COLOR_TEXT_B
    );

    draw_text(
        x + 8u,
        y + 169u,
        "PITCH  0 deg",
        COLOR_TEXT_R,
        COLOR_TEXT_G,
        COLOR_TEXT_B
    );

    draw_text(
        x + panel_width / 2u,
        y + 169u,
        "ROLL  0 deg",
        COLOR_TEXT_R,
        COLOR_TEXT_G,
        COLOR_TEXT_B
    );

    draw_text(
        x + 8u,
        y + 193u,
        "TILT  0 deg",
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );
}

void mission_display_init(void)
{
    layout_ready = 0;

    if (framebuffer.address == 0) {
        return;
    }

    if (framebuffer.width < 800u ||
        framebuffer.height < 500u) {
        return;
    }

    uint32_t usable_width =
        framebuffer.width - (SCREEN_MARGIN * 2u);

    if (usable_width <= PANEL_GAP) {
        return;
    }

    panel_width = (usable_width - PANEL_GAP) / 2u;
    panel_height = DISPLAY_BOTTOM - DISPLAY_TOP;

    left_x = SCREEN_MARGIN;
    right_x = SCREEN_MARGIN + panel_width + PANEL_GAP;

    layout_ready = 1;
}

void mission_display_draw(void)
{
    if (!layout_ready) {
        return;
    }

    /* Clear only the mission display area. */
    framebuffer_fill_rect(
        SCREEN_MARGIN,
        DISPLAY_TOP,
        framebuffer.width - (SCREEN_MARGIN * 2u),
        panel_height,
        COLOR_BACKGROUND_R,
        COLOR_BACKGROUND_G,
        COLOR_BACKGROUND_B
    );

    draw_telemetry_panel();
    draw_trajectory_panel();
}
