// Host-only process and rail service doubles. No Switch APIs are called.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../source/logic.h"

#define PAIR_STOP_HOST_TEST
#define MAKERESULT(m,d) (((d)<<9)|(m))
#define R_VALUE(x) ((x)&0x3fffff)
typedef uint64_t u64;
typedef uint32_t Result;

static u64 clock_ms, pid;
static unsigned right, attempts, scans, change_at;
static Result query_error, scan_error, stop_error, service_error;
static u64 milliseconds(void) { return clock_ms; }
static Result pmdmntInitialize(void) { return 0; }
static void pmdmntExit(void) {}
static Result pmdmntGetProcessId(u64 *out, u64 program) {
    assert(program==UINT64_C(0x00FF5241494C5047));
    *out=pid;
    return query_error;
}
static Result pmshellInitialize(void) { return service_error; }
static void pmshellExit(void) {}
static Result pmshellTerminateProcess(u64 target) {
    assert(pid==42 && target==pid && !query_error && !scan_error);
    assert(right==ABSENT || right==BT);
    assert(!attempts);
    ++attempts;
    return stop_error;
}
void scan_physical(Snapshot *s) {
    ++scans;
    if (scans==change_at) right=RAIL;
    s->physical_right=right;
    s->scan_error=scan_error;
}

#include "../bridge/pair_launch.c"

static Link begin(unsigned link) {
    pid=42;
    clock_ms=500;
    right=link;
    scans=attempts=change_at=0;
    query_error=scan_error=stop_error=service_error=0;
    Link a={0};
    refresh_helper(&a,clock_ms);
    assert(a.active && !a.lookup_failed);
    request_stop(&a,0,clock_ms);
    assert(a.stop.phase==STOP_DETACH && a.stop.pid==42);
    return a;
}

static void advance(Link *a, unsigned samples) {
    while (samples--) {
        clock_ms+=50;
        check_stop(a,clock_ms,false);
    }
}

int main(void) {
    Link a={0};
    request_stop(&a,0,0);
    assert(a.stop.phase==STOP_IDLE);
    unsigned rejected[]={RAIL,MULTIPLE,OTHER,UNCERTAIN,99};
    for (unsigned i=0;i<sizeof rejected/sizeof *rejected;i++) {
        a=begin(rejected[i]);
        advance(&a,300);
        assert(!attempts && a.stop.phase==STOP_TIMEOUT);
    }
    a=begin(ABSENT);
    scan_error=9;
    advance(&a,300);
    assert(!attempts && a.stop.phase==STOP_TIMEOUT);
    a=begin(BT);
    advance(&a,20);
    check_stop(&a,clock_ms+50,true);
    advance(&a,40);
    assert(!attempts && a.stop.phase==STOP_CANCELLED);
    a=begin(ABSENT);
    advance(&a,20);
    right=RAIL;
    advance(&a,1);
    right=BT;
    advance(&a,20);
    assert(!attempts);
    advance(&a,1);
    assert(attempts==1 && a.active && !a.stopped && a.stop.phase==STOP_CONFIRM);
    advance(&a,5);
    assert(attempts==1 && a.active && !a.stopped);
    query_error=MAKERESULT(15,1);
    advance(&a,3);
    assert(a.stopped && !a.active && a.stop.phase==STOP_DONE);
    a=begin(BT);
    change_at=22; // Reattachment between the final PID check and the stop command.
    advance(&a,30);
    assert(!attempts && !a.stop.stable);
    a=begin(ABSENT);
    advance(&a,20);
    clock_ms+=500;
    advance(&a,1);
    assert(!attempts);
    a=begin(BT);
    pid=43;
    advance(&a,21);
    assert(!attempts && a.stop.phase==STOP_CHANGED);
    a=begin(BT);
    pid=0;
    advance(&a,21);
    assert(!attempts && a.stop.phase==STOP_UNKNOWN);
    a=begin(BT);
    query_error=99;
    advance(&a,21);
    assert(!attempts && a.stop.phase==STOP_UNKNOWN);
    a=begin(BT);
    query_error=MAKERESULT(15,1);
    advance(&a,21);
    assert(!attempts && a.stop.phase==STOP_DONE);
    a=begin(BT);
    service_error=50;
    advance(&a,21);
    assert(!attempts && a.stop.phase==STOP_FAILED);
    a=begin(BT);
    stop_error=51;
    advance(&a,80);
    assert(attempts==1 && a.stop.phase==STOP_FAILED && !a.stopped);
    a=begin(ABSENT);
    advance(&a,82);
    assert(attempts==1 && a.stop.phase==STOP_UNKNOWN && !a.stopped);
    a=begin(ABSENT);
    advance(&a,21);
    pid=43;
    advance(&a,2);
    assert(attempts==1 && a.stop.phase==STOP_CHANGED && !a.stopped);
    puts("PASS: detached interval, cancellation, timeout, rail recheck, exact PID, service failures, one request, exit confirmation");
    return 0;
}
