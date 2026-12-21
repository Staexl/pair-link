// Pair Link keeps the original wireless left on its player slot. Only the
// right rail's real buttons and stick are sent to the virtual right side.
#ifndef BRIDGE_HOST_TEST
#include <switch.h>
#endif
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

static bool ready;
#ifndef BRIDGE_HOST_TEST
u32 __nx_applet_type=AppletType_None;
void __libnx_initheap(void) {
    static u8 heap[0x14000] __attribute__((aligned(16)));
    extern void *fake_heap_start,*fake_heap_end;
    fake_heap_start=heap;
    fake_heap_end=heap+sizeof heap;
}
void __appInit(void) {
    if (R_FAILED(smInitialize())) return;
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            hosversionSet(MAKEHOSVERSION(fw.major,fw.minor,fw.micro));
        setsysExit();
    }
    if (hosversionAtLeast(9,0,0) && R_SUCCEEDED(hiddbgInitialize())) ready=true;
    smExit();
}
void __appExit(void) {
    if (ready) hiddbgExit();
}
#endif

static unsigned char work[0x1000] __attribute__((aligned(0x1000)));
static HiddbgHdlsStateList pads;
static HiddbgHdlsSessionId session;
static HiddbgHdlsHandle output;
enum { ACTIVE_MS=8, WAIT_MS=40, IDLE_MS=250, SETTLE_MS=400, STOP_MS=2000,
       LEFT_GRACE_MS=8000, MAX_READ_ERRORS=20 };

typedef struct {
    const HiddbgHdlsState *left,*rail;
    uint64_t left_id,right_id;
    bool wireless_right,own,read_error;
} Inputs;

// A detached right may disappear before it returns by Bluetooth. The
// virtual right is also Bluetooth, so exclude our own handle first.
static bool scan(Inputs *s,bool active) {
    *s=(Inputs){0};
    if (R_FAILED(hiddbgDumpHdlsStates(session,&pads))) {
        s->read_error=true;
        return false;
    }
    if (pads.total_entries<0 || pads.total_entries>(active?3:2)) return false;
    for (int i=0;i<pads.total_entries;i++) {
        const HiddbgHdlsStateListEntry *e=&pads.entries[i];
        if (active && e->handle.handle==output.handle) {
            if (s->own) return false;
            s->own=true;
        } else if (!s->left && e->device.deviceType==HidDeviceType_JoyLeft2 &&
                   e->device.npadInterfaceType==HidNpadInterfaceType_Bluetooth) {
            s->left=&e->state;
            s->left_id=e->handle.handle;
        } else if (!s->rail && !s->wireless_right && e->device.deviceType==HidDeviceType_JoyRight1) {
            if (e->device.npadInterfaceType==HidNpadInterfaceType_Rail) s->rail=&e->state;
            else if (e->device.npadInterfaceType==HidNpadInterfaceType_Bluetooth) s->wireless_right=true;
            else return false;
            s->right_id=e->handle.handle;
        } else return false;
    }
    return !s->left || (!s->rail && !s->wireless_right) || s->left_id!=s->right_id;
}

static bool attach(void) {
    HiddbgHdlsDeviceInfo info={.deviceType=HidDeviceType_JoyRight1,
        .npadInterfaceType=HidNpadInterfaceType_Bluetooth,.singleColorBody=0xFF6457FF,
        .singleColorButtons=0x331015FF};
    return R_SUCCEEDED(hiddbgAttachHdlsVirtualDevice(&output,&info));
}

static bool detach(void) {
    HiddbgHdlsState neutral={.battery_level=4};
    for (int i=0;i<3;i++) {
        hiddbgSetHdlsState(output,&neutral);
        if (R_SUCCEEDED(hiddbgDetachHdlsVirtualDevice(output))) return true;
        if (i<2) svcSleepThread(25000000LL);
    }
    return false;
}

static void relay(void) {
    Inputs s;
    if (!scan(&s,false) || !s.left || !s.rail || !attach()) return;
    uint64_t pinned=s.right_id, candidate_l=0,candidate_r=0;
    bool active=true,seen_output=false,settling=false;
    const uint64_t chord=HidNpadButton_Minus|HidNpadButton_ZL|HidNpadButton_L;
    unsigned stopping=0,missing=0,stable=0,read_errors=0;
    for (;;) {
        if (!scan(&s,active)) {
            // Retry short service interruptions at wake, but never reinterpret
            // an unexpected third controller or a malformed inventory.
            if (!s.read_error) break;
            if (active && !detach()) return;
            active=seen_output=settling=false;
            stopping=missing=0;
            if (++read_errors>=MAX_READ_ERRORS) break;
            svcSleepThread((int64_t)IDLE_MS*1000000);
            continue;
        }
        read_errors=0;
        const unsigned step=active ? ACTIVE_MS : s.left ? WAIT_MS : IDLE_MS;
        stopping=s.left && (s.left->buttons&chord)==chord ? stopping+step : 0;
        missing=active && !s.left ? missing+step : 0;
        if (stopping>=STOP_MS) break;

        if (active) {
            // Sleep can remove both sides or change their handles. Retire
            // the old output before looking for a stable pair again.
            bool vanished=seen_output && !s.own;
            bool standby=vanished || !s.rail || s.right_id!=pinned || missing>=LEFT_GRACE_MS;
            if (!standby) {
                seen_output=s.own;
                HiddbgHdlsState state={.battery_level=4};
                if (s.left) {
                    state.buttons=s.rail->buttons & UINT64_C(0x6AF);
                    state.analog_stick_r=s.rail->analog_stick_r;
                    state.battery_level=s.rail->battery_level<=4 ? s.rail->battery_level : 4;
                }
                standby=R_FAILED(hiddbgSetHdlsState(output,&state));
            }
            if (standby) {
                if (!detach()) {
                    // The OS may already have removed the virtual controller.
                    // Require a second clean inventory before abandoning its handle.
                    Inputs check;
                    if (!vanished || !scan(&check,true) || check.own) return;
                }
                active=seen_output=settling=false;
            }
        } else if (s.rail && s.left && !stopping) {
            // The reinserted right normally has a new handle. Require
            // consecutive observations of the same two inputs before reuse.
            if (!settling || s.left_id!=candidate_l || s.right_id!=candidate_r) {
                candidate_l=s.left_id;
                candidate_r=s.right_id;
                settling=true;
                stable=0;
            } else if ((stable+=WAIT_MS)>=SETTLE_MS) {
                if (!attach()) return;
                pinned=candidate_r;
                seen_output=settling=false;
                active=true;
            }
        } else settling=false;
        svcSleepThread((int64_t)step*1000000);
    }
    if (active) detach();
}

int main(void) {
    if (!ready || R_FAILED(hiddbgAttachHdlsWorkBuffer(&session,work,sizeof work))) return 0;
    relay();
    hiddbgReleaseHdlsWorkBuffer(session);
    return 0;
}
