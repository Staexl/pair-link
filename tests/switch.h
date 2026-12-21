#pragma once
/* Minimal host substitute for the libnx calls used by source/input.c.
   Include this directory only for the simulated-input test. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint32_t u32, Result;
typedef uint64_t u64;
typedef int32_t s32;
#define R_SUCCEEDED(rc) ((rc) == 0)
#define R_FAILED(rc) ((rc) != 0)

typedef enum {
    HidNpadIdType_No1, HidNpadIdType_No2, HidNpadIdType_No3, HidNpadIdType_No4,
    HidNpadIdType_No5, HidNpadIdType_No6, HidNpadIdType_No7, HidNpadIdType_No8,
    HidNpadIdType_Handheld = 0x20
} HidNpadIdType;
enum {
    HidNpadStyleTag_NpadFullKey = 1,
    HidNpadStyleTag_NpadHandheld = 2,
    HidNpadStyleTag_NpadJoyDual = 4,
    HidNpadStyleTag_NpadJoyLeft = 8,
    HidNpadStyleTag_NpadJoyRight = 16,
    HidDeviceTypeBits_HandheldLeft = 4,
    HidDeviceTypeBits_HandheldRight = 8,
    HidDeviceTypeBits_JoyLeft = 16,
    HidDeviceTypeBits_JoyRight = 32,
    HidNpadAttribute_IsConnected = 1,
    HidNpadAttribute_IsWired = 2,
    HidNpadAttribute_IsLeftConnected = 4,
    HidNpadAttribute_IsLeftWired = 8,
    HidNpadAttribute_IsRightConnected = 16,
    HidNpadAttribute_IsRightWired = 32,
    HidNpadButton_L = 64,
    HidNpadButton_R = 128
};
typedef struct {
    u64 sampling_number, buttons;
    u32 attributes;
} HidNpadCommonState;
typedef HidNpadCommonState HidNpadHandheldState, HidNpadJoyDualState,
                           HidNpadJoyLeftState, HidNpadJoyRightState;

u32 hidGetNpadStyleSet(HidNpadIdType id);
u32 hidGetNpadDeviceType(HidNpadIdType id);
size_t hidGetNpadStatesHandheld(HidNpadIdType id, HidNpadHandheldState *out, size_t count);
size_t hidGetNpadStatesJoyDual(HidNpadIdType id, HidNpadJoyDualState *out, size_t count);
size_t hidGetNpadStatesJoyLeft(HidNpadIdType id, HidNpadJoyLeftState *out, size_t count);
size_t hidGetNpadStatesJoyRight(HidNpadIdType id, HidNpadJoyRightState *out, size_t count);

typedef struct { u64 id; } HidsysUniquePadId;
typedef enum {
    HidsysUniquePadType_Embedded, HidsysUniquePadType_FullKeyController,
    HidsysUniquePadType_RightController, HidsysUniquePadType_LeftController,
    HidsysUniquePadType_DebugPadController
} HidsysUniquePadType;
typedef enum {
    HidNpadInterfaceType_Bluetooth = 1, HidNpadInterfaceType_Rail,
    HidNpadInterfaceType_USB, HidNpadInterfaceType_Unknown4
} HidNpadInterfaceType;
Result hidsysGetUniquePadIds(HidsysUniquePadId *out, s32 count, s32 *total);
Result hidsysGetUniquePadType(HidsysUniquePadId id, HidsysUniquePadType *out);
Result hidsysGetUniquePadInterface(HidsysUniquePadId id, HidNpadInterfaceType *out);
