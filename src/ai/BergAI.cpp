// Berg AI.cpp - cBergAIObject. PS2 twin Berg AI.cpp / cBergAIObject. Backend base.

#include "BergAI.h"
#include "MathsConstants.h"
#include "MiniFigConstants.h"
#include "RaceStartConstants.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// The registration object; its inline ctor is the load-time initializer. Name [inferred].
cRegisterBergAIObject gRegisterBergAIObject;   // 0x0056f748

// cBergAIObject::cBergAIObject(sInitCObject&)  (OG 0x00453480, 0x2f; PS2 __ct__13cBergAIObjectFR12sInitCObject) -- an AI object of type 9.
cBergAIObject::cBergAIObject(sInitCObject &init) : cLegoAIObject(9, &init)
{
}

// cBergAIObject::GetObjectSize()  (OG 0x004534d0; PS2 cBergAIObject::GetObjectSize) -- the object size.
int cBergAIObject::GetObjectSize()
{
    return 0x2e8;
}

// cRegisterBergAIObject::MakeGameObj(int, void*)  (OG 0x00453450, 0x25 bytes) — allocate a cBergAIObject (0x2e8
// = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x2e8.
void *cRegisterBergAIObject::MakeGameObj(int version, void *initData)
{
    cBergAIObject *obj = (cBergAIObject *)::operator new(0x2e8);
    if (obj != 0)
        return new (obj) cBergAIObject(*(sInitCObject *)initData);
    return 0;
}

#include "RaceData.h"   // gpRaceData

// Berg reset halves this speed before applying the race difficulty.
static const float BergMaxSpeed = 42.0f;   // 0x00531f0c [name inferred]

// cBergAIObject::ResetObject (OG 0x00453500; PAL 0x0035dff0). Same reset as cMechAIObject's, plus the smash timers.
void cBergAIObject::ResetObject()
{
    m_perceptionRange = 1400.0f;
    if (m_supervisor->m_i58 > 0) {
        m_section = m_supervisor->m_sections[0];
        m_sectionNode = 0;
    }

    const float halfSpeed = BergMaxSpeed * 0.5f;
    float scaled = gpRaceData->m_difficulty * halfSpeed;
    m_speedThreshold = scaled + halfSpeed;
    m_state = 0;
    m_windUpTimer = 10000.0f;
    m_steeringDirection = Vector(0.0f, 0.0f, 1.0f);
    m_lineDirection = 1;
    m_speed = 0.0f;
    m_stuckTime = 0.0f;
    m_reset2ac = 0;
    m_reset2c4 = 0;
    m_directionTime = 0.0f;
    m_weaponTime = 0.0f;
    m_checkpointElapsed = 0.0f;
    m_cutSceneState = 1;
    m_reachedTarget = 1;
    m_recoverTimer = 0.0f;
    m_smashing = 0;
    m_smashCooldown = 10000.0f;
    m_tracked = 0;
    m_i1f8 = 1;

    for (sAITargetSlot *target = m_targets; target != m_targets + 32; ++target) {
        target->m_distance = 0.0f;
        target->m_cosAngle = 0.0f;
        target->c = 0;
    }
    m_numTargets = 0;
    m_control.SetButton(1, 0);
    m_control.SetButton(2, 0);
    m_control.SetButton(4, 0);
    m_control.m_axis[0] = 0;
    m_control.m_axis[1] = 0;
}

// cBergAIObject::StartSequenceInitiated()  (OG 0x00453620, 0x18 bytes; PS2 0x0035e100) — arm the Berg's start-of-
// sequence timers: the wind-up time (@+0x2a8 = 0.8f) and the release time (@+0x2e4 = 2.0f), both pooled float consts.
void cBergAIObject::StartSequenceInitiated()
{
    m_windUpTimer = DAT_00531edc;
    m_smashCooldown = DAT_00531f00;
}

#include "RaceControl.h"      // g_raceMgr @0x00554474 -- its +0x64 is the race context
#include "WeaponsManager.h"   // g_weaponsManager @0x005544a4
#include "PoolConstants.h"    // g_pt05_52fae0 (= 0.05f), g_one52f2d0
#include "LegoBergRacer.h"   // cBergSkeleton::m_racer (+0x39c)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// The two script-event name blocks BergSMASH fires. Content-independent for the match (masked relocs).
#include "LegoObjectMessages.h"   // LRMSG_* message-name globals

