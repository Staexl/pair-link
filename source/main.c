#include <switch.h>
#include "logic.h"
#include "trace.h"

static Result service_rc;
static const Result mismatch = MAKERESULT(Module_Libnx, LibnxError_BadInput);

uint32_t set_rails(bool enabled) {
    if (R_FAILED(service_rc)) return service_rc;
    Result rc = hidsysSetJoyConRailEnabled(enabled);
    if (R_FAILED(rc)) return rc;
    bool state = !enabled;
    rc = hidsysIsJoyConRailEnabled(&state);
    if (R_FAILED(rc)) return rc;
    return state == enabled ? 0 : mismatch;
}

uint32_t enable_handheld(void) {
    if (R_FAILED(service_rc)) return service_rc;
    Result rc = hidsysEnableHandheldHids();
    if (R_FAILED(rc)) return rc;
    bool state = false;
    rc = hidsysIsHandheldHidsEnabled(&state);
    return R_FAILED(rc) ? rc : (state ? 0 : mismatch);
}

static uint64_t ms(void) {
    return armGetSystemTick() / (armGetSystemTickFreq()/1000);
}

static void read_service(Snapshot *s) {
    s->error = service_rc;
    s->rails = s->handheld = UNKNOWN;
    s->physical_left=s->physical_right=UNCERTAIN;
    s->scan_error=service_rc;
    if (R_FAILED(service_rc)) return;
    scan_physical(s);
    bool flag = false;
    s->error = hidsysIsJoyConRailEnabled(&flag);
    if (!s->error) s->rails = flag ? ON : OFF;
    if (hosversionAtLeast(10,0,0) && R_SUCCEEDED(hidsysIsHandheldHidsEnabled(&flag)))
        s->handheld = flag ? ON : OFF;
}

static void on_applet_event(AppletHookType hook, void *context) {
    if (hook==AppletHookType_OnResume || hook==AppletHookType_OnFocusState ||
        hook==AppletHookType_OnOperationMode)
        *(bool *)context=true;
}

static Action input_action(PadState *pad) {
    static bool held = true;
    HidTouchScreenState ts = {0};
    Action a = NONE;
    if (hidGetTouchScreenStates(&ts, 1)) {
        if (ts.count == 1 && !held) a = hit_test(ts.touches[0].x,ts.touches[0].y);
        held = ts.count > 0;
    }
    u64 down = padGetButtonsDown(pad);
    if (down & HidNpadButton_X) return RESTORE;
    if (down & HidNpadButton_Plus) return EXIT_APP;
    return a;
}

int main(void) {
    Framebuffer fb;
    if (R_FAILED(framebufferCreate(&fb, nwindowGetDefault(), 1280,720,PIXEL_FORMAT_RGBA_8888,2))) return 1;
    if (R_FAILED(framebufferMakeLinear(&fb))) {
        framebufferClose(&fb);
        return 1;
    }
    padConfigureInput(8,HidNpadStyleSet_NpadStandard);
    hidSetNpadHandheldActivationMode(HidNpadHandheldActivationMode_Single);
    hidInitializeTouchScreen();
    PadState pad;
    padInitializeAny(&pad);
    padUpdate(&pad);
    service_rc = hidsysInitialize();
    if (appletGetAppletType()==AppletType_Application)
        appletSetFocusHandlingMode(AppletFocusHandlingMode_SuspendHomeSleepNotify);
    bool interrupted=false;
    AppletHookCookie hook;
    appletHook(&hook,on_applet_event,&interrupted);
    Trial t = {0};
    Snapshot s = {0};
    uint64_t next_poll = 0, previous = 0;
    while (appletMainLoop()) {
        uint64_t now = ms();
        padUpdate(&pad);
        s.focused=appletGetFocusState()==AppletFocusState_InFocus;
        s.undocked=appletGetOperationMode()==AppletOperationMode_Handheld;
        read_pads(&s);
        Action action = input_action(&pad);
        if (now >= next_poll || action != NONE) {
            read_service(&s);
            next_poll = now + 200;
        }
        bool paused=interrupted || (previous && now-previous>1500);
        interrupted=false;
        previous=now;
        if (paused && t.trial) s.focused=false;
        if (!s.focused) action = NONE;
        trace_record(now, action==PRIMARY?"test-button":action==RESTORE?"restore":
                     action==EXIT_APP?"exit":paused?"interruption":NULL, &s,&t);
        bool before = t.trial, already_warned = t.pending_restore;
        update_trial(&t,s,now,action);
        if (before != t.trial || action != NONE || already_warned!=t.pending_restore) {
            read_service(&s);
            read_pads(&s);
            trace_record(now,"readback",&s,&t);
        }
        if (action == EXIT_APP && (!t.pending_restore || already_warned)) break;
        Screen u = describe(&t,s,now);
        u32 pitch;
        u32 *pixels = framebufferBegin(&fb,&pitch);
        draw_screen(pixels,pitch / sizeof(*pixels),&u);
        framebufferEnd(&fb);
    }
    appletUnhook(&hook);
    for (int i=0; i<3 && (t.trial || t.pending_restore); i++) {
        if (i) svcSleepThread(150000000LL);
        update_trial(&t,s,ms(),EXIT_APP);
        read_service(&s);
        trace_record(ms(),"cleanup",&s,&t);
    }
    trace_record(ms(),"end",&s,&t);
    trace_save("sdmc:/switch");
    if (R_SUCCEEDED(service_rc)) hidsysExit();
    framebufferClose(&fb);
    return 0;
}
