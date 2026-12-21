/* Host fixtures only. Build with gcc -Itests tests/input_test.c source/input.c */
#include "switch.h"
#include "../source/logic.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    u32 style, types;
    HidNpadCommonState handheld, dual, left, right;
} Slot;
static Slot slots[HidNpadIdType_Handheld + 1];

u32 hidGetNpadStyleSet(HidNpadIdType id) {
    assert(id <= HidNpadIdType_No8 || id == HidNpadIdType_Handheld);
    return slots[id].style;
}
u32 hidGetNpadDeviceType(HidNpadIdType id) { return slots[id].types; }

static size_t sample(HidNpadCommonState state, HidNpadCommonState *out, size_t count) {
    assert(out && count > 0);
    if (!state.sampling_number) return 0;
    *out = state;
    return 1;
}
size_t hidGetNpadStatesHandheld(HidNpadIdType id, HidNpadCommonState *out, size_t count) {
    return sample(slots[id].handheld, out, count);
}
size_t hidGetNpadStatesJoyDual(HidNpadIdType id, HidNpadCommonState *out, size_t count) {
    return sample(slots[id].dual, out, count);
}
size_t hidGetNpadStatesJoyLeft(HidNpadIdType id, HidNpadCommonState *out, size_t count) {
    return sample(slots[id].left, out, count);
}
size_t hidGetNpadStatesJoyRight(HidNpadIdType id, HidNpadCommonState *out, size_t count) {
    return sample(slots[id].right, out, count);
}

typedef struct {
    HidsysUniquePadType type;
    HidNpadInterfaceType iface;
    Result type_error, iface_error;
} Device;
static Device devices[16];
static s32 device_count;
static Result list_error;
static bool duplicate_id;

Result hidsysGetUniquePadIds(HidsysUniquePadId *out, s32 count, s32 *total) {
    if (list_error) return list_error;
    *total = device_count;
    for (s32 i = 0; i < device_count && i < count; ++i) out[i].id = (u64)i + 1;
    if (duplicate_id && device_count>=3 && count>=3) out[2]=out[1];
    return 0;
}
static Device *lookup(HidsysUniquePadId id) {
    assert(id.id && id.id <= 16 && id.id <= (u64)device_count);
    return &devices[id.id - 1];
}
Result hidsysGetUniquePadType(HidsysUniquePadId id, HidsysUniquePadType *out) {
    Device *d = lookup(id);
    if (!d->type_error) *out = d->type;
    return d->type_error;
}
Result hidsysGetUniquePadInterface(HidsysUniquePadId id, HidNpadInterfaceType *out) {
    Device *d = lookup(id);
    if (!d->iface_error) *out = d->iface;
    return d->iface_error;
}

