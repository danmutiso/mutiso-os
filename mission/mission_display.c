#include <stdint.h>

#include "mission_display.h"
#include "../drivers/framebuffer.h"
#include "../drivers/font.h"

#define SCREEN_MARGIN       32u
#define DISPLAY_TOP         116u
#define DISPLAY_BOTTOM      384u
#define DISPLAY_SEPARATOR_Y 400u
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

#define ROW_HEIGHT           18u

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

static void draw_hline(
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

static void draw_vline(
    uint32_t x,
    uint32_t y,
    uint32_t height,
    uint8_t r,
    uint8_t g,
    uint8_t b
)
{
    framebuffer_fill_rect(x, y, 1u, height, r, g, b);
}

static void draw_telemetry_row(
    uint32_t x,
    uint32_t y,
    const char *label,
    const char *value
)
{
    draw_text(
        x, y, label,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );

    draw_text(
        x + 112u, y, value,
        COLOR_TEXT_R,
        COLOR_TEXT_G,
        COLOR_TEXT_B
    );
}

static void draw_panel_title(
    uint32_t x,
    const char *title
)
{
    /* Subtle illuminated title background. */
    framebuffer_fill_rect(
        x,
        DISPLAY_TOP - 2u,
        panel_width,
        24u,
        22u, 30u, 27u
    );

    draw_text(
        x + 8u,
        DISPLAY_TOP + 2u,
        title,
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );
}

static void draw_telemetry_panel(void)
{
    uint32_t x = left_x + 8u;
    uint32_t y = DISPLAY_TOP + 42u;

    draw_panel_title(left_x, "VEHICLE TELEMETRY");

    /* One continuous telemetry column. */
    draw_telemetry_row(x, y, "STATE", "STANDBY");
    draw_telemetry_row(x, y + ROW_HEIGHT, "ALTITUDE", "--- m");
    draw_telemetry_row(x, y + ROW_HEIGHT * 2u, "MAX APOGEE", "--- m");
    draw_telemetry_row(x, y + ROW_HEIGHT * 3u, "VELOCITY", "--- m/s");
    draw_telemetry_row(x, y + ROW_HEIGHT * 4u, "ACCEL Z", "--- m/s2");
    draw_telemetry_row(x, y + ROW_HEIGHT * 5u, "PRESSURE", "---");
    draw_telemetry_row(x, y + ROW_HEIGHT * 6u, "TEMP", "--- C");
    draw_telemetry_row(x, y + ROW_HEIGHT * 7u, "PYRO CH1", "UNKNOWN");
    draw_telemetry_row(x, y + ROW_HEIGHT * 8u, "PYRO CH2", "UNKNOWN");
    draw_telemetry_row(x, y + ROW_HEIGHT * 9u, "PKT RX/ERR", "0 / 0");
    draw_telemetry_row(x, y + ROW_HEIGHT * 10u, "LINK", "DISCONNECTED");
    draw_telemetry_row(x, y + ROW_HEIGHT * 11u, "SYS", "READY");
}

static void draw_rocket(void)
{
    uint32_t center_x = right_x + (panel_width * 3u) / 4u;
    uint32_t pad_y = DISPLAY_BOTTOM - 40u;

    /* Vertical visual reference line. */
    /* Single divider between telemetry and trajectory. */
    draw_vline(
        framebuffer.width / 2u,
        DISPLAY_TOP,
        panel_height,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );

    /* Direction reference markers. */
    draw_text(
        center_x - 64u,
        pad_y - 8u,
        "W",
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    draw_text(
        center_x + 52u,
        pad_y - 8u,
        "E",
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    /* Rocket body. */
    framebuffer_fill_rect(
        center_x - 4u, pad_y - 62u,
        8u, 27u,
        COLOR_ROCKET_R,
        COLOR_ROCKET_G,
        COLOR_ROCKET_B
    );

    /* Nose. */
    framebuffer_fill_rect(
        center_x - 2u, pad_y - 68u,
        4u, 6u,
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    /* Fins. */
    framebuffer_fill_rect(
        center_x - 9u, pad_y - 40u,
        5u, 12u,
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    framebuffer_fill_rect(
        center_x + 4u, pad_y - 40u,
        5u, 12u,
        COLOR_ACCENT_R,
        COLOR_ACCENT_G,
        COLOR_ACCENT_B
    );

    /* Launch-pad illustration. */
    framebuffer_fill_rect(
        center_x - 28u, pad_y,
        56u, 3u,
        COLOR_TEXT_R,
        COLOR_TEXT_G,
        COLOR_TEXT_B
    );

    framebuffer_fill_rect(
        center_x - 18u, pad_y + 3u,
        3u, 8u,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );

    framebuffer_fill_rect(
        center_x + 15u, pad_y + 3u,
        3u, 8u,
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );
}

static void draw_trajectory_panel(void)
{
    uint32_t x = right_x + 8u;
    uint32_t y = DISPLAY_TOP + 42u;

    draw_panel_title(right_x, "TRAJECTORY & TILT");

    draw_telemetry_row(x, y, "ALTITUDE", "--- m");
    draw_telemetry_row(x, y + ROW_HEIGHT, "PITCH", "0 deg");
    draw_telemetry_row(x, y + ROW_HEIGHT * 2u, "ROLL", "0 deg");
    draw_telemetry_row(x, y + ROW_HEIGHT * 3u, "TILT", "0 deg");

    draw_rocket();
}

void mission_display_init(void)
{
    layout_ready = 0;

    if (framebuffer.address == 0)
        return;

    if (framebuffer.width < 800u ||
        framebuffer.height < 500u)
        return;

    uint32_t usable_width =
        framebuffer.width - (SCREEN_MARGIN * 2u);

    if (usable_width <= PANEL_GAP)
        return;

    panel_width = (usable_width - PANEL_GAP) / 2u;
    panel_height = DISPLAY_BOTTOM - DISPLAY_TOP;

    left_x = SCREEN_MARGIN;
    right_x = SCREEN_MARGIN + panel_width + PANEL_GAP;

    layout_ready = 1;
}

void mission_display_draw(void)
{
    if (!layout_ready)
        return;

    framebuffer_fill_rect(
        SCREEN_MARGIN,
        DISPLAY_TOP,
        framebuffer.width - (SCREEN_MARGIN * 2u),
        panel_height,
        0, 0, 0
    );

    draw_telemetry_panel();
    draw_trajectory_panel();

    /* Separate mission display from the operator console. */
    draw_hline(
        SCREEN_MARGIN,
        DISPLAY_SEPARATOR_Y,
        framebuffer.width - (SCREEN_MARGIN * 2u),
        COLOR_MUTED_R,
        COLOR_MUTED_G,
        COLOR_MUTED_B
    );
}