// PC 0x00454990, PS2 CheckpointTest__13cBergAIObjectFf; same test as cMechAIObject's. Compare the racer's next
// checkpoint against its current direction on the racing line and turn round after 1.5s of disagreement.
void cBergAIObject::CheckpointTest(float dt)
{
    cAISection *sec;
    cCheckPointSupervisor *cps;
    if (m_supervisor->m_i58 > 0 && (sec = m_section) != 0 &&
        (cps = gTheGameManager.m_raceMgr->m_checkPoints) != 0) {
        cCheckPointObjectInfo *info = 0;
        for (int i = 0; i < cps->m_numObjects; i++) {
            if (cps->m_objects[i].m_mobile == m_mobile) {
                info = &cps->m_objects[i];
                break;
            }
        }
        if (info != 0) {
            if (info->m_lap > info->m_numLaps) {
                m_lineDirection = 1;
            } else if (info->m_nextCheckPoint != 0) {
                cAISection *fsec = sec;
                int idx = m_sectionNode;
                cCheckPoint *cp = cps->m_checkPoints[info->m_nextCheckPoint - 1];
                Vector at = *cp->GetPosition();
                m_supervisor->FindWhereIAm(&fsec, &idx, at);
                int inFront = m_supervisor->IsPointInFront(m_section, m_sectionNode, fsec, idx, m_lineDirection, 0);
                if ((m_lineDirection == 0 || inFront != 0) && (m_lineDirection != 0 || inFront == 0))
                    m_directionTime = 0.0f;
                else
                    m_directionTime = m_directionTime + dt;
                if (m_directionTime > 1.5f) {
                    m_lineDirection = (m_lineDirection == 0);
                    m_directionTime = 0.0f;
                }
            }
        }
    }
}


// cBergAIObject::BergSMASH()  (OG 0x00454b00, 0xdb; PS2 BergSMASH__13cBergAIObjectFv 0x35ff30) --
// body-confirmed. The iceberg's smash attack. During an actual race (g_quitState == 4) with a live race
// context (g_raceMgr+0x64), it first looks this berg's racer (+0x58) up in the context's 0x44-stride
// entry table (base +0x140, count +0x138); if that entry is found and its +0x2c still exceeds its +0x30,
// the smash is SUPPRESSED and the call returns. Otherwise it fires two scripted events through the
// weapons manager (slot 15) -- the first carrying a two-dword payload of the racer's +0x39c handle and
// the literal 9 -- then clears +0x2e0 and winds the cooldown at +0x2e4 down by 0.05, clamped at 1.0.
// 2026-12-04: rewritten on real members (cCheckPointSupervisor::m_objects, cBergSkeleton::m_racer); the plain
// indexed lookup loop (PS2 shape) is what matches -- the old char* walk was the raw form. Keep the +0x2e0 clear
// BETWEEN the cooldown subtraction and its store-back (the OG's order).
void cBergAIObject::BergSMASH()
{
    if (gTheGameManager.m_gameMode == 4) {
        cCheckPointSupervisor *cps = gTheGameManager.m_raceMgr->m_checkPoints;
        if (cps != 0) {
            cCheckPointObjectInfo *found = 0;
            int i = 0;
            for (; i < cps->m_numObjects; i++) {
                if (cps->m_objects[i].m_mobile == m_mobile) {
                    found = &cps->m_objects[i];
                    break;
                }
            }
            if (found != 0 && found->m_lap > found->m_numLaps)
                return;
        }
    }
    cBergSkeleton *skel = (cBergSkeleton *)m_mobile;
    int payload[2];
    payload[0] = (int)skel->m_racer;
    payload[1] = 9;
    gTheGameManager.m_weaponsMgr->ProcessMessage(LRMSG_PlayerDemandsWeapon, payload);
    gTheGameManager.m_weaponsMgr->ProcessMessage(LRMSG_PlayerFiresWeapon,
        ((cBergSkeleton *)m_mobile)->m_racer);
    float c = m_smashCooldown - g_pt05_52fae0;
    m_smashing = 0;
    m_smashCooldown = c;
    if (c < g_one52f2d0)
        m_smashCooldown = 1.0f;
}

