// CheckPoint.cpp — race checkpoint / lap-counting (PC reconstruction). PS2 oracle: CheckPoint.cpp.
// See include/CheckPoint.h for layout/anchors. Backend: base.

#include "Application.h"
// Local extern (same name+type mangles identically; avoids pulling PoolConstants.h into this TU).
extern float gRepeatWidthThreshold;   // 0x0052fb5c = 0.0001f   // cApplication::GetApp() @0x0049a760 -- the canonical static getter
#include "LegoBricks.h"   // cGeneralStatic spine -- the real base teardown @0x004bcef0
#include "CheckPoint.h"
#include "Maths.h"     // Vector — the tracked position @+0x4 and the zeroed delta @+0x1c
#include "VisualizationObjects.h"   // vizSetColour/vizAddCylinder + cRGBA (Visualization Objects.cpp)
#include <math.h>          // sqrt
#include "LapTimer.h"   // cLapTimer::NewLap (called on the object's owning timer @+0x40)
#include "GenMobile.h"  // cGeneralMobile : cObject, cMobilePhysics (GetPosition = secondary slot 5)
#include "CollisionSystem.h"
#include "LayerMask.h"
#include "RenderObject.h"   // cRenderObject::m_model (+0x08)


cObject *EnsureGetcObject(const String24 &name, int mode, cLayerMask *layer);  // 0x004a37f0

// 0x004bb9f0 (PAL 0x00264280). Course IDs are one-based; RegisterCheckPoint uses the supplied ID.
cCheckPoint::cCheckPoint(sInitCheckPoint &init)
    : cGeneralStatic(eObjType(9), &init), m_id(init.id), m_linePos(init.linePos),
      m_polygon(init.polygon), m_radius(init.radius), m_savedModel(0), m_savedModel2(0)
{
    for (int i = 3; i >= 0; --i)
        m_links[i] = init.links[i];
    for (int j = 3; j >= 0; --j)
        m_linkWeights[j] = init.linkWeights[j];

    cLayerMask layer((unsigned char)init.control.m_layer);
    m_supervisor = static_cast<cCheckPointSupervisor *>(EnsureGetcObject(init.owner, 1, &layer));
    m_supervisor->RegisterCheckPoint(this);
}

// cRegisterCheckPoint::MakeGameObj(int, void*)  (OG 0x004bcce0, 0x25 bytes) — allocate a cCheckPoint and
// construct it from the init data; null on allocation failure.
void *cRegisterCheckPoint::MakeGameObj(int version, void *initData)
{
    cCheckPoint *obj = (cCheckPoint *)::operator new(0x180);
    if (obj != 0)
        return new (obj) cCheckPoint(*(sInitCheckPoint *)initData);
    return 0;
}

// 0x004bbf60 (PAL 0x00264850). The eight record constructors are compiler-generated.
cCheckPointSupervisor::cCheckPointSupervisor(sInitCheckPointSupervisor &init)
    : cObject(eObjType(9), &init, 0), m_lapTimers(0), m_systemReset(1),
      m_numLaps(1), m_wrapLaps(0), m_numCheckPoints(init.numCheckPoints),
      m_lapCheckPoint(init.lapCheckPoint), m_numObjects(0), m_numRacers(0),
      m_numFinished(0), _unk364(0)
{
    for (int i = 0; i < 50; ++i)
        m_checkPoints[i] = 0;
}

// cRegisterCheckPointSupervisor::MakeGameObj(int, void*)  (OG 0x004bcc40) — allocate + construct a
// cCheckPointSupervisor.
void *cRegisterCheckPointSupervisor::MakeGameObj(int version, void *initData)
{
    cCheckPointSupervisor *obj = (cCheckPointSupervisor *)::operator new(0x368);
    if (obj != 0)
        return new (obj) cCheckPointSupervisor(*(sInitCheckPointSupervisor *)initData);
    return 0;
}

// cCheckPointSupervisor::GetObjectSize()  (OG 0x004bbff0, 6B) — the supervisor object size.
int cCheckPointSupervisor::GetObjectSize()
{
    return 0x368;
}

// cCheckPointSupervisor::ShutDownObject()  (OG 0x004bc110, 0x41 bytes; PS2 0x00264bb0, vtable slot 7) — outside
// the editor, shut the sub-object @+0x58 down (its own ShutDownObject, vtable slot 7); always run the cObject
// base teardown; then (still outside the editor, if the sub-object still exists) delete it via its scalar-
// deleting-dtor (vtable slot 0). The editor keeps the sub-object alive, so both actions are GetApp()->IsEditor() gated.
void cCheckPointSupervisor::ShutDownObject()
{
    if (((cCPSApp *)cApplication::GetApp())->IsEditor() == 0) {
        m_lapTimers->objSlot7();                    // ShutDownObject (vtable slot 7)
    }
    cObject::ShutDownObject();
    if (((cCPSApp *)cApplication::GetApp())->IsEditor() == 0)
        delete m_lapTimers;                         // virtual ??_G (slot 0), null-checked
}

