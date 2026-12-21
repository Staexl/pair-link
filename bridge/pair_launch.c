#ifndef PAIR_STOP_HOST_TEST
#include <switch.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include "../source/logic.h"
#ifndef PAIR_STOP_HOST_TEST
#include "tile_check.h"
#endif

typedef struct {
    unsigned left, right, pair, handheld;
    bool l, r, extra;
    u64 sample;
} Players;

#define PAIR_ID UINT64_C(0x00FF5241494C5047)

typedef enum {
    STOP_IDLE, STOP_DETACH, STOP_CONFIRM, STOP_DONE, STOP_CANCELLED, STOP_TIMEOUT,
    STOP_HID_ERROR, STOP_CHANGED, STOP_FAILED, STOP_UNKNOWN
} StopPhase;

typedef struct {
    StopPhase phase;
    u64 pid, deadline, next, since;
    bool stable;
    Result rc;
} Stop;

typedef struct {
    Stop stop;
    bool active, dual, stopped, lookup_failed;
    u64 poll, missing_since;
    Result mode_rc, launch_rc, join_rc;
    bool attempted, joined, merged, observed, verified, released, holding, passed;
    unsigned original, added, checked, last_pair;
    u64 start, candidate_since, hold_start, first_sample;
} Link;

#ifndef PAIR_STOP_HOST_TEST
static u64 milliseconds(void) {
    return armGetSystemTick() / (armGetSystemTickFreq() / 1000);
}

static Result start_link(void) {
    const NcmProgramLocation program = {
        .program_id = PAIR_ID, .storageID = NcmStorageId_None
    };
    Result rc = pmshellInitialize();
    if (R_SUCCEEDED(rc)) {
        u64 pid;
        rc = pmshellLaunchProgram(0, &program, &pid);
        pmshellExit();
    }
    return rc;
}

#endif

// Query the one Pair Link program. Resolve a PID on the explicit tap and
// once more at the last possible moment before sending a stop request.
static Result lookup_helper(u64 *pid, bool *missing) {
    *pid=0;
    *missing=false;
    Result rc=pmdmntInitialize();
    if (!rc) {
        rc=pmdmntGetProcessId(pid,PAIR_ID);
        *missing=R_VALUE(rc)==MAKERESULT(15,1); // pm::ProcessNotFound
        pmdmntExit();
    }
    return rc;
}

static void refresh_helper(Link *a, u64 now) {
    u64 pid;
    bool missing;
    a->poll=now+700;
    Result rc=lookup_helper(&pid,&missing);
    a->lookup_failed=!missing && (rc || !pid);
    if (a->lookup_failed) return;
    if (!missing) {
        a->active=true;
        a->stopped=false;
        a->launch_rc=0;
        if (a->stop.phase==STOP_DONE) a->stop=(Stop){0};
    } else if (a->active) {
        a->active=false;
        a->stopped=true;
        a->stop.phase=STOP_DONE;
    }
}

static void confirmed_exit(Link *a) {
    a->active=false;
    a->stopped=true;
    a->lookup_failed=false;
    a->stop=(Stop){.phase=STOP_DONE};
}

static bool same_helper(Link *a) {
    Stop *s=&a->stop;
    u64 pid;
    bool missing;
    s->rc=lookup_helper(&pid,&missing);
    if (missing) confirmed_exit(a);
    else if (s->rc || !pid) s->phase=STOP_UNKNOWN;
    else if (pid!=s->pid) s->phase=STOP_CHANGED;
    else return true;
    return false;
}

static void request_stop(Link *a, Result hid_rc, u64 now) {
    if (!a->active || a->stop.phase==STOP_DETACH || a->stop.phase==STOP_CONFIRM) return;
    Stop *s=&a->stop;
    *s=(Stop){.phase=STOP_DETACH,.deadline=now+15000};
    if (hid_rc) { s->phase=STOP_HID_ERROR; s->rc=hid_rc; return; }
    bool missing;
    s->rc=lookup_helper(&s->pid,&missing);
    if (missing) confirmed_exit(a);
    else if (s->rc || !s->pid) s->phase=STOP_UNKNOWN;
}

static bool right_detached(Stop *s) {
    Snapshot physical={.physical_right=UNCERTAIN};
    scan_physical(&physical);
    s->rc=physical.scan_error;
    return !s->rc && (physical.physical_right==BT || physical.physical_right==ABSENT);
}

