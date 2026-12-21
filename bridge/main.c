#include <switch.h>
#include <stdio.h>
#include "../source/logic.h"
#include "check.h"
#include "log.h"

static u8 work[0x1000] __attribute__((aligned(0x1000)));
static HiddbgHdlsSessionId session;
static HiddbgHdlsHandle output;
static bool attached,interrupted;
static HiddbgHdlsStateList devices;
static Check check;
static u64 real_id;
static u64 right_id;
static bool right_stable,ambiguous;
static unsigned source_slot;
static bool use_hdls;
static const char *notice;
static Result fault;
static u64 now_ms(void) { return armGetSystemTick()/(armGetSystemTickFreq()/1000); }

static void event_hook(AppletHookType event, void *ctx) {
    (void)ctx;
    if (event==AppletHookType_OnFocusState || event==AppletHookType_OnResume ||
        event==AppletHookType_OnOperationMode) interrupted=true;
}

static Action pressed(PadState *pad) {
    static bool held=true;
    HidTouchScreenState ts={0};
    Action action=NONE;
    if (hidGetTouchScreenStates(&ts,1)) {
        if (!held && ts.count==1) action=hit_test(ts.touches[0].x,ts.touches[0].y);
        held=ts.count!=0;
    }
    u64 buttons=padGetButtonsDown(pad);
    if (buttons & HidNpadButton_X) return RESTORE;
    if (buttons & HidNpadButton_Plus) return EXIT_APP;
    return action;
}

static Result stop_output(void) {
    if (!attached) return 0;
    HiddbgHdlsState empty={.battery_level=4};
    hiddbgSetHdlsState(output,&empty);
    Result rc=hiddbgDetachHdlsVirtualDevice(output);
    if (R_SUCCEEDED(rc)) attached=false;
    return rc;
}

static Result start_output(u64 now) {
    HiddbgHdlsDeviceInfo info={.deviceType=HidDeviceType_JoyLeft2,
        .npadInterfaceType=HidNpadInterfaceType_Rail,.singleColorBody=0x28BEEDFF,
        .singleColorButtons=0x153041FF};
    Result rc=hiddbgAttachHdlsVirtualDevice(&output,&info);
    if (R_SUCCEEDED(rc)) {
        attached=true;
        check=(Check){.start=now};
    }
    return rc;
}

// Perform the final check on the handheld stream alone, without aggregating inputs.
static void read_handheld(BridgeRow *row) {
    HidNpadIdType h=HidNpadIdType_Handheld;
    HidNpadHandheldState p={0};
    if (!(hidGetNpadStyleSet(h)&HidNpadStyleTag_NpadHandheld) ||
        !hidGetNpadStatesHandheld(h,&p,1) || !(p.attributes&HidNpadAttribute_IsConnected)) return;
    u32 types=hidGetNpadDeviceType(h);
    if ((types&HidDeviceTypeBits_HandheldLeft) || (p.attributes&HidNpadAttribute_IsLeftConnected)) row->hh_mask|=1;
    if ((types&HidDeviceTypeBits_HandheldRight) || (p.attributes&HidNpadAttribute_IsRightConnected)) row->hh_mask|=2;
    row->hh_l=!!(p.buttons&HidNpadButton_L);
    row->hh_r=!!(p.buttons&HidNpadButton_R);
}

static bool player_input(unsigned slot,HiddbgHdlsState *state) {
    if (!slot || slot>8) return false;
    HidNpadIdType id=(HidNpadIdType)(slot-1);
    u32 style=hidGetNpadStyleSet(id);
    HidNpadCommonState d={0};
    if (!((style & HidNpadStyleTag_NpadJoyDual) && hidGetNpadStatesJoyDual(id,&d,1) &&
          (d.attributes&HidNpadAttribute_IsConnected) && (d.attributes&HidNpadAttribute_IsLeftConnected)) &&
        !((style & HidNpadStyleTag_NpadJoyLeft) && hidGetNpadStatesJoyLeft(id,&d,1) &&
          (d.attributes&HidNpadAttribute_IsConnected))) return false;
    state->buttons=d.buttons & LEFT_BUTTONS;
    state->analog_stick_l=d.analog_stick_l;
    return true;
}

