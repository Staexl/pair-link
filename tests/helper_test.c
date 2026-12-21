/* Host-only service doubles. Build with gcc -std=gnu11 -Wall -Wextra -Werror
   tests/helper_test.c -o build/helper_test.exe */
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef uint8_t u8;
typedef uint32_t u32, Result;
typedef uint64_t u64;
typedef int32_t s32;
typedef int64_t s64;
#define R_SUCCEEDED(rc) ((rc)==0)
#define R_FAILED(rc) ((rc)!=0)

/* HDLS uses NpadInterfaceType, which differs from UniquePadInterface. */
enum {
    HidNpadButton_Minus=1<<11, HidNpadButton_L=1<<6, HidNpadButton_ZL=1<<8,
    HidNpadInterfaceType_Bluetooth=1, HidNpadInterfaceType_Rail=2,
    HidDeviceType_JoyRight1=1, HidDeviceType_JoyLeft2=2,
    HidDeviceType_FullKey3=3, HidDeviceType_JoyLeft4=4, HidDeviceType_JoyRight5=5
};
typedef struct { s32 x,y; } HidAnalogStickState;
typedef struct { float x,y,z; } HidVector;
typedef struct { u64 handle; } HiddbgHdlsHandle;
typedef struct { u64 id; } HiddbgHdlsSessionId;
typedef struct {
    u8 deviceType, npadInterfaceType, pad[2];
    u32 singleColorBody, singleColorButtons, colorLeftGrip, colorRightGrip;
} HiddbgHdlsDeviceInfo;
typedef struct {
    u32 battery_level, flags;
    u64 buttons;
    HidAnalogStickState analog_stick_l, analog_stick_r;
    HidVector six_axis_sensor_acceleration, six_axis_sensor_angle;
    u32 attribute;
    u8 indicator, padding[3];
} HiddbgHdlsState;
typedef struct {
    HiddbgHdlsHandle handle;
    HiddbgHdlsDeviceInfo device;
    HiddbgHdlsState state;
} HiddbgHdlsStateListEntry;
typedef struct {
    s32 total_entries;
    u32 pad;
    HiddbgHdlsStateListEntry entries[16];
} HiddbgHdlsStateList;

enum Scenario {
    NOT_READY, BUFFER_ERROR, FIRST_DUMP_ERROR, NO_LEFT, NO_RIGHT,
    LEFT_ON_RAIL, RIGHT_WIRELESS, WRONG_LEFT_TYPE, WRONG_RIGHT_TYPE,
    EXTRA_AT_START, NEGATIVE_COUNT, OVER_CAPACITY, SAME_HANDLE,
    OTHER_LEFT_MODEL, OTHER_RIGHT_MODEL, ATTACH_ERROR,
    RIGHT_REMOVED, LEFT_REMOVED, LEFT_REPLACED, RIGHT_REPLACED,
    EXTRA_DURING, INTERFACE_CHANGED, DUMP_ERROR, WRITE_ERROR,
    DETACH_RETRY, RELEASE_ERROR, BUTTON_SWEEP, STOP_CHORD, INTERRUPTED_CHORD, SCENARIOS
};
typedef struct {
    enum Scenario scenario;
    unsigned work_calls, dumps, attach_calls, relay_calls, neutral_calls;
    unsigned detach_calls, releases, sleeps;
    bool session_live, output_live, last_neutral, invalidated;
    HiddbgHdlsState source;
} Simulation;
static Simulation sim;
static const u64 left_key=UINT64_C(0x10000000a);
static const u64 right_key=UINT64_C(0x20000000b);
static const u64 virtual_key=UINT64_C(0x30000000c);

static void svcSleepThread(s64 ns) {
    ++sim.sleeps;
    assert(ns>0 && sim.sleeps<10000);
}

static Result hiddbgAttachHdlsWorkBuffer(HiddbgHdlsSessionId *id, void *buffer, size_t size) {
    ++sim.work_calls;
    assert(sim.work_calls==1 && id && buffer && size>=sizeof(HiddbgHdlsStateList));
    assert(((uintptr_t)buffer & 4095u)==0 && size==4096);
    if (sim.scenario==BUFFER_ERROR) return 1;
    id->id=91;
    sim.session_live=true;
    return 0;
}

