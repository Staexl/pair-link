/* Desktop render fixture. The snapshots below are simulated inputs. */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include "../source/logic.h"

uint32_t enable_handheld(void) { return 0; }
uint32_t set_rails(bool enabled) { (void)enabled; return 0; }
enum { PITCH = 1296, HEIGHT = 720 };
static uint32_t pixels[PITCH*(HEIGHT+2)];
static void capture(const char *file, Screen s) {
    memset(pixels,0xa5,sizeof pixels);
    draw_screen(pixels+PITCH,PITCH,&s);
    FILE *out=fopen(file,"wb");
    assert(out);
    for(int j=0; j<HEIGHT+2; ++j) {
        int active=(j && j<=HEIGHT) ? 1280 : 0;
        uint32_t *p=pixels+PITCH*j;
        for(int x=active; x<PITCH; ++x) assert(p[x]==UINT32_C(0xa5a5a5a5));
        for(int x=0; x<active; ++x) assert(p[x]>>24==255);
        fwrite(p,4,active,out);
    }
    fclose(out);
    puts(file);
}
int main(void) {
    assert(hit_test(300,620)==PRIMARY && hit_test(780,626)==RESTORE && hit_test(1100,650)==EXIT_APP);
    assert(hit_test(-1,-1)==NONE && hit_test(570,652)==NONE && hit_test(1240,655)==NONE);
    Snapshot s={.rails=ON, .handheld=ON, .right=ON_RAIL, .undocked=true, .focused=true,
                .physical_right=RAIL,.right_player=HANDHELD_PLAYER};
    Trial t={0};
    capture("build/preview-left.rgba",describe(&t,s,0));
    s.left=CONNECTED; s.physical_left=BT; s.left_player=1;
    capture("build/preview-mixed.rgba",describe(&t,s,0));
    s.left=s.right=WIRELESS; s.physical_right=BT; s.right_player=s.pair=1;
    capture("build/preview-ready.rgba",describe(&t,s,0));
    t.trial=true; t.deadline=45000; s.rails=OFF;
    capture("build/preview-test.rgba",describe(&t,s,1234));
    s.physical_right=ABSENT; s.right=MISSING; s.right_player=s.pair=0;
    capture("build/preview-drop.rgba",describe(&t,s,2100));
    s.physical_right=RAIL;
    capture("build/preview-slot.rgba",describe(&t,s,3100));
    s.physical_right=BT;
    s.right=WIRELESS; s.right_player=s.pair=1;
    s.l=s.r=t.confirmed=true; t.player=1;
    capture("build/preview-confirm.rgba",describe(&t,s,27500));
    t.trial=false; t.kept=true; s.l=s.r=false;
    capture("build/preview-kept.rgba",describe(&t,s,45000));
    s.rails=s.handheld=UNKNOWN; s.error=42;
    capture("build/preview-error.rgba",describe(&t,s,45000));
    Screen test=describe(&t,s,45000);
    test.seconds=45;
    test.heading="Check both connections before starting";
    test.line1="1. Slide both Joy-Cons into place, then hold L and R together to verify the inputs.";
    test.line2="2. Tap Keep Bluetooth only after confirming both Joy-Cons work when fully attached.";
    assert(strlen(test.heading)>=38 && strlen(test.line1)>=82 && strlen(test.line2)>=82);
    capture("build/preview-long.rgba",test);
    return 0;
}
