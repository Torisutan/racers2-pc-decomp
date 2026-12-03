// Weapons Manager.cpp — cWeaponsManager active-list/pickup container methods (PC reconstruction).
// PS2 oracle: Weapons Manager.cpp. See include/WeaponsManager.h. Backend: base.

#include "WeaponsManager.h"
#include "Renderer.h"     // cRenderer::UnloadTexture (0x4c0ee0) / UnloadMaterial (0x4c1050)
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc

// cWeaponPickupBandRenderer — the pickup-band render effect (Weapons Manager.cpp). Two render groups (@+0x54,
// +0xbc) plus two texture/material pairs (@+0x08/+0x0c and +0x70/+0x74). Its Teardown helper is the shared
// render-primitive teardown (0x004a7cc0).
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)
// cWeaponPickupBandRenderer is declared in WeaponsManager.h (embedded at cWeaponsManager+0x220).
#include "LegoWeapon.h"      // cLegoWeapon m_kind @+0x180 / state @+0x184 (array element type)

// cWeaponPickupBandRenderer::Shutdown()  (OG 0x00490dc0, 0x89; PS2 Shutdown__25cWeaponPickupBandRendererFv
// 0x2e2a00) -- tear down + free render group 1 (+0xbc), unload texture/material pair 2 (+0x74/+0x70) and pair 1
// (+0x0c/+0x08), then tear down + free render group 2 (+0x54).
void cWeaponPickupBandRenderer::Shutdown()
{
    void *rg = rgBC;
    if (rg != 0) {
        ((cRenderGroup *)rg)->~cRenderGroup();
        operator delete(rg);
        rgBC = 0;
    }
    gpRenderer->UnloadTexture(tex74, 1);
    gpRenderer->UnloadMaterial(mat70);
    gpRenderer->UnloadTexture(texC, 1);
    gpRenderer->UnloadMaterial(mat8);
    void *rg2 = rg54;
    if (rg2 != 0) {
        ((cRenderGroup *)rg2)->~cRenderGroup();
        operator delete(rg2);
        rg54 = 0;
    }
}


// cWeaponsManager::GetObjectSize()  (OG 0x0048fe60, vtable slot 20; PS2 cWeaponsManager::GetObjectSize) -- size.
int cWeaponsManager::GetObjectSize()
{
    return 0x498;
}

// cWeaponsManager::UpdateObject(float)  (OG 0x0048ff80, 0x2a bytes; PS2 UpdateObject__15cWeaponsManagerFf
// 0x002e1590, vtable slot 6) — tick the two EMBEDDED renderer sub-objects @+0x220 and @+0x2f8 via their own
// vtable slot 1, then return 1. The dt argument is ignored (matches the OG: no forward). PS2 calls the subs'
// slot 3; PC slot 1 (the PS2=PC+8 vtable-byte rule). Body-confirmed vs PS2 0x2e1590.
int cWeaponsManager::UpdateObject(float dt)
{
    m_bandRenderer.Update();
    m_bonusRenderer.Update();
    return 1;
}

// cWeaponsManager::ShutDownObject()  (OG 0x0048ff30, 0x4f bytes; PS2 0x002e14f0, vtable slot 7) — shut down each
// child object in the array @+0x5c (count @+0x58, walked BACKWARD, vtable slot 7); run the cObject base teardown;
// destroy every weapon owned this game; then tear down the two EMBEDDED sub-objects @+0x2f8 and @+0x220 (vtable
// slot 4). The child-array guard is the count-1/trip-count form (dec+js guard, trip = count).
void cWeaponsManager::ShutDownObject()
{
    int i = m_numWeapons - 1;
    if (i >= 0) {
        cWMChild **p = (cWMChild **)&m_weapons[i];
        int n = i + 1;
        do {
            (*p)->ShutDownObject();
            p--;
            n--;
        } while (n != 0);
    }
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    DestroyAllWeaponsForThisGame();
    m_bonusRenderer.Shutdown();
    m_bandRenderer.Shutdown();
}