cCheckPointObjectInfo *cCheckPointSupervisor::RegisterObject(cGeneralMobile *obj, int flag)
{
    int i = 0;
    int found = 1;
    int n = m_numObjects;
    cCheckPointObjectInfo *rec;
    if (n > 0) {
        cCheckPointObjectInfo *search = m_objects;
        do {
            if (search->m_mobile == obj) {
                rec = &m_objects[i];
                goto common;
            }
            i++;
            search++;
        } while (i < n);
    }
    rec = &m_objects[n];
    found = 0;
common:
    rec->m_mobile = obj;
    if (obj != 0) {
        rec->m_lastPos = *static_cast<cMobilePhysics *>(obj)->GetPosition();
    }
    rec->m_lastCheckPoint = 0;
    rec->m_lap = 0;
    rec->m_numLaps = m_numLaps;
    rec->m_lapPosition = 0;
    if (!found) {
        rec->m_i3c = 0;
        int nx = m_numLaps;
        int cellY = nx / 2 + 1;
        if (cellY > 4)
            cellY = 5;
        if (nx > 8)
            nx = 9;
        rec->m_timer = m_lapTimers->GetLapTimer(nx, cellY);
        m_numObjects = m_numObjects + 1;
        if (flag != 0)
            m_numRacers = m_numRacers + 1;
    }
    return rec;
}

// cCheckPointSupervisor::~cCheckPointSupervisor()  (OG 0x004bc020, 0x2e bytes) — restore the vtable
// (0x005361d0) @+0, destroy the embedded cCheckPointObjectInfo[8] array @+0x140 (stride 0x44, ending at
// +0x360) in REVERSE order — each element dtor is ICF-folded to the shared empty stub 0x00479030 — then
// tail-call the cObject base dtor 0x004a2ed0. The element dtor is declared-only so the loop survives and
// emits a per-element `mov ecx,esi; call`. auto_inline(off) keeps the body out-of-line for the ??_G thunk.
// The vtable store and the element-dtor loop are compiler-emitted from the real class (03.12.2026).
#pragma auto_inline(off)
cCheckPointSupervisor::~cCheckPointSupervisor()
{
}
#pragma auto_inline(on)

// cCheckPointSupervisor::~cCheckPointSupervisor() [scalar deleting destructor]  (OG 0x004bc000, 0x1e bytes)
// — MSVC ??_G thunk (vtable slot 0): run ~cCheckPointSupervisor() (RealDtor 0x004bc020), then operator
// delete(this) iff the deleting flag (hidden arg bit0) is set.
void *cCheckPointSupervisor::ScalarDeletingDtor(char flags)
{
    this->cCheckPointSupervisor::~cCheckPointSupervisor();
    if (flags & 1) operator delete(this);
    return this;
}

// cCheckPointSupervisor::RegisterCheckPoint(cCheckPoint*)  (OG 0x004bc580, 0x11 bytes)
// Slot the checkpoint into the supervisor's pointer array @+0x68, indexed by the checkpoint's id (@+0xb8).
void cCheckPointSupervisor::RegisterCheckPoint(cCheckPoint *cp)
{
    m_checkPoints[cp->m_id - 1] = cp;           // ids are 1-based
}

// FUNCTIONAL FLOOR (ResetTimers 80.6% / StartTimers 86.4%, behaviorally exact): the loop body matches
// but the OG shrink-wraps a callee-saved register (pushes ebx only inside the count>0 block and caches a
// field in it), while our build pushes it unconditionally at entry. Register-allocation/shrink-wrap
// decision, not source-controllable (tried &&-combined and nested-if + flag-local forms).
//
// cCheckPointSupervisor::ResetCheckPointSystem()  (OG 0x004bc160, 0x55 bytes; PS2 0x00264c50) — reset every
// registered racer's checkpoint-info record (the cCheckPointObjectInfo[] array @+0x140, stride 0x44, count
// @+0x138) via ResetInfo(), then clear the current-index field @+0x360 and raise the "system reset" flag
// @+0x5c. The OG tail-duplicates the two trailing stores across both the count<=0 skip and the loop-exit.
void cCheckPointSupervisor::ResetCheckPointSystem()
{
    for (int i = 0; i < m_numObjects; i++)
        m_objects[i].ResetInfo();
    m_numFinished = 0;
    m_systemReset = 1;
}

