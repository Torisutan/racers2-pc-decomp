#ifndef LR2_CONTROLLERCONFIG_H
#define LR2_CONTROLLERCONFIG_H

// Controller Config.cpp — cControllerConfig: the per-player controller button-mapping configuration state.
// PS2 oracle: Controller Config.cpp. PC cluster ~0x004158b0-0x00416c00. The live mapping table hangs off
// this+0x104 (each record 8 bytes: {code@+0, button@+4 / dev-face fields}); two player banks (2 + 9 rows).
//
// **`cControllerConfig : cMenuItem` (2026-12-04).** LR2.MAP gives it exactly the cMenuItem widget method set
// (Initialise(cFont*), ShutDown, Begin, End, Update(int&,const sEdgeControlData&), SetClipWindow,
// FindMenuItemBounds) plus its own __vt__17cControllerConfig; the PS2 ctor 0x003297c0 starts with
// __ct__9cMenuItemFi(-1). The PS2 base is the same 0x48 bytes (vptr at +0x44 there, +0 on PC), so every
// derived offset is identical on both builds -- +0x104/+0x17c/+0x180 below are read at the same offsets.
#include "MenuItems.h"   // cMenuItem base + cStringSelect (the two option widgets)

struct sLegoControllerMappings;   // opaque here (TextBox.h); only passed by reference

// sButtonString -- one entry of the JoypadLookupTable / KeyboardLookupTable / AxisLookupTable (LR2.MAP, all in
// Controller Config.cpp): a 16-wide-char button name plus an int. LR2.MAP `__ct__13sButtonStringFPci
// (func,multidef) found in Controller Config.cpp` = sButtonString(char*, int); PS2 0x0032b090, PC 0x004132c0.
// Stride 0x24 from the PC table initializer 0x00413310 (+0x0055ed50 name, +0x0055ed70 int, next name +0x0055ed74).
// Member names are [inferred].
struct sButtonString {
    short m_name[16];   // +0x00  ASCII widened to 16-bit, zero-terminated
    int   m_value;      // +0x20
    // Widens the ASCII name, terminator included; a null name gives "". Out-of-line copy 0x004132c0.
    sButtonString(char *name, int value)
    {
        if (name != 0) {
            char *s = name;
            short *d = m_name;
            do {
                *d++ = *s;
            } while (*s++ != 0);
        } else
            m_name[0] = 0;
        m_value = value;
    }
};
struct cControllerConfig : cMenuItem {
    // The 3rd argument is the oracle eDeviceType enum; modelled as int here (its enumerators are not yet
    // known — only the sentinel value 3 is exercised). [inferred param type]
    int HasOtherPlayerAlreadyMappedThisButton(int button, int code, int deviceType) const;  // 0x00416aa0 (PS2 0x32aff0)
    // 0x004158b0 (PS2 0x3299f0) — slot 2 override: shut down and delete the two option widgets.
    void ShutDown();
    // 0x00416a80 (PS2 GetMapping__17cControllerConfigFR23sLegoControllerMappings) [declared-only]
    void GetMapping(sLegoControllerMappings &out);

    // ---- DATA (only what this TU's reconstructed bodies read; `_unk` = not yet read by any body). ----
    // The PS2 ctor also zeroes 8-byte element arrays at +0x64 (2), +0x74 (9), +0xbc (9), +0x108, and int
    // arrays at +0x10c (15) / +0x14c (11); their types/roles are TODO.
    char           _unk48[0x104 - 0x48];   // +0x48
    sLegoControllerMappings *m_mapping;    // +0x104  live mapping table (HasOtherPlayerAlreadyMappedThisButton)
    char           _unk108[0x148 - 0x108]; // +0x108  (PS2 ctor: 15-int array @+0x10c, roles TODO)
    // +0x148: compared against 0xe by cMenuManager::GetControllerConfigMapping (PC 0x00423980, PS2 0x002a0d90)
    // before GetMapping is allowed; ROLE unattested (0xe reads like a final step/row index). [inferred]
    int            m_f148;                 // +0x148
    char           _unk14c[0x17c - 0x14c]; // +0x14c  (PS2 ctor: 11-int array @+0x14c, roles TODO)
    // The two cStringSelect option widgets. PS2 Initialise 0x00329920 builds both identically (new(0xac),
    // cStringSelect ctor inlined, then their Initialise(font) vcall) -- +0x17c first, +0x180 second; nothing
    // distinguishes their roles yet, so the names are positional. [inferred]
    cStringSelect *m_option0;              // +0x17c
    cStringSelect *m_option1;              // +0x180
    char           _unk184[0x18c - 0x184]; // +0x184  not yet read by any body (size from the new() below)
    cControllerConfig();                   // 0x00415760 (PS2 __ct__17cControllerConfigFv 0x003297c0) [declared-only]
};

// Attested size: `push 0x18c; call operator new` in cMenuManager::CreateSecondaryOnlyMenuItems 0x0041c890.
typedef char _chk_ccc_size[(sizeof(cControllerConfig) == 0x18c) ? 1 : -1];

typedef char _chk_ccc_mapping[((unsigned)&((cControllerConfig *)0)->m_mapping == 0x104) ? 1 : -1];
typedef char _chk_ccc_f148[((unsigned)&((cControllerConfig *)0)->m_f148 == 0x148) ? 1 : -1];
typedef char _chk_ccc_option0[((unsigned)&((cControllerConfig *)0)->m_option0 == 0x17c) ? 1 : -1];

#endif // LR2_CONTROLLERCONFIG_H
