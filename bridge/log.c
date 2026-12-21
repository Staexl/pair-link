#include "log.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { CAPACITY = 512 };
typedef struct {
    uint64_t elapsed;
    char event[24];
    uint32_t state[16];
} Entry;

static Entry entries[CAPACITY];
static unsigned next, count;
static uint64_t start;

void log_bridge(uint64_t ms, const char *event, BridgeRow s) {
    Entry row = {.state = {
        s.left_slot, s.right_slot, s.hh_mask, s.source, s.src_l, s.src_r, s.hh_l, s.hh_r,
        s.active, s.passed, s.device_count, s.lt, s.li, s.rt, s.ri, s.error
    }};
    if (event && *event) {
        for (size_t i = 0; i + 1 < sizeof row.event && event[i]; ++i) {
            char c = event[i];
            bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || (i && c == '-');
            row.event[i] = safe ? c : '_';
        }
    } else if (count && !memcmp(row.state, entries[(next + CAPACITY - 1) % CAPACITY].state, sizeof row.state)) {
        return;
    }
    if (!count) start = ms;
    row.elapsed = ms >= start ? ms - start : 0;
    entries[next] = row;
    next = (next + 1) % CAPACITY;
    if (count < CAPACITY) ++count;
}

static FILE *create_log(const char *directory) {
    char path[512];
    for (unsigned i = 1; i <= 999; ++i) {
        int n = snprintf(path, sizeof path, "%s/RailBridge-%03u.csv", directory, i);
        if (n < 0 || (size_t)n >= sizeof path) return NULL;
        int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd >= 0) {
            FILE *out = fdopen(fd, "w");
            if (!out) close(fd);
            return out;
        }
        if (errno != EEXIST) return NULL;
    }
    return NULL;
}

bool save_bridge(const char *directory) {
    if (!directory || !*directory || !count) return false;
    FILE *out = create_log(directory);
    if (!out) return false;
    bool ok = fputs("elapsed_ms,event,left_slot,right_slot,hh_mask,source,src_l,src_r,hh_l,hh_r,"
                    "active,passed,device_count,lt,li,rt,ri,error\n", out) >= 0;
    for (unsigned i = 0; i < count && ok; ++i) {
        const Entry *row = &entries[(next + CAPACITY - count + i) % CAPACITY];
        ok = fprintf(out, "%llu,%s", (unsigned long long)row->elapsed, row->event) >= 0;
        for (unsigned j = 0; j < 15 && ok; ++j)
            ok = fprintf(out, ",%lu", (unsigned long)row->state[j]) >= 0;
        if (ok) ok = fprintf(out, ",0x%08lX\n", (unsigned long)row->state[15]) >= 0;
    }
    return fclose(out) == 0 && ok;
}