static void check_stop(Link *a, u64 now, bool cancel) {
    Stop *s=&a->stop;
    if (s->phase==STOP_CONFIRM) {
        if (now>=s->next) {
            s->next=now+100;
            if (same_helper(a) && now>=s->deadline) s->phase=STOP_UNKNOWN;
        }
        return;
    }
    if (s->phase!=STOP_DETACH) return;
    if (cancel) { s->phase=STOP_CANCELLED; return; }
    if (now>=s->deadline) { s->phase=STOP_TIMEOUT; return; }
    if (now<s->next) return;
    if (now>s->next+150) s->stable=false;
    s->next=now+50;
    if (!right_detached(s)) {
        s->stable=false;
        return;
    }
    if (!s->stable) {
        s->stable=true;
        s->since=now;
        return;
    }
    if (now-s->since<1000) return;

    s->rc=pmshellInitialize();
    if (s->rc) { s->phase=STOP_FAILED; return; }
    if (same_helper(a)) {
        if (!right_detached(s)) s->stable=false;
        else if (milliseconds()>=s->deadline) s->phase=STOP_TIMEOUT;
        else {
            s->rc=pmshellTerminateProcess(s->pid);
            s->phase=s->rc?STOP_FAILED:STOP_CONFIRM;
            s->deadline=now+3000;
            s->next=now+100;
        }
    }
    pmshellExit();
}

#ifndef PAIR_STOP_HOST_TEST
// Briefly use Single when opening, refreshing or changing between the real
// wireless pair and the helper. Return to Dual after seeing the right rail.
static void activation(Link *a, bool dual, unsigned source, u64 now) {
    a->mode_rc=hidSetNpadHandheldActivationMode(dual ?
        HidNpadHandheldActivationMode_Dual : HidNpadHandheldActivationMode_Single);
    if (a->mode_rc) return;
    a->dual=dual;
    a->original=source;
    a->joined=a->merged=a->released=a->holding=a->passed=false;
    a->added=a->checked=a->join_rc=0;
    a->start=now;
    a->missing_since=0;
}

static Action pressed(PadState *pad, bool enabled, bool allow_x) {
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
    if (down & HidNpadButton_X) return allow_x?RESTORE:NONE;
    return action;
}

// Ask for both halves in the same JoyDual sample. Some controllers report
// wired bits on a wireless left, so transport bits are irrelevant here.
static Players scan(void) {
    Players p={0};
    const u32 connected=HidNpadAttribute_IsConnected;
    const u32 left=HidNpadAttribute_IsLeftConnected, right=HidNpadAttribute_IsRightConnected;
    const u32 generic=HidNpadStyleTag_NpadSystem | HidNpadStyleTag_NpadSystemExt;
    HidNpadCommonState d={0};
    const HidNpadIdType hh=HidNpadIdType_Handheld;
    if ((hidGetNpadStyleSet(hh)&HidNpadStyleTag_NpadHandheld) &&
        hidGetNpadStatesHandheld(hh,&d,1) && (d.attributes&connected)) {
        u32 types=hidGetNpadDeviceType(hh);
        if ((types&HidDeviceTypeBits_HandheldLeft) || (d.attributes&left)) p.handheld|=1;
        if ((types&HidDeviceTypeBits_HandheldRight) || (d.attributes&right)) p.handheld|=2;
        p.r=(d.buttons&HidNpadButton_R)!=0;
    }
    for (unsigned i=0;i<8;++i) {
        HidNpadIdType id=(HidNpadIdType)i;
        u32 style=hidGetNpadStyleSet(id)&~generic;
        if (!style) continue;
        bool l=false, r=false;
        if (style==HidNpadStyleTag_NpadJoyDual && hidGetNpadStatesJoyDual(id,&d,1) &&
            (d.attributes&connected)) {
            l=(d.attributes&left)!=0;
            r=(d.attributes&right)!=0;
            if (l && r) {
                p.pair=i+1;
                p.sample=d.sampling_number;
            }
        } else if (style==HidNpadStyleTag_NpadJoyLeft && hidGetNpadStatesJoyLeft(id,&d,1) &&
                   (d.attributes&connected)) l=true;
        else if (style==HidNpadStyleTag_NpadJoyRight && hidGetNpadStatesJoyRight(id,&d,1) &&
                 (d.attributes&connected)) r=true;
        if ((!l && !r) || (l && p.left) || (r && p.right)) p.extra=true;
        if (l) { p.left=i+1; p.l=(d.buttons&HidNpadButton_L)!=0; }
        if (r) { p.right=i+1; p.r=(d.buttons&HidNpadButton_R)!=0; }
    }
    if (p.extra || p.handheld) p.pair=0;
    return p;
}