// The percept classes ExaminePerception tries, in order: checkpoints (5), then obstacles (0).
// LR2.MAP: PerceptPriority (object,local) .rodata, 8 bytes, this compiland.
static const int PerceptPriority[2] = { 5, 0 };   // 0x00531f18

// cBergAIObject::ExaminePerception()  (OG 0x00454070, 0x172; PS2 ExaminePerception__13cBergAIObjectFv) --
// when the driven mobile is a racer (type 3): bubble-sort the perceived targets by descending cosAngle,
// then walk them once per PerceptPriority class (checkpoints / obstacles), tracking each in turn and
// handing the first in-range one to its interaction; if none takes, restore the tracked percept.
void cBergAIObject::ExaminePerception()
{
    if ((unsigned char)(m_mobile->m_objControl >> 13) == 3 && m_numTargets != 0) {
        if (m_numTargets > 1) {
            int swapped;
            do {
                swapped = 0;
                for (int i = 0; i < m_numTargets - 1; i++) {
                    if (m_targets[i].m_cosAngle < m_targets[i + 1].m_cosAngle) {
                        sAITargetSlot tmp = m_targets[i + 1];
                        swapped = 1;
                        m_targets[i + 1] = m_targets[i];
                        m_targets[i] = tmp;
                    }
                }
            } while (swapped);
        }
        cAtomPhysics *saved = m_tracked;
        int done;
        int p = 0;
        do {
            done = 0;
            int i = 0;
            while (i < m_numTargets) {
                unsigned int objControl = m_targets[i].c->m_owner->m_objControl;
                m_tracked = m_targets[i].c;
                char type = (char)(objControl >> 13);
                if (type == PerceptPriority[p]) {
                    switch (type) {
                    case 5:
                        if (m_targets[i].m_distance < m_perceptionRange / 2.0f)
                            done = DoCheckpointInteraction();
                        break;
                    case 0:
                        if (m_targets[i].m_distance < m_perceptionRange / 2.0f)
                            done = DoObstacleAvoid();
                        break;
                    default:
                        done = 0;
                        break;
                    }
                }
                if (done)
                    i = m_numTargets;
                else
                    i++;
            }
            if (done)
                p = 2;
            else
                p++;
        } while (p < 2);
        if (!done)
            m_tracked = saved;
    }
}

// cBergAIObject::PinkMe()  (OG 0x00454790, 0x1ff; PS2 PinkMe__13cBergAIObjectFv; slot 24) -- put the Berg
// back on the track: at the racer's own pose when one was recorded (+0x218), else in campaign mode on the
// current racing-line node (raised 2.0, facing along the line), else at the stored spawn pose (raised 2.0).
// Then stop it dead, enter state 1, end any cut-scene and release the drive buttons.
void cBergAIObject::PinkMe()
{
    Vector pos;
    Vector up(0.0f, 1.0f, 0.0f);
    Quaternion ori(Vector(0.0f, 0.0f, 0.0f), 1.0f);
    if (m_i218 != 0) {
        pos = m_racerPosition;
        ori = m_racerOrientation;
    } else if (gTheGameManager.m_gameMode == 4 && m_supervisor->m_i58 > 0 && m_section != 0) {
        cAISection::sAINode *node = &m_section->m_nodes[m_sectionNode];
        pos = node->pos;
        pos.y += 2.0f;
        Vector dir = node->dir;
        if (m_lineDirection == 0) {
            dir.x = -dir.x;
            dir.y = -dir.y;
            dir.z = -dir.z;
        }
        Vector zero(0.0f, 0.0f, 0.0f);
        ori.CreateLineOfSightOri(dir, zero, up, 0);
    } else {
        pos = m_spawnPos;
        pos.y += 2.0f;
        ori = m_spawnOri;
    }
    m_mobile->SetPosition(pos);
    m_mobile->SetOrientation(ori);
    m_mobile->ZeroKineticEnergy();
    m_state = 1;
    m_cutSceneState = 0;
    m_control.SetButton(1, 0);
    m_control.SetButton(2, 0);
    m_control.SetButton(4, 0);
}