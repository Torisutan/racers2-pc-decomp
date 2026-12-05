// SecondaryControls.cpp -- cSecondaryControls, the multi-controller (secondary/co-op) input aggregator.
// PS2 twin: Secondary Controls.cpp. Anchored on PC via cCarBuilderManager::Update (0x468350), whose input
// loop calls IsControllerActive/GetEdgeControlData on its cSecondaryControls* arg. Layout: an active-mask
// bitset @+0x00, then a per-controller sEdgeControlData array (each 0x10 bytes) starting at +0x04.
// Backend base.

#include "SecondaryControls.h"   // cSecondaryControls — canonical home (this TU owns the method bodies)

// Pause-button code tables, indexed by device (joystick slot 6, keyboard slot 10). Also walked by
// Initialise to seed the default per-device mappings (joystick 0x530604..0x53062f, keyboard 0x5305e0..).
extern unsigned int SecJoystickMappings[];   // 0x0053060c
extern unsigned int SecKeyboardMappings[];   // 0x005305e0
// DEFINED HERE: LR2.MAP attests both tables as objects of THIS compiland --
//   0038C0E0 44 .rodata SecKeyboardMappings (Secondary Controls.cpp)   = 11 dwords
//   0038C110 28 .rodata SecJoystickMappings (Secondary Controls.cpp)   =  7 dwords
// The PC lays them out in the same order, back to back, in .rdata: keyboard at 0x005305e0 (44 B),
// joystick at 0x0053060c (28 B). Both are read out of the image at those addresses; .rdata, and
// neither has a WRITE xref, so these are link-time constants:
//   keyboard = {203, 205, 200, 208, 28, 1, 80, 72, 75, 77, 1}
//   joystick = {0, 4, 5, 2, 6, 7, 8}
// GetPauseButton reads keyboard slot 10 / joystick slot 6. The keyboard entries read as input
// codes [inferred]: 203/205/200/208 are the extended arrow keys, 28 Enter, 1 Escape, and
// 72/75/77/80 are the ASCII codes H/K/M/P.
// OG QUIRK, REPRODUCED NOT FIXED: the joystick case of the mapping loop walks
// SecJoystickMappings + 9, i.e. TWO dwords past the 7-entry object, so the OG also consumes the
// adjacent .rdata pair {1, 3} at 0x00530628. The array below is the attested 7 entries; the
// over-read is left to the loop that does it.
unsigned int SecJoystickMappings[7]  = { 0, 4, 5, 2, 6, 7, 8 };                            // 0x0053060c
unsigned int SecKeyboardMappings[11] = { 203, 205, 200, 208, 28, 1, 80, 72, 75, 77, 1 };   // 0x005305e0


// cControllerMapper -- one input mapping slot (24 bytes / 6 ints). Mirrors include/ControlGeneric.h.
#include "ControllerMapper.h"   // cControllerMapper spine (0x18-byte input-mapping record)

// Device resolver singleton @0x549e80 -- vtable slot 4 (+0x10) resolves a (hwId, kind) to a live
// controller id (nonzero => that device is present).
#include "DeviceResolver.h"   // sDeviceResolver [inferred] (shared with ControlGeneric.cpp)

// 4-byte raw read buffer filled by the control interface, then processed into each controller's edge data.
// NOTE: g_inputMgr is actually the cObject* the controls read into (PS2 uVar2); cControlReader::ReadData is
// cControlInterface::ReadController (FUN_004b8250); g_controlInterface is the cControlInterface* @0x54a330.
struct cInputDevice;                                          // the cObject* @0x554470
extern cInputDevice *g_inputMgr;
struct sCtrlReadBuf { char b0; char b1; short w2; };
// cControlReader is the cControlInterface @0x54a330 (only the methods this TU calls are modelled).
struct cControlReader {
    void  ReadData(cInputDevice *dev, sCtrlReadBuf *buf, int i, int notThree);  // ReadController FUN_004b8250
    void  AssignControls(void *owner, int mode, int a, int b);                  // FUN_004b8040
    void *GetController(void *owner, int mode, int createFlag, int deviceId);   // FUN_004b7f60
    void  AddNewMapping(void *owner, int mode, const cControllerMapper &m);     // FUN_004b8220
};
// 0x0054a330 is ONE object; this TU's `cControlReader` view is kept (it models only the slots/fields this
// consumer uses) but now reaches the canonical global by cast -- a cast-only view adds no symbol.
struct cControlInterface;
extern cControlInterface *g_controlInterface;   // 0x0054a330
// sEdgeControlData::CalculateEdgeValues (reconstructed in ControlGeneric.cpp) folds a raw frame into edge data.
#include "EdgeControlData.h"   // sEdgeControlData spine (shared with ControlGeneric.h); oracle CalculateEdgeValues(cControlData&)

