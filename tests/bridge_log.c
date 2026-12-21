#include "../bridge/log.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void expect_line(FILE *f, const char *prefix) {
    char line[512];
    assert(fgets(line, sizeof line, f));
    assert(!strncmp(line, prefix, strlen(prefix)));
    unsigned commas = 0;
    for (char *p = line; *p; ++p) commas += *p == ',';
    assert(commas == 17);
}

// Run in a fresh, empty build subdirectory.
int main(void) {
    BridgeRow s = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,0xF1111111};
    uint64_t base = UINT64_C(7700000000);
    assert(!save_bridge("."));
    log_bridge(base, "start", s);
    log_bridge(base + 1, NULL, s);
    log_bridge(base + 2, "", s);
    log_bridge(base + 3, "=mark,\n", s);
    s.passed=1;
    log_bridge(base + 4, "", s);
    assert(!save_bridge(NULL) && !save_bridge("") && !save_bridge("missing/subdir"));
    assert(save_bridge("."));
    for (unsigned i = 0; i < 600; ++i) {
        s.src_l=i % 2;
        log_bridge(base + 10 + i, NULL, s);
    }
    assert(save_bridge("."));
    FILE *f = fopen("RailBridge-001.csv", "r");
    assert(f);
    expect_line(f, "elapsed_ms,event,left_slot,right_slot,hh_mask,source,src_l,src_r,hh_l,hh_r,active,passed,device_count,lt,li,rt,ri,error");
    expect_line(f, "0,start,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,0xF1111111");
    expect_line(f, "3,_mark__,1,2,3,");
    expect_line(f, "4,,1,2,3,4,5,6,7,8,9,1,11,12,13,14,15,0xF1111111");
    assert(fgetc(f) == EOF && !ferror(f));
    fclose(f);
    f = fopen("RailBridge-002.csv", "r");
    assert(f);
    expect_line(f, "elapsed_ms,event,");
    for (unsigned i = 98; i < 610; ++i) {
        char prefix[24];
        snprintf(prefix, sizeof prefix, "%u,,1,2,3,4,%u,", i, i % 2);
        expect_line(f, prefix);
    }
    assert(fgetc(f) == EOF && !ferror(f));
    fclose(f);
    puts("PASS: bridge fields, timing, deduplication, event sanitization, ring wrap, exclusive save");
}
