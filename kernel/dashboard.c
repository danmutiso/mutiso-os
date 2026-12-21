#include "dashboard.h"
#include "../drivers/framebuffer.h"
#include "../drivers/font.h"

/* Dashboard begins to the right of the OS identity. */
#define DASHBOARD_X       400u
#define DASHBOARD_Y       24u
#define DASHBOARD_MARGIN  32u
#define DASHBOARD_ROW_GAP 20u


static void dashboard_get_color(dashboard_status_t status,uint8_t *r,uint8_t *g,uint8_t *b){
    switch(status) {

        case DASHBOARD_READY:
            *r = 120;
            *g = 190;
            *b = 130;
            break;

        case DASHBOARD_WARNING:
            *r = 220;
            *g = 160;
            *b = 70;
            break;

        case DASHBOARD_ERROR:
            *r = 220;
            *g = 80;
            *b = 80;
            break;

        case DASHBOARD_DATA:
            *r = 190; 
            *g = 145; 
            *b = 85;
            break;

        case DASHBOARD_NEUTRAL:
        default:
            *r = 190;
            *g = 190;
            *b = 190;
            break;
    }
}


static uint32_t dashboard_text_width(const char *text) {

    uint32_t length = 0;

    if(text == 0) {
        return 0;
    }

    while(text[length] != '\0') {
        length++;
    }

    return length * FONT_WIDTH;
}

void dashboard_draw(const dashboard_metric_t *metrics,uint32_t metric_count){
    /* Nothing to draw if the metrics array is invalid. */
    if(metrics == 0 || metric_count == 0)
        return;

    /* Ensure the framebuffer has enough horizontal space. */
    if(framebuffer.width <= DASHBOARD_X + DASHBOARD_MARGIN)
        return;

    uint32_t right_limit = framebuffer.width - DASHBOARD_MARGIN;
    uint32_t available_width = right_limit - DASHBOARD_X;

    uint32_t x = DASHBOARD_X;
    uint32_t y = DASHBOARD_Y;

    for(uint32_t i = 0; i < metric_count; i++) {

        /* Skip incomplete metric entries. */
        if(metrics[i].label == 0 || metrics[i].value == 0)
            continue;

        uint32_t label_width = dashboard_text_width(metrics[i].label);
        uint32_t value_width = dashboard_text_width(metrics[i].value);

        /* Width of LABEL: VALUE, including colon and space. */
        uint32_t item_width = label_width + (2 * FONT_WIDTH) + value_width;

        /* A metric wider than the dashboard cannot be displayed. */
        if(item_width > available_width)
            continue;

        /* Move to the next row if this metric will not fit. */
        if (x > right_limit || item_width > right_limit - x) {
            x = DASHBOARD_X;
            y += DASHBOARD_ROW_GAP;
        }

        /* Keep every row inside the header. */
        if(y + FONT_HEIGHT > 100u)
            break;

        uint8_t r, g, b;

        dashboard_get_color(metrics[i].status, &r, &g, &b);

        /* Draw the label and separator in neutral grey. */
        framebuffer_draw_string(x, y, metrics[i].label,190, 190, 190);
        framebuffer_draw_string(x + label_width, y, ":",190, 190, 190);

        /* Draw the value using its assigned status colour. */
        framebuffer_draw_string(x + label_width + (2 * FONT_WIDTH), y,metrics[i].value,r, g, b);

        /* Advance horizontally for the next metric. */
        x += item_width + (3 * FONT_WIDTH);
    }
}
