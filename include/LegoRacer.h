#ifndef LR2_LEGORACER_H
#define LR2_LEGORACER_H

#include "Renderer.h"   // cRenderer spine + gpRenderer (0x00549dfc)

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// cLegoRacer — the player/AI racer game object (Lego Racer.cpp; a cLegoCar subclass). Modelled FLAT
// (non-polymorphic) so the accessor bodies keep their raw-offset codegen; slot vcalls go through the
// placeholder-virtual VIEW cLegoRacerVT (the OG primary vtable @*this). Unified 2026-07-19 (was a flat
// owner model in LegoRacer.cpp + a separate polymorphic consumer view in BonusGames.h — both now use
// the flat class + the shared view; BonusGames' "SetControlLock" is FreezeC, slot 29 / +0x74).
#include "ControlData.h"
#include "MagnaTrack.h"
struct cGeneralMobile;
struct Vector;
struct Quaternion;

// Placeholder-virtual VIEW of cLegoRacer's primary vtable: only the slots consumers vcall are pinned.
// FreezeC @ idx29 (+0x74) is the control-lock slot; FreezePlayer dispatches FreezeC/FreezeA/FreezeB.
struct cLegoRacerVT {
    virtual void v00() {}virtual void v01() {}virtual void v02() {}virtual void v03() {}virtual void v04() {}
    virtual void v05() {}virtual void v06() {}virtual void v07() {}virtual void v08() {}virtual void v09() {}
    virtual void v10() {}virtual void v11() {}virtual void v12() {}virtual void v13() {}virtual void v14() {}
    virtual void v15() {}virtual void v16() {}virtual void v17() {}virtual void v18() {}virtual void v19() {}
    virtual void v20() {}virtual void v21() {}virtual void v22() {}virtual void v23() {}virtual void v24() {}
    virtual void v25() {}virtual void v26() {}virtual void v27() {}virtual void v28() {}
    virtual void FreezeC(int);   // idx 29 -> vtable +0x74  (== BonusGames' SetControlLock)
    virtual void FreezeA();      // idx 30 -> vtable +0x78
    virtual void FreezeB(int);   // idx 31 -> vtable +0x7c
    // idx 32 -> vtable +0x80. The weapon-hit reaction: ProcessMessage 0x0044a280 vcalls it from four
    // arms with (weapon id, a float, 0) -- CORK SCREW (4, 255.0f), SLIZER (5, 0.0f), BLOODHOUND
    // (3, 170.0f), ICE SPIKE (9, 200.0f). The name is NOT recovered; the arity and the float are read
    // off the pushes, and the third argument is 0 at every site so its type is not pinned either.
    virtual void Slot32(int weaponId, float amount, int flags);
};

extern float g_zero52f2f0;   // 0x0052f2f0 (= 0.0f; interest-rating float compares)

// The renderer as ShutdownShield uses it (declared-only view; masked reloc vcalls are direct thiscalls here).

#include "MobilePhysics.h"   // sPhysicalSurfaceProps -- embedded at cLegoRacer+0xe4
#include "EdgeControlData.h" // sEdgeControlData -- the edge half of each cLegoRacer control bank
#include "InputDevice.h"     // cInputDevice (cLegoRacerFeedback)

struct cAISupervisor;
struct cCheckPointObjectInfo;
struct cRacerGhostCar;

// One racer control bank, 0x14: the raw frame + its decoded edge masks. PS2 InitialiseObject clears the
// frame via ClearData and the edge block as four dwords (+0xb4..+0xc0), twice (+0xb0 / +0xc4).
struct sRacerControlBank {
    cControlData     m_raw;    // +0x00
    sEdgeControlData m_edge;   // +0x04
};
typedef char _chk_sRacerControlBank_size[(sizeof(sRacerControlBank) == 0x14) ? 1 : -1];

// [inferred] the 8-byte forced-texture override (cLegoRacer +0x1c4). SetForcedTexture copies it as two
// dwords, ResetForcedTexture clears `mode` (dword) and `texture` (WORD) to -1, the ctor 0x004484b0 seeds
// b6/b7 = 0x0f / 3. Same shape as cLegoMiniFig's pair (Minifigs.cpp).
struct sRacerForcedTexture {
    int mode;                        // +0x00  -1 = no override, 1 = shield
    union {
        int word1;                   // +0x04  the second dword as SetForcedTexture copies it
        struct {
            short texture;           // +0x04  texture id, -1 = none
            char  b6;                // +0x06
            char  b7;                // +0x07
        };
    };
};
typedef char _chk_sRacerForcedTexture_size[(sizeof(sRacerForcedTexture) == 8) ? 1 : -1];