// cCheckPointSupervisor::ResetTimers()  (OG 0x004bc700, 0x52 bytes) — walk the registered-object array
// (count @+0x138, timer sub-object @element+0x40 from +0x180, stride 0x44), zero each timer's lap/split
// fields, and pause it (+0x58 = 1 if not already paused).
void cCheckPointSupervisor::ResetTimers()
{
    if (m_numObjects > 0) {
        cCheckPointObjectInfo *r = m_objects;
        int i = 0;
        do {
            cLapTimer *info = r->m_timer;
            if (info != 0) {
                info->m_raceTime.fraction = 0;
                info->m_raceTime.whole = 0;
                info->m_lapTime.fraction = 0;
                info->m_lapTime.whole = 0;
                info->m_numBest = 0;
                info->m_numLaps = 0;
                if (info->m_held == 0)
                    info->m_held = 1;
            }
            i++;
            r++;
        } while (i < m_numObjects);
    }
}

// cCheckPointSupervisor::StartTimers()  (OG 0x004bc760, 0x39 bytes) — un-pause each registered object's
// timer (+0x58 = 0 where it was paused).
void cCheckPointSupervisor::StartTimers()
{
    if (m_numObjects > 0) {
        cCheckPointObjectInfo *r = m_objects;
        int i = 0;
        do {
            cLapTimer *info = r->m_timer;
            if (info != 0 && info->m_held != 0)
                info->m_held = 0;
            i++;
            r++;
        } while (i < m_numObjects);
    }
}

// cCheckPointSupervisor::ChangeRegisteredObject(cGeneralMobile*, cGeneralMobile*)  (OG 0x004bc690, 0x66 bytes)
// Find `from` in the registered-object array (base @+0x140, stride 0x44, count @+0x138); replace its slot
// with `to`, then refresh the cached position (element +4/+8/+0xc) from to->field58's slot-5 accessor.
// REIMPLEMENTED FLOOR (73% skel / 10% reg-norm, INVARIANT): the same array-walk shrink-wrap floor as
// ResetTimers/StartTimers — the OG parks `from` in EDI + count in ESI and compares memory-direct
// (`cmp [edx],edi`) using only 2 callee-saved regs; our build caches the element in a 3rd (`push ebx;
// mov ebx,[..]; cmp ebx,edi`). Whole-fn register COLORING, not source-controllable. Behaviorally exact; no golden.
void cCheckPointSupervisor::ChangeRegisteredObject(cGeneralMobile *from, cGeneralMobile *to)
{
    int n = m_numObjects;   // read ONCE (the OG keeps it in esi)
    int i = 0;
    if (n <= 0)
        return;
    cCheckPointObjectInfo *p = m_objects;
    do {
        if (p->m_mobile == from)
            goto found;
        i++;
        p++;
    } while (i < n);
    return;
found:
    cCheckPointObjectInfo *e = &m_objects[i];
    if (e != 0) {
        e->m_mobile = to;
        if (to != 0)
            e->m_lastPos = *static_cast<cMobilePhysics *>(to)->GetPosition();
    }
}

// 0x004bbb00. PC vtable slot 20.
int cCheckPoint::GetObjectSize()
{
    return sizeof(cCheckPoint);
}

// 0x004bbb10 (PAL 0x002644a0). InitialiseObject, engine slot 4.
void cCheckPoint::objSlot4()
{
    cGeneralStatic::InitialiseObject();
    m_objControl = (m_objControl & ~(0xffu << 13)) | (5u << 13);
    m_savedModel = m_renderObject->m_model;
    m_savedModel2 = m_savedModel;
    cCollisionSystem::EnableCollisions(cAtomPhysics::m_collObj);
}

// 0x004bbb50 (PAL 0x00264500). ShutDownObject, engine slot 7.
void cCheckPoint::objSlot7()
{
    m_renderObject->m_model = m_savedModel;
    cGeneralStatic::ShutDownObject();
}

// The PC plane and edge expressions are inline and add the x/y terms before z.
static inline Vector Difference(const Vector &a, const Vector &b)
{
    Vector result = a;
    result.x -= b.x;
    result.y -= b.y;
    result.z -= b.z;
    return result;
}

static inline float Dot(const Vector &a, const Vector &b)
{
    float sum = b.x * a.x + b.y * a.y;
    sum += b.z * a.z;
    return sum;
}

