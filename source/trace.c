#include "trace.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { CAPACITY = 512 };
typedef struct {
    uint64_t elapsed;
    char event[24];
    char state[160];
} Entry;

static Entry entries[CAPACITY];
static unsigned next, count;
static uint64_t start;

static const char *flag(unsigned v) {
    return v == ON ? "on" : v == OFF ? "off" : "unknown";
}

static const char *input(unsigned v, unsigned player) {
    switch (v) {
        case MISSING: return "none";
        case CONNECTED: return "wired-flag";
        case WIRELESS: return "player";
        case ON_RAIL: return player==HANDHELD_PLAYER ? "rail" : "unknown";
        default: return "unknown";
    }
}

static const char *physical(unsigned v) {
    static const char *const names[] = {"absent","bluetooth","rail","other","multiple"};
    return v < sizeof names / sizeof *names ? names[v] : "unknown";
}

void trace_record(uint64_t ms, const char *event, const Snapshot *s, const Trial *t) {
    if (!s || !t) return;
    Entry row = {0};
    int n = snprintf(row.state, sizeof row.state,
        "%s,%s,%s,%s,%s,%s,%u,%u,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,0x%08lX,0x%08lX,0x%08lX",
        flag(s->rails), flag(s->handheld), physical(s->physical_left), physical(s->physical_right),
        input(s->left,s->left_player), input(s->right,s->right_player), s->left_player, s->right_player, s->pair,
        s->l, s->r, s->focused, s->undocked, t->trial, t->confirmed, t->kept, t->pending_restore,
        t->released, (unsigned long)s->scan_error, (unsigned long)s->error, (unsigned long)t->error);
    if (n < 0 || (size_t)n >= sizeof row.state) return;
    if (event && *event) {
        for (size_t i = 0; i + 1 < sizeof row.event && event[i]; ++i) {
            char c = event[i];
            bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || (i && c == '-');
            row.event[i] = safe ? c : '_';
        }
    } else if (count && !strcmp(row.state, entries[(next + CAPACITY - 1) % CAPACITY].state)) {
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
        int n = snprintf(path, sizeof path, "%s/RailTrace-%03u.csv", directory, i);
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

bool trace_save(const char *directory) {
    if (!directory || !*directory || !count) return false;
    FILE *out = create_log(directory);
    if (!out) return false;
    bool ok = fputs("elapsed_ms,event,rails,handheld,physical_left,physical_right,input_left,input_right,"
                    "left_player,right_player,pair,L,R,focused,undocked,trial,confirmed,kept,pending_restore,"
                    "released,scan_error,service_error,trial_error\n", out) >= 0;
    for (unsigned i = 0; i < count && ok; ++i) {
        const Entry *row = &entries[(next + CAPACITY - count + i) % CAPACITY];
        ok = fprintf(out, "%llu,%s,%s\n", (unsigned long long)row->elapsed, row->event, row->state) >= 0;
    }
    return fclose(out) == 0 && ok;
}