// cLegoRacerFeedback -- the racer's rage force-feedback latch, embedded at cLegoRacer+0x1ec. Class and
// SetRagePower from LR2.MAP (SetRagePower__18cLegoRacerFeedbackFf, Minifigs.cpp, multidef = header inline);
// body shape from the PS2 copy 0x291f20. The PC inlines it into cLegoSkeleton::SetFeedback 0x00451800.
// Member names [inferred].
struct cLegoRacerFeedback {
    int           m_active;     // +0x00  1 while the sine effect runs
    cInputDevice *m_device;     // +0x04
    void SetRagePower(float rage)
    {
        if (m_device != 0) {
            if (rage <= 0.0f) {
                if (m_device != 0) {
                    m_device->RemoveSinePeriodic();
                    m_active = 0;
                }
            } else if (m_active == 0) {
                m_device->ApplySinePeriodic(100.0f, 0.5f);
                m_active = 1;
            }
        }
    }
};

#include "InitCObject.h"   // sInitCObject -- the base of the racer init descriptor
struct cCamera;
struct cController;

// sInitLegoRacer -- the racer init descriptor. PS2 attests the type through all four ctors
// (__ct__10cLegoRacerFP14sInitLegoRacer and the Normal/Mech/Berg overloads). cLegoRacer::CreateARacer
// 0x004487b0 (PS2 0x00288c20) fills one per player slot -- cGameManager::m_playerRecords[] -- from the
// race-data player record and hands it to the selected subclass ctor. Fields after the sInitCObject base
// are read off those stores; names follow their sRacePlayerRecord sources [inferred].
struct sInitLegoRacer : sInitCObject {
    int          playerIndex;   // +0x34  <- sRacePlayerRecord::m_playerIndex
    int          unk38;         // +0x38  <- m_unk04
    int          racerKind;     // +0x3c  <- m_racerKind (selects Normal 1/3/5/6, Mech 2, Berg 4)
    int          control;       // +0x40  <- m_control
    unsigned     ghostHandle;   // +0x44  <- m_unk18 (non-zero: cRacerGhostCar(handle) is attached)
    cCamera     *camera;        // +0x48  the viewport camera (gTheGameManager.m_cameras[m_viewport]) or 0
    cController *controller;    // +0x4c  <- m_controller
    float        upgrades[3];   // +0x50  <- m_upgrades
};
struct cLegoRacer : cObject {
    // PC vtable 0x005318b0; cObject supplies slots 0..19. These declarations recover the named racer
    // slots directly from the reviewed hierarchy and race call-site evidence.
    virtual int GetObjectSize();
    virtual Vector *GetPosition();
    virtual Quaternion *GetOrientation();
    virtual void SetPosition(const Vector &pos, int update) = 0;
    virtual void SetOrientation(const Quaternion &orientation, int update) = 0;
    virtual void RepairRacer() = 0;
    virtual void HitThePits(float dt) = 0;
    virtual void TurboBoost(float amount) = 0;             // slot 27, PC 0x00410726
    virtual void SetDefaultMode() = 0;
    virtual void StopPlayerMoving(int stop) = 0;           // slot 29, PC 0x004104e8
    virtual void KillPlayerMotion() = 0;
    virtual void SetIgnorePlayerInputs(int ignore) = 0;    // slot 31, PC 0x004104df
    virtual void HitRacerWithWeapon(int weapon, float strength, void *source) = 0;
    // ADDITIVE 27.11.2026 (Game Control.cpp raw cleanup): the racer's player slot, the index into
    // cGameManager::m_controllers[8] (Set/Assign/UnassignController guard it < 8). [name inferred]
    int  m_playerSlot;                             // +0x58
    int  m_networkPlayerId;                        // +0x5c [inferred], passed to NetworkRacerFinished
    // ---- 30.11.2026 (Lego Racer.cpp raw cleanup). Offsets read off the PC bodies; roles from the PS2
    // twins (InitialiseObject 0x288e80, GetCinematicInterestRating 0x28b7d0), which use the SAME offsets
    // for this span. Names [inferred] unless noted.
    int  m_i60;                                    // +0x60  CreateARacer copies it from the ghost's source racer
    int  m_i64;                                    // +0x64  PS2 InitialiseObject: player record word; ==2 lets the
                                                   //   racer carry a shield (CanHaveShield/TriggerShield). TODO
    // +0x68 the racer control mode SetRacerControl (attested) stores: 1 = player, 2 = AI. Was m_i68.
    // cLegoCar::CollisionCallBack 0x00444a00 tests ==1 in game mode 6.
    int  m_racerControl;                           // +0x68
    int  m_raceResult;                             // +0x6c  1 = won the race (cStoryManager InformRaceResult /
                                                   //   DoINeedToPlayTheCredits test ==1) [name inferred]
    // [inferred] Fade accessors: PC car UpdateObject transfers these through x87.
    float GetFadeAmount() const { return m_f70; }
    float GetShieldStrength() const { return m_shieldStrength; }
    float m_f70;                                   // +0x70  ResetGhostCar sets 1.0f for a playback ghost. TODO
    float m_f74;                                   // +0x74  cLegoCar::InitialiseObject copies it to the car (f_21c). Role TODO
    float m_f78;                                   // +0x78  >0 lets the racer carry a shield (CanHaveShield). TODO
    float m_cornerSpeedBias;                       // +0x7c  [inferred] scales AI slowdown and feeds LegoCar f_218
    // +0x80 set to 1 by cWeaponStealth::ProcessMessage 0x0048e3a0 on the racer bound to the stealth weapon
    // when it steals one (PS2 twin same offset). [role inferred] TODO
    int  m_i80;                                    // +0x80
    struct cCamera *m_fadeCamera;                  // +0x84 [inferred], propagated to car and wheels
    cAISupervisor *m_aiSupervisor;                 // +0x88  PS2 InitialiseObject: GetcObject(...) per game mode
    cObject *m_obj8c;                              // +0x8c  [inferred] owned cObject: ShutDownObject shuts it down (slot 7) then `delete`s it; PS2 reaches its vptr at +0x54 = cObject
    // ADDITIVE 04.12.2026: the racer's AI-object NAME. cLegoBergRacer::InitialiseObject 0x0043e100 (PS2
    // 0x00360210) assigns String24("cBergAIObject") into it (24-byte copy). [name inferred]
    String24 m_aiName;                             // +0x90..+0xa7
    // +0xa8 the racer's chase camera. ATTESTED by use: cLegoNormalRacer::SetModeOnFoot/SetModeDriving
    // (0x00447930/0x00447990, PS2 twins identical) store the minifig/car into [+0xa8]+0x180, which is
    // cCamera::m_target (GetTargetCameraMode 0x004ba120 vcalls through it). Name [inferred].
    struct cCamera *m_camera;                      // +0xa8
    int  m_camOneShot;                             // +0xac  chase-camera one-shot reset flag
    sRacerControlBank m_controls[2];               // +0xb0 / +0xc4  [0] player-input bank, [1] the other
    unsigned m_flags;                              // +0xd8  bit0 ignore controller inputs, bit2/bit8 camera
    int  m_cameraMode;                             // +0xdc  5 = cut scene (BeginCutScene), 2 = rated 3
    int  m_savedCameraMode;                        // +0xe0  BeginCutScene saves, EndCutScene restores
    // +0xe4 the racer's current surface properties (an sPhysicalSurfaceProps, 0x14): cLegoWheel::
    // CollisionEffectCallBack 0x0044c630 reads its m_magnitude (+0x08) and m_colour (+0x0c) off this record.
    sPhysicalSurfaceProps m_surfaceFX;             // +0xe4..+0xf7
    cMagnaTrack m_magnaTrack;                      // +0xf8 UpdateObject calls Reset on it
    float m_gripLoss;                              // +0x110 [inferred], subtracted from 1 by GetSurfaceGrip
    int  m_ghostRaceIndex;                         // +0x114 [inferred] CreateARacer copies the ghost's m_raceIndex
    int  m_ghostMode;                              // +0x118 [inferred] CreateARacer copies the ghost's m_mode
    cRacerGhostCar *m_ghostCar;                    // +0x11c  CreateARacer attaches it (0 = none)
    // +0x120 PS2 InitialiseObject (game mode 4): cCheckPointSupervisor::RegisterObject(mobile) result.
    cCheckPointObjectInfo *m_checkPointInfo;       // +0x120
    float m_startLinePower;                       // +0x124, PC StartOfRace countdown/light power
    float m_driveAndBrakeScale;                    // +0x128 [inferred], applied to both inputs
    float m_camFov;                                // +0x12c [inferred] smoothed chase-camera FOV (ProcessNormalRacerCamera
                                                   //   blends 0.75 of it with the speed FOV and writes it back + to cCamera::m_fov)
    // ADDITIVE 02.12.2026 (Lego Normal Racer.cpp raw cleanup). cLegoNormalRacer::SetPosition 0x00447a40
    // biases m_position by this Vector; SetOrientation 0x00447ac0 post-multiplies m_orientation by the
    // Quaternion via Quaternion::operator*= 0x004a5500 (PS2 0x002e44f0). Names [inferred].
    Vector     m_seatOffset;                       // +0x130..+0x13b
    Quaternion m_seatOrient;                       // +0x13c..+0x14b
    // ADDITIVE 30.11.2026: the racer's world position / orientation -- GetPosition 0x00445f10 and
    // GetOrientation 0x00445f20 return their ADDRESSES (`lea eax,[ecx+0x14c]` / `[ecx+0x158]`).
    Vector     m_position;                         // +0x14c..+0x157
    Quaternion m_orientation;                      // +0x158..+0x167
    // +0x168..+0x18b the chase-camera state ProcessNormalRacerCamera 0x00449750 keeps between frames (both
    // the cut and the chase bodies write them; whole-Vector copies). Names [inferred].
    Vector     m_camAim;                           // +0x168  camera target minus focus point
    Vector     m_camUp;                            // +0x174  last accepted up-vector
    Vector     m_camPos;                           // +0x180  smoothed camera position (read back from the camera)
    int        m_i18c;                             // +0x18c  not touched by any modelled body. TODO
    float m_rage;                                  // +0x190  rage level [0,1] (UpdateRage / CheckRage)
    float m_rageStrength;                          // +0x194  0.5 at full rage, else 0.25 (CheckRage)
    float m_rageRequest;                           // +0x198  per-frame request; cinematic rating 6
    float m_rating19c;                             // +0x19c  >0 -> cinematic rating 10. TODO
    float m_rating1a0;                             // +0x1a0  >0 -> cinematic rating 9. TODO
    float m_rating1a4;                             // +0x1a4  >0 -> cinematic rating 5. TODO
    float m_shieldTimeLeft;                        // +0x1a8  counts down by the physics tick (UpdateShield)
    float m_shieldDuration;                        // +0x1ac  armed with the time left (TriggerShield: 2.5)
    float m_shieldStrength;                        // +0x1b0  overlay strength pushed to SetShieldAnimator
    int  m_shieldTexture;                          // +0x1b4 shield texture handle, -1 = this racer has no shield
                                                   //   (ShutdownShield unloads it; CollisionCallBack tests != -1)
    int  m_shieldMaterial;                         // +0x1b8  ShutdownShield unloads it
    int  m_cutCamState;                            // +0x1bc  (ProcessNormalRacerCamera)
    int  m_cutCamCounter;                          // +0x1c0  (ProcessNormalRacerCamera)
    sRacerForcedTexture m_forcedTexture;           // +0x1c4
    int  m_forcedMaterial;                         // +0x1cc  -1 = none
    int  m_sounds[6];                              // +0x1d0..+0x1e7  sound handles (RemoveSounds)
    cGeneralMobile *m_mobile;                      // +0x1e8  the racer's current vehicle mobile
    cLegoRacerFeedback m_feedback;                 // +0x1ec  (PS2 SetRagePower(this+0x1ec))
                                                   //   (ChangeCurrentMobile; AI/checkpoint registration key)
    // ORACLE-ATTESTED pair (LR2.MAP UpdateRage__10cLegoRacerFf / CheckRage__10cLegoRacerFf), sitting
    // between ProcessNormalRacerCamera and ProcessMessage in the roster -- and on PC in exactly that
    // order, in the hole between 0x00449750 (0xa09, ends 0x0044a159) and 0x0044a4c0 BeginCutScene.
    // The rage level itself is the float @+0x190, clamped to [0,1].
    // 0x004484b0 (PS2 __ct__10cLegoRacerFP14sInitLegoRacer 0x002887e0) [declared-only]. DECLARED 02.12.2026 so
    // derived racers (cLegoBergRacer/...) chain it as a real mem-initializer: without it the implicit default
    // ctor is NON-trivial (sPhysicalSurfaceProps m_surfaceFX has a ctor) and gets inlined into theirs.
    cLegoRacer(sInitLegoRacer *init);
    virtual int UpdateObject(float dt);                // slot 6 = PS2 UpdateObject__10cLegoRacerFf, PC 0x00448fc0
    void UpdateRage(float dt);                     // 0x44a160
    void CheckRage(float dt);                      // 0x44a1b0 [declared-only so far]
    int  GetCinematicInterestRating();             // 0x44a870
    void BeginCutScene();                          // 0x44a4c0
    void EndCutScene();                            // 0x44a4e0
    cControlData *GetControlData(int edge);        // 0x44a4f0
    cControlData *GetEdgeControlData(int edge);    // 0x44a520
    void SetIgnoreControllerInputs(int ignore);    // 0x44a550
    void SetRacerControl(int mode);                // 0x449640
    void ChangeCurrentMobile(cGeneralMobile *from, cGeneralMobile *to);  // 0x4496d0
    void FreezePlayer(int freeze);                 // 0x4496a0
    void SetForcedTexture(const int *texPair);     // 0x44ace0 [inferred]
    void SetForcedMaterial(int material);          // 0x44ad00 [inferred]
    void ResetForcedTexture();                     // 0x44ad10
    void ResetForcedMaterial();                    // 0x44ad30
    int  CanHaveShield();                          // 0x44b060 -- 1 if the racer can carry a shield
    void ShutdownShield();                         // 0x44ae80 -- if(CanHaveShield()) unload shield texture@+0x1b4 + material@+0x1b8
    void UpdateShield();                           // 0x44aec0 -- fade the shield overlay + expire it
    // 0x44afb0 (PS2 TriggerShield__10cLegoRacerFf) -- start the racer's shield. THE FLOAT IS ACCEPTED
    // AND NEVER READ: the body arms both timers with a literal 2.5f, not with the argument. The one
    // known call site (cLegoCar::CollisionCallBack 0x00444a00) passes 5.0f, which is discarded.
    void TriggerShield(float duration);            // 0x44afb0
    int  IsStealthy();                             // 0x44b0a0 -- 1 if the racer holds an active stealth weapon (state 7, sub-state 5)
    void StartSequenceInitiated();                 // 0x449730 -- notify this racer's AI object a start sequence began (AI-obj vtable +0x5c)
    // 0x004487b0 (PS2 CreateARacer__10cLegoRacerFi 0x00288c20). STATIC — the PS2 twin takes no `this`
    // (its only parameter indexes the session table), so this is a static member, not a method.
    // Return type is not attested (LR2.MAP demangles parameters only); cLegoRacer* is our own spine type.
    static cLegoRacer *CreateARacer(int idx);      // 0x004487b0
    void RemoveSounds();                           // 0x44ab90 -- stop + clear this racer's 6 sound handles (@+0x1d0..+0x1e4)
    void ShutDownObject();                         // 0x448f40 (cObject vtable slot 7; PS2 0x00289520)
    void InitialiseObject();                       // 0x448980 (cObject vtable slot 4; PS2 0x00288e80) [declared-only]
    // 0x0044a280 (PS2 ProcessMessage__10cLegoRacerFR8String24Pv 0x28ad20, 1204 bytes). NINE arms, each
    // an independent `if`; only the "HIT A RACER" arm returns. Declared NON-VIRTUAL like the rest of
    // this flat view -- the OG's `ret 8` __thiscall shape is what a plain member emits.
    void ProcessMessage(struct String24 &msg, void *param);   // 0x0044a280
    // cLegoRacer::eRacerSounds -- LR2.MAP PlaySound__C10cLegoRacerQ210cLegoRacer12eRacerSounds; the
    // enumerators are not attested (callers pass 4 and 5).
    enum eRacerSounds { eRacerSounds_unreconstructed };
    void PlaySound(eRacerSounds snd) const;                  // 0x0044abd0 (PS2 0x0028bd80)
    // 0x00449750 [declared-only] -- ORACLE-NAMED: PS2 cLegoMiniFig::SpecialCameraControl 0x00290f40 calls
    // ProcessNormalRacerCamera__10cLegoRacerFP7cCameraRiff. ADDED 27.11.2026, non-virtual: no layout change.
    // Return type int as in the reconstruction (src/racer/LegoRacer.cpp sRacerCamOwner view).
    int  ProcessNormalRacerCamera(struct cCamera *cam, int &mode, float pitch, float speed);
};
#include <stddef.h>   // offsetof (layout guards)
typedef char _chk_cLegoRacer_controls[(offsetof(cLegoRacer, m_controls) == 0xb0) ? 1 : -1];
typedef char _chk_cLegoRacer_ghost[(offsetof(cLegoRacer, m_ghostCar) == 0x11c) ? 1 : -1];
typedef char _chk_cLegoRacer_pos[(offsetof(cLegoRacer, m_position) == 0x14c) ? 1 : -1];
typedef char _chk_cLegoRacer_rage[(offsetof(cLegoRacer, m_rage) == 0x190) ? 1 : -1];
typedef char _chk_cLegoRacer_tex[(offsetof(cLegoRacer, m_forcedTexture) == 0x1c4) ? 1 : -1];
typedef char _chk_cLegoRacer_mobile[(offsetof(cLegoRacer, m_mobile) == 0x1e8) ? 1 : -1];
typedef char _chk_cLegoRacer_cam[(offsetof(cLegoRacer, m_camera) == 0xa8) ? 1 : -1];
typedef char _chk_cLegoRacer_seat[(offsetof(cLegoRacer, m_seatOrient) == 0x13c) ? 1 : -1];
typedef char _chk_cLegoRacer_size[(sizeof(cLegoRacer) == 0x1f4) ? 1 : -1];   // GetObjectSize 0x004487a0