// cSecondaryControls::SetControllerActive(int)  (OG FUN_0042b1e0) -- mark controller n active.
void cSecondaryControls::SetControllerActive(int n)
{
    m_activeMask |= (1 << n);
}

// cSecondaryControls::IsControllerActive(int) const  (OG FUN_0042b200) -- test controller n's active bit.
int cSecondaryControls::IsControllerActive(int n) const
{
    return (m_activeMask & (1 << n)) != 0;
}

// cSecondaryControls::GetEdgeControlData(int)  (OG FUN_0042b2b0) -- &m_edge[n] (array of 0x10 @ this+0x04).
void *cSecondaryControls::GetEdgeControlData(int n)
{
    return &m_edge[n];
}

// cSecondaryControls::AnyControllerActivity()  (OG FUN_0042b2c0, PS2 0x32b6e0) -- 1 if any active controller
// has edge data pending (its +0x08 or +0x00 edge field is non-zero). Walks the per-controller edge blocks
// (0x10 stride @ this+0x08). IsControllerActive is out-of-line on PC (inlined on PS2).
int cSecondaryControls::AnyControllerActivity()
{
    int i = 0;
    unsigned *p = &m_edge[0].buttonEdge;           // walk anchored on +0x08: analogEdge = p[2]
    for (; i < 4; i++, p += 4) {
        if (IsControllerActive(i)) {
            if (p[2] != 0 || *p != 0)
                return 1;
        }
    }
    return 0;
}

// cSecondaryControls::GetPauseButton(eDeviceType) const  (OG FUN_0042b370, PS2 0x32b890) -- the pause-
// button code for the device (keyboard=1 uses slot 10, otherwise joystick slot 6). Dead `this`.
unsigned int cSecondaryControls::GetPauseButton(int deviceType) const
{
    unsigned int *table = SecJoystickMappings;
    int idx = 6;
    if (deviceType == 1) {
        table = SecKeyboardMappings;
        idx = 10;
    }
    return table[idx];
}

// cSecondaryControls::ReadSecondaryControllerData(int mask)  (OG FUN_0042b220, PS2 0x32b5b0) -- for each
// controller selected by `mask` that is active, read its raw data from the control interface and fold it
// into that controller's edge data (this + i*0x10 + 4); controller 3's value is also cached at this+0x44.
void cSecondaryControls::ReadSecondaryControllerData(unsigned int mask)
{
    cInputDevice *dev = g_inputMgr;
    for (int i = 0; i < 4; i++) {
        if (mask & (1 << i)) {
            if (IsControllerActive(i)) {
                sCtrlReadBuf buf;
                buf.w2 = 0;
                buf.b0 = 0;
                buf.b1 = 0;
                ((cControlReader *)g_controlInterface)->ReadData(dev, &buf, i, i != 3);
                m_edge[i].CalculateEdgeValues(*(cControlData *)&buf);
                if (i == 3)
                    m_ctrl3Raw = *(int *)&buf;
            }
        }
    }
}

// cSecondaryControls::ReadButtons()  (OG FUN_0042b330, PS2 0x32b750) -- refresh all controllers, then OR
// together the edge data (first dword @ this+4+i*0x10) of every active controller except controller 3.
// On PS2 the read loop is inlined; on PC it is factored into ReadSecondaryControllerData.
unsigned int cSecondaryControls::ReadButtons()
{
    unsigned int mask = 0;
    ReadSecondaryControllerData((unsigned int)-1);
    int i = 0;
    sEdgeControlData *p = m_edge;
    for (; i < 4; i++, p++) {
        if (IsControllerActive(i) && i != 3)
            mask |= p->buttons;
    }
    return mask;
}

