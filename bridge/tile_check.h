#pragma once
#include <string.h>
#include <stdio.h>
#include "../source/ui.h"

// Sphaira 1.0.0, sdmc:/switch/PairLink.nro, no custom arguments.
// This is the HOME shortcut, distinct from the controller helper.
#define TILE_ID UINT64_C(0x05815FE720A7C000)
typedef enum { TILE_UNCHECKED, TILE_ERROR, TILE_ABSENT, TILE_EMPTY,
               TILE_NO_LABEL, TILE_MATCH, TILE_DIFFERENT } TileState;
typedef struct {
    TileState state;
    Result rc;
    s32 count;
} TileCheck;

static TileCheck inspect_tile(void) {
    NsApplicationRecord records[32];
    static NsApplicationControlData control;
    TileCheck t={.state=TILE_ERROR, .count=-1};
    t.rc=nsInitialize();
    if (t.rc) return t;
    for (s32 start=0; start<16384;) {
        s32 n=0;
        t.rc=nsListApplicationRecord(records,32,start,&n);
        if (t.rc || n<0 || n>32) break;
        if (!n) { t.state=TILE_ABSENT; break; }
        bool found=false;
        for (s32 i=0; i<n; ++i)
            if (records[i].application_id==TILE_ID) found=true;
        start+=n;
        if (!found) continue;
        t.rc=nsCountApplicationContentMeta(TILE_ID,&t.count);
        if (t.rc || t.count<0) break;
        if (!t.count) { t.state=TILE_EMPTY; break; }
        u64 bytes=0;
        memset(&control,0,sizeof control);
        t.rc=nsGetApplicationControlData(NsApplicationControlSource_StorageOnly,
                TILE_ID,&control,sizeof control,&bytes);
        if (t.rc || bytes<sizeof(control.nacp) || bytes>sizeof control) {
            t.state=TILE_NO_LABEL;
            break;
        }
        t.state=TILE_NO_LABEL;
        for (int i=0; i<16; ++i) {
            const char *name=control.nacp.lang[i].name;
            if (!name[0]) continue;
            if (memcmp(name,"Pair Link",sizeof("Pair Link"))) {
                t.state=TILE_DIFFERENT;
                break;
            }
            t.state=TILE_MATCH;
        }
        break;
    }
    nsExit();
    return t;
}

static void tile_screen(Screen *u, TileCheck t) {
    static char detail[110];
    u->tile_button="Back";
    u->primary="Check again";
    u->primary_enabled=true;
    u->secondary="Back";
    u->restore_enabled=true;
    u->heading="Could not check HOME";
    u->warning=t.state!=TILE_MATCH && t.state!=TILE_ABSENT;
    switch (t.state) {
        case TILE_ABSENT: u->heading="No Pair Link shortcut found"; break;
        case TILE_EMPTY: u->heading="Empty Pair Link record"; break;
        case TILE_NO_LABEL: u->heading="Shortcut label unavailable"; break;
        case TILE_MATCH: u->heading="Pair Link shortcut found"; break;
        case TILE_DIFFERENT: u->heading="Different application name"; break;
        default: break;
    }
    if (t.rc) snprintf(detail,sizeof detail,"HOME ID %016llX    Switch error 0x%08lX",
                      (unsigned long long)TILE_ID,(unsigned long)t.rc);
    else if (t.count>=0) snprintf(detail,sizeof detail,"HOME ID %016llX    Content records %d",
                                (unsigned long long)TILE_ID,(int)t.count);
    else snprintf(detail,sizeof detail,"Checked HOME ID %016llX",(unsigned long long)TILE_ID);
    u->line1=detail;
    u->line2="Read-only check. Nothing was changed. Tap Back to return to the controllers.";
}