// Placeholder-virtual view: slot 0 = the ??_G scalar-deleting dtor, invoked with flag 1 to `delete` the weapon.
struct cWeaponDel { virtual void ScalarDtor(int flag); };   // vtable[0] (+0)

// cWeaponsManager::DestroyAllWeaponsForThisGame()  (OG 0x00490570, 0x24 bytes) — delete every live weapon in
// the active list @+0x5c (count @+0x58, walked back-to-front) via its scalar-deleting dtor (vtable slot 0,
// flag 1); null slots are skipped.
// Another .cpp-LOCAL placeholder-virtual view over the SAME child array @+0x5c, for the same
// blast-radius reason as cWMChildInit above: WeaponsManager.h reaches six directories. DeActivateAllWeapons
// calls vtable offset +0x60, i.e. SLOT 24, so the twenty-four earlier slots are declared-only fillers.
struct cWMChildDeact {
    virtual void s00(); virtual void s01(); virtual void s02(); virtual void s03();
    virtual void s04(); virtual void s05(); virtual void s06(); virtual void s07();
    virtual void s08(); virtual void s09(); virtual void s10(); virtual void s11();
    virtual void s12(); virtual void s13(); virtual void s14(); virtual void s15();
    virtual void s16(); virtual void s17(); virtual void s18(); virtual void s19();
    virtual void s20(); virtual void s21(); virtual void s22(); virtual void s23();
    virtual void DeActivate();                // slot 24 (+0x60) -- `call [vtbl+0x60]`
};

// cWeaponsManager::DeActivateAllWeapons()  (OG 0x004907f0, 0x31 bytes, BARE `ret` at 0x00490820 -- nullary
// thiscall -- then FIFTEEN `90`; PS2 0x002e21f0) -- walk the live-weapon array @+0x5c (count @+0x58) FRONT
// to back and, for every weapon whose state field @+0x184 is non-zero, call its vtable slot 24.
//
// **THE HEADER CALLED THIS ONE "float/RNG-heavy, not reconstructed here". IT IS NOT.** The bytes are a
// clean 0x31 integer loop with no x87 and no RNG at all -- that note belongs to its two neighbours
// WeaponBlackBoxAllocator and WeaponInstantAllocator, not to this function. Another header claim that
// only survived because nobody had read the listing. (And the neighbour was misnamed too -- it was
// declared `GiveRacerRandomWeapon`, an invented name; see the tick-216 note in WeaponsManager.h.)
//
// **THE COUNT IS RE-READ FROM +0x58 AT THE BOTTOM OF EVERY ITERATION** (`mov eax,[ebx+0x58]`), so the
// condition is a bare member read, exactly as InitialiseObject's child loop above spells it. Hoisting it
// into a local would diverge (34u).
//
// Note this walks FORWARD (esi starts at +0x5c and advances by 4), unlike DestroyAllWeaponsForThisGame
// below, which walks the same array BACK to front.
void cWeaponsManager::DeActivateAllWeapons()
{
    int i;
    for (i = 0; i < m_numWeapons; i++) {
        cLegoWeapon **p = &m_weapons[i];
        if ((*p)->state != 0)
            ((cWMChildDeact *)*p)->DeActivate();
    }
}

void cWeaponsManager::DestroyAllWeaponsForThisGame()
{
    int i = m_numWeapons - 1;
    if (i >= 0) {
        cWeaponDel **p = (cWeaponDel **)&m_weapons[i];
        int cnt = i + 1;
        do {
            if (*p != 0)
                (*p)->ScalarDtor(1);
            p--;
        } while (--cnt != 0);
    }
}

// cWeaponsManager::RegisterPickup(cWeaponPickup*)  (OG 0x004900a0, 0x25 bytes)
void cWeaponsManager::RegisterPickup(cWeaponPickup* pickup)
{
    if (m_numPickups < 0x40) {
        m_pickups[m_numPickups] = pickup;
        m_numPickups++;
    }
}

