#include <switch.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include "../source/logic.h"

typedef struct {
    Result mode_rc, launch_rc;
    bool attempted, observed, verified;
    bool released, holding, passed;
    u64 start, hold_start;
} Link;

static u64 milliseconds(void) {
    return armGetSystemTick() / (armGetSystemTickFreq() / 1000);
}

static bool both(const Snapshot *s) {
    return s->left_player == HANDHELD_PLAYER && s->right_player == HANDHELD_PLAYER;
}

static bool ready(const Link *link, const Snapshot *s) {
    return !link->mode_rc && !link->attempted && s->focused && s->undocked &&
           s->right_player == HANDHELD_PLAYER && s->left_player >= 1 && s->left_player <= 8;
}

static Result start_link(void) {
    const NcmProgramLocation program = {
        .program_id = UINT64_C(0x00FF5241494C4247), .storageID = NcmStorageId_None
    };
    Result rc = pmshellInitialize();
    if (R_SUCCEEDED(rc)) {
        u64 pid;
        rc = pmshellLaunchProgram(0, &program, &pid);
        pmshellExit();
    }
    return rc;
}

// read_pads takes both shoulder buttons from the same handheld sample
// whenever both player slots are HANDHELD_PLAYER.
static void verify(Link *link, const Snapshot *s, u64 now, bool reset) {
    if (reset || !s->focused || !s->undocked || !both(s)) {
        link->released = link->holding = link->passed = false;
        return;
    }
    link->observed = true;
    if (!s->l && !s->r) link->released = true;
    if (!link->released || !s->l || !s->r) {
        link->holding = false;
    } else if (!link->holding) {
        link->holding = true;
        link->hold_start = now;
    } else if (now - link->hold_start >= 1000) {
        link->passed = link->verified = true;
    }
}

static Action pressed(PadState *pad, bool enabled) {
    static bool held = true;
    HidTouchScreenState ts = {0};
    Action action = NONE;
    if (hidGetTouchScreenStates(&ts, 1)) {
        if (!held && ts.count == 1) action = hit_test(ts.touches[0].x, ts.touches[0].y);
        held = ts.count != 0;
    }
    if (!enabled) {
        held = true;
        return NONE;
    }
    u64 down = padGetButtonsDown(pad);
    if (down & HidNpadButton_Plus) return EXIT_APP;
    if (down & HidNpadButton_X) return RESTORE;
    return action;
}

static Screen screen(const Link *link, const Snapshot *s, u64 now) {
    static char error[96];
    bool left = s->left_player == HANDHELD_PLAYER;
    bool right = s->right_player == HANDHELD_PLAYER;
    Screen u = {
        .title="Handheld Link", .secondary="Refresh", .exit_label="Exit",
        .primary="Start link", .primary_enabled=ready(link,s), .restore_enabled=true,
        .rail="Unchanged", .handheld=both(s)?"Both":left?"Left":right?"Right":"None",
        .left=left?"Handheld":s->left_player?"Player input":"Not listed",
        .right=right?"Handheld":s->right_player?"Player input":"Not listed",
        .left_detail=left?"Handheld input":s->left_player?"Input found":"Press a direction",
        .right_detail=right?"Handheld input":"Slide fully in",
        .l_held=s->l, .r_held=s->r,
        .heading="Connect both Joy-Cons",
        .line1="Click the right Joy-Con into its rail. Press a direction on the left to wake it.",
        .line2="Keep the left connected wirelessly. Tap Start link when it lights up."
    };
    if (link->mode_rc || link->launch_rc) {
        u.warning=true;
        u.heading=link->mode_rc?"Handheld input unavailable":"Link could not start";
        snprintf(error,sizeof error,"Switch returned 0x%08lX. Tap Exit to save the result.",
                 (unsigned long)(link->mode_rc ? link->mode_rc : link->launch_rc));
        u.line1=error;
        u.line2="No automatic retry. Check the helper installation before trying again.";
    } else if (!s->undocked) {
        u.heading="Remove the Switch from the dock";
        u.line1="Use the console screen to start the link and check both controls.";
    } else if (both(s)) {
        u.heading=link->passed?"Handheld controls verified":"Both sides in handheld";
        u.line1=link->passed?"Tap Exit. Test the left stick and A on the HOME Menu.":
                "Release L and R, then hold both for one second. Or tap Exit to try HOME.";
        u.line2=link->attempted?"The link continues after Exit. Detach the right Joy-Con to stop it.":
                "Both sides already share one controller. No new link is needed.";
    } else if (link->attempted) {
        bool waiting=!link->observed && now-link->start<5000;
        u.heading=waiting?"Waiting for handheld input":link->observed?"Handheld input lost":"No handheld pair detected";
        u.line1=waiting?"Keep both clicked in. Press a direction on the left Joy-Con.":
                "Tap Exit to save the result. Detach the right Joy-Con to stop the link.";
        u.line2="The link stops if either input is lost or the Switch restarts.";
        u.warning=!waiting;
    } else if (u.primary_enabled) {
        u.heading="Ready to link both sides";
        u.line1="Tap Start link to use the wireless left with the attached right in handheld mode.";
        u.line2="The link runs after Exit. Detach the right Joy-Con to stop it.";
    }
    return u;
}

