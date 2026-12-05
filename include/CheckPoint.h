#ifndef LR2_CHECKPOINT_H
#define LR2_CHECKPOINT_H

#include "LegoBricks.h"   // cGeneralStatic spine -- the real base InitialiseObject (0x004a3de0)
#include "Maths.h"
#include "InitGeneralStatic.h"

#include "Object.h"   // cObject spine -- the real base methods (InitialiseObject 0x004a2f10 / ShutDownObject 0x004a2fe0)

// CheckPoint.cpp — the race checkpoint / lap-counting system (cCheckPoint / cCheckPointSupervisor /
// cCheckPointObjectInfo). PS2 oracle: CheckPoint.cpp. PC cluster ~0x004bb910-0x004bcf60. Registration:
// cCheckPointSupervisor obj vtable 0x005361d0 (size 0x368), cCheckPoint obj vtable 0x0053617c (size 0x180).
// Checkpoint id lives at cCheckPoint+0xb8; the supervisor keeps a checkpoint pointer array @+0x68.

struct cCheckPoint;
// PAL 0x264850 and PC 0x4bbf60 copy these descriptor fields.
struct sInitCheckPointSupervisor : sInitCObject {
    int lapCheckPoint;   // +0x34 [inferred] lap-line checkpoint id
    int numCheckPoints; // +0x38 [inferred] course checkpoint count
};
struct cGeneralMobile;

// The object hanging off cGeneralMobile+0x58 whose vtable slot 5 (+0x14) returns its {x,y,z} position
// (copied as three plain dwords). Placeholder-virtual view so the slot-5 vcall emits `call [reg+0x14]`.
struct cMobilePosSource {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void v4() {}
    virtual int *GetPos();                      // slot 5 (+0x14)
};

// ShutDownObject callees (declared-only, uniquely-named views to stay clear of the dup ratchet):
// the cApplication editor gate, the sub-object @+0x58 (its own ShutDownObject slot 7 + scalar-dtor slot 0),
// and the cObject base teardown.
struct cCPSApp {   // cApplication vtable-view; only slot 5 (IsEditor, +0x14) is pinned
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void v4() {}
    virtual int  IsEditor();   // slot 5 (+0x14)
};
#include "Application.h"   // cApplication::GetApp() @0x0049a760 -- the canonical static getter
struct cCPSSub {   // sub-object @cCheckPointSupervisor+0x58
    virtual void ScalarDtor(char flags);   // slot 0 (+0x00)
    virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void InitialiseObject();       // slot 4 (+0x10)
    virtual void v5() {} virtual void v6() {}
    virtual void ShutDownObject();         // slot 7 (+0x1c)
};

// CONSUMER VTABLE VIEW (not a canonical type). Each cCheckPoint holds a pointer at +0x54 to an object
// whose vtable slot 5 (byte 0x14) returns its world position as a float[3]. VisualiseCPLinks is the only
// caller that needs it, and the OG reaches it purely by offset + slot, so this models exactly those two
// facts and nothing else. TODO: identify the real class (PS2 goes through a SECONDARY base at +0x50 ->
// +0x58 and slot 0x1c, i.e. PC slot + 8, so it is a multiply-inherited type).
struct cCPPositionSource {
    virtual void v00() {} virtual void v01() {} virtual void v02() {} virtual void v03() {} virtual void v04() {}
    virtual const struct Vector *GetPosition();   // slot 5 (byte 0x14)
};

struct cLapTimerManager;
struct cLapTimer;
struct cModel;

// cCheckPointObjectInfo -- the per-racer checkpoint/lap record the supervisor keeps for each registered
// object (0x44 bytes). Field layout from the PC ctor/ResetInfo/IncrementLap/RegisterObject bodies
// (03.12.2026). [names inferred unless noted]
struct cCheckPointObjectInfo {
    cGeneralMobile *m_mobile;      // +0x00  the tracked racer
    Vector m_lastPos;              // +0x04  stored racer position used by the crossing test
    int    m_lastCheckPoint;       // +0x10  ID of the most recently crossed checkpoint
    int    m_nextCheckPoint;       // +0x14  selected outgoing checkpoint ID
    float  m_nextDistance;         // +0x18  distance to that checkpoint (zero on crossing)
    Vector m_toCheckPoint;         // +0x1c  displacement from racer to checkpoint centre
    int    _unk28;                 // +0x28
    int    m_lap;                  // +0x2c  lap count (IncrementLap)
    int    m_numLaps;              // +0x30  RegisterObject copies the supervisor's +0x60
    float  m_lapPosition;          // +0x34  fractional position along the lap
    unsigned int m_flags;          // +0x38  2 = first line, 4 = crossed, 8 = lap counted
    int    m_i3c;                  // +0x3c  race position, one-based; zero before the first ranking pass
    cLapTimer *m_timer;            // +0x40  owning lap timer (RegisterObject: cLapTimerManager::GetLapTimer)
    cCheckPointObjectInfo(cGeneralMobile *mobile = 0, int idx = 0);   // 0x004bca20 (PS2 0x2648f0)
    ~cCheckPointObjectInfo();      // 0x00479030 (ICF-folded empty stub) [declared-only]
    void IncrementLap(int lapLimit, int wrap);  // 0x004bcba0 (PS2 IncrementLap__21cCheckPointObjectInfoFii)
    void ResetInfo();                           // 0x004bcb10 (PS2 0x002659d0)
};
typedef char _chk_cCPOI_timer[((unsigned)&((cCheckPointObjectInfo *)0)->m_timer == 0x40) ? 1 : -1];
typedef char _chk_cCPOI_size[(sizeof(cCheckPointObjectInfo) == 0x44) ? 1 : -1];