enum {
    C = HidNpadAttribute_IsConnected,
    LC = HidNpadAttribute_IsLeftConnected,
    RC = HidNpadAttribute_IsRightConnected,
    L = HidNpadButton_L,
    R = HidNpadButton_R
};
static HidNpadCommonState state(u32 attributes, u64 buttons) {
    return (HidNpadCommonState){.sampling_number=1, .attributes=attributes, .buttons=buttons};
}
static void expect_input(Snapshot *s, Connection left, unsigned lp,
                         Connection right, unsigned rp, unsigned pair, u64 keys) {
    read_pads(s);
    assert(s->left == left && s->left_player == lp);
    assert(s->right == right && s->right_player == rp);
    assert(s->pair == pair);
    assert(s->l == !!(keys & L) && s->r == !!(keys & R));
}
static void test_players(void) {
    Snapshot s = {.physical_left=BT, .physical_right=RAIL, .rails=ON};
    /* Missing samples and stale attributes must not light either button. */
    slots[0].style = HidNpadStyleTag_NpadJoyLeft;
    slots[7].style = HidNpadStyleTag_NpadJoyRight;
    slots[7].right = state(0,R);
    expect_input(&s,MISSING,0,MISSING,0,0,0);

    /* A stale dual style during a transition cannot hide a live single. */
    slots[0].style |= HidNpadStyleTag_NpadJoyDual;
    slots[0].left = state(C,L);
    slots[7].right = state(C,R);
    expect_input(&s,WIRELESS,1,WIRELESS,8,0,L|R);
    slots[0].dual = state(LC|RC,L|R);
    slots[0].left = state(C,R);
    slots[7].right = state(C,L);
    expect_input(&s,WIRELESS,1,WIRELESS,8,0,0);

    /* An earlier spare cannot supply L to a complete pair on another player. */
    slots[0].left = state(C,L);
    slots[5].style = HidNpadStyleTag_NpadJoyDual;
    slots[5].dual = state(C|LC|RC,R);
    expect_input(&s,WIRELESS,6,WIRELESS,6,6,R);
    memset(slots,0,sizeof slots);
    slots[7].style = HidNpadStyleTag_NpadJoyDual;
    slots[7].dual = state(C|LC|RC,L|R);
    expect_input(&s,WIRELESS,8,WIRELESS,8,8,L|R);
    slots[7].dual = state(C|RC,L|R);
    expect_input(&s,MISSING,0,WIRELESS,8,0,R);
    slots[2].style = HidNpadStyleTag_NpadJoyDual;
    slots[2].dual = state(C|LC,L);
    expect_input(&s,WIRELESS,3,WIRELESS,8,0,L|R);
    memset(slots,0,sizeof slots);
    expect_input(&s,MISSING,0,MISSING,0,0,0);
    assert(s.physical_left == BT && s.physical_right == RAIL && s.rails == ON);
}
static void test_transports(void) {
    Snapshot s = {0};
    const u32 both = C|LC|RC;
    slots[0].style = HidNpadStyleTag_NpadJoyDual;
    slots[0].dual = state(both | HidNpadAttribute_IsWired,L);
    expect_input(&s,CONNECTED,1,CONNECTED,1,0,L);
    slots[0].dual.attributes |= HidNpadAttribute_IsRightWired;
    expect_input(&s,WIRELESS,1,CONNECTED,1,0,L);
    slots[0].dual = state(both | HidNpadAttribute_IsLeftWired,R);
    expect_input(&s,CONNECTED,1,WIRELESS,1,0,R);

    Slot *h = &slots[HidNpadIdType_Handheld];
    h->style = HidNpadStyleTag_NpadHandheld;
    h->types = HidDeviceTypeBits_HandheldRight;
    h->handheld = state(C,0);
    slots[0].dual = state(both,L|R);
    expect_input(&s,WIRELESS,1,ON_RAIL,HANDHELD_PLAYER,0,L);
    h->types = 0;
    h->handheld = state(C|LC,0);
    expect_input(&s,ON_RAIL,HANDHELD_PLAYER,WIRELESS,1,0,R);
    h->handheld = state(both,L|R);
    expect_input(&s,ON_RAIL,HANDHELD_PLAYER,ON_RAIL,HANDHELD_PLAYER,0,L|R);
    h->handheld = state(0,L|R);
    slots[0].dual = state(both,0);
    expect_input(&s,WIRELESS,1,WIRELESS,1,1,0);
    memset(slots,0,sizeof slots);
}
static void expect_scan(Snapshot *s, unsigned left, unsigned right, Result error) {
    scan_physical(s);
    assert(s->physical_left == left && s->physical_right == right);
    assert(s->scan_error == error);
    assert(s->left == MISSING && s->right == WIRELESS && s->right_player == 2);
    assert(s->error == 0 && s->rails == OFF && !s->pair);
}
static void test_inventory(void) {
    /* Command 808 returns UniquePadInterface numbers through an Npad-typed
       output. Use wire numbers in the fixture, independent of the decoder. */
    const HidNpadInterfaceType unique_rail=(HidNpadInterfaceType)1;
    const HidNpadInterfaceType unique_bluetooth=(HidNpadInterfaceType)2;
    assert(unique_rail==HidNpadInterfaceType_Bluetooth);
    assert(unique_bluetooth==HidNpadInterfaceType_Rail);
    Snapshot s = {.right=WIRELESS, .right_player=2, .rails=OFF};
    expect_scan(&s,ABSENT,ABSENT,0);
    devices[0] = (Device){.type=HidsysUniquePadType_FullKeyController, .iface_error=7};
    devices[1] = (Device){.type=HidsysUniquePadType_LeftController, .iface=unique_rail};
    devices[2] = (Device){.type=HidsysUniquePadType_RightController, .iface=unique_bluetooth};
    device_count = 3;
    expect_scan(&s,RAIL,BT,0);
    duplicate_id = true;
    expect_scan(&s,UNCERTAIN,UNCERTAIN,UINT32_MAX);
    duplicate_id = false;
    devices[1].iface = unique_bluetooth;
    expect_scan(&s,BT,BT,0);
    devices[2].iface = unique_rail;
    expect_scan(&s,BT,RAIL,0);
    devices[1].iface = 0;
    devices[2].iface = HidNpadInterfaceType_Unknown4;
    expect_scan(&s,OTHER,OTHER,0);
    devices[2].iface = (HidNpadInterfaceType)5;
    expect_scan(&s,OTHER,OTHER,0);
    devices[2].iface = unique_bluetooth;
    devices[1].iface = HidNpadInterfaceType_USB;
    expect_scan(&s,OTHER,BT,0);

    /* Keep the physical side even if its diagnostic query failed. */
    devices[1].iface_error = 31;
    expect_scan(&s,OTHER,BT,31);
    devices[1].iface_error = 0;
    devices[3] = devices[1];
    device_count = 4;
    expect_scan(&s,MULTIPLE,BT,0);

    /* A partial scan must not report a failed device as absent. */
    devices[3].type_error = 32;
    expect_scan(&s,UNCERTAIN,UNCERTAIN,32);
    list_error = 33;
    expect_scan(&s,UNCERTAIN,UNCERTAIN,33);
    list_error = 0;
    device_count = 17;
    expect_scan(&s,UNCERTAIN,UNCERTAIN,UINT32_MAX);
    device_count = -1;
    expect_scan(&s,UNCERTAIN,UNCERTAIN,UINT32_MAX);
    device_count = 2;
    expect_scan(&s,OTHER,ABSENT,0);
}
int main(void) {
    test_players();
    test_transports();
    test_inventory();
    puts("PASS: simulated Npad samples, player assignment, per-side transport, physical inventory and errors");
    return 0;
}