static Result hiddbgReleaseHdlsWorkBuffer(HiddbgHdlsSessionId id) {
    assert(sim.session_live && id.id==91 && !sim.output_live);
    ++sim.releases;
    sim.session_live=false;
    return sim.scenario==RELEASE_ERROR ? 2 : 0;
}

static Result hiddbgAttachHdlsVirtualDevice(HiddbgHdlsHandle *out, const HiddbgHdlsDeviceInfo *info) {
    assert(sim.session_live && !sim.output_live && out && info);
    assert(info->deviceType==2 && info->npadInterfaceType==2);
    ++sim.attach_calls;
    assert(sim.attach_calls==1);
    if (sim.scenario==ATTACH_ERROR) return 3;
    sim.output_live=true;
    out->handle=virtual_key;
    return 0;
}

static Result hiddbgSetHdlsState(HiddbgHdlsHandle h, const HiddbgHdlsState *s) {
    assert(sim.session_live && sim.output_live && h.handle==virtual_key && s);
    assert(!s->analog_stick_r.x && !s->analog_stick_r.y);
    assert(!s->attribute && !s->flags && !s->indicator);
    assert(!s->six_axis_sensor_acceleration.x && !s->six_axis_sensor_angle.z);
    sim.last_neutral=!s->buttons && !s->analog_stick_l.x && !s->analog_stick_l.y;
    if (sim.last_neutral) {
        ++sim.neutral_calls;
        return 0;
    }
    assert(!sim.invalidated);
    assert(s->battery_level==(sim.source.battery_level>4 ? 4 : sim.source.battery_level));
    assert(s->buttons==(sim.source.buttons & UINT64_C(0xF950)));
    assert(s->analog_stick_l.x==sim.source.analog_stick_l.x);
    assert(s->analog_stick_l.y==sim.source.analog_stick_l.y);
    ++sim.relay_calls;
    if (sim.scenario==WRITE_ERROR && sim.relay_calls==2) {
        sim.invalidated=true;
        return 4;
    }
    return 0;
}

static Result hiddbgDetachHdlsVirtualDevice(HiddbgHdlsHandle h) {
    assert(sim.session_live && sim.output_live && h.handle==virtual_key);
    assert(sim.last_neutral && sim.neutral_calls);
    ++sim.detach_calls;
    if (sim.scenario==DETACH_RETRY && sim.detach_calls==1) return 5;
    sim.output_live=false;
    return 0;
}