// cSecondaryControls::Initialise()  (OG FUN_0042af70, PS2 Initialise__18cSecondaryControlsFv 0x32b0d0,
// 608B) -- detect the (up to) three present controllers, then for each active controller assign it to the
// shared cObject and seed its device-specific default mapping table via the control interface.
//   - 3x device-detect on the resolver @0x549e80: Resolve(0,3)/(1,3)/(0,1) -> SetControllerActive(0/1/2).
//   - loop i=0..3 over active controllers. i!=3: AssignControls(cObj,i,0,0), GetController(cObj,i,0,1)
//     and mark it (+0x174 = 1). i==3: only AssignControls(cObj,3,1,0). Then a switch(i) seeds mappings:
//       case 0/1 (joystick): walk SecJoystickMappings[-2..8], build a 6-int cControllerMapper per slot.
//       case 2   (keyboard): walk SecKeyboardMappings[0..10] + one trailing pause-key mapping.
//       case 3            : 14 fixed mappings (n<2 vs n>=2 split).
// REIMPLEMENTED behavioural floor (large jump-table + 3 nested stack-struct builders => reg-alloc /
// scheduling divergence). cObj = *(cObject**)0x554470 (PS2 uVar2). Backend base.
void cSecondaryControls::Initialise()
{
    cInputDevice *cObj = g_inputMgr;

    if (((sDeviceResolver *)g_inputManager)->Resolve(0, 3))  SetControllerActive(0);
    if (((sDeviceResolver *)g_inputManager)->Resolve(1, 3))  SetControllerActive(1);
    if (((sDeviceResolver *)g_inputManager)->Resolve(0, 1))  SetControllerActive(2);

    for (int i = 0; i < 4; i++) {
        if (!IsControllerActive(i))
            continue;

        if (i != 3) {
            ((cControlReader *)g_controlInterface)->AssignControls(cObj, i, 0, 0);
            void *ctrl = ((cControlReader *)g_controlInterface)->GetController(cObj, i, 0, 1);
            *(int *)((char *)ctrl + 0x174) = 1;
        } else {
            ((cControlReader *)g_controlInterface)->AssignControls(cObj, 3, 1, 0);
        }

        switch (i) {
        case 0:
        case 1: {
            cControllerMapper mapper;
            mapper.key = 3;
            mapper.b = i;
            int n = 0;
            unsigned int *p = SecJoystickMappings - 2;
            do {
                if ((int)p < (int)SecJoystickMappings) {
                    mapper.type = 0;
                    mapper.a = n & 1;
                    mapper.c = 0;
                    mapper.d = n & 1;
                } else {
                    mapper.type = 3;
                    mapper.a = n - 2;
                    mapper.c = 6;
                    mapper.d = *p;
                }
                ((cControlReader *)g_controlInterface)->AddNewMapping(cObj, i, mapper);
                p++;
                n++;
            } while ((int)p < (int)(SecJoystickMappings + 9));
            break;
        }
        case 2: {
            cControllerMapper mapper;
            mapper.key = 1;
            mapper.b = 0;
            mapper.c = 6;
            int n = 0;
            unsigned int *p = SecKeyboardMappings;
            do {
                if ((int)p < (int)(SecKeyboardMappings + 4)) {
                    mapper.type = ((n & 1) != 0) + 1;
                    mapper.a = ((unsigned)n >> 1) & 1;
                    mapper.d = *p;
                } else {
                    mapper.type = 3;
                    mapper.a = n - 4;
                    mapper.d = *p;
                }
                ((cControlReader *)g_controlInterface)->AddNewMapping(cObj, 2, mapper);
                p++;
                n++;
            } while ((int)p < (int)(SecKeyboardMappings + 11));
            mapper.type = 3;
            mapper.a = 9;
            mapper.d = 1;
            ((cControlReader *)g_controlInterface)->AddNewMapping(cObj, 2, mapper);
            break;
        }
        case 3: {
            cControllerMapper mapper;
            mapper.key = 2;
            mapper.b = 0;
            for (int n = 0; n < 0xe; n++) {
                if (n < 2) {
                    mapper.type = 0;
                    mapper.a = n;
                    mapper.c = 3;
                    mapper.d = n;
                } else {
                    mapper.type = 3;
                    mapper.a = n - 2;
                    mapper.c = 6;
                    mapper.d = n - 2;
                }
                ((cControlReader *)g_controlInterface)->AddNewMapping(cObj, 3, mapper);
            }
            break;
        }
        }
    }
}

// cSecondaryControls::KeyboardPauseButtonPressed()  (OG 0x0042b300, 0x25 bytes) -- has the keyboard's
// pause key been pressed this frame? Bail out returning 0 unless keyboard device 2 is active, otherwise
// refresh the keyboard's controller data (mask 4) and hand back bit 6 of the button byte at +0x28.
//
// NAME ATTESTED, and it took the mangled section to find it: LR2.MAP line 12362 lists
// KeyboardPauseButtonPressed__18cSecondaryControlsFv in Secondary Controls.cpp, but the symbol does NOT
// appear in the demangled listing that the class's other nine methods came from. Zero arguments matches
// the plain `c3` terminator (the only other unrowed 0-arg candidate was ShutDown, which this plainly is
// not), and both callees are already-rowed siblings: IsControllerActive 0x0042b200 and
// ReadSecondaryControllerData 0x0042b220.
//
// The early exit really does return 0: the OG falls out of `test eax,eax` straight into `pop esi; ret`
// with eax still zero, rather than loading a constant.
int cSecondaryControls::KeyboardPauseButtonPressed()
{
    if (IsControllerActive(2) == 0)
        return 0;
    ReadSecondaryControllerData(4);
    // The PC body reads the signed first byte of the +0x28 button-edge mask, then applies the keyboard
    // pause bit. The typed byte view is in sEdgeControlData; the unsigned mask mirrors the decompiled
    // expression. SP5 still emits a low-byte load here, so this row remains an unaccepted source floor.
    return ((int)m_edge[2].buttonEdgeByte0 & 0x40u) >> 6;
}