static bool ready(const Link *a, Players p) {
    return !a->mode_rc && !a->active && !a->dual && (!a->attempted || a->stopped) && !p.extra && p.handheld==2 && p.left && !p.right;
}

static bool split(const Link *a, Players p) {
    return a->active && a->dual && a->original && !a->launch_rc && !a->mode_rc && !p.extra && !p.handheld &&
           !p.pair && p.left==a->original && p.right && p.right!=p.left;
}

static bool can_join(const Link *a, Players p, u64 now) {
    return !a->joined && split(a,p) && p.right==a->added &&
           now-a->candidate_since>=350;
}

// Revalidate after each assignment. A pair can form by itself, or either
// player may disappear while the app is talking to the input service.
static void join(Link *a) {
    const HidNpadIdType ids[2]={(HidNpadIdType)(a->original-1),(HidNpadIdType)(a->added-1)};
    a->joined=true;
    for (int i=0; i<2; ++i) {
        Players p=scan();
        if (!split(a,p) || p.right!=a->added) return;
        a->join_rc=hidSetNpadJoyAssignmentModeDual(ids[i]);
        if (a->join_rc) return;
    }
    Players p=scan();
    if (split(a,p) && p.right==a->added) {
        a->merged=true;
        a->join_rc=hidMergeSingleJoyAsDualJoy(ids[0],ids[1]);
    }
}

static void verify(Link *a, Players p, u64 now, bool reset) {
    if (!a->joined) {
        unsigned candidate=!reset && split(a,p)?p.right:0;
        if (candidate!=a->added) {
            a->added=candidate;
            a->candidate_since=now;
        }
    }
    if (reset || !p.pair || a->checked!=p.pair) {
        a->passed=a->holding=a->released=false;
        a->checked=reset?0:p.pair;
    }
    if (reset || !p.pair) return;
    a->observed=true;
    a->last_pair=p.pair;
    if (!p.l && !p.r) a->released=true;
    if (!a->released || !p.l || !p.r) {
        a->holding=false;
    } else if (!a->holding) {
        a->holding=true;
        a->hold_start=now;
        a->first_sample=p.sample;
    } else if (now-a->hold_start>=1000 && p.sample!=a->first_sample) {
        a->passed=a->verified=true;
    }
}

static void update_mode(Link *a, Players p, u64 now, bool refresh) {
    if (refresh || (!a->active && a->dual)) {
        activation(a,false,0,now);
        return;
    }
    if (a->mode_rc || !a->active) return;
    if (!a->dual) {
        if (p.handheld==2 && p.left && p.right && !p.extra)
            activation(a,true,p.left,now);
        return;
    }
    if (p.pair) {
        a->missing_since=0;
        return;
    }
    // On removal, the helper drops the virtual right. Recheck the physical
    // rail before offering another join, including after a previous success.
    if (!p.right && !a->missing_since && now-a->start>=1800) a->missing_since=now;
    if (a->checked || (a->missing_since && now-a->missing_since>=300))
        activation(a,false,0,now);
    else if (p.right) a->missing_since=0;
}

static void stop_screen(const Link *a, Screen *u, u64 now) {
    static char message[100];
    const Stop *s=&a->stop;
    if (a->active) u->secondary="Stop link";
    if (s->phase==STOP_IDLE) return;
    if (s->phase==STOP_DETACH || s->phase==STOP_CONFIRM) {
        bool waiting=s->phase==STOP_DETACH;
        u->primary="Stopping link";
        u->primary_enabled=false;
        u->secondary=waiting?"Cancel":"Checking";
        u->restore_enabled=waiting;
        u->heading=!waiting?"Checking for exit":s->stable?"Keep the right detached":"Slide off the right Joy-Con";
        u->line1=!waiting?"Waiting for the Switch to confirm that Pair Link has stopped.":
                 s->stable?"Checking the right connection for one second. Leave the controller off.":
                 "Detach the right Joy-Con completely so the link can stop safely.";
        unsigned sec=now<s->deadline?(unsigned)((s->deadline-now+999)/1000):0;
        snprintf(message,sizeof message,"Tap Cancel or Exit to keep the link running. Request expires in %u s.",sec);
        u->line2=waiting?message:"The stop request has already been sent.";
        u->warning=false;
        return;
    }
    u->warning=s->phase!=STOP_DONE && s->phase!=STOP_CANCELLED;
    if (s->phase==STOP_DONE) {
        u->heading="Pair Link stopped";
        u->line1="Tap Exit to play wirelessly. Sliding the right Joy-Con in will not restart the link.";
        u->line2="To use the link again, slide the right Joy-Con in and tap Start link.";
    } else if (s->phase==STOP_CANCELLED || s->phase==STOP_TIMEOUT) {
        u->heading=s->phase==STOP_TIMEOUT?"Stop request expired":"Stop cancelled";
        u->line1="No stop command was sent. Tap Stop link to try again.";
        u->line2="Leave the right Joy-Con off until the app confirms that the link has stopped.";
    } else {
        u->heading=s->phase==STOP_CHANGED?"The helper changed":
                   s->phase==STOP_HID_ERROR?"Rail check unavailable":
                   s->phase==STOP_FAILED?"Stop request failed":"Could not verify helper status";
        snprintf(message,sizeof message,"Switch returned 0x%08lX. Leave the right Joy-Con detached.",(unsigned long)s->rc);
        u->line1=s->rc?message:"Keep the right Joy-Con detached. The helper status needs another check.";
        u->line2="Tap Exit and reopen Pair Link to check the status.";
    }
}