static HiddbgHdlsStateListEntry pad_entry(u64 id, u8 type, u8 iface) {
    return (HiddbgHdlsStateListEntry){.handle={id}, .device={.deviceType=type,.npadInterfaceType=iface}};
}
static Result hiddbgDumpHdlsStates(HiddbgHdlsSessionId id, HiddbgHdlsStateList *list) {
    ++sim.dumps;
    assert(sim.session_live && id.id==91 && list && sim.dumps<10000);
    *list=(HiddbgHdlsStateList){0};
    if (sim.scenario==FIRST_DUMP_ERROR) return 6;
    /* Make the two successive samples distinguishable and include HOME,
       Capture, right stick, motion and right buttons in the first sample. */
    sim.source=(HiddbgHdlsState){
        .battery_level=sim.relay_calls ? 3 : 7,
        .buttons=sim.relay_calls ? UINT64_C(0x30001) : UINT64_MAX,
        .analog_stick_l={sim.relay_calls ? 7123 : -32767, 1368},
        .analog_stick_r={17,-51}, .attribute=3, .flags=2, .indicator=9,
        .six_axis_sensor_acceleration={1,2,3}, .six_axis_sensor_angle={4,5,6}
    };
    if (sim.scenario==BUTTON_SWEEP && sim.relay_calls<64)
        sim.source.buttons=UINT64_C(1)<<sim.relay_calls;
    if (sim.scenario==STOP_CHORD || sim.scenario==INTERRUPTED_CHORD) {
        sim.source.buttons=UINT64_C(0x940);
        if (sim.scenario==INTERRUPTED_CHORD && sim.relay_calls==249)
            sim.source.buttons=UINT64_C(0x140);
    }
    HiddbgHdlsStateListEntry left=pad_entry(left_key,2,1);
    HiddbgHdlsStateListEntry right=pad_entry(right_key,1,2);
    left.state=sim.source;
    bool show_left=true, show_right=true, extra=false;
    switch (sim.scenario) {
        case NO_LEFT: show_left=false; break;
        case NO_RIGHT: show_right=false; break;
        case LEFT_ON_RAIL: left.device.npadInterfaceType=2; break;
        case RIGHT_WIRELESS: right.device.npadInterfaceType=1; break;
        case WRONG_LEFT_TYPE: left.device.deviceType=3; break;
        case WRONG_RIGHT_TYPE: right.device.deviceType=3; break;
        case EXTRA_AT_START: extra=true; break;
        case NEGATIVE_COUNT: list->total_entries=-1; return 0;
        case OVER_CAPACITY: list->total_entries=17; return 0;
        case SAME_HANDLE: right.handle=left.handle; break;
        case OTHER_LEFT_MODEL: left.device.deviceType=4; break;
        case OTHER_RIGHT_MODEL: right.device.deviceType=5; break;
        default: break;
    }
    if (sim.scenario!=STOP_CHORD && sim.scenario!=INTERRUPTED_CHORD &&
        sim.relay_calls>=(sim.scenario==BUTTON_SWEEP ? 64u : 2u)) {
        sim.invalidated=true;
        switch (sim.scenario) {
            case LEFT_REMOVED: show_left=false; break;
            case LEFT_REPLACED: left.handle.handle+=UINT64_C(1)<<32; break;
            case RIGHT_REPLACED: right.handle.handle+=UINT64_C(1)<<32; break;
            case EXTRA_DURING: extra=true; break;
            case INTERFACE_CHANGED: right.device.npadInterfaceType=1; break;
            case DUMP_ERROR: return 7;
            default: show_right=false; break;
        }
    }
    /* The virtual left appears first after attachment. It must never feed
       itself. The two physical entries also move to different indices. */
    if (sim.output_live) list->entries[list->total_entries++]=pad_entry(virtual_key,2,2);
    if (show_right) list->entries[list->total_entries++]=right;
    if (show_left) list->entries[list->total_entries++]=left;
    if (extra) list->entries[list->total_entries++]=pad_entry(77,3,1);
    return 0;
}

#define BRIDGE_HOST_TEST
#define main run_helper
#include "../bridge/helper.c"
#undef main

int main(void) {
    for (int i=0;i<SCENARIOS;i++) {
        sim=(Simulation){.scenario=(enum Scenario)i};
        ready=i!=NOT_READY;
        run_helper();
        assert(!sim.output_live && !sim.session_live);
        assert(sim.work_calls==(unsigned)(i!=NOT_READY));
        assert(sim.releases==(unsigned)(i>BUFFER_ERROR));
        assert(sim.attach_calls==(unsigned)(i>=ATTACH_ERROR));
        if (i<=ATTACH_ERROR) {
            assert(!sim.relay_calls && !sim.neutral_calls && !sim.detach_calls);
        } else {
            if (i==STOP_CHORD || i==INTERRUPTED_CHORD) {
                assert(sim.relay_calls==(i==STOP_CHORD ? 249u : 499u));
                assert(!sim.invalidated);
            } else {
                assert(sim.relay_calls==(i==BUTTON_SWEEP ? 64u : 2u) && sim.invalidated);
            }
            assert(sim.neutral_calls && sim.last_neutral);
            assert(sim.detach_calls==(i==DETACH_RETRY ? 2u : 1u));
        }
    }
    printf("PASS: %d simulated helper scenarios, left-only relay, source loss, errors and cleanup\n",SCENARIOS);
    return 0;
}