// cWeaponsManager::WeaponIsActive(cLegoWeapon*, cLegoRacer*)  (OG 0x00490170, 0x31 bytes)
void cWeaponsManager::WeaponIsActive(cLegoWeapon* weapon, cLegoRacer* racer)
{
    m_active[m_numActive].racer = racer;
    m_active[m_numActive].weapon = weapon;
    m_numActive++;
}

// cWeaponsManager::DoesRacerHaveAWeapon(cLegoRacer*)  (OG 0x00490130, 0x36 bytes)
cLegoWeapon* cWeaponsManager::DoesRacerHaveAWeapon(cLegoRacer* racer)
{
    int n = m_numActive;
    int i = 0;
    if (n > 0) {
        cLegoRacer** p = &m_active[0].racer;
        do {
            cLegoWeapon* w = ((cLegoWeapon**)p)[-1];
            if (w->state != 4 && *p == racer)
                return w;
            i++;
            p += 2;
        } while (i < n);
    }
    return 0;
}

// cWeaponsManager::WeaponIsStolen(cLegoWeapon*, cLegoRacer*)  (OG 0x00490210, 0x38 bytes)
// Find the weapon in the active list and clear its racer slot.
// FUNCTIONAL FLOOR (65%, behaviorally exact): the search-loop-then-indexed-store shape needs one more
// live register than the OG's tight esi(n)/edi(weapon)/eax(i)/edx(p) allocation, so our build spills n
// into a 3rd callee-saved (ebx) and reorders the guard. Register-alloc floor (do-while + i-before-guard
// got the sibling DoesRacerHaveAWeapon to byte-PASS, but the store variants keep the extra reg).
void cWeaponsManager::WeaponIsStolen(cLegoWeapon* weapon, cLegoRacer* racer)
{
    int n = m_numActive;
    int i = 0;
    if (n > 0) {
        cLegoWeapon** p = &m_active[0].weapon;
        do {
            if (*p == weapon) {
                m_active[i].racer = 0;
                return;
            }
            i++;
            p += 2;
        } while (i < n);
    }
}

// cWeaponsManager::GiveRacerStolenWeapon(cLegoWeapon*, cLegoRacer*)  (OG 0x00490250, 0x38 bytes)
void cWeaponsManager::GiveRacerStolenWeapon(cLegoWeapon* weapon, cLegoRacer* racer)
{
    int n = m_numActive;
    int i = 0;
    if (n > 0) {
        cLegoWeapon** p = &m_active[0].weapon;
        do {
            if (*p == weapon) {
                m_active[i].racer = racer;
                return;
            }
            i++;
            p += 2;
        } while (i < n);
    }
}

// cWeaponsManager::WeaponIsInactive(cLegoWeapon*, cLegoRacer*)  (OG 0x004901b0, 0x53 bytes)
// Find the weapon, swap-remove it (copy the last pair into its slot), decrement the count.
void cWeaponsManager::WeaponIsInactive(cLegoWeapon* weapon, cLegoRacer* racer)
{
    int n = m_numActive;
    int i = 0;
    if (n > 0) {
        cLegoWeapon** p = &m_active[0].weapon;
        do {
            if (*p == weapon) {
                if (i != n) {
                    m_active[i].weapon = m_active[n - 1].weapon;
                    m_active[i].racer = m_active[n - 1].racer;
                }
                m_numActive--;
                return;
            }
            i++;
            p += 2;
        } while (i < n);
    }
}

// cWeaponsManager::GiveRacerAWeapon(cLegoRacer*)  (OG 0x004900d0, 0x2b bytes)
int cWeaponsManager::GiveRacerAWeapon(cLegoRacer* racer)
{
    if (DoesRacerHaveAWeapon(racer))
        return 0;
    return WeaponBlackBoxAllocator(racer) == 1;
}

// cWeaponsManager::RacerDemandsAWeapon(cLegoRacer*, int)  (OG 0x00490100, 0x2f bytes)
int cWeaponsManager::RacerDemandsAWeapon(cLegoRacer* racer, int type)
{
    if (DoesRacerHaveAWeapon(racer))
        return 0;
    WeaponInstantAllocator(racer, type);
    return 1;
}

