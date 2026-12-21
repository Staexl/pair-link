#pragma once
#include "ui.h"

typedef enum { UNKNOWN, OFF, ON } Flag;
typedef enum { MISSING, CONNECTED, WIRELESS, ON_RAIL } Connection;
typedef enum { ABSENT, BT, RAIL, OTHER, MULTIPLE, UNCERTAIN } Physical;
enum { HANDHELD_PLAYER=9 };
typedef struct {
    Flag rails, handheld;
    Connection left, right;
    unsigned physical_left, physical_right, left_player, right_player;
    uint32_t scan_error;
    bool undocked, focused, l, r;
    unsigned pair;  // 1..8 for both halves of one wireless JoyDual, otherwise 0
    uint32_t error;
} Snapshot;

typedef struct {
    bool trial, kept, released, confirmed, pending_restore;
    unsigned player;
    uint64_t deadline, hold_start, retry_at;
    unsigned attempts;
    uint32_t error;
    const char *notice;
} Trial;

// Implementations must check the requested state after changing it.
void read_pads(Snapshot *s);
void scan_physical(Snapshot *s);
uint32_t set_rails(bool enabled);
uint32_t enable_handheld(void);
void update_trial(Trial *t, Snapshot s, uint64_t now, Action action);
Screen describe(const Trial *t, Snapshot s, uint64_t now);