static inline Vector Cross(const Vector &a, const Vector &b)
{
    return Vector(a.y * b.z - a.z * b.y,
                  a.z * b.x - a.x * b.z,
                  a.x * b.y - a.y * b.x);
}

// 0x004bbb70 (PAL 0x00264510). Also reports distance when the radius test misses.
int cCheckPoint::DoObjectToCPCheck(const cCheckPointObjectInfo *info, float, float &distanceSquared)
{
    cGeneralMobile *mobile = info->m_mobile;
    {
        Vector offset;
        offset = *mobile->m_physics->GetPosition();
        offset -= m_polygon.centre;
        const float distance = offset.Dot(offset);
        distanceSquared = distance;
        if (distance > m_radius * m_radius)
            return 0;
    }

    const Vector previousPosition = info->m_lastPos;
    const Vector current = *mobile->m_physics->GetPosition();
    Vector point = m_polygon.centre;
    point.x -= previousPosition.x;
    point.y -= previousPosition.y;
    point.z -= previousPosition.z;
    const float from = Dot(point, m_polygon.normal);
    point = m_polygon.centre;
    point.x -= current.x;
    point.y -= current.y;
    point.z -= current.z;
    const float to = Dot(point, m_polygon.normal);
    if (from == 0.0f) {
        if (to == 0.0f) {
            point = previousPosition;
            point.x += current.x;
            point.y += current.y;
            point.z += current.z;
            point.x *= 0.5f;
            point.y *= 0.5f;
            point.z *= 0.5f;
        } else {
            point = previousPosition;
        }
    } else if (to == 0.0f) {
        point = current;
    } else {
        if (((from >= 0.0f || to <= 0.0f) && (from <= 0.0f || to >= 0.0f)))
            return 0;
        const Vector travel = Difference(current, previousPosition);
        const float fraction = from / Dot(travel, m_polygon.normal);
        point.x = previousPosition.x + travel.x * fraction;
        point.y = previousPosition.y + travel.y * fraction;
        point.z = previousPosition.z + travel.z * fraction;
    }

    const int vertexCount = m_polygon.vertexCount;
    if (vertexCount > 0) {
        const Vector *previous = &m_polygon.vertices[vertexCount - 1];
        const Vector *vertex = m_polygon.vertices;
        int i = 0;
        do {
            const Vector a = Difference(*previous, point);
            const Vector b = Difference(*vertex, point);
            if (Dot(Cross(a, b), m_polygon.normal) < 0.0f)
                return 0;
            previous = vertex;
            ++vertex;
        } while (++i < vertexCount);
    }
    return 1;
}

int cCheckPointSupervisor::VisualisationOn;   // 0x0067a068

// 0x004bc1c0 (PAL 0x00264cc0) cCheckPointSupervisor::UpdateObject(float).
// Use the base class's current slot-6 declaration so the engine dispatches here.
int cCheckPointSupervisor::objSlot6(float dt)
{
    static int RacePositions[8];              // 0x0067a048  PAL RacePositions$1040
    if (m_numCheckPoints == 0)
        return 0;
    if (VisualisationOn)
        VisualiseCPLinks();

    if (!m_systemReset) {
        m_numFinished = 0;
        int firstActive = 0;
        cCheckPointObjectInfo *record = m_objects;
        for (int i = 0; i < m_numObjects; ++i, ++record) {
            cCheckPointObjectInfo &info = *record;
            info.m_flags = 0;
            if (info.m_lap > info.m_numLaps) {
                ++m_numFinished;
                const int finishedRank = info.m_i3c;
                if (finishedRank >= firstActive)
                    firstActive = finishedRank;
                continue;
            }

            const int rank = info.m_i3c ? info.m_i3c : i + 1;
            RacePositions[rank - 1] = i;
            const int from = info.m_lastCheckPoint;
            const int *links;
            int linkCount;
            if (from == 0) {
                links = &m_lapCheckPoint;
                linkCount = 1;
            } else {
                links = m_checkPoints[from - 1]->m_links;
                linkCount = 4;
            }

            int next = 0;
            int crossed = 0;
            float nearestSquared = 1.0e12f;
            for (int link = 0; link < linkCount; ++link, ++links) {
                if (*links != 0) {
                    cCheckPoint *candidate = m_checkPoints[*links - 1];
                    float distanceSquared;
                    if (candidate->DoObjectToCPCheck(&info, dt, distanceSquared) == 0) {
                        if (distanceSquared >= 1.0e12f)
                            distanceSquared = 1.0e12f;
                        if (distanceSquared < nearestSquared) {
                            nearestSquared = distanceSquared;
                            next = *links;
                        }
                    } else {
                        info.m_lastCheckPoint = *links;
                        crossed = 1;
                        info.m_flags |= 1;
                        next = *links;
                        nearestSquared = 0.0f;
                        break;
                    }
                }
            }

            info.m_nextCheckPoint = next;
            info.m_nextDistance = sqrtf(nearestSquared);
            Vector &direction = info.m_toCheckPoint;
            direction = m_checkPoints[next - 1]->m_polygon.centre;
            const Vector &position = *info.m_mobile->GetPosition();
            direction.x -= position.x;
            direction.y -= position.y;
            direction.z -= position.z;
            info._unk28 = 0;
            info.m_lapPosition = CalculateLapLinePos(from, next, info.m_nextDistance, crossed);
            if (crossed && next == m_lapCheckPoint)
                info.IncrementLap(m_numLaps, m_wrapLaps);
        }

        if (m_numRacers > 0) {
            int *positions = RacePositions + firstActive;
            for (int place = firstActive; place <= m_numRacers - 1; ++place, ++positions) {
                if (place == m_numRacers - 1) {
                    m_objects[RacePositions[place]].m_i3c = m_numRacers;
                    break;
                }
                const int b = positions[1];
                const int a = positions[0];
                const cCheckPointObjectInfo &challenger = m_objects[b];
                const cCheckPointObjectInfo &leader = m_objects[a];
                if (challenger.m_lap + challenger.m_lapPosition > leader.m_lap + leader.m_lapPosition) {
                    positions[0] = b;
                    positions[1] = a;
                }
                m_objects[positions[0]].m_i3c = place + 1;
            }
        }

        if (m_numRacers != 0) {
            cCheckPoint **checkPoint = m_checkPoints;
            for (int id = 1; id <= m_numCheckPoints; ++id, ++checkPoint) {
                cCheckPoint *cp = *checkPoint;
                cp->m_renderObject->m_model = cp->m_savedModel;
            }
            if (m_objects[0].m_lap <= m_numLaps) {
                const int last = m_objects[0].m_lastCheckPoint;
                const int *links;
                int linkCount;
                if (last == 0) {
                    links = &m_lapCheckPoint;
                    linkCount = 1;
                } else {
                    links = m_checkPoints[last - 1]->m_links;
                    linkCount = 4;
                }
                for (int link = 0; link < linkCount; ++link, ++links) {
                    if (*links != 0) {
                        cCheckPoint *cp = m_checkPoints[*links - 1];
                        cp->m_renderObject->m_model = cp->m_savedModel2;
                    }
                }
            }
        }
    }

    cCheckPointObjectInfo *snapshot = m_objects;
    for (int obj = 0; obj < m_numObjects; ++obj, ++snapshot) {
        if (snapshot->m_mobile)
            snapshot->m_lastPos = *static_cast<cMobilePhysics *>(snapshot->m_mobile)->GetPosition();
    }
    m_systemReset = 0;
    return 1;
}

// cRegisterCheckPointSupervisor::GetVersionNum()  (OG 0x004ba110, 6B) — the init-data format version.
int cRegisterCheckPointSupervisor::GetVersionNum()
{
    return 3;
}

// cCheckPointObjectInfo::IncrementLap(int, int)  (OG 0x004bcba0, 0x67 bytes; PS2 0x265a70) — advance this
// racer's lap: if it has not started a lap yet (lap@+0x2c < 1) flag "first line" (bit 2); otherwise flag
// "crossed" (bit 4) and, if the owning cLapTimer (@+0x40) reports a real new lap, flag "counted" (bit 8).
// Then bump the lap count; once past the limit, wrap back to 1 (`wrap`) or latch the timer's finished flag
// (@+0x40 +0x58). Body-confirmed == PS2 IncrementLap.
void cCheckPointObjectInfo::IncrementLap(int lapLimit, int wrap)
{
    int lap = m_lap;
    if (lap > 0) {
        m_flags |= 4;
        if (m_timer->NewLap() != 0)
            m_flags |= 8;
    } else {
        m_flags |= 2;
    }

    if (++m_lap > lapLimit) {
        if (wrap != 0) {
            m_lap = 1;
            return;
        }
        if (m_timer->m_held == 0)
            m_timer->m_held = 1;
    }
}

