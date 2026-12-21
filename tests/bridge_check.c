#include "../bridge/check.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    assert(!(LEFT_BUTTONS & ((1u<<18)|(1u<<19)|(1u<<10)|(1u<<7)|15)));
    assert(LEFT_BUTTONS==((1<<4)|(1<<6)|(1<<8)|(1<<11)|(15<<12)));
    Check c={0};
    check_buttons(&c,1,true,true,true,true,true);
    check_buttons(&c,1101,true,true,true,true,true);
    assert(!c.pass);
    check_buttons(&c,1300,true,false,false,false,false);
    check_buttons(&c,1500,true,true,true,false,true);
    check_buttons(&c,2800,true,true,true,false,true);
    assert(!c.pass);
    check_buttons(&c,3000,true,true,true,true,true);
    check_buttons(&c,3999,true,true,true,true,true);
    assert(!c.pass);
    check_buttons(&c,4000,true,true,true,true,true);
    assert(c.pass);
    check_buttons(&c,4100,false,true,true,true,true);
    assert(!c.pass && !c.released);
    puts("PASS: left controls only, no HOME or capture, release, matching handheld L+R, timing, loss");
}
