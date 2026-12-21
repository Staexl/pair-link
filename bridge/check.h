#pragma once
#include <stdbool.h>
#include <stdint.h>

// Npad stick direction bits overlap HOME and Capture in HDLS.
#define LEFT_BUTTONS UINT64_C(0xF950)
typedef struct {
    uint64_t start,hold;
    bool released,pass;
} Check;

static inline void check_buttons(Check *c, uint64_t now, bool joined, bool source_l,
                                 bool source_r, bool hh_l, bool hh_r) {
    if (!joined) {
        c->released=c->pass=false;
        c->hold=0;
        return;
    }
    if (!source_l && !source_r && !hh_l && !hh_r) c->released=true;
    if (!c->released || !source_l || !source_r || !hh_l || !hh_r) {
        c->hold=0;
        return;
    }
    if (!c->hold) c->hold=now;
    if (now-c->hold>=1000) c->pass=true;
}