static Screen screen(const Link *a, Players p, u64 now, bool enabled) {
    static char detail[96], lslot[24], rslot[24];
    snprintf(lslot,sizeof lslot,"Player %u",p.left);
    snprintf(rslot,sizeof rslot,"Player %u",p.right);
    bool offer=enabled && can_join(a,p,now);
    const char *stop="To stop, tap Stop link and slide off the right Joy-Con. Wait for Link to show Off.";
    Screen u={
        .title="Pair Link", .secondary="Refresh", .exit_label="Exit",
        .primary=offer?"Join pair":a->active?"Link running":"Start link",
        .primary_enabled=offer || (enabled && ready(a,p)), .restore_enabled=true,
        .link_status=a->lookup_failed?"Unknown":a->active?"On":"Off",
        .handheld=p.handheld==3?"Both":p.handheld==2?"Right":p.handheld?"Left":"None",
        .left=p.left?lslot:(p.handheld&1)?"Handheld":"Not listed",
        .right=p.right?rslot:(p.handheld&2)?"Handheld":"Not listed",
        .left_detail=p.pair?"Paired":p.left?"Input found":"Press a direction",
        .right_detail=p.pair?"Paired":p.right?"Input found":(p.handheld&2)?"On rail":"Slide fully in",
        .l_held=p.l, .r_held=p.r,
        .heading="Connect both Joy-Cons",
        .line1="Slide the right Joy-Con fully in. Press a direction on the left to wake it.",
        .line2="Leave the left connected wirelessly. Tap Start link when it lights up."
    };
    Result rc=a->mode_rc?a->mode_rc:a->launch_rc?a->launch_rc:a->join_rc;
    if (rc && !p.pair) {
        u.warning=true;
        u.heading=a->mode_rc?"Input mode unavailable":a->launch_rc?"Link could not start":"Could not join the pair";
        snprintf(detail,sizeof detail,"Switch returned 0x%08lX. Tap Exit to save the result.",(unsigned long)rc);
        u.line1=detail;
        u.line2=a->active?stop:"Tap Exit, check the helper installation and reopen Pair Link.";
    } else if (p.handheld==3) {
        u.heading="Both sides are in handheld mode";
        u.line1="Both controllers are already available as handheld inputs.";
        u.line2=a->active?stop:"Tap Exit to try them in your game.";
    } else if (p.extra) {
        u.heading="Check the other controllers";
        u.line1="Only the two Joy-Cons should be connected. Disconnect any extra controllers.";
        u.line2=a->active?stop:"Tap Refresh to check the players again.";
    } else if (p.pair) {
        u.heading=a->passed?"Player controls verified":"Both sides share one player";
        u.line1=a->passed?"Tap Exit to return to your game. Both Joy-Cons share one player.":
                "Release L and R, then hold both for one second to verify this player.";
        u.line2=a->active?stop:"This pair works without starting a new link. Tap Exit to try it in a game.";
    } else if (offer) {
        u.heading="Joy-Cons on separate players";
        snprintf(detail,sizeof detail,"Tap Join pair to combine Player %u and Player %u.",p.left,p.right);
        u.line1=detail;
        u.line2="Once they share a player, release L and R and hold both for one second.";
    } else if (a->active) {
        u.heading=a->dual?"Checking the player slots":p.handheld==2?"Waiting for both inputs":"Pair Link is standing by";
        u.line1=a->dual?"Wake the left with a direction and the right with A. Keep the left awake.":
                "Use the right wirelessly or slide it in to resume. Keep the left awake.";
        u.line2=stop;
    } else if (u.primary_enabled) {
        u.heading=a->stopped?"Link stopped. Ready to restart":"Ready to link both sides";
        u.line1="Tap Start link, then hold L and R together to check both Joy-Cons.";
        u.line2="After you tap Exit, the link stays on and resumes when you slide the right back in.";
    }
    stop_screen(a,&u,now);
    return u;
}

