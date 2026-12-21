#include "../source/logic.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned on,off,hid,fail_on,fail_off;
uint32_t set_rails(bool enabled) {
    if (enabled) { ++on; return fail_on; }
    ++off;
    return fail_off;
}
uint32_t enable_handheld(void) { ++hid; return 0; }

static Snapshot ready(void) {
    return (Snapshot){.rails=ON,.handheld=ON,.undocked=true,.focused=true,
                      .left=WIRELESS,.right=WIRELESS,.pair=1,
                      .physical_left=BT,.physical_right=BT,.left_player=1,.right_player=1};
}
static Trial start(void) {
    on=off=hid=fail_on=fail_off=0;
    Trial t={0};
    Snapshot s=ready();
    assert(describe(&t,s,0).primary_enabled);
    update_trial(&t,s,500,PRIMARY);
    assert(t.trial && off==1 && !on && t.deadline==45500);
    return t;
}
int main(void) {
    Trial t={0};
    Snapshot s;
    for (int i=0;i<8;i++) {
        s=ready();
        switch(i) {
            case 0: s.right=ON_RAIL; break;
            case 1: s.pair=0; break;
            case 2: s.left=MISSING; break;
            case 3: s.handheld=OFF; break;
            case 4: s.undocked=false; break;
            case 5: s.focused=false; break;
            case 6: s.rails=UNKNOWN; break;
            case 7: s.error=1; break;
        }
        assert(!describe(&t,s,5).primary_enabled);
        update_trial(&t,s,10,PRIMARY);
        assert(!t.trial && !off && !on && !hid);
    }
    for (int i=0;i<7;i++) {
        t=start();
        s=ready(); s.rails=OFF;
        Action a=NONE;
        uint64_t when=550;
        switch(i) {
            case 0: a=RESTORE; break;
            case 1: a=EXIT_APP; break;
            case 2: s.undocked=false; break;
            case 3: s.focused=false; break;
            case 4: s.error=2; break;
            case 5: s.rails=ON; break;
            case 6: when=t.deadline; a=PRIMARY; break;
        }
        update_trial(&t,s,when,a);
        assert(!t.trial && !t.kept && !t.pending_restore && on==1 && !hid);
    }
    t=start(); s=ready(); s.rails=OFF;
    s.l=s.r=true;
    update_trial(&t,s,600,NONE);
    update_trial(&t,s,1800,PRIMARY);
    assert(!t.confirmed && !t.kept);
    s.l=s.r=false; update_trial(&t,s,1900,NONE);
    s.l=true; update_trial(&t,s,2000,NONE);
    update_trial(&t,s,3300,PRIMARY);
    assert(!t.confirmed && !t.kept);
    s.r=true;
    update_trial(&t,s,3500,NONE);
    update_trial(&t,s,4499,PRIMARY);
    assert(!t.confirmed && !t.kept);
    update_trial(&t,s,4500,NONE);
    assert(t.confirmed && describe(&t,s,4500).primary_enabled);
    s.pair=s.left_player=s.right_player=2; update_trial(&t,s,4510,PRIMARY);
    assert(!t.kept && !t.confirmed);
    s.pair=s.left_player=s.right_player=1; s.l=s.r=false;
    update_trial(&t,s,4520,NONE);
    update_trial(&t,s,4600,NONE);
    s.l=s.r=true;
    update_trial(&t,s,4700,NONE);
    update_trial(&t,s,5700,NONE);
    update_trial(&t,s,5800,PRIMARY);
    assert(t.kept && !t.trial && !on);
    update_trial(&t,s,90000,EXIT_APP);
    assert(t.kept && !on);
    update_trial(&t,s,91000,RESTORE);
    assert(!t.kept && on==1);
    s=ready(); s.handheld=OFF;
    update_trial(&t,s,92000,RESTORE);
    assert(hid==1);
    t=start(); s=ready(); s.rails=OFF; fail_on=55;
    update_trial(&t,s,45500,NONE);
    assert(t.pending_restore && t.error==55 && on==1);
    update_trial(&t,s,45600,NONE);
    assert(on==1 && describe(&t,s,45600).restore_enabled);
    fail_on=0;
    update_trial(&t,s,46400,NONE);
    assert(!t.pending_restore && on==2);
    fail_off=22;
    s=ready();
    update_trial(&t,s,50000,PRIMARY);
    assert(!t.trial && t.error==22 && on==3);
    for (int i=0;i<10;i++) {
        s=ready();
        switch(i) {
            case 0: s.scan_error=100; break;
            case 1: s.physical_right=ABSENT; break;
            case 2: s.physical_left=MULTIPLE; break;
            case 3: s.left_player=2; break;
            case 4: s.left=CONNECTED; break;
            case 5: s.physical_left=UNCERTAIN; break;
            case 6: s.pair=s.left_player=s.right_player=HANDHELD_PLAYER; break;
            case 7: s.physical_right=RAIL; s.pair=0; break;
            case 8: s.left=s.right=ON_RAIL; s.left_player=s.right_player=HANDHELD_PLAYER; s.pair=0; break;
            case 9: s.left=ON_RAIL; s.pair=0; break;
        }
        Trial blocked={0};
        assert(!describe(&blocked,s,10).primary_enabled);
        update_trial(&blocked,s,10,PRIMARY);
        assert(!blocked.trial);
        t=start(); s.rails=OFF;
        s.l=s.r=false;
        update_trial(&t,s,800,NONE);
        s.l=s.r=true;
        update_trial(&t,s,1000,NONE);
        update_trial(&t,s,2300,PRIMARY);
        assert(!t.confirmed && !t.kept);
    }
    // A working physical link alone does not prove a usable input slot.
    s=ready(); t=(Trial){0};
    s.physical_left=OTHER; s.physical_right=OTHER;
    Screen ui=describe(&t,s,0);
    assert(!ui.primary_enabled && !strcmp(ui.left,"Player input") && !strcmp(ui.right,"Player input"));
    s.physical_left=RAIL; s.physical_right=BT;
    s.left=ON_RAIL; s.left_player=HANDHELD_PLAYER; s.pair=0;
    ui=describe(&t,s,0);
    assert(ui.primary_enabled && !strcmp(ui.left,"On rail") && !strcmp(ui.right,"Bluetooth"));
    s.physical_right=RAIL;
    assert(!describe(&t,s,0).primary_enabled);
    s.physical_right=ABSENT;
    assert(!describe(&t,s,0).primary_enabled);

    // Replay the observed mixed start. The right answers when removed but
    // both buttons on P1 are insufficient while the left has a wired flag.
    s=ready(); s.left=CONNECTED; s.physical_right=RAIL;
    s.right=ON_RAIL; s.right_player=HANDHELD_PLAYER; s.pair=0;
    t=(Trial){0}; on=off=fail_off=0;
    ui=describe(&t,s,0);
    assert(ui.primary_enabled && !strcmp(ui.left,"Bluetooth") && !strcmp(ui.right,"On rail"));
    update_trial(&t,s,100,PRIMARY);
    assert(t.trial && off==1 && !t.kept);
    s.rails=OFF; s.physical_right=BT; s.right=WIRELESS; s.right_player=1;
    update_trial(&t,s,300,NONE);
    s.l=s.r=true;
    update_trial(&t,s,400,NONE);
    update_trial(&t,s,1500,PRIMARY);
    ui=describe(&t,s,1500);
    assert(!ui.primary_enabled && !t.confirmed && !t.kept);
    assert(!strcmp(ui.left,"Bluetooth") && !strcmp(ui.right,"Bluetooth"));
    s.physical_right=RAIL; s.right=MISSING; s.right_player=0; s.r=false;
    ui=describe(&t,s,1800);
    assert(!ui.primary_enabled && !strcmp(ui.right,"Rail link") && !strcmp(ui.right_detail,"No game input"));
    s.rails=OFF; s.physical_right=ABSENT; s.right=MISSING; s.right_player=0;
    update_trial(&t,s,2000,PRIMARY);
    assert(!t.confirmed && !t.kept);
    s=ready(); s.rails=OFF; s.pair=s.left_player=s.right_player=2;
    update_trial(&t,s,2100,NONE);
    update_trial(&t,s,2200,NONE);
    s.l=s.r=true;
    update_trial(&t,s,2400,NONE);
    update_trial(&t,s,3500,NONE);
    assert(t.confirmed && t.player==2);
    s.right=CONNECTED;
    assert(!describe(&t,s,3600).primary_enabled);
    update_trial(&t,s,3600,PRIMARY);
    assert(!t.confirmed && !t.kept);
    s.rails=ON;
    update_trial(&t,s,3800,NONE);
    assert(!t.trial && !t.kept && on==1);
    puts("PASS: eligibility, timeout, cancel, focus, dock, service errors, L+R, re-pair, keep, retry, restore, physical links, mixed start");
}