// cRacerGhostCar -- the per-racer ghost recorder/player (Lego Racer.cpp; PS2 class name attested,
// __ct__14cRacerGhostCarFUi). sizeof 0x46538 is the CreateARacer allocation. Moved here from
// src/racer/LegoRacer.cpp 30.11.2026 so cLegoRacer::ProcessMessage can read the mode through m_ghostCar.
// Member names [inferred] from GhostLapChecker 0x0044a780 / the ctor 0x0044a590.
struct sGhostRecord {
    float    pos[3];          // +0x00
    cCompressedQuat dir;      // +0x0c  packed orientation (cCompressedQuat::operator= 0x004a5380)
};
struct cRacerGhostCar {
    int          m_state;           // +0x00  header: 1 = slot holds a stored lap
    int          m_numRecords;      // +0x04
    unsigned     m_frameCount;      // +0x08  lap slot = frameCount % 3
    unsigned     m_writeIndex;      // +0x0c
    int          m_lap;             // +0x10
    sGhostRecord m_records[18000];  // +0x14  (288000 bytes; copied whole by GhostLapChecker)
    Vector       m_samplePos;       // +0x46514
    Quaternion   m_sampleDir;       // +0x46520
    int          m_mode;            // +0x46530  handle bits 3..4: 1 = recording, 2 = playback
    int          m_raceIndex;       // +0x46534  handle bits 0..1: gpRaceData racer slot

    cRacerGhostCar(unsigned handle);         // 0x44a590 (PS2 __ct__14cRacerGhostCarFUi 0x0028b2d0)
    void ResetGhostCar(cLegoRacer *racer);   // 0x44a5c0
    void OverlayGhostDataForFrame(cLegoRacer *racer); // 0x44a5f0 (PS2-attested)
    void GenerateGhostDataForFrame();         // 0x44a710 (PS2-attested)
    void GhostLapChecker(int store);         // 0x44a780
};
typedef char _chk_cRacerGhostCar_mode[(offsetof(cRacerGhostCar, m_mode) == 0x46530) ? 1 : -1];
typedef char _chk_cRacerGhostCar_size[(sizeof(cRacerGhostCar) == 0x46538) ? 1 : -1];

#endif // LR2_LEGORACER_H
