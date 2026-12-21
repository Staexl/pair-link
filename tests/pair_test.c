/* Host-only service doubles. Build with gcc -std=gnu11 -Wall -Wextra -Werror
   tests/pair_test.c -o build/pair_test.exe */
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
    RIGHT_REMOVED, LEFT_TIMEOUT, LEFT_REJOIN, LEFT_REPLACED, RIGHT_REPLACED,
    EXTRA_DURING, INTERFACE_CHANGED, DUMP_ERROR, WRITE_ERROR,
    INVALID_COUNT_DURING, RIGHT_REMOVED_DURING_GRACE, LEFT_TYPE_CHANGED,
    DETACH_RETRY, RELEASE_ERROR, BUTTON_SWEEP, STOP_CHORD, INTERRUPTED_CHORD,
    VIRTUAL_MISSING, DETACH_FAILED, LONG_WIRELESS, REPEATED_HANDOFF,
    CONTACT_BOUNCE, REPLACED_DURING_WAIT, SECOND_ATTACH_ERROR,
    WAIT_NO_LEFT, WAIT_EXTRA, WAIT_BAD_COUNT, WAIT_DUMP_ERROR,
    WAIT_STOP, WAIT_INTERRUPTED_STOP, WAIT_STOP_BOUNCE,
    SLEEP_BOTH, SLEEP_WIRELESS, SLEEP_BOUNCE, SLEEP_STOP_RESET,
    WAIT_SCAN_RECOVERS, SLEEP_REPEAT, WAKE_REMOVED_OUTPUT, SCENARIOS
};
typedef struct {
    enum Scenario scenario;
    unsigned work_calls, dumps, attach_calls, relay_calls, neutral_calls;
    unsigned detach_calls, releases, sleeps, missing, active_samples;
    unsigned wait_samples, total_wait, stable, stable_start_ms, time_ms, idle_polls;
    u64 virtual_key, right_key, left_key, candidate, candidate_left;
    bool idle, failed_scan;
    bool session_live, output_live, last_neutral, invalidated, in_grace, sampled_active;
    HiddbgHdlsState source;
} Simulation;
static Simulation sim;
static const u64 left_key=UINT64_C(0x10000000a);
static const u64 right_key=UINT64_C(0x20000000b);

static unsigned expected_attaches(enum Scenario c) {
    switch (c) {
        case INTERFACE_CHANGED: case LONG_WIRELESS: case CONTACT_BOUNCE:
        case LEFT_TIMEOUT: case RIGHT_REMOVED_DURING_GRACE:
        case SLEEP_BOTH: case SLEEP_WIRELESS: case SLEEP_BOUNCE:
        case WAIT_SCAN_RECOVERS: case WAKE_REMOVED_OUTPUT:
        case REPLACED_DURING_WAIT: case SECOND_ATTACH_ERROR: return 2;
        case REPEATED_HANDOFF: return 4;
        case SLEEP_REPEAT: return 101;
        default: return c>=ATTACH_ERROR ? 1 : 0;
    }
}

static void svcSleepThread(s64 ns) {
    ++sim.sleeps;
    assert(ns>0 && sim.sleeps<10000);
    if (ns==25000000LL) {
        assert(sim.detach_calls && sim.last_neutral);
    } else if (sim.failed_scan) {
        assert(ns==250000000LL && !sim.output_live && sim.last_neutral);
        ++sim.idle_polls;
    } else if (sim.scenario==WAKE_REMOVED_OUTPUT && sim.attach_calls==1 && sim.wait_samples==1) {
        // The confirmation scan happened inside the retiring active frame.
        assert(ns==8000000LL && !sim.output_live && sim.last_neutral);
    } else if (sim.sampled_active) {
        assert(ns==8000000LL && (!sim.invalidated || !sim.output_live));
    } else if (sim.idle) {
        assert(ns==250000000LL && !sim.output_live && sim.last_neutral);
        ++sim.idle_polls;
    } else {
        assert(ns==40000000LL);
    }
    sim.time_ms+=(unsigned)(ns/1000000);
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
    assert(sim.session_live && id.id==91);
    assert(!sim.output_live || (sim.scenario==DETACH_FAILED && sim.last_neutral));
    ++sim.releases;
    sim.session_live=false;
    return sim.scenario==RELEASE_ERROR ? 2 : 0;
}

static Result hiddbgAttachHdlsVirtualDevice(HiddbgHdlsHandle *out, const HiddbgHdlsDeviceInfo *info) {
    assert(sim.session_live && !sim.output_live && out && info);
    assert(info->deviceType==1 && info->npadInterfaceType==1);
    ++sim.attach_calls;
    assert(sim.attach_calls<=expected_attaches(sim.scenario));
    if (sim.attach_calls>1) {
        assert(sim.stable==11 && sim.time_ms-sim.stable_start_ms>=400);
        unsigned retries=sim.scenario==WAKE_REMOVED_OUTPUT?2:0;
        assert(sim.detach_calls==sim.attach_calls-1+retries && sim.last_neutral);
        sim.right_key=sim.candidate;
        sim.left_key=sim.candidate_left;
    }
    if (sim.scenario==ATTACH_ERROR ||
        (sim.scenario==SECOND_ATTACH_ERROR && sim.attach_calls==2)) return 3;
    sim.output_live=true;
    sim.invalidated=sim.last_neutral=false;
    sim.active_samples=sim.wait_samples=sim.stable=0;
    sim.virtual_key=UINT64_C(0x30000000c)+((u64)sim.attach_calls<<32);
    out->handle=sim.virtual_key;
    return 0;
}

static Result hiddbgSetHdlsState(HiddbgHdlsHandle h, const HiddbgHdlsState *s) {
    assert(sim.session_live && sim.output_live && h.handle==sim.virtual_key && s);
    assert(!s->analog_stick_l.x && !s->analog_stick_l.y);
    assert(!s->attribute && !s->flags && !s->indicator);
    assert(!s->six_axis_sensor_acceleration.x && !s->six_axis_sensor_angle.z);
    sim.last_neutral=!s->buttons && !s->analog_stick_r.x && !s->analog_stick_r.y;
    if (sim.last_neutral) {
        ++sim.neutral_calls;
        return 0;
    }
    assert(!(sim.scenario==VIRTUAL_MISSING && sim.invalidated));
    assert(!sim.invalidated && !sim.in_grace);
    assert(s->battery_level==(sim.source.battery_level>4 ? 4 : sim.source.battery_level));
    assert(s->buttons==(sim.source.buttons & UINT64_C(0x6AF)));
    assert(s->analog_stick_r.x==sim.source.analog_stick_r.x);
    assert(s->analog_stick_r.y==sim.source.analog_stick_r.y);
    ++sim.relay_calls;
    ++sim.active_samples;
    if (sim.scenario==WRITE_ERROR && sim.relay_calls==2) {
        sim.invalidated=true;
        return 4;
    }
    return 0;
}

static Result hiddbgDetachHdlsVirtualDevice(HiddbgHdlsHandle h) {
    assert(sim.session_live && sim.output_live && h.handle==sim.virtual_key);
    assert(sim.last_neutral && sim.neutral_calls);
    if (sim.attach_calls==1 && sim.scenario==LEFT_TIMEOUT)
        assert(sim.missing==1000 && sim.neutral_calls>=1000);
    if (sim.attach_calls==1 && sim.scenario==RIGHT_REMOVED_DURING_GRACE)
        assert(sim.missing==5);
    ++sim.detach_calls;
    if (sim.scenario==WAKE_REMOVED_OUTPUT && sim.attach_calls==1) {
        // The service has removed our controller before our detach call.
        if (sim.detach_calls==3) sim.output_live=false;
        return 5;
    }
    if ((sim.scenario==DETACH_RETRY && sim.detach_calls==1) || sim.scenario==DETACH_FAILED)
        return 5;
    sim.output_live=false;
    return 0;
}

static HiddbgHdlsStateListEntry pad_entry(u64 id, u8 type, u8 iface) {
    return (HiddbgHdlsStateListEntry){.handle={id}, .device={.deviceType=type,.npadInterfaceType=iface}};
}

/* The wait phase contains real devices only. Measure uninterrupted validity
   independently of the worker, including handle changes with no empty frame. */
static Result paused_sample(HiddbgHdlsStateList *list) {
    assert(sim.last_neutral && !sim.output_live);
    unsigned n=++sim.wait_samples;
    ++sim.total_wait;
    bool rail=false, wireless=false, hold=false, missing_left=false;
    u64 handle=right_key+((u64)sim.attach_calls<<32);
    HiddbgHdlsStateListEntry l=pad_entry(left_key,2,1);
    if (sim.attach_calls<expected_attaches(sim.scenario)) {
        switch (sim.scenario) {
            case SLEEP_REPEAT:
                missing_left=n<=48;
                rail=n>40 || sim.attach_calls%2;
                l.handle.handle+=(u64)sim.attach_calls<<32;
                break;
            case WAKE_REMOVED_OUTPUT:
                // The first poll confirms the old handle is gone.
                missing_left=n<=5;
                rail=n>5;
                break;
            case LEFT_TIMEOUT:
                // The same right remains on its rail for a minute after the
                // helper stops the neutral eight-second grace period.
                handle=right_key;
                rail=true;
                missing_left=n<=240;
                l.handle.handle+=UINT64_C(1)<<32;
                break;
            case RIGHT_REMOVED_DURING_GRACE:
                missing_left=n<=240;
                rail=!missing_left;
                break;
            case SLEEP_BOTH:
                // Fifteen minutes with neither side, then right wakes first.
                rail=n>3600;
                missing_left=n<=3640;
                l.handle.handle+=UINT64_C(2)<<32;
                break;
            case SLEEP_WIRELESS:
                // Only a wireless right, then both wireless for two seconds.
                // A virtual right must stay absent until the real one docks.
                missing_left=n<=240;
                wireless=n<=290;
                rail=!wireless;
                break;
            case SLEEP_BOUNCE:
                // Losing the left just before reattachment cancels settling.
                rail=true;
                missing_left=n>10 && n<=250;
                break;
            case WAIT_SCAN_RECOVERS:
                // Two interrupted settling periods with 19 failed scans
                // apiece. A good sample should reset consecutive failures.
                if ((n>10 && n<=29) || (n>39 && n<=58)) {
                    sim.stable=0;
                    sim.failed_scan=true;
                    return 10;
                }
                rail=true;
                break;
            case LONG_WIRELESS:
                wireless=n<=1500; // 60 seconds of normal wireless use.
                rail=!wireless;
                break;
            case INTERFACE_CHANGED:
                wireless=n<=5;
                rail=!wireless;
                break;
            case CONTACT_BOUNCE:
                // Ten good frames, a gap, ten more, a wireless frame, then stable.
                rail=n!=11 && n!=22;
                wireless=n==22;
                break;
            case REPLACED_DURING_WAIT:
                rail=true;
                if (n<=10) handle+=UINT64_C(100)<<32;
                if (n<=20) l.handle.handle+=UINT64_C(200)<<32;
                break;
            default:
                rail=n>4;
                break;
        }
    } else {
        switch (sim.scenario) {
            case WAIT_NO_LEFT:
                missing_left=n<=240;
                hold=!missing_left;
                break;
            case SLEEP_STOP_RESET:
                missing_left=n>49 && n<=289;
                hold=!missing_left;
                break;
            case WAIT_DUMP_ERROR: sim.failed_scan=true; return 10;
            case WAIT_BAD_COUNT: list->total_entries=17; return 0;
            case WAIT_EXTRA:
                list->entries[list->total_entries++]=pad_entry(77,3,1);
                rail=true;
                break;
            case WAIT_STOP: hold=true; rail=true; break;
            case WAIT_INTERRUPTED_STOP: hold=n!=50; break;
            case WAIT_STOP_BOUNCE:
                hold=true; rail=n%10!=0; wireless=!rail;
                break;
            default: hold=true; break;
        }
    }
    if (hold) l.state.buttons=UINT64_C(0x940);
    if (!missing_left) list->entries[list->total_entries++]=l;
    if (rail || wireless) list->entries[list->total_entries++]=pad_entry(handle,1,rail?2:1);
    if (missing_left) {
        sim.stable=0;
        sim.idle=true;
        return 0;
    }
    if (!rail || sim.candidate!=handle || sim.candidate_left!=l.handle.handle) sim.stable=0;
    if (rail) {
        if (!sim.stable) sim.stable_start_ms=sim.time_ms;
        sim.candidate=handle;
        sim.candidate_left=l.handle.handle;
        ++sim.stable;
    }
    return 0;
}

static Result hiddbgDumpHdlsStates(HiddbgHdlsSessionId id, HiddbgHdlsStateList *list) {
    ++sim.dumps;
    assert(sim.session_live && id.id==91 && list && sim.dumps<10000);
    sim.sampled_active=sim.output_live;
    sim.idle=sim.failed_scan=false;
    *list=(HiddbgHdlsStateList){0};
    if (sim.scenario==FIRST_DUMP_ERROR) return 6;
    if (sim.in_grace) assert(sim.last_neutral);
    sim.in_grace=false;
    if (sim.attach_calls && !sim.output_live) return paused_sample(list);
    assert(!sim.invalidated);
    /* Make the two successive samples distinguishable and include HOME,
       Capture, left stick, motion and left buttons in the first sample. */
    sim.source=(HiddbgHdlsState){
        .battery_level=sim.relay_calls ? 3 : 7,
        .buttons=sim.relay_calls ? UINT64_C(0x30001) : UINT64_MAX,
        .analog_stick_r={sim.relay_calls ? 7123 : -32767, 1368},
        .analog_stick_l={17,-51}, .attribute=3, .flags=2, .indicator=9,
        .six_axis_sensor_acceleration={1,2,3}, .six_axis_sensor_angle={4,5,6}
    };
    if (sim.scenario==BUTTON_SWEEP && sim.relay_calls<64)
        sim.source.buttons=UINT64_C(1)<<sim.relay_calls;
    HiddbgHdlsStateListEntry left=pad_entry(sim.left_key,2,1);
    HiddbgHdlsStateListEntry right=pad_entry(sim.right_key,1,2);
    right.state=sim.source;
    if (sim.scenario==STOP_CHORD || sim.scenario==INTERRUPTED_CHORD) {
        left.state.buttons=UINT64_C(0x940);
        if (sim.scenario==INTERRUPTED_CHORD && sim.relay_calls==249)
            left.state.buttons=UINT64_C(0x140);
    }
    bool show_left=true, show_right=true, show_virtual=sim.output_live, extra=false;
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
    /* Losing left while running requires immediate neutral state. Permit
       two 999-frame gaps with a new left handle after each, proving the
       grace counter resets when the player reconnects. */
    bool grace=sim.scenario==LEFT_TIMEOUT || sim.scenario==LEFT_REJOIN ||
               sim.scenario==RIGHT_REMOVED_DURING_GRACE;
    if (grace && sim.attach_calls==1 && sim.relay_calls>=2 && sim.relay_calls<=3 &&
        (sim.scenario!=LEFT_REJOIN || sim.missing<(sim.relay_calls-1)*999)) {
        show_left=false;
        sim.in_grace=true;
        ++sim.missing;
        if (sim.scenario==LEFT_TIMEOUT) assert(sim.missing<=1000);
        if (sim.scenario==RIGHT_REMOVED_DURING_GRACE && sim.missing==5) {
            sim.invalidated=true;
            show_right=false;
        }
    } else if ((sim.scenario==LEFT_REJOIN && sim.relay_calls>=2 && sim.relay_calls<=3) ||
               (sim.scenario==LEFT_REPLACED && sim.relay_calls==2)) {
        left.handle.handle+=(u64)sim.relay_calls<<32;
    } else if (sim.scenario!=STOP_CHORD && sim.scenario!=INTERRUPTED_CHORD &&
               sim.active_samples>=(sim.scenario==BUTTON_SWEEP ? 64u : 2u)) {
        sim.invalidated=true;
        switch (sim.scenario) {
            case SLEEP_BOTH:
                if (sim.attach_calls==1) show_left=false;
                show_right=false;
                break;
            case SLEEP_WIRELESS:
                if (sim.attach_calls==1) show_left=false;
                right.device.npadInterfaceType=1;
                break;
            case RIGHT_REPLACED: right.handle.handle+=UINT64_C(1)<<32; break;
            case EXTRA_DURING: extra=true; break;
            case INTERFACE_CHANGED:
                right.device.npadInterfaceType=1;
                right.handle.handle+=UINT64_C(1)<<32;
                break;
            case DUMP_ERROR: sim.failed_scan=true; return 7;
            case WAKE_REMOVED_OUTPUT:
                if (sim.attach_calls==1) show_virtual=false;
                else show_right=false;
                break;
            case VIRTUAL_MISSING: show_virtual=false; break;
            case INVALID_COUNT_DURING: list->total_entries=17; return 0;
            case LEFT_TYPE_CHANGED: left.device.deviceType=3; break;
            default: show_right=false; break;
        }
    }
    /* The virtual right appears first after attachment. It must never feed
       itself. The two physical entries also move to different indices. */
    if (show_virtual) list->entries[list->total_entries++]=pad_entry(sim.virtual_key,1,1);
    if (show_right) list->entries[list->total_entries++]=right;
    if (show_left) list->entries[list->total_entries++]=left;
    if (extra) list->entries[list->total_entries++]=pad_entry(77,3,1);
    return 0;
}

#define BRIDGE_HOST_TEST
#define main run_helper
#include "../bridge/pair_helper.c"
#undef main

