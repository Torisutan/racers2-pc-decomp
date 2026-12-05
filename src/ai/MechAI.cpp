// Mech AI.cpp - cMechAIObject. PAL compiland: Mech AI.cpp.

#include "MechAI.h"
#include "RaceData.h"
#include "PoolConstants.h"
#include "GameControl.h"
#include "RaceControl.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cMechAIObject::GetObjectSize()  (OG 0x00459940; PS2 cMechAIObject::GetObjectSize) -- the object size.
int cMechAIObject::GetObjectSize()
{
    return sizeof(cMechAIObject);
}

// cRegisterMechAIObject::MakeGameObj(int, void*)  (OG 0x004598e0, 0x25 bytes) — allocate a cMechAIObject (0x2e0
// = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x2e0.
void *cRegisterMechAIObject::MakeGameObj(int version, void *initData)
{
    cMechAIObject *obj = (cMechAIObject *)::operator new(sizeof(cMechAIObject));
    if (obj != 0)
        return new (obj) cMechAIObject(*(sInitMechAIObject *)initData);
    return 0;
}

// cMechAIObject::InitialiseObject (OG 0x00459950; PAL 0x00331800).
// Slot 4 of the Mech and Berg vtables shares this body. Slot 20 selects each class's reset.
void cMechAIObject::objSlot4()
{
    cObject::InitialiseObject();
    m_f240 = gpRaceData->m_difficulty;
    m_skill = gpRaceData->m_difficulty;
    m_targetDist = 0.3f;
    m_f250 = 1.0f;
    m_f248 = 1.0f;
    ResetObject();
}

// Mech reset halves this speed before applying the race difficulty.
static const float MechMaxSpeed = 45.0f;   // 0x00532248 [name inferred]

// cMechAIObject::ResetObject (OG 0x004599a0; PAL 0x00331870).
void cMechAIObject::ResetObject()
{
    m_perceptionRange = 1400.0f;
    if (m_supervisor->m_i58 > 0) {
        m_section = m_supervisor->m_sections[0];
        m_sectionNode = 0;
    }

    const float halfSpeed = MechMaxSpeed * 0.5f;
    m_speedThreshold = gpRaceData->m_difficulty * halfSpeed + halfSpeed;
    m_state = 0;
    m_stateTime = 10000.0f;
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
    m_tracked = 0;
    m_i1f8 = 1;

    for (sAITargetSlot *target = m_targets; target != m_targets + 32; ++target) {
        target->m_distance = 0.0f;
        target->b = 0;
        target->c = 0;
    }
    m_numTargets = 0;
    m_control.m_buttons[1] &= ~1;
    m_control.m_buttons[1] &= ~2;
    m_control.m_buttons[1] &= ~4;
    m_control.m_axis[0] = 0;
    m_control.m_axis[1] = 0;
}

// cMechAIObject::StartSequenceInitiated (OG 0x00459ab0; PAL 0x00331980).
void cMechAIObject::StartSequenceInitiated()
{
    m_stateTime = g_four5303a4 * g_pt8_53221c;
}

// cMechAIObject::CheckpointTest (OG 0x0045b060; PAL 0x00333580).
// Compare this racer's next checkpoint against its current direction on the racing line.
void cMechAIObject::CheckpointTest(float dt)
{
    if (m_supervisor->m_i58 <= 0 || !m_section)
        return;
    cCheckPointSupervisor *checkpoints = gTheGameManager.m_raceMgr->m_checkPoints;
    if (!checkpoints)
        return;

    cCheckPointObjectInfo *info = 0;
    for (int i = 0; i < checkpoints->m_numObjects; ++i) {
        if (checkpoints->m_objects[i].m_mobile == m_mobile) {
            info = &checkpoints->m_objects[i];
            break;
        }
    }
    if (!info)
        return;
    if (info->m_lap > info->m_numLaps) {
        m_lineDirection = 1;
        return;
    }
    int next = info->m_nextCheckPoint;
    if (!next)
        return;

    cAISection *section = m_section;
    int node = m_sectionNode;
    cCheckPoint *checkpoint = checkpoints->m_checkPoints[next - 1];
    Vector position = *checkpoint->GetPosition();
    m_supervisor->FindWhereIAm(&section, &node, position);
    int inFront = m_supervisor->IsPointInFront(m_section, m_sectionNode, section, node,
                                               m_lineDirection, 0);
    int direction = m_lineDirection;
    if ((!direction || inFront) && (direction || !inFront))
        m_directionTime = 0.0f;
    else
        m_directionTime = dt + m_directionTime;
    if (m_directionTime > 1.5f) {
        m_lineDirection = !direction;
        m_directionTime = 0.0f;
    }
}
