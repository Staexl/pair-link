#include "logic.h"
#include <stdio.h>

static bool one_device(unsigned physical) {
    return physical!=ABSENT && physical!=MULTIPLE && physical!=UNCERTAIN;
}

static bool both_present(Snapshot s) {
    return !s.scan_error && one_device(s.physical_left) && one_device(s.physical_right);
}

static bool on_rail(Connection input, unsigned player) {
    return input==ON_RAIL && player==HANDHELD_PLAYER;
}

static bool valid_pair(Snapshot s) {
    // read_pads sets pair only for a live JoyDual with both sides connected
    // and no wired flags. Verify its physical transports independently.
    return !s.scan_error && s.physical_left==BT && s.physical_right==BT &&
           s.pair>=1 && s.pair<=8 &&
           s.left==WIRELESS && s.right==WIRELESS &&
           s.left_player==s.pair && s.right_player==s.pair;
}

static bool mixed(Snapshot s) {
    if (s.scan_error || s.pair) return false;
    bool left=on_rail(s.left,s.left_player), right=on_rail(s.right,s.right_player);
    return left!=right &&
           (left ? s.physical_left==RAIL && s.physical_right==BT :
                   s.physical_right==RAIL && s.physical_left==BT);
}

static bool eligible(Snapshot s) {
    return s.focused && s.undocked && !s.error && s.rails == ON &&
           s.handheld != OFF && (valid_pair(s) || mixed(s));
}

static void restore(Trial *t, Snapshot s, uint64_t now, bool manual) {
    // An automatic rollback never changes handheld policy. A manual Restore
    // can also re-enable handheld input when the OS reports it is disabled.
    t->trial = t->confirmed = t->kept = false;
    if (manual) t->attempts = 0;
    t->attempts++;
    t->error = set_rails(true);
    t->pending_restore = t->error != 0;
    t->retry_at = now + 900;
    t->notice = t->pending_restore ? "Could not verify rail recovery" : "Rails enabled";
    if (!t->error && manual && s.undocked && s.handheld == OFF) {
        t->error = enable_handheld();
        t->notice = t->error ? "Handheld input could not be enabled" : "Handheld input enabled";
    }
}

void update_trial(Trial *t, Snapshot s, uint64_t now, Action a) {
    if (a == RESTORE && (t->trial || t->pending_restore ||
        (s.undocked && s.focused && s.rails != UNKNOWN))) {
        restore(t, s, now, true);
        return;
    }
    if (t->pending_restore) {
        if (s.rails == ON) {
            t->pending_restore = false;
            t->error = 0;
            t->notice = "Rails enabled";
        } else if ((now >= t->retry_at && t->attempts < 3) || a == EXIT_APP)
            restore(t, s, now, false);
        return;
    }
    if (!t->trial) {
        if (t->kept && s.rails == ON) {
            t->kept = false;
            t->notice = "System re-enabled the rails";
        }
        if (a == PRIMARY && eligible(s)) {
            *t = (Trial){ .player = s.pair, .deadline = now + 45000 };
            uint32_t rc = set_rails(false);
            if (rc) {
                restore(t, s, now, false);
                if (!t->error) {
                    t->error = rc;
                    t->notice = "Switch rejected the rail test";
                }
            } else t->trial = true;
        }
        return;
    }
    if (now >= t->deadline || !s.focused || !s.undocked || a == EXIT_APP ||
        s.error || s.rails != OFF) {
        restore(t, s, now, false);
        return;
    }
    if (!valid_pair(s) || s.pair!=t->player) {
        // After a rail handover the OS can assign the pair to a new player.
        // Discard all earlier button evidence, then allow a fresh test there.
        t->player=valid_pair(s) ? s.pair : 0;
        t->released = t->confirmed = false;
        t->hold_start = 0;
        return;
    }
    // Require a fresh L+R hold on one player, never an aggregate of two pads.
    if (!s.l && !s.r) t->released = true;
    if (t->released && s.l && s.r) {
        if (!t->hold_start) t->hold_start = now;
        if (now - t->hold_start >= 1000) t->confirmed = true;
    } else t->hold_start = 0;
    if (a == PRIMARY && t->confirmed) {
        t->trial = false;
        t->kept = true;
        t->notice = NULL;
    }
}