static void save_status(const Link *link) {
    char filename[64], result[128];
    int n=snprintf(result,sizeof result,
        "launch=%s0x%08lX\nhandheld_observed=%u\nlr_verified=%u\n",
        link->attempted?"":link->mode_rc?"mode_error_":"not_attempted_",
        (unsigned long)(link->mode_rc ? link->mode_rc : link->launch_rc),
        (unsigned)link->observed,(unsigned)link->verified);
    if (n<=0 || (size_t)n>=sizeof result) return;
    for (unsigned i=1; i<=999; ++i) {
        snprintf(filename,sizeof filename,"sdmc:/switch/HandheldLink-%03u.txt",i);
        int fd=open(filename,O_CREAT|O_EXCL|O_WRONLY,0600);
        if (fd<0) {
            if (errno==EEXIST) continue;
            return;
        }
        for (int pos=0; pos<n;) {
            ssize_t written=write(fd,result+pos,(size_t)(n-pos));
            if (written<=0) break;
            pos+=(int)written;
        }
        close(fd);
        return;
    }
}

static void on_event(AppletHookType event, void *data) {
    if (event==AppletHookType_OnResume || event==AppletHookType_OnFocusState ||
        event==AppletHookType_OnOperationMode) *(bool *)data=true;
}

int main(void) {
    Framebuffer fb;
    if (R_FAILED(framebufferCreate(&fb,nwindowGetDefault(),1280,720,PIXEL_FORMAT_RGBA_8888,2))) return 1;
    if (R_FAILED(framebufferMakeLinear(&fb))) { framebufferClose(&fb); return 1; }
    padConfigureInput(8,HidNpadStyleSet_NpadStandard);
    Link link={.mode_rc=hidSetNpadHandheldActivationMode(HidNpadHandheldActivationMode_Single)};
    hidInitializeTouchScreen();
    PadState pad;
    padInitializeAny(&pad);
    padUpdate(&pad);
    AppletHookCookie hook;
    bool interrupted=false;
    appletHook(&hook,on_event,&interrupted);
    u64 previous=0;
    while (appletMainLoop()) {
        u64 now=milliseconds();
        bool reset=interrupted || (previous && now-previous>250);
        interrupted=false;
        previous=now;
        padUpdate(&pad);
        Snapshot s={.focused=appletGetFocusState()==AppletFocusState_InFocus,
                    .undocked=appletGetOperationMode()==AppletOperationMode_Handheld};
        read_pads(&s);
        Action action=pressed(&pad,s.focused && !reset);
        verify(&link,&s,now,reset || action==RESTORE);
        if (action==EXIT_APP) break;
        if (action==PRIMARY && ready(&link,&s)) {
            link=(Link){.attempted=true,.start=now,.launch_rc=start_link()};
        }
        Screen u=screen(&link,&s,now);
        u32 pitch;
        u32 *pixels=framebufferBegin(&fb,&pitch);
        draw_screen(pixels,pitch/sizeof(*pixels),&u);
        framebufferEnd(&fb);
    }
    appletUnhook(&hook);
    save_status(&link);
    framebufferClose(&fb);
    return 0;
}