static void save_status(const Link *a, Players p) {
    char path[64];
    for (unsigned i=1; i<=999; ++i) {
        snprintf(path,sizeof path,"sdmc:/switch/PairLink-%03u.csv",i);
        int fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0600);
        if (fd<0) {
            if (errno==EEXIST) continue;
            return;
        }
        FILE *f=fdopen(fd,"w");
        if (!f) { close(fd); return; }
        fputs("attempted,launch_rc,mode_rc,original,added,left,right,handheld,extra,join,merge,join_rc,"
              "last_pair,current_pair,observed,verified,verified_at_exit,active,dual,lookup_failed,stop_state,stop_rc,game_result\n",f);
        // A launcher that exits before a game starts cannot observe gameplay.
        fprintf(f,"%d,0x%08lX,0x%08lX,%u,%u,%u,%u,%u,%d,%d,%d,0x%08lX,%u,%u,%d,%d,%d,%d,%d,%d,%d,0x%08lX,unobserved\n",
                a->attempted,(unsigned long)a->launch_rc,(unsigned long)a->mode_rc,a->original,a->added,
                p.left,p.right,p.handheld,p.extra,a->joined,a->merged,(unsigned long)a->join_rc,
                a->last_pair,p.pair,a->observed,a->verified,a->passed,a->active,a->dual,a->lookup_failed,a->stop.phase,(unsigned long)a->stop.rc);
        fclose(f);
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
    Result hid_rc=hidsysInitialize();
    hidInitializeTouchScreen();
    PadState pad;
    padInitializeAny(&pad);
    padUpdate(&pad);
    AppletHookCookie hook;
    bool interrupted=false;
    appletHook(&hook,on_event,&interrupted);
    u64 previous=0;
    Players p={0};
    TileCheck tile={0};
    while (appletMainLoop()) {
        u64 now=milliseconds();
        bool reset=interrupted || (previous && now-previous>250);
        interrupted=false;
        previous=now;
        padUpdate(&pad);
        bool focus=appletGetFocusState()==AppletFocusState_InFocus;
        bool enabled=focus && !reset && appletGetOperationMode()==AppletOperationMode_Handheld;
        bool waiting=link.stop.phase==STOP_DETACH;
        bool busy=waiting || link.stop.phase==STOP_CONFIRM;
        bool stop_visible=link.active && !busy;
        Action action=pressed(&pad,focus && !reset,!link.active || waiting || tile.state);
        p=scan();
        if (tile.state && action!=EXIT_APP) {
            if (action==PRIMARY && enabled) tile=inspect_tile();
            if (action==CHECK_TILE || action==RESTORE) tile=(TileCheck){0};
            action=NONE;
        } else if (action==CHECK_TILE) {
            if (enabled && !busy) tile=inspect_tile();
            action=NONE;
        }
        if (busy) {
            check_stop(&link,now,!enabled || action==RESTORE || action==EXIT_APP);
            if (action!=EXIT_APP) action=NONE;
        } else if (enabled && stop_visible && action==RESTORE) {
            request_stop(&link,hid_rc,now);
            action=NONE;
        } else if (focus && (now>=link.poll || action==RESTORE || action==PRIMARY)) {
            refresh_helper(&link,now);
        }
        if (action==EXIT_APP) break;
        if (enabled && !busy) update_mode(&link,p,now,action==RESTORE);
        verify(&link,p,now,!enabled || busy || action==RESTORE);
        if (action==PRIMARY && enabled) {
            if (ready(&link,p)) {
                link=(Link){.attempted=true,.start=now,.poll=now+1000,
                            .original=p.left,.launch_rc=start_link()};
                if (!link.launch_rc) {
                    link.active=true;
                    activation(&link,true,p.left,now);
                }
            } else if (can_join(&link,p,now)) {
                join(&link);
            }
        }
        Screen u=screen(&link,p,now,enabled);
        if (!busy) u.tile_button="HOME tile";
        if (tile.state) tile_screen(&u,tile);
        u32 pitch;
        u32 *pixels=framebufferBegin(&fb,&pitch);
        draw_screen(pixels,pitch/sizeof(*pixels),&u);
        framebufferEnd(&fb);
    }
    appletUnhook(&hook);
    if (R_SUCCEEDED(hid_rc)) hidsysExit();
    save_status(&link, p);
    framebufferClose(&fb);
    return 0;
}
#endif