// cCheckPointObjectInfo::cCheckPointObjectInfo(cGeneralMobile*, int)  (OG 0x004bca20, 0x60 bytes) -- a per-racer
// timing record: store the racer index(+0x10) and mobile(+0), zero the lap/timing fields, and (if the mobile
// exists) seed the last-checkpoint position(+0x4..+0xc) from its current position (cMobilePosSource@+0x58->GetPos).
cCheckPointObjectInfo::cCheckPointObjectInfo(cGeneralMobile *mobile, int idx)
{
    m_lastCheckPoint = idx;
    m_mobile = mobile;
    m_nextCheckPoint = 0;
    m_nextDistance = 0;
    m_toCheckPoint.x = 0;
    m_toCheckPoint.y = 0;
    m_toCheckPoint.z = 0;
    _unk28 = 0;
    m_lap = 0;
    m_lapPosition = 0;
    m_flags = 0;
    m_i3c = 0;
    m_timer = 0;
    if (mobile != 0 && m_mobile != 0) {
        m_lastPos = *static_cast<cMobilePhysics *>(mobile)->GetPosition();
    }
}

// cCheckPointObjectInfo::ResetInfo()  (OG 0x004bcb10, 0x8c bytes; PS2 0x002659d0) — re-seed this racer's
// checkpoint record: snapshot the tracked mobile's current world position into +0x4 (embedded position
// source @mobile+0x58, vtable slot 5), then clear the progress fields — +0x10, the delta Vector @+0x1c,
// +0x18, lap count @+0x2c, +0x34, +0x3c — and, if the record owns a lap timer (@+0x40), clear that
// timer's six accumulators too. Body-confirmed vs PS2 0x2659d0.
void cCheckPointObjectInfo::ResetInfo()
{
    cGeneralMobile *mobile = m_mobile;
    if (mobile != 0)
        m_lastPos = *static_cast<cMobilePhysics *>(mobile)->GetPosition();

    m_lastCheckPoint = 0;

    // The +0x1c delta is cleared as a whole Vector built on the stack, not three scalar stores: the OG
    // writes three zero slots then copies them through a register (the separate-temp assign lever).
    Vector zero;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    m_toCheckPoint = zero;

    m_nextDistance = 0;
    m_lap = 0;
    m_lapPosition = 0;
    m_i3c = 0;

    cLapTimer *timer = m_timer;
    if (timer != 0) {
        timer->m_raceTime.fraction = 0;
        timer->m_raceTime.whole = 0;
        timer->m_lapTime.fraction = 0;
        timer->m_lapTime.whole = 0;
        timer->m_numBest = 0;
        timer->m_numLaps = 0;
    }
}

// cCheckPointSupervisor::CalculateLapLinePos(int, int, float, int)  (OG 0x004bc7a0, 0xb3 bytes; PS2
// 0x2654b0 CalculateLapLinePos__21cCheckPointSupervisorFiifi) -- where along the lap line an object sits.
// With `from` == 0 there is no previous checkpoint, so the answer is just the clamped decay
// 1 - t*0.0001. Otherwise start from the `to` checkpoint's own line position (+0xdc), force it to 1.0
// when `to` is the lap checkpoint (+0x134), and -- unless `flag` suppresses it -- interpolate back
// towards the `from` checkpoint's line position by the clamped weight taken from that checkpoint's
// per-link table: find `to` among its up-to-4 links (+0xbc) and use the matching float at +0xcc.
// BODY-CONFIRMED vs the PS2 twin: same branch structure, same +0xbc link scan bounded at 4, same +0xcc
// weight table, same clamps, same lerp. The twin also pins the constant -- it prints the multiplier as
// 0.0001, which is gRepeatWidthThreshold @0x0052fb5c (bits 0x38d1b717), already in PoolConstants.
// NOTE the PC RETURNS EARLY on the clamped-zero path where the twin assigns and falls through.
float cCheckPointSupervisor::CalculateLapLinePos(int from, int to, float t, int flag)
{
    float r;
    if (from == 0) {
        r = 1.0f - t * gRepeatWidthThreshold;
        if (r < 0.0f)
            return 0.0f;
    } else {
        r = m_checkPoints[to - 1]->m_linePos;
        if (flag == 0) {
            if (to == m_lapCheckPoint)
                r = 1.0f;
            cCheckPoint *cp = m_checkPoints[from - 1];
            int i = 0;
            int *p = cp->m_links;
            do {
                if (*p == to)
                    break;
                i++;
                p++;
            } while (i < 4);
            float s = 1.0f - cp->m_linkWeights[i] * t;
            if (s < 0.0f)
                s = 0.0f;
            r = (r - cp->m_linePos) * s + cp->m_linePos;
        }
    }
    return r;
}