static const char *assignment(unsigned player) {
    static const char *const names[]={"No game input","Player 1","Player 2","Player 3","Player 4",
                                     "Player 5","Player 6","Player 7","Player 8","Handheld input"};
    return player<=HANDHELD_PLAYER ? names[player] : "Unknown input";
}

static const char *side_label(unsigned physical, Connection input, unsigned player) {
    if (physical==MULTIPLE) return "Multiple";
    if (on_rail(input,player)) return "On rail";
    if (physical==BT) return "Bluetooth";
    if (physical==RAIL) return "Rail link";
    if (player>=1 && player<=8 && (input==WIRELESS || input==CONNECTED))
        return "Player input";
    if (physical==ABSENT) return "Not listed";
    return one_device(physical) ? "Detected" : "Unknown";
}

Screen describe(const Trial *t, Snapshot s, uint64_t now) {
    static const char *const states[] = {"Unknown","Off","On"};
    static char reason[84];
    const bool left_rail=on_rail(s.left,s.left_player);
    const bool right_rail=on_rail(s.right,s.right_player);
    Screen u = {
        .left=side_label(s.physical_left,s.left,s.left_player),
        .right=side_label(s.physical_right,s.right,s.right_player),
        .left_detail=assignment(s.left_player), .right_detail=assignment(s.right_player),
        .rail=states[s.rails], .handheld=states[s.handheld],
        .l_held=s.l, .r_held=s.r, .primary="Test Bluetooth",
        .primary_enabled=eligible(s) && !t->pending_restore,
        .restore_enabled=t->pending_restore || t->trial ||
                         (s.focused && s.undocked && s.rails != UNKNOWN)
    };
    if (t->pending_restore || s.error || t->error) {
        u.warning=true;
        u.heading=t->pending_restore ? "Restore the rails" :
                  s.error ? "Rail status unavailable" : t->notice;
        snprintf(reason,sizeof reason,"Switch input service returned 0x%08lX.",
                 (unsigned long)(t->error ? t->error : s.error));
        u.line1=reason;
        u.line2=t->pending_restore ? "Tap Restore to retry. Exit again to leave and use both Joy-Cons detached." :
                s.error ? "Use firmware 9.0+ with hid:sys access. Try launching via title override." :
                "Check the rail status. Tap Restore to retry normal handheld operation.";
    } else if (!s.undocked) {
        u.heading="Remove the Switch from its dock";
        u.line1="Use the console screen for this test. Keep the touchscreen accessible.";
        u.line2="The rail test is disabled while docked.";
    } else if (t->trial) {
        u.seconds=(int)((t->deadline>now ? t->deadline-now : 0)+999)/1000;
        u.primary="Keep Bluetooth";
        u.primary_enabled=t->confirmed && valid_pair(s) && t->player==s.pair &&
                          s.focused && s.rails==OFF && now<t->deadline;
        u.line2="Stay here with both clicked in. Tap Restore if either side stops working.";
        if (u.primary_enabled) {
            u.heading="Both buttons responded";
            u.line1="Only tap Keep Bluetooth if both Joy-Cons are clicked in and working.";
        } else if (s.scan_error) {
            u.heading="Controller scan unavailable";
            u.line1="Cannot verify both connections. Tap Restore, then Exit to save the log.";
        } else if (s.physical_left==ABSENT || s.physical_right==ABSENT) {
            u.heading=s.physical_left==ABSENT && s.physical_right==ABSENT ? "Both links dropped" :
                      s.physical_left==ABSENT ? "Left link dropped" : "Right link dropped";
            u.line1="Press a direction on the left and A on the right. Wait five seconds.";
        } else if (left_rail || right_rail || s.physical_left==RAIL || s.physical_right==RAIL) {
            u.heading="Rail link detected";
            u.line1="Wait five seconds. If the rail link remains, tap Restore, then Exit.";
        } else if (s.physical_left==MULTIPLE || s.physical_right==MULTIPLE) {
            u.heading="Extra Joy-Cons detected";
            u.line1="Tap Restore. Disconnect any spare Joy-Cons before trying again.";
        } else if (!valid_pair(s)) {
            u.heading="Waiting for one controller pair";
            u.line1="Press L and R together, then release. Look for the same player on both cards.";
        } else {
            u.heading="Check both shoulder buttons";
            u.line1="Click both Joy-Cons in. Release L and R, then hold them together for one second.";
        }
    } else if (s.rails == OFF) {
        u.heading=t->kept ? "Bluetooth test accepted" : "The rails are disabled";
        u.primary="Rails off";
        u.line1=t->kept ? "Exit and check both controls in a game. To undo, reopen this app and tap Restore." :
                          "Tap Restore to turn the rails back on and check handheld mode.";
        u.line2="Charging may be affected. The system can turn the rails back on after exit or sleep.";
    } else if (s.handheld == OFF) {
        u.heading="Handheld input is off";
        u.line1="Tap Restore to enable handheld input and the Joy-Con rails.";
        u.line2="Then attach both Joy-Cons and check HOME > Controllers.";
    } else if (s.scan_error) {
        u.warning=true;
        u.heading="Controller scan unavailable";
        snprintf(reason,sizeof reason,"Controller query returned 0x%08lX. Input slots are shown on the cards.",
                 (unsigned long)s.scan_error);
        u.line1=reason;
        u.line2="Leave the rails on. Tap Exit to save the log.";
    } else if (left_rail && right_rail) {
        u.heading="Both sides in handheld mode";
        u.line1="Check the L and R buttons. Exit and try handheld mode on the HOME Menu.";
        u.line2="There is no need to turn off the rails if both controllers work.";
    } else if (mixed(s) && eligible(s)) {
        u.heading=right_rail ? "Right side in handheld mode" : "Left side in handheld mode";
        u.line1="Leave both clicked in. Tap Test Bluetooth, then press a left direction and A.";
        u.line2="This turns off the rails for 45 seconds. Stay here until you tap Restore or Keep.";
    } else if (eligible(s)) {
        u.heading="Ready for a Bluetooth test";
        u.line1="Tap Test Bluetooth, then click both Joy-Cons into place and check the cards.";
        u.line2="This turns off the rails for 45 seconds. Charging may be affected.";
    } else if (s.physical_left==MULTIPLE || s.physical_right==MULTIPLE) {
        u.heading="Extra Joy-Cons detected";
        u.line1="Disconnect any spare Joy-Cons before trying again.";
        u.line2="Leave one left and one right Joy-Con connected.";
    } else if (s.physical_left==BT && s.physical_right==BT && (s.left==CONNECTED || s.right==CONNECTED)) {
        u.heading="Bluetooth links detected";
        u.line1="The Switch still flags a wired input. Keep Bluetooth is unavailable.";
        u.line2="Detach both Joy-Cons and pair them with L + R in HOME > Controllers.";
    } else if (both_present(s)) {
        u.heading="Both Joy-Cons detected";
        u.line1="Rail Check cannot verify both sides as one Bluetooth pair.";
        u.line2="Use HOME > Controllers > Change Grip/Order and press L and R together.";
    } else {
        u.heading=right_rail ? "Check the left connection" :
                  left_rail ? "Check the right connection" :
                  t->notice ? t->notice : "Check the Joy-Con connections";
        u.line1="If one side is missing, detach it, tap SYNC once, press another button and refit it.";
        u.line2="For the test, detach both and pair with L + R in HOME > Controllers > Change Grip/Order.";
    }
    return u;
}
