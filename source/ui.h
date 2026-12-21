#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { NONE, PRIMARY, RESTORE, EXIT_APP, CHECK_TILE } Action;
typedef struct {
    const char *title, *secondary, *timer, *exit_label;
    const char *left;      // Physical transport, separate from player assignment
    const char *right;
    const char *left_detail;
    const char *right_detail;
    const char *rail;      // "On", "Off", "Unknown"
    const char *link_status;
    const char *tile_button;
    const char *handheld;  // "On", "Off", "Unknown"
    const char *heading;   // max 38 chars
    const char *line1;     // max 82 chars
    const char *line2;     // max 82 chars
    const char *primary;   // "Test Bluetooth", "Keep Bluetooth", "Rails off", "Unavailable"
    bool primary_enabled, restore_enabled, warning;
    bool l_held, r_held;
    int seconds;           // 1..45 if testing, otherwise 0
} Screen;

void draw_screen(uint32_t *pixels, unsigned pitch, const Screen *screen);
Action hit_test(int x, int y);