static HiddbgHdlsStateListEntry *get_left(BridgeRow *r) {
    HiddbgHdlsStateListEntry *left=NULL;
    int count=0,rights=0;
    ambiguous=true;
    right_stable=false;
    if (devices.total_entries<0 || devices.total_entries>16) return NULL;
    r->device_count=devices.total_entries;
    for (int i=0;i<devices.total_entries;i++) {
        HiddbgHdlsStateListEntry *e=&devices.entries[i];
        if (attached && e->handle.handle==output.handle) continue;
        unsigned type=e->device.deviceType;
        if (type==HidDeviceType_JoyLeft2 || type==HidDeviceType_JoyLeft4) {
            r->lt=type; r->li=e->device.npadInterfaceType;
            left=e; count++;
        }
        if (type==HidDeviceType_JoyRight1 || type==HidDeviceType_JoyRight5) {
            rights++;
            if (!attached) right_id=e->handle.handle;
            right_stable=right_id==e->handle.handle;
            r->rt=type; r->ri=e->device.npadInterfaceType;
        }
    }
    ambiguous=count>1 || rights>1;
    return count==1 ? left : NULL;
}

static Screen screen(BridgeRow r,bool ready,u64 now) {
    static char detail[120];
    bool right=(r.hh_mask&2)!=0;
    Screen s={.title="Rail Bridge",.secondary="Stop",.timer="Stops in",
        .rail="Unchanged",.handheld=r.hh_mask==3?"Both":right?"Right":r.hh_mask?"Left":"None",
        .left=r.source?"Input found":"No input",.right=right?"On rail":"Not on rail",
        .left_detail=r.source==2?"Controller data":r.source?"Player input":"Press a direction",
        .right_detail=right?"Handheld input":"Slide fully in",
        .l_held=attached?r.hh_l:r.src_l,.r_held=r.hh_r,
        .primary=attached?"Test running":"Test handheld",.primary_enabled=ready && !attached,
        .restore_enabled=attached,.heading="Click both Joy-Cons in",
        .line1="Leave the right attached. Wake the left with a direction button.",
        .line2="This test leaves both rails on. Save & Exit writes a short diagnostic log."};
    if (fault) {
        s.heading=attached?"Tap Stop to retry":"Bridge unavailable";
        snprintf(detail,sizeof detail,"%s (0x%08lX).",notice?notice:"Controller service error",(unsigned long)fault);
        s.line1=detail;
        s.line2="Tap Save & Exit to record the error. The rail settings have not changed.";
        s.warning=true;
    } else if (attached) {
        s.seconds=now<check.start+45000?(int)((check.start+45999-now)/1000):0;
        s.left_detail=(r.hh_mask&1)?"Handheld input":"Waiting for handheld";
        s.heading=check.pass?"Handheld controls verified":
                  r.hh_mask==3?"Hold L and R together":"Checking the left input";
        s.line1=check.pass?"Both buttons reached one handheld controller. Try the stick and buttons.":
                "Keep both clicked in. Release L and R, then hold them together for two seconds.";
        s.line2="The temporary left controller stops on exit. Stay here until the test finishes.";
    } else if (ready) {
        s.heading=notice?notice:"Ready to test handheld input";
        s.line1="Tap Test handheld to send left stick and button input to a virtual left Joy-Con.";
        s.line2="Keep both clicked in. This test runs only in this app for up to 45 seconds.";
    } else if (notice) s.heading=notice;
    else if (r.hh_mask==3) {
        s.heading="Both sides already in handheld";
        s.line1="Check the shoulder buttons. No virtual controller is needed.";
    }
    return s;
}