int main(void) {
    for (int i=0;i<SCENARIOS;i++) {
        sim=(Simulation){.scenario=(enum Scenario)i,.right_key=right_key,.left_key=left_key};
        ready=i!=NOT_READY;
        run_helper();
        assert(sim.output_live==(i==DETACH_FAILED) && !sim.session_live);
        assert(sim.work_calls==(unsigned)(i!=NOT_READY));
        assert(sim.releases==(unsigned)(i>BUFFER_ERROR));
        assert(sim.attach_calls==expected_attaches(sim.scenario));
        if (i<=ATTACH_ERROR) {
            assert(!sim.relay_calls && !sim.neutral_calls && !sim.detach_calls);
        } else {
            if (i==STOP_CHORD || i==INTERRUPTED_CHORD) {
                assert(sim.relay_calls==(i==STOP_CHORD ? 249u : 499u));
                assert(!sim.invalidated);
            } else if (i==LEFT_TIMEOUT) {
                assert(sim.relay_calls==4 && sim.missing==1000 && sim.last_neutral);
            } else if (i==LEFT_REJOIN) {
                assert(sim.relay_calls==4 && sim.missing==1998 && sim.invalidated);
            } else if (i==LEFT_REPLACED) {
                assert(sim.relay_calls==3 && sim.invalidated);
            } else if (i==RIGHT_REMOVED_DURING_GRACE) {
                assert(sim.relay_calls==4 && sim.missing==5 && sim.invalidated);
            } else {
                unsigned cycles=sim.attach_calls-(i==SECOND_ATTACH_ERROR);
                assert(sim.relay_calls==(i==BUTTON_SWEEP ? 64u : 2u*cycles) && sim.invalidated);
            }
            assert(sim.neutral_calls && sim.last_neutral);
            unsigned detaches=sim.attach_calls-(i==SECOND_ATTACH_ERROR)+(i==DETACH_RETRY);
            if (i==WAKE_REMOVED_OUTPUT) detaches+=2;
            assert(sim.detach_calls==(i==DETACH_FAILED ? 3u : detaches));
            switch (i) {
                case WAIT_STOP: case WAIT_STOP_BOUNCE: case RIGHT_REMOVED:
                case VIRTUAL_MISSING: case RIGHT_REPLACED: case WRITE_ERROR:
                    assert(sim.wait_samples==50); break;
                case DUMP_ERROR:
                    assert(sim.wait_samples==50 && sim.idle_polls==1); break;
                case WAIT_INTERRUPTED_STOP: assert(sim.wait_samples==100); break;
                case WAIT_NO_LEFT:
                    assert(sim.idle_polls==240 && sim.wait_samples==240+50); break;
                case SLEEP_STOP_RESET:
                    assert(sim.idle_polls==240 && sim.wait_samples==49+240+50); break;
                case LEFT_TIMEOUT: case RIGHT_REMOVED_DURING_GRACE:
                    assert(sim.idle_polls==240 && sim.total_wait==240+11+50); break;
                case SLEEP_BOTH:
                    assert(sim.idle_polls==3640 && sim.total_wait==3640+11+50); break;
                case SLEEP_WIRELESS:
                    assert(sim.idle_polls==240 && sim.total_wait==240+50+11+50); break;
                case SLEEP_BOUNCE:
                    assert(sim.idle_polls==240 && sim.total_wait==10+240+11+50); break;
                case WAIT_DUMP_ERROR:
                    assert(sim.wait_samples==20 && sim.idle_polls==19); break;
                case WAIT_SCAN_RECOVERS:
                    assert(sim.total_wait==58+11+50 && sim.idle_polls==38); break;
                case SLEEP_REPEAT:
                    assert(sim.total_wait==100*(48+11)+50 && sim.idle_polls==4800); break;
                case WAKE_REMOVED_OUTPUT:
                    assert(sim.total_wait==5+11+50 && sim.idle_polls==4); break;
                case WAIT_BAD_COUNT: case WAIT_EXTRA:
                    assert(sim.wait_samples==1); break;
                case LONG_WIRELESS: assert(sim.total_wait==1511+50); break;
                case REPEATED_HANDOFF: assert(sim.total_wait==3*15+50); break;
                case CONTACT_BOUNCE: assert(sim.total_wait==33+50); break;
                case REPLACED_DURING_WAIT: assert(sim.total_wait==31+50); break;
                case SECOND_ATTACH_ERROR: assert(sim.total_wait==15); break;
                case INTERFACE_CHANGED: assert(sim.total_wait==16+50); break;
                case EXTRA_DURING: case INVALID_COUNT_DURING: case LEFT_TYPE_CHANGED:
                case STOP_CHORD: case INTERRUPTED_CHORD: case DETACH_FAILED:
                    assert(!sim.total_wait); break;
                default: break;
            }
        }
    }
    printf("PASS: %d Pair Link simulations, relay, handoff, standby, wake, bounce, stop and cleanup\n",SCENARIOS);
    return 0;
}