// ---------------------------------------------------------------------------------------------
// cCheckPointSupervisor::VisualiseCPLinks()  (OG 0x004bc860, 0x1c0 bytes; PS2
// VisualiseCPLinks__21cCheckPointSupervisorFv @0x2655b0) -- body-confirmed against the twin.
//
// Editor-only debug draw: a yellow cylinder from each checkpoint to each of its (up to 4) linked
// checkpoints. Both endpoints are lifted 3 units so the links float above the track surface. Links
// closer than 0.1 units apart (0.01 squared) are skipped -- a degenerate cylinder would be invisible
// anyway and Normalise would divide by ~0.
//
// NOTE the endpoint is built as a Vector COPY followed by a component-wise add of (0, 3, 0): the OG
// stores x and z TWICE, once from the copy and once from the add whose `+ 0.0f` folded away. The
// redundant stores survive /O2 only because the Vector is address-taken (it is passed by reference to
// vizAddCylinder), which is what stops MSVC eliminating the self-assignment.
void cCheckPointSupervisor::VisualiseCPLinks()
{
    if (m_numCheckPoints != 0) {
        if (cApplication::GetApp()->IsEditor() != 0) {
            cRGBA col;
            col.b = 0;
            col.r = 255;
            col.g = 255;
            col.a = 255;
            vizSetColour(col);

            if (0 < m_numCheckPoints) {
                cCheckPoint **slot = m_checkPoints;
                int i = 1;
                do {
                    cCheckPoint *cp = *slot;
                    Vector from = *((cCPPositionSource *)cp->m_physics)->GetPosition();
                    from.x = from.x + 0.0f;
                    from.y = from.y + 3.0f;
                    from.z = from.z + 0.0f;

                    int *link = cp->m_links;
                    int k = 4;
                    do {
                        int id = *link;
                        if (id != 0 && id <= m_numCheckPoints) {
                            Vector to =
                                *((cCPPositionSource *)m_checkPoints[id - 1]->m_physics)->GetPosition();
                            to.x = to.x + 0.0f;
                            to.y = to.y + 3.0f;
                            to.z = to.z + 0.0f;

                            float dx = from.x - to.x;
                            float dy = from.y - to.y;
                            float dz = from.z - to.z;
                            float distSq = dz * dz + dy * dy + dx * dx;
                            if (0.01f <= distSq) {
                                to.x = to.x - from.x;
                                to.y = to.y - from.y;
                                to.z = to.z - from.z;
                                to.Normalise();
                                vizAddCylinder(from, to, 0.2f, (float)sqrt(distSq));
                            }
                        }
                        link++;
                        k--;
                    } while (k != 0);
                    i++;
                    slot++;
                } while (i <= m_numCheckPoints);
            }
        }
    }
}

// The runtime-filled 24-byte name buffer at 0x00553888 -- .data, NOT an .rdata literal (a read shows
// non-printable bytes at rest). cRaceManager::InitialiseObject 0x0040ba40 passes the same buffer.
extern char g_ownerName553888[];   // 0x00553888

// cCheckPointSupervisor::InitialiseObject()  (OG 0x004bc050, 0xbd bytes; PS2 0x264a20, vtable slot 4) --
// outside the editor, build the lap-timer manager into +0x58 from an sInitCObject descriptor and mark it
// with flag 0x400000; then the cObject base init; then, again outside the editor, run the sub-object's own
// InitialiseObject (its vtable slot 4).
//
// SIZE 0xbd RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x004bc10c, three `90` bytes, next function
// ShutDownObject at the 16-byte-aligned 0x004bc110.
//
// THE `sub esp,0x64` DECOMPOSES EXACTLY: two 24-byte String24 temporaries plus the 0x34-byte sInitCObject.
// Unlike cRaceManager::InitialiseObject 0x0040ba40 (deferred at 13m) there is NO extra copy here -- the
// descriptor is built in place and its address passed straight to the ctor, which is what makes this the
// cheaper member of the pair to do first.
//
// ARGUMENT EVALUATION ORDER IS WHY THE CTOR TAKES (ctl, name, owner) IN THAT ORDER: MSVC evaluates
// arguments RIGHT-TO-LEFT, so the OG builds the `owner` String24 (from the 0x00553888 buffer) FIRST and the
// `name` String24 ("Lap Timer Manager") SECOND; the member initialisers then run in DECLARATION order,
// giving the head store followed by the two `rep movsd` copies -- name first, owner second. That is exactly
// the OG's sequence, and it is why sInitCObject is declared {ctl, name, owner} rather than any other order.
//
// THE EDITOR GATE IS TESTED TWICE, not cached: the OG calls GetApp()->IsEditor() once before building the
// manager and again after the base init. Both calls are re-issued, matching the twin.
void cCheckPointSupervisor::InitialiseObject()
{
    if ((((cObject *)this)->m_objControl & 0x800000) == 0) {
        if (((cCPSApp *)cApplication::GetApp())->IsEditor() == 0) {
            sInitCObject init(0, String24("Lap Timer Manager"), String24(g_ownerName553888));
            void *mem = ::operator new(0x80);
            cLapTimerManager *mgr = mem ? new (mem) cLapTimerManager(&init) : 0;
            m_lapTimers = mgr;
            mgr->m_objControl = (mgr->m_objControl & 0xffbfffff) | 0x400000;
        }
    }
    cObject::InitialiseObject();                    // cObject::InitialiseObject 0x004a2f10
    if (((cCPSApp *)cApplication::GetApp())->IsEditor() == 0)
        m_lapTimers->objSlot4();                    // InitialiseObject (vtable slot 4)
}

