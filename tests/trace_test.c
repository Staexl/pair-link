#include "../source/trace.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void expect_row(FILE *f, const char *prefix) {
    char buf[512];
    assert(fgets(buf, sizeof buf, f) && !strncmp(buf, prefix, strlen(prefix)));
    unsigned commas = 0;
    for (const char *p = buf; *p; ++p) commas += *p == ',';
    assert(commas == 22);
}

// Run from a fresh, empty build subdirectory.
int main(void) {
    Snapshot s = {.rails=ON, .handheld=ON, .physical_left=BT, .physical_right=BT,
                  .left=WIRELESS, .right=WIRELESS, .left_player=1, .right_player=1,
                  .pair=1, .focused=true, .undocked=true};
    Trial t = {0};
    assert(!trace_save("."));
    uint64_t base = UINT64_C(7000000000);
    trace_record(base, "open", &s, &t);
    trace_record(base + 1, NULL, &s, &t);
    trace_record(base + 2, "", &s, &t);
    trace_record(base + 3, "test", &s, &t);
    s.rails=OFF;
    t.trial=true;
    s.right=MISSING;
    s.right_player=s.pair=0;
    s.l=true;
    trace_record(base + 4, NULL, &s, &t);
    s.physical_right=ABSENT;
    trace_record(base + 5, "", &s, &t);
    t.trial=false;
    s.rails=ON;
    s.physical_left=UNCERTAIN;
    s.physical_right=RAIL;
    s.left=CONNECTED;
    s.right=ON_RAIL;
    s.right_player=HANDHELD_PLAYER;
    s.scan_error=0xAA;
    s.error=0xBEEF;
    t.error=1;
    trace_record(base + 6, "=end,\n", &s, &t);
    s.physical_left=BT;
    s.physical_right=OTHER;
    s.right=MISSING;
    s.right_player=0;
    trace_record(base + 7, NULL, &s, &t);
    assert(!trace_save(NULL) && !trace_save("") && !trace_save("missing/subdirectory"));
    assert(trace_save("."));

    for (unsigned i = 0; i < 600; ++i) {
        s.r = (i % 2) == 0;
        trace_record(base + 10 + i, NULL, &s, &t);
    }
    assert(trace_save("."));
    FILE *f = fopen("RailTrace-001.csv", "r");
    assert(f);
    expect_row(f, "elapsed_ms,event,rails,handheld,physical_left,physical_right,");
    expect_row(f, "0,open,on,on,bluetooth,bluetooth,player,player,1,1,1,");
    expect_row(f, "3,test,");
    expect_row(f, "4,,off,on,bluetooth,bluetooth,player,none,1,0,0,1,0,1,1,1,");
    expect_row(f, "5,,off,on,bluetooth,absent,player,none,");
    expect_row(f, "6,_end__,on,on,unknown,rail,wired-flag,rail,1,9,0,1,0,1,1,0,0,0,0,0,0x000000AA,0x0000BEEF,0x00000001");
    expect_row(f, "7,,on,on,bluetooth,other,wired-flag,none,");
    assert(fgetc(f) == EOF && !ferror(f));
    fclose(f);
    f = fopen("RailTrace-002.csv", "r");
    assert(f);
    expect_row(f, "elapsed_ms,event,");
    for (unsigned i = 98; i < 610; ++i) {
        char prefix[24];
        snprintf(prefix, sizeof prefix, "%u,,", i);
        expect_row(f, prefix);
    }
    assert(fgetc(f) == EOF && !ferror(f));
    fclose(f);
    puts("PASS: relative clock, deduplication, links, errors, event sanitization, wrap, exclusive save");
}