// cWeaponsManager::~cWeaponsManager()  (OG 0x0048fe90, 0x0b bytes) — restore the vtable (0x00534150) @+0
// then tail-call (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps the body out-of-line so
// the ??_G thunk emits a real masked-reloc CALL.
// Since 02.12.2026 the empty body on the real cObject subclass: MSVC emits the vtable 0x00534150 store and the
// tail jump to ~cObject 0x004a2ed0 itself (cRaceManager precedent, RaceControl.cpp).
cWeaponsManager::~cWeaponsManager()
{
}

// cWeaponsManager::~cWeaponsManager() [scalar deleting destructor]  (OG 0x0048fe70, 0x1e bytes) — MSVC
// ??_G thunk (vtable slot 0): run ~cWeaponsManager() (RealDtor 0x0048fe90), then operator delete(this)
// iff the deleting flag (hidden arg bit0) is set.
// (compiler-generated from the virtual destructor since 02.12.2026)

// ---------------------------------------------------------------------------------------------------
// cWeaponsManager::InitialiseObject()  (OG 0x0048fea0, 0x83 bytes; vtable 0x00534150 slot 4) -- bring the
// manager up: unless the "already initialised" flag is set, re-init the two embedded renderers and clear
// the child count; then run the cObject base init, clear both counters, init every child, and blank the
// 16-entry active-weapon table.
//
// SIZE VERIFIED THIS TICK: `ret` at 0x0048ff22, `90` padding from 0x0048ff23, so 0x83 is exact. The row
// carried pc_size 0x83 with its PROVENANCE UNRECORDED and an explicit warning to treat it as unverified;
// it is now confirmed off the listing rather than trusted.
//
// .cpp-LOCAL PLACEHOLDER-VIRTUAL VIEWS, NOT the header's cWMEmbed/cWMChild. Those two exist for
// ShutDownObject and expose the slots IT calls (cWMEmbed slot 4, cWMChild slot 7) with every earlier slot
// given an INLINE EMPTY BODY. InitialiseObject calls slot 0 of the embedded objects and slot 4 of the
// children -- slots the header defines inline, which VC6 would be free to inline away instead of emitting
// the indirect call the OG shows. Declaring the needed slot DECLARED-ONLY in a local view guarantees the
// vcall, and keeps this tick's blast radius at zero: WeaponsManager.h is included by eight directories,
// so editing it would mean re-gating all of them.
struct cWMEmbedInit {
    virtual void InitialiseObject();          // slot 0 (+0x00) -- `call [vtbl]`
};
struct cWMChildInit {
    virtual void slot0(); virtual void slot1(); virtual void slot2(); virtual void slot3();
    virtual void InitialiseObject();          // slot 4 (+0x10) -- `call [vtbl+0x10]`
};

// 0x00490290 -- __thiscall on the manager (ecx = this, no arguments), reached only from here. Not declared
// in WeaponsManager.h and not added to it, for the blast-radius reason above; called through a .cpp-local
// view instead, which emits the same `mov ecx,esi / call <reloc>`. The call operand is masked by the
// matcher, so the golden does NOT confirm this target -- the address comes from the resolved displacement
// at 0x0048fed0.
//
// 2026-09-03: the note above began "UNROWED callee" and the method was spelled `Helper490290`.
// **THAT CLAIM HAD EXPIRED** -- 0x00490290 is rowed (IDENTIFIED) as
// `cWeaponsManager::CreateAllWeaponsForThisGame()`, and the receiver here IS a cWeaponsManager, so the
// class matches and the attested method name applies. The VIEW keeps its own spelling (the canonical
// declaration is deliberately not in the header); only the method takes the oracle's name.
struct cWMInitHelper {
    void CreateAllWeaponsForThisGame();   // 0x00490290
};

