#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    unsigned left_slot, right_slot, hh_mask, source, src_l, src_r, hh_l, hh_r;
    unsigned active, passed, device_count, lt, li, rt, ri;
    uint32_t error;
} BridgeRow;

void log_bridge(uint64_t now_ms, const char *event, BridgeRow row);
bool save_bridge(const char *dir);