// cRegisterCheckPoint::cRegisterCheckPoint()  (OG 0x004bccc0, 0x1a bytes; `ret` at 0x004bccd9, then SIX
// `90` before cRegisterCheckPoint::MakeGameObj at 0x004bcce0 -- the +0x20 spacing.)
// ORACLE: LR2.MAP 4502 places gRegisterCheckPoint in `CheckPoint.cpp`, this TU; the .bss line at 23830
// gives the object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// The seventeenth instance of the 0x1a registration idiom, and the EIGHTH in the absolute-addressing
// encoding: `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is FORWARD and TINY (0x004bcccf + 0x531 == 0x004bd200): this TU sits immediately
// below cClassRegistration's own ctor in the image. Direction and magnitude both carry no meaning.
//
// The pushed literal is at 0x0054a424 and READS "cCheckPoint".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration independent of the codegen: MakeGameObj at +0x20 opens `push 0x180` (imm32 form), the
// cCheckPoint object size the already-byte-matched factory 0x004bcce0 records.
//
// The SIBLING REGISTRY in this same TU is written directly below (37m).
extern int cRegisterCheckPoint_vt;      // 0x00536238 -- slots NOT read

inline cRegisterCheckPoint::cRegisterCheckPoint()
    : cClassRegistration((char *)"cCheckPoint")
{
}

cRegisterCheckPoint gRegisterCheckPoint;    // 0x0067a008

// cRegisterCheckPointSupervisor::cRegisterCheckPointSupervisor()  (OG 0x004bcc20, 0x1a bytes; `ret` at
// 0x004bcc39, then SIX `90` before cRegisterCheckPointSupervisor::MakeGameObj at 0x004bcc40 -- the +0x20
// spacing, CONFIRMED FROM THE BYTES, not assumed from the rule.)
// ORACLE: LR2.MAP 4456 places gRegisterCheckPointSupervisor in `CheckPoint.cpp`, this TU; the .bss line at
// 23829 gives the object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// The eighteenth instance of the 0x1a registration idiom and the NINTH in the absolute-addressing encoding:
// `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is forward and tiny (0x004bcc2f + 0x5d1 == 0x004bd200), like its sibling's.
//
// The pushed literal is at 0x0054a3f8 and READS "cCheckPointSupervisor".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// THE RUNTIME OBJECT ADDRESS IS 0x0067a028, TAKEN FROM `mov ecx,<imm32>` -- NOT from the .bss line. Note it
// is gRegisterCheckPoint (0x0067a008) + 0x20, NOT + 0x1c: the two registry objects in this TU are adjacent
// but PADDED apart, so adjacency does not let you compute one from the other.
//
// **THE VTABLE STORED HERE IS 0x00536228 -- the REGISTRY's own, distinct from cRegisterCheckPoint's
// 0x00536238 and from the PRODUCT class cCheckPointSupervisor's 0x005361d0 recorded in the header.
// SLOTS OF NONE OF THEM WERE READ.**
//
// Corroboration independent of the codegen: MakeGameObj at +0x20 opens `push 0x368` (imm32 form; far outside
// the sign-extended `6a imm8` range), the cCheckPointSupervisor size the byte-matched factory 0x004bcc40
// records.
extern int cRegisterCheckPointSupervisor_vt;   // 0x00536228 -- slots NOT read

inline cRegisterCheckPointSupervisor::cRegisterCheckPointSupervisor()
    : cClassRegistration((char *)"cCheckPointSupervisor")
{
}

cRegisterCheckPointSupervisor gRegisterCheckPointSupervisor;    // 0x0067a028