// A real cObject subclass (03.12.2026; size 0x368 = GetObjectSize). The out-of-line dtor makes the
// compiler emit the vtable restore (0x005361d0) and the reverse m_objects[] element-dtor loop.
struct cCheckPointSupervisor : cObject {
    cLapTimerManager *m_lapTimers;              // +0x58  built by InitialiseObject outside the editor
    int   m_systemReset;                        // +0x5c  ResetCheckPointSystem raises it
    int   m_numLaps;                            // +0x60  copied into each record's +0x30; GetLapTimer arg
    int   m_wrapLaps;                           // +0x64  passed to IncrementLap
    // +0x68: count of registered checkpoints, immediately followed by the checkpoint pointers -- ids are
    // 1-BASED and RegisterCheckPoint writes [this + 0x68 + id*4], i.e. m_checkPoints[id - 1].
    int   m_numCheckPoints;                     // +0x68
    cCheckPoint *m_checkPoints[50];             // +0x6c
    int   m_lapCheckPoint;                      // +0x134 id of the lap-line checkpoint (CalculateLapLinePos)
    int   m_numObjects;                         // +0x138 registered records
    int   m_numRacers;                          // +0x13c RegisterObject(flag != 0) count
    cCheckPointObjectInfo m_objects[8];         // +0x140 (stride 0x44)
    int   m_numFinished;                        // +0x360 records past their lap limit
    int   _unk364;                              // +0x364
    cCheckPointSupervisor(sInitCheckPointSupervisor &init);   // 0x004bbf60
    ~cCheckPointSupervisor();                   // 0x004bc020 (vtable 0x005361d0)
    // 0x004bc050 (slot 4; PS2 InitialiseObject__21cCheckPointSupervisorFv 0x264a20) -- outside the
    // editor, build the lap-timer manager into +0x58 from an sInitCObject descriptor; then the cObject
    // base init; then (again outside the editor) run the sub-object own InitialiseObject.
    void InitialiseObject();
    int  GetObjectSize();                       // 0x004bbff0  return 0x368
    void ShutDownObject();                      // 0x004bc110 (slot 7) editor-gated sub-obj shutdown + base + sub-obj delete
    void RegisterCheckPoint(cCheckPoint *cp);   // 0x004bc580  checkpoints[cp->id] = cp
    cCheckPointObjectInfo *RegisterObject(cGeneralMobile *obj, int flag);  // 0x004bc5a0  find-or-append the object's info record
    void ResetCheckPointSystem();               // 0x004bc160 (PS2 0x264c50) reset every object-info record + flags
    static int VisualisationOn;                 // PAL map names this class static
    virtual int objSlot6(float dt);             // 0x004bc1c0  UpdateObject(float), cObject virtual slot 6
    void ResetTimers();                         // 0x004bc700  clear each registered object's timer fields
    // 0x004bc860 (PS2 VisualiseCPLinks__21cCheckPointSupervisorFv @0x2655b0) -- editor-only debug
    // draw: a yellow cylinder from each checkpoint to each of its (up to 4) linked checkpoints.
    void VisualiseCPLinks();
    // Lap-line interpolant between two checkpoints. PS2 CalculateLapLinePos__21cCheckPointSupervisorFiifi.
    float CalculateLapLinePos(int from, int to, float t, int flag);   // 0x004bc7a0
    void StartTimers();                         // 0x004bc760  un-pause each registered object's timer
    void ChangeRegisteredObject(cGeneralMobile *from, cGeneralMobile *to);  // 0x004bc690
    void *ScalarDeletingDtor(char flags);       // 0x004bc000  ??_G scalar deleting dtor (vtable slot 0)
};

