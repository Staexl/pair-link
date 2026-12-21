// Manual session only. No boot flag, filesystem, network or controller settings.
#ifndef BRIDGE_HOST_TEST
#include <switch.h>
#endif
#include "check.h"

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
static uint64_t left_id,right_id;

// HDLS uses NpadInterfaceType, unlike hid:sys command 808. Match the
// exact pair observed with the tablet undocked. Never feed back the output.
static const HiddbgHdlsState *read_pair(bool running) {
    if (R_FAILED(hiddbgDumpHdlsStates(session,&pads))) return NULL;
    if (pads.total_entries<2 || pads.total_entries>3) return NULL;
    const HiddbgHdlsStateListEntry *left=NULL,*right=NULL;
    for (int i=0;i<pads.total_entries;i++) {
        const HiddbgHdlsStateListEntry *e=&pads.entries[i];
        if (running && e->handle.handle==output.handle) continue;
        if (!left && e->device.deviceType==HidDeviceType_JoyLeft2 &&
            e->device.npadInterfaceType==HidNpadInterfaceType_Bluetooth) left=e;
        else if (!right && e->device.deviceType==HidDeviceType_JoyRight1 &&
                 e->device.npadInterfaceType==HidNpadInterfaceType_Rail) right=e;
        else return NULL;
    }
    if (!left || !right || left->handle.handle==right->handle.handle) return NULL;
    if (!running) {
        left_id=left->handle.handle;
        right_id=right->handle.handle;
    }
    if (left->handle.handle!=left_id || right->handle.handle!=right_id) return NULL;
    return &left->state;
}

static void relay(void) {
    if (!read_pair(false)) return;
    HiddbgHdlsDeviceInfo info={.deviceType=HidDeviceType_JoyLeft2,
        .npadInterfaceType=HidNpadInterfaceType_Rail,.singleColorBody=0x28BEEDFF,
        .singleColorButtons=0x153041FF};
    if (R_FAILED(hiddbgAttachHdlsVirtualDevice(&output,&info))) return;
    unsigned stopping=0;
    const uint64_t stop_keys=HidNpadButton_Minus|HidNpadButton_L|HidNpadButton_ZL;
    for (;;) {
        const HiddbgHdlsState *left=read_pair(true);
        if (!left) break;
        stopping=(left->buttons&stop_keys)==stop_keys ? stopping+1 : 0;
        if (stopping>=250) break;
        HiddbgHdlsState state={.battery_level=left->battery_level<=4?left->battery_level:4,
            .buttons=left->buttons & LEFT_BUTTONS,.analog_stick_l=left->analog_stick_l};
        if (R_FAILED(hiddbgSetHdlsState(output,&state))) break;
        svcSleepThread(8000000LL);
    }
    HiddbgHdlsState neutral={.battery_level=4};
    for (int retry=0;retry<3;retry++) {
        hiddbgSetHdlsState(output,&neutral);
        if (R_SUCCEEDED(hiddbgDetachHdlsVirtualDevice(output))) break;
        svcSleepThread(25000000LL);
    }
}

int main(void) {
    if (!ready || R_FAILED(hiddbgAttachHdlsWorkBuffer(&session,work,sizeof work))) return 0;
    relay();
    hiddbgReleaseHdlsWorkBuffer(session);
    return 0;
}
