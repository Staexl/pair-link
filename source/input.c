#include <switch.h>
#include "logic.h"

// libnx types the command 808 result as HidNpadInterfaceType, but the
// service returns nn::hid::system::UniquePadInterface. Their rail and
// Bluetooth values differ. See https://www.switchbrew.org/wiki/HID_services#UniquePadInterface
typedef enum {
    UniquePadInterface_Embedded=0,
    UniquePadInterface_Rail=1,
    UniquePadInterface_Bluetooth=2,
    UniquePadInterface_Usb=3
} UniquePadInterface;

static Physical physical_link(HidNpadInterfaceType raw) {
    switch ((UniquePadInterface)raw) {
        case UniquePadInterface_Rail: return RAIL;
        case UniquePadInterface_Bluetooth: return BT;
        default: return OTHER;
    }
}

// Inventory is independent of the per-application Npad slots. Never infer
// absence when HID was unable to enumerate a controller or switched modes.
void scan_physical(Snapshot *s) {
    HidsysUniquePadId ids[16];
    s32 n=0;
    s->physical_left=s->physical_right=UNCERTAIN;
    s->scan_error=hidsysGetUniquePadIds(ids,16,&n);
    if (s->scan_error) return;
    if (n<0 || n>16) {
        s->scan_error=UINT32_MAX;
        return;
    }
    unsigned left=ABSENT, right=ABSENT;
    for (s32 i=0;i<n;i++) {
        HidsysUniquePadType kind;
        HidNpadInterfaceType iface;
        for (s32 j=0;j<i;j++) {
            if (ids[i].id==ids[j].id) {
                s->scan_error=UINT32_MAX;
                return;
            }
        }
        Result rc=hidsysGetUniquePadType(ids[i],&kind);
        if (rc) {
            s->scan_error=rc;
            return;
        }
        unsigned *side;
        if (kind==HidsysUniquePadType_LeftController) side=&left;
        else if (kind==HidsysUniquePadType_RightController) side=&right;
        else continue;
        if (*side!=ABSENT) {
            *side=MULTIPLE;
            continue;
        }
        // A known side stays present even when the interface query fails.
        rc=hidsysGetUniquePadInterface(ids[i],&iface);
        if (rc) {
            if (!s->scan_error) s->scan_error=rc;
            *side=OTHER;
        } else {
            *side=physical_link(iface);
        }
    }
    s->physical_left=left;
    s->physical_right=right;
}

static void take_side(Snapshot *s, bool right, unsigned player, HidNpadCommonState pad) {
    const u32 a=pad.attributes;
    const u32 specific=HidNpadAttribute_IsLeftWired|HidNpadAttribute_IsRightWired;
    const u32 mask=right ? HidNpadAttribute_IsRightWired : HidNpadAttribute_IsLeftWired;
    bool wired=(a & mask) || ((a & HidNpadAttribute_IsWired) && !(a & specific));
    Connection link=player==HANDHELD_PLAYER ? ON_RAIL : wired ? CONNECTED : WIRELESS;
    if (right) {
        s->right=link;
        s->right_player=player;
        s->r=(pad.buttons & HidNpadButton_R)!=0;
    } else {
        s->left=link;
        s->left_player=player;
        s->l=(pad.buttons & HidNpadButton_L)!=0;
    }
}

void read_pads(Snapshot *s) {
    s->left=s->right=MISSING;
    s->left_player=s->right_player=s->pair=0;
    s->l=s->r=false;
    const HidNpadIdType handheld=HidNpadIdType_Handheld;
    HidNpadCommonState d={0};
    const u32 connected=HidNpadAttribute_IsConnected;
    const u32 left=HidNpadAttribute_IsLeftConnected, right=HidNpadAttribute_IsRightConnected;
    const u32 wired=HidNpadAttribute_IsWired|HidNpadAttribute_IsLeftWired|HidNpadAttribute_IsRightWired;
    if ((hidGetNpadStyleSet(handheld) & HidNpadStyleTag_NpadHandheld) &&
        hidGetNpadStatesHandheld(handheld,&d,1) && (d.attributes & connected)) {
        u32 types=hidGetNpadDeviceType(handheld);
        if ((types & HidDeviceTypeBits_HandheldLeft) || (d.attributes & left))
            take_side(s,false,HANDHELD_PLAYER,d);
        if ((types & HidDeviceTypeBits_HandheldRight) || (d.attributes & right))
            take_side(s,true,HANDHELD_PLAYER,d);
    }
    for (unsigned i=0;i<8;i++) {
        HidNpadIdType id=(HidNpadIdType)i;
        u32 style=hidGetNpadStyleSet(id);
        if ((style & HidNpadStyleTag_NpadJoyDual) && hidGetNpadStatesJoyDual(id,&d,1) &&
            (d.attributes & connected)) {
            // A complete pair takes precedence over any spare single Joy-Con.
            // Only sample L and R from that pair when validating Bluetooth.
            if ((d.attributes & (left|right|wired))==(left|right) &&
                s->left!=ON_RAIL && s->right!=ON_RAIL) {
                s->pair=i+1;
                take_side(s,false,i+1,d);
                take_side(s,true,i+1,d);
                return;
            }
            if ((d.attributes & left) && s->left==MISSING) take_side(s,false,i+1,d);
            if ((d.attributes & right) && s->right==MISSING) take_side(s,true,i+1,d);
        }
        if (s->left==MISSING && (style & HidNpadStyleTag_NpadJoyLeft) &&
            hidGetNpadStatesJoyLeft(id,&d,1) && (d.attributes & connected))
            take_side(s,false,i+1,d);
        if (s->right==MISSING && (style & HidNpadStyleTag_NpadJoyRight) &&
            hidGetNpadStatesJoyRight(id,&d,1) && (d.attributes & connected))
            take_side(s,true,i+1,d);
    }
}