typedef char _chk_cCPS_objs[((unsigned)&((cCheckPointSupervisor *)0)->m_objects == 0x140) ? 1 : -1];
typedef char _chk_cCPS_size[(sizeof(cCheckPointSupervisor) == 0x368) ? 1 : -1];

// cCheckPoint -- a cGeneralStatic (0xb4) subclass, size 0x180 (GetObjectSize). [names inferred]
// Course descriptor and runtime object copy this polygon as one value (PC 0x004bb9f0).
// The PAL constructor copies ten vertices between the vertex count and the plane normal.
struct sCheckPointPolygon {             // [inferred]
    int vertexCount;
    Vector vertices[10];
    Vector normal;
    Vector centre;
};
typedef char _chk_sCheckPointPolygon_size[(sizeof(sCheckPointPolygon) == 0x94) ? 1 : -1];

struct sInitCheckPoint : sInitGeneralStatic {
    int id;                             // +0xdc
    int links[4];                       // +0xe0
    float linkWeights[4];               // +0xf0
    float linePos;                      // +0x100
    sCheckPointPolygon polygon;         // +0x104
    float radius;                       // +0x198
};
typedef char _chk_sInitCheckPoint_polygon[((unsigned)&((sInitCheckPoint *)0)->polygon == 0x104) ? 1 : -1];
typedef char _chk_sInitCheckPoint_size[(sizeof(sInitCheckPoint) == 0x19c) ? 1 : -1];

struct cCheckPoint : cGeneralStatic {
    cCheckPointSupervisor *m_supervisor;         // +0xb4  owning supervisor, resolved from the course descriptor
    int    m_id;                                // +0xb8  1-based id (RegisterCheckPoint)
    int    m_links[4];                          // +0xbc  linked checkpoint ids (0 = none)
    float  m_linkWeights[4];                    // +0xcc  per-link decay (CalculateLapLinePos)
    float  m_linePos;                           // +0xdc  position along the lap line
    sCheckPointPolygon m_polygon;               // +0xe0
    float  m_radius;                            // +0x174
    cModel *m_savedModel;                       // +0x178 render model saved at init, restored at shutdown
    cModel *m_savedModel2;                      // +0x17c
    cCheckPoint(sInitCheckPoint &init);         // 0x004bb9f0
    virtual int GetObjectSize();                       // 0x004bbb00  return 0x180
    virtual void objSlot4();                    // 0x004bbb10  (vtable slot 4): base init + flags + helper
    virtual void objSlot7();                      // 0x004bbb50  restore the saved render model, tail-call teardown
    int DoObjectToCPCheck(const cCheckPointObjectInfo *info, float dt, float &distanceSquared); // 0x004bbb70
};
typedef char _chk_cCheckPoint_id[((unsigned)&((cCheckPoint *)0)->m_id == 0xb8) ? 1 : -1];
typedef char _chk_cCheckPoint_line[((unsigned)&((cCheckPoint *)0)->m_linePos == 0xdc) ? 1 : -1];
typedef char _chk_cCheckPoint_vertices[((unsigned)&((cCheckPoint *)0)->m_polygon.vertices == 0xe4) ? 1 : -1];
typedef char _chk_cCheckPoint_normal[((unsigned)&((cCheckPoint *)0)->m_polygon.normal == 0x15c) ? 1 : -1];
typedef char _chk_cCheckPoint_radius[((unsigned)&((cCheckPoint *)0)->m_radius == 0x174) ? 1 : -1];
typedef char _chk_cCheckPoint_size[(sizeof(cCheckPoint) == 0x180) ? 1 : -1];

#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// BOTH registries in this TU derive from cClassRegistration. Each file-scope initializer runs the base
// ctor with its class name and then overwrites the base vtable with its own. The two ctor declarations
// were added together (37l) because CheckPoint.h has TWO includers -- src/checkpoint and src/racer -- so
// one header edit re-gates both dirs and a second edit would cost the same again.
struct cRegisterCheckPoint : cClassRegistration {
    cRegisterCheckPoint();                                     // 0x004bccc0  initializer; "cCheckPoint"
                                                               // @0x0054a424, obj @0x0067a008, vt 0x00536238
    void *MakeGameObj(int version, void *initData);            // 0x004bcce0  new(0x180) + cCheckPoint ctor
};

struct cRegisterCheckPointSupervisor : cClassRegistration {
    cRegisterCheckPointSupervisor();            // 0x004bcc20 [DECLARED-ONLY as of 37l; initialiser not yet
                                                //  decoded -- expected at FACTORY-0x20, NOT yet confirmed]
    int GetVersionNum();                        // 0x004ba110  return 3
    void *MakeGameObj(int version, void *initData);           // 0x004bcc40  new(0x368) + supervisor ctor
};

#endif // LR2_CHECKPOINT_H