int main(void) {
    Framebuffer fb;
    if (R_FAILED(framebufferCreate(&fb,nwindowGetDefault(),1280,720,PIXEL_FORMAT_RGBA_8888,2))) return 1;
    if (R_FAILED(framebufferMakeLinear(&fb))) { framebufferClose(&fb); return 1; }
    padConfigureInput(8,HidNpadStyleSet_NpadStandard);
    Result mode=hidSetNpadHandheldActivationMode(HidNpadHandheldActivationMode_Single);
    hidInitializeTouchScreen();
    PadState pad;
    padInitializeAny(&pad);
    padUpdate(&pad);
    AppletHookCookie hook;
    appletHook(&hook,event_hook,NULL);
    Result rc=hiddbgInitialize();
    bool service=R_SUCCEEDED(rc);
    if (service) rc=hiddbgAttachHdlsWorkBuffer(&session,work,sizeof work);
    bool session_ok=R_SUCCEEDED(rc);
    if (!session_ok || mode) {
        fault=rc?rc:mode;
        notice=!service?"Debug service unavailable":rc?"Cannot start input session":"Single rail input unavailable";
    }
    u64 previous=0;
    BridgeRow r={0};
    while (appletMainLoop()) {
        u64 now=now_ms();
        padUpdate(&pad);
        bool focus=appletGetFocusState()==AppletFocusState_InFocus;
        bool undocked=appletGetOperationMode()==AppletOperationMode_Handheld;
        Action a=focus?pressed(&pad):NONE;
        Snapshot inputs={0};
        read_pads(&inputs);
        r=(BridgeRow){.left_slot=inputs.left_player,.right_slot=inputs.right_player};
        read_handheld(&r);
        r.src_r=r.hh_r;
        HiddbgHdlsState out={.battery_level=4};
        HiddbgHdlsStateListEntry *physical=NULL;
        if (session_ok && !fault) {
            rc=hiddbgDumpHdlsStates(session,&devices);
            if (!rc) physical=get_left(&r);
            else { fault=rc; notice="Controller scan failed"; }
        }
        if (!attached) {
            source_slot=inputs.left_player;
            use_hdls=physical && source_slot>0 && source_slot<=8;
            if (use_hdls) real_id=physical->handle.handle;
        }
        if (use_hdls && physical && physical->handle.handle==real_id) {
            out.buttons=physical->state.buttons & LEFT_BUTTONS;
            out.analog_stick_l=physical->state.analog_stick_l;
            r.source=2;
        } else if (!use_hdls && player_input(source_slot,&out)) r.source=1;
        if (ambiguous) r.source=0;
        r.src_l=!!(out.buttons & HidNpadButton_L);
        bool paused=interrupted || (previous && now-previous>1000);
        previous=now; interrupted=false;
        bool ready=!fault && !paused && focus && undocked && r.source && r.hh_mask==2;
        const char *event=NULL;
        if (!attached && ready && a==PRIMARY) {
            notice=NULL; event="start";
            fault=start_output(now);
            if (fault) notice="Virtual left attachment failed";
        }
        if (attached) {
            bool transition=now<check.start+500 && right_stable && !(r.hh_mask&2);
            if (transition) out=(HiddbgHdlsState){.battery_level=4};
            bool cancel=paused || !focus || !undocked || a==RESTORE || a==EXIT_APP ||
                        now>=check.start+45000 || !r.source || (!(r.hh_mask&2) && !transition) ||
                        (r.rt && !right_stable);
            if (!cancel && !fault) {
                fault=hiddbgSetHdlsState(output,&out);
                if (fault) notice="Virtual left update failed";
                else check_buttons(&check,now,r.hh_mask==3,r.src_l,r.src_r,r.hh_l,r.hh_r);
            }
            if (cancel || fault) {
                event="stop";
                Result stop=stop_output();
                if (stop) { fault=stop; notice="Virtual left removal failed"; }
                else if (!fault) notice=check.pass?"Handheld test passed":"Test stopped";
            }
        }
        r.active=attached; r.passed=check.pass; r.error=fault;
        log_bridge(now,event,r);
        if (a==EXIT_APP && !attached) break;
        Screen u=screen(r,ready,now);
        u32 pitch;
        u32 *pixels=framebufferBegin(&fb,&pitch);
        draw_screen(pixels,pitch/sizeof(*pixels),&u);
        framebufferEnd(&fb);
    }
    appletUnhook(&hook);
    for (int i=0;i<3 && attached;i++) {
        if (i) svcSleepThread(25000000LL);
        rc=stop_output();
        if (rc) fault=rc;
    }
    if (session_ok) {
        rc=hiddbgReleaseHdlsWorkBuffer(session);
        if (rc) fault=rc;
    }
    if (service) hiddbgExit();
    r.active=attached; r.error=fault;
    log_bridge(now_ms(),"exit",r);
    save_bridge("sdmc:/switch");
    framebufferClose(&fb);
    return 0;
}