void cWeaponsManager::InitialiseObject()
{
    if ((((cObject *)this)->m_objControl & 0x800000) == 0) {
        m_bandRenderer.Initialise();
        m_bonusRenderer.Initialise();
        m_numWeapons = 0;
        ((cWMInitHelper *)this)->CreateAllWeaponsForThisGame();
    }
    ((cObject *)this)->InitialiseObject();          // cObject::InitialiseObject 0x004a2f10
    m_numPickups = 0;
    m_numActive = 0;
    int i;
    for (i = 0; i < m_numWeapons; i++) {
        cWMChildInit **p = (cWMChildInit **)&m_weapons[i];
        (*p)->InitialiseObject();
    }
    sActiveWeapon *a = m_active;
    int n = 16;
    do {
        a->racer = 0;
        a->weapon = 0;
        a++;
        n--;
    } while (n != 0);
}

#include "String24.h"        // String24 + its INLINED operator== -- the whole ProcessMessage compare
#include "LegoWeapon.h"      // cLegoWeapon::SelectWeapon (0x004814f0) + the state word @+0x184
#include "WeaponPickups.h"   // cWeaponPickup::PlayPickupSound / SetStatus (both byte-DONE this session)

// ---------------------------------------------------------------------------------------------------
// cWeaponsManager::ProcessMessage(String24&, void*)  (OG 0x0048ffb0, 0xe1, ends `c2 08 00` at 0x0049008e
// then FIFTEEN `90`; PS2 ProcessMessage__15cWeaponsManagerFR8String24Pv 0x2e17e0, 416 bytes; vtable
// slot 5) -- the manager's message handler. THREE message names, all three read out of the image:
//
//   "PLAYER WANTS WEAPON"   @0x00576f80  (ctor at 0x004918b0 from the literal @0x0054903c)
//   "PLAYER DEMANDS WEAPON" @0x00576ff8  (ctor at 0x004918d0 from the literal @0x00549050)
//   "PLAYER FIRES WEAPON"   @0x00577010  (ctor at 0x004918f0)
//
// They are String24 globals in BSS (past .data's raw size), built by dynamic initializers -- which is
// why the strings had to be read from the CTOR's literal rather than from the global itself.
//
// The whole body is String24::operator== INLINED THREE TIMES -- the delta-pointer compare
// (`sub ebx,esi` then `cmp [ebx+eax],dl`) that String24.h documents, with `msg` as the left operand
// exactly as cWeaponStealth::ProcessMessage in this same dir already has it.
//
// `this` IS FORWARDED UNTOUCHED: ecx is never reloaded before the three member calls, which is the
// standing "a call with ecx not reloaded is a same-this member forward" lever.
//
// THE PARAM BLOCK IS TYPED PER MESSAGE. WANTS and DEMANDS pass a two-dword block; FIRES passes the
// racer pointer directly (the OG pushes [esp+0x14] itself, not [[esp+0x14]]).
struct sWmMsgParam {
    cLegoRacer *racer;   // +0x00
    int         extra;   // +0x04  the touched cWeaponPickup (WANTS) or the weapon type (DEMANDS)
};

// TU-LOCAL CAST-ONLY VIEW of cLegoWeapon's vtable slot 23 (+0x5c), which LegoWeapon.h does not model.
// Cast-only, never instantiated, so it mints no symbol and emits no vtable.
struct cWMFireView {
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();
    virtual void v4();  virtual void v5();  virtual void v6();  virtual void v7();
    virtual void v8();  virtual void v9();  virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14(); virtual void v15();
    virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
    virtual void v20(); virtual void v21(); virtual void v22();
    virtual void Slot23();                  // vtbl+0x5c
};

extern String24 LRMSG_PlayerWantsWeapon;     // 0x00576f80
extern String24 LRMSG_PlayerDemandsWeapon;   // 0x00576ff8
extern String24 LRMSG_PlayerFiresWeapon;     // 0x00577010

