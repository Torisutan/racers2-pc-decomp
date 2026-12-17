#ifndef LR2_NVRSYSTEM_H
#define LR2_NVRSYSTEM_H

// cNVRInterface -- the platform memory-card ("non-volatile RAM") interface. PS2 compiland `NVR system.cpp`
// (LR2.MAP); header named after it per rule 9. PC rows 0x004c1cd0..0x004c1d70 (currently unattributed).
// Evidence: docs/ai/discovery/Secondaries.md s6.
//   - GetNVRSystem 0x004c1d30 = PS2 0x00359e10 (static): returns the function-local static NVRInterface
//     (PC 0x0067a3e0, PS2 `NVRInterface$2128`, sib #39880) -- MSVC local-static guard.
//   - base vtable PC 0x005364c0 = PS2 cNVRInterface::__vt 0x003a06f0 (sib #39879); slot order = PS2.
//   - the PC concrete class (vptr 0x0053648c, ctor 0x004c1cd0) has no attested name; its CreateResource
//     0x004c1d00 is `xor eax,eax; ret 0x18` (6 args).
// Parameter types are the PS2 manglings; return types not attested by a body are [inferred].
struct cNVRInterface {
    struct sResource;                                   // PS2 cNVRInterface::sResource (layout not needed yet)

    static cNVRInterface *GetNVRSystem();               // 0x004c1d30 (PS2 0x00359e10)

    virtual ~cNVRInterface();                           // slot 0
    virtual int  OnBootCheck(sResource *r) = 0;         // slot 1  [ret inferred]
    virtual sResource *CreateResource(signed char *a, signed char *b, signed char *c,
                                      int d, int e, signed char *f) = 0;   // slot 2 (PC impl 0x004c1d00)
    virtual void DestroyResource(sResource *r) = 0;     // slot 3
    // slots 4..12 (GetNVRStatusInfo, InterrorgateNVRDevice, OpenNVRFile, SeekNVRFile, ReadNVRFile,
    // WriteNVRFile, FormatNVRDevice, CloseNVRFile, ResourceSync): signatures not yet needed by any body --
    // TODO declare them from the PS2 manglings before anything constructs a cNVRInterface.
};

#endif // LR2_NVRSYSTEM_H