void cWeaponsManager::ProcessMessage(String24 &msg, void *param)
{
    if (msg == LRMSG_PlayerWantsWeapon) {
        sWmMsgParam *p = (sWmMsgParam *)param;
        // The pickup is RE-FETCHED for the second call (the OG loads [esi+4] twice), so it is spelled
        // out twice rather than cached in a local.
        if (this->GiveRacerAWeapon(p->racer) == 1 && p->extra != 0) {
            ((cWeaponPickup *)p->extra)->PlayPickupSound();
            ((cWeaponPickup *)p->extra)->SetStatus(3);
        }
    } else if (msg == LRMSG_PlayerDemandsWeapon) {
        sWmMsgParam *p = (sWmMsgParam *)param;
        this->RacerDemandsAWeapon(p->racer, p->extra);
    } else if (msg == LRMSG_PlayerFiresWeapon) {
        cLegoWeapon *w = this->DoesRacerHaveAWeapon((cLegoRacer *)param);
        if (w != 0) {
            // Loaded ONCE into a register and compared twice -- a named local, per the standing lever.
            int state = w->state;
            if (state == 2)
                w->SelectWeapon();
            else if (state == 3)
                ((cWMFireView *)w)->Slot23();
        }
    }
}

// Another .cpp-LOCAL placeholder-virtual view over the SAME child array @+0x5c, for the same
// blast-radius reason as the views above -- WeaponsManager.h reaches several directories, and nothing
// here needs to be visible outside this TU. WeaponInstantAllocator calls vtable offset +0x58, i.e.
// SLOT 22, so the twenty-two earlier slots are declared-only fillers.
struct cWMChildGive {
    virtual void s00(); virtual void s01(); virtual void s02(); virtual void s03();
    virtual void s04(); virtual void s05(); virtual void s06(); virtual void s07();
    virtual void s08(); virtual void s09(); virtual void s10(); virtual void s11();
    virtual void s12(); virtual void s13(); virtual void s14(); virtual void s15();
    virtual void s16(); virtual void s17(); virtual void s18(); virtual void s19();
    virtual void s20(); virtual void s21();
    virtual void GiveToRacer(cLegoRacer *racer);   // slot 22 (+0x58) -- `call [vtbl+0x58]`
};

// cWeaponsManager::WeaponInstantAllocator(cLegoRacer*, int)  (OG 0x004906a0, 0x45) -- hand the racer the
// first weapon of the requested type that is not already in use.
//
// Walks the live-weapon array @+0x5c (count @+0x58) FRONT to back, matching the type word @+0x180 and
// requiring the state field @+0x184 to be ZERO. That is the same +0x184 flag DeActivateAllWeapons above
// tests for NON-zero, which is what fixes its sense: +0x184 is the in-use marker, so this routine is
// looking for an idle weapon of that type. On the first hit it calls vtable slot 22 with the racer and
// returns immediately; if the scan finds nothing it simply returns.
//
// The early-out is the loop's own guard, not a separate test: `test esi,esi / jle` skips straight to the
// return when the count is zero or negative, which is what a for-loop with a signed count compiles to.
void cWeaponsManager::WeaponInstantAllocator(cLegoRacer *racer, int type)
{
    // A PLAIN FOR LOOP, chosen for CONTROL FLOW rather than the headline score. A do-while guarded by
    // `if (n > 0)` scores higher on the skeleton (88.1 vs 80.6) but gets the loop-back branch sense
    // WRONG -- it emits `jge` where the OG has `jl`, and control flow drops to 71.4. The for-loop form
    // reproduces the OG's branch structure exactly (control flow 100), leaving a residual that is
    // operand and register shape rather than a mis-shaped loop. A wrong structure with a better
    // percentage is the worse reconstruction.
    int n = m_numWeapons;
    cWMChildGive **p = (cWMChildGive **)m_weapons;
    for (int i = 0; i < n; i++, p++) {
        cWMChildGive *w = *p;
        if (((cLegoWeapon *)w)->m_kind == type &&
            ((cLegoWeapon *)w)->state == 0) {
            w->GiveToRacer(racer);
            return;
        }
    }
}
