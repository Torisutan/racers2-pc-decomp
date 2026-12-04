// NPC Text.cpp — cNPCTextManager (NPC subtitle/jibber text manager) PC reconstruction.
// PS2 oracle: NPC Text.cpp (LR2.MAP), class cNPCTextManager : cObject-derived game object.
// Located on PC via the "NPC Text Manager" object-name string @0x53e538 (factory @0x407240),
// which constructs it through `new` -> ctor FUN_0045f9e0 (base ctor FUN_004a2e20, vtable
// PTR_FUN_00532628). TU cluster begins at 0x45f9e0. Backend sp5/8966 /O2 (File/Debug/Timing cohort).
// Byte-match target: --bytes PASS.

// mywcslen — free __cdecl helper (LR2.MAP: mywcslen(unsigned short*)). Returns wide-string
// length + 5 (header slack). OG FUN_0045fe80, 0x0045fe80, 0x21 bytes.
extern "C" int mywcslen(unsigned short *s)
{
    int count = 0;
    while (*s++)
        count++;
    return count + 5;
}

// cNPCTextManager::GetObjectSize() — virtual (vtable slot 20 @0x532628+0x50). Returns the
// object size 0x70 (this-in-ecx unused -> plain ret, codegen identical to a __cdecl leaf).
// OG FUN_0045fa20, 0x0045fa20, 0x6 bytes.
extern "C" int NPCText_GetObjectSize()
{
    return 0x70;
}

// cObject base (offset 0 of cNPCTextManager). This flat TU reinterpret-casts `this` to cObject* so
// the __thiscall passes the same ecx into the base InitialiseObject (FUN_004a2f10). Spine base.
#include "Object.h"

// A 24-byte name/string key (String24 in the LR2.MAP mangling == sFileName-shaped 24-byte buffer).
// LoadNPCs constructs these (default ctor FUN_004a2170 = zero; char* ctor FUN_004a2130 = zero+copy).
#include "String24.h"   // 24-byte fixed name buffer (spine value type; ctors FUN_004a2170/2130)

// A 128-byte directory/path buffer (sDirectoryName); default ctor FUN_004a2360.
struct sDirName {
    char d[0x80];
    sDirName();               // FUN_004a2360
};

// An 8-byte colour/tag record returned by the tag-lookup table (two dwords).
struct sColourPair {
    unsigned int a;
    unsigned int b;
};

struct sNPCText;   // forward decl (defined below)

// The text-render sub-object pointed to by cNPCTextManager::renderer (+0x58). SetTimerSpeed forwards
// the speed to it (FUN_00439040, __thiscall). StartNPCText also drives it: CreateText builds the
// on-screen text object, GetCharTime returns the per-character display time, SetCharTime overrides it.
struct sNPCTextRender {
    void SetTimerSpeed(unsigned int s);   // FUN_00439040 (float bit-copied as a dword)
    sNPCText *CreateText(unsigned short *wstr, sColourPair *c0, sColourPair *c1,
                         int type, int field6c, int mode, int arg5);   // FUN_00438fd0
    float GetCharTime();                  // FUN_00439060
    void SetCharTime(float t);            // FUN_00439050
};

// The 0x554480+0x64 lookup table this file reads for its two colour records used to be declared here as a
// local `sTagTable::GetTag` view. COLLAPSED 2026-07-31: that is the attested
// cHUDPositions::GetHUDPosition (0x0042dd40), embedded at cHUDManager+0x64 -- see Hud.h. The two names
// were one function, so this view cost an extra mangled symbol for nothing. What this file reads out of
// the returned record (an 8-byte colour pair) is retained as a cast: the record's field meaning is still
// open, since cHUD::UpdateBonusTimer reads its first dword as a float scale instead.
#include "Hud.h"   // cHUDManager (+ cHUDPositions @+0x64) + g_hudManager @0x00554480

// The Localisation strings manager singleton (cLocalisationStringsManager*). StartNPCText resolves the
// String24 key to a wide string via GetString(const String24&, unsigned short*&) = FUN_004b7910.
struct cLocStringsManager {
    int GetString(const String24 &s, unsigned short *&out);   // FUN_004b7910 (String24 key)
    int GetString(int index, unsigned short *&out);           // FUN_004b78c0 (int index)
};
// gLocStringsMgr: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// Lead-in slack subtracted from the requested duration when pacing the per-character time (0x52f408).
extern float g_half52f408;              // _DAT_0052f408

// Default text-render object stashed into renderer by InitialiseObject (dword from 0x55448c).
extern sNPCTextRender *gDefaultNPCText;   // DAT_0055448c

// Per-category NPC id lists + their entry counts (extern data; content-independent for the match).
extern int gNPCList0[];   // 0x543c14
extern int gNPCList1[];   // 0x543c84
extern int gNPCList2[];   // 0x543cac
extern int gNPCList3[];   // 0x543cd0
extern int gNPCList4[];   // 0x543cf4
extern int gNPCListDef[]; // 0x570c54
extern int gNPCCount0;    // 0x543c80
extern int gNPCCount1;    // 0x543ca8
extern int gNPCCount2;    // 0x543ccc
extern int gNPCCount3;    // 0x543cf0
extern int gNPCCount4;    // 0x543d34
extern int gNPCCountDef;  // 0x543d38

// Per-NPC info records (0x14 stride) at 0x543730; field0 = the NPC's jibber bit index (-1 = none).
struct sNPCInfo {
    int  jibberBit;   // +0x00
    char pad[0x10];   // +0x04
};
extern sNPCInfo gNPCInfoTable[];   // 0x543730

// The on-screen NPC text object referenced by cNPCTextManager::text (+0x60). This TU only
// touches its +0x58 "active" flag and its Release() (FUN_00438540, __thiscall).
struct sNPCText {
    char pad[0x58];
    int  active;                    // +0x58
    void Release();                 // FUN_00438540
};

// Per-category jibber name table at 0x5436e0 (6 entries, 3 dwords each): {count, fmtName, altName}.
// LoadNPCs walks the altName column (0x5436e8) forward; DestroyNPCs walks the fmtName column
// (0x543720) backward. Modeled as a flat pointer array so the column pointers land on the exact
// element addresses the OG uses.
extern void *gNPCJibberTableRaw[18];   // 0x5436e0
extern char gJibberFmt[];              // 0x541b50  (sprintf format for a per-index sound name)

// sprintf-target 24-byte name buffer with the shared default ctor (FUN_004a2170 = zero-init).
struct sNPCName {
    char d[0x18];
    sNPCName();   // FUN_004a2170
};

// Sound-effects manager returned by FUN_004af2f0(1). DestroyNPCs looks up and releases each jibber
// sound through its vtable: slot 15 (0x3c) = ReleaseSound, slot 17 (0x44) = FindSound.
struct sNPCSoundEntry;
struct ISoundManager {
    virtual void slot00() {} virtual void slot01() {} virtual void slot02() {} virtual void slot03() {}
    virtual void slot04() {} virtual void slot05() {} virtual void slot06() {} virtual void slot07() {}
    virtual void slot08() {} virtual void slot09() {} virtual void slot10() {} virtual void slot11() {}
    virtual void slot12() {}
    virtual void RegisterSound(sNPCSoundEntry *desc, void *owner, int flag);   // slot 13 (0x34)
    virtual void slot14() {}
    virtual void ReleaseSound(int handle);                    // slot 15 (0x3c)
    virtual void slot16() {}
    virtual int  FindSound(void *owner, const char *name);    // slot 17 (0x44)
};
extern "C" ISoundManager *FUN_004af2f0(int);   // sound-manager singleton getter

// Singleton at 0x554488: Prep opens a DestroyNPCs/LoadNPCs pass, Finish closes it.
struct sNPCLoadHelper {
    void Prep(int ctx);     // FUN_00434ed0
    void Finish(int ctx);   // FUN_00435870
};
// 0x00554488 is ONE object; the `((sNPCLoadHelper *)g_overlayTexMgr)` view is kept as a CAST (a cast-only view adds no symbol).
#include "OverlayTextures.h"   // g_overlayTexMgr @0x00554488

extern "C" int npc_sprintf(void *dst, const char *fmt, ...);   // FUN_00519f9f (sprintf)
extern char gVoiceFmtLo[];    // 0x5436b8 "Game Data\Sounds\Voices\%s0%d.vag" (index < 10)
extern char gVoiceFmtHi[];    // 0x543694 "Game Data\Sounds\Voices\%s%d.vag"  (index >= 10)

// A per-sound registration record marshalled on the stack in LoadNPCs and passed to
// ISoundManager::RegisterSound (sizeof 0x118). Header copied from this+0x10; name/path formatted;
// emptyName defaults then set to "Empty"; a 20-dword parameter block follows.
struct sNPCSoundEntry {
    int      header[6];    // +0x00  (copied from cNPCTextManager+0x10)
    char     name[0x18];   // +0x18  (formatted sound name)
    char     path[0x80];   // +0x30  (formatted .vag path)
    String24 emptyName;    // +0xb0  (default-ctor'd, then = "Empty")
    float    p0, p1, p2;   // +0xc8  (1,1,1)
    int      p3, p4;       // (0,0)
    int      p5, p6;       // (1,5)
    float    p7, p8;       // (30,150)
    int      p9,  p10, p11, p12, p13, p14, p15, p16, p17, p18, p19;   // zeros
};
struct sHdr6 { int v[6]; };   // 24-byte header block at cNPCTextManager+0x10

// cNPCTextManager — cObject-derived NPC subtitle/jibber manager (sizeof == 0x70, per GetObjectSize).
// Base cObject body occupies [0..0x57]; own fields follow.
#include "NPCText.h"   // cNPCTextManager : cObject spine definition (flat __vftable/base == cObject base)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// cNPCTextManager::GetNPCList(int type, int& count)  (OG FUN_004600a0, 0x004600a0, 0x90 bytes)
// Return the NPC id list for a category and its entry count. `this` is unused (the body reads only
// the stack args); jump-table switch over categories 0..4 with a default. Byte-match target.
void *__stdcall cNPCTextManager::GetNPCList(int type, int &count)
{
    // FUNCTIONAL FLOOR (behaviorally exact): OG holds `type` in eax and `&count` in ecx; our
    // toolchain inverts the pair (type->ecx, &count->eax) — a register-role transposition invariant
    // across all 5 backends and source shapes (default in/out of switch, local-for-type, drop
    // count=0). Control-flow is 100%; residual is purely the eax<->ecx coloring + one case store
    // schedule. No golden (sub-100%).
    count = 0;
    switch (type) {
    case 0: count = gNPCCount0; return gNPCList0;
    case 1: count = gNPCCount1; return gNPCList1;
    case 2: count = gNPCCount2; return gNPCList2;
    case 3: count = gNPCCount3; return gNPCList3;
    case 4: count = gNPCCount4; return gNPCList4;
    default: count = gNPCCountDef; return gNPCListDef;
    }
}

// cNPCTextManager::GetJibberMask(int type)  (OG FUN_00460130, 0x00460130, 0x53 bytes)
// Build a bitmask of the jibber bits used by the NPCs in a category's list; categories other than
// the sentinel also OR in 0x26. `this` is unused.
int cNPCTextManager::GetJibberMask(int type)
{
    int count;
    int *list = (int *)GetNPCList(type, count);
    int mask = 0;
    for (int i = 0; i < count; i++) {
        int bit = gNPCInfoTable[*list].jibberBit;
        if (bit != -1)
            mask |= 1 << bit;
        list++;
    }
    return type == -1 ? 0 : mask | 0x26;
}

// cNPCTextManager::InitialiseObject()  (OG FUN_0045fa60, 0x0045fa60, 0x12 bytes)
// Chain the base initialiser, then seed field58 with the default NPC-text handle.
void cNPCTextManager::InitialiseObject()
{
    ((cObject *)this)->InitialiseObject();
    renderer = gDefaultNPCText;
}

// cNPCTextManager::SetTimerSpeed(float s)  (OG FUN_0045fad0, 0x0045fad0, 0x15 bytes)
// Store the per-second countdown rate and forward it to the render sub-object. The float is a pure
// copy (no arithmetic), so the OG bit-moves it through integer registers.
void cNPCTextManager::SetTimerSpeed(float s)
{
    timerSpeed = s;
    renderer->SetTimerSpeed(*(unsigned int *)&s);
}

// cNPCTextManager::UpdateObject(float dt)  (OG FUN_0045fa80, 0x0045fa80, 0x45 bytes)
// Per-frame tick: while an NPC text is active with a non-negative timer, count the timer down by
// dt*timerSpeed; when it reaches zero remove the text. Returns 1 while active, 0 when idle.
int cNPCTextManager::UpdateObject(float dt)
{
    if (npcType != -1 && timer >= 0.0f) {
        timer = timer - dt * timerSpeed;
        if (timer <= 0.0f)
            RemoveNPCText(npcType);
        return 1;
    }
    return 0;
}

// cNPCTextManager::RemoveNPCText()  (OG FUN_00460070, 0x00460070, 0x2c bytes)
// Tear down the active NPC text: if a text object exists and is active, release it; clear npcType.
void cNPCTextManager::RemoveNPCText()
{
    if (npcType != -1) {
        if (text != 0 && text->active != 0) {
            text->Release();
            text = 0;
        }
        npcType = -1;
    }
}

// cNPCTextManager::RemoveNPCText(eNPCType type)  (OG FUN_00460050, 0x00460050, 0x11 bytes)
// Remove the active text only if it belongs to the given NPC type.
void cNPCTextManager::RemoveNPCText(int type)
{
    if (npcType == type)
        RemoveNPCText();
}

// cNPCTextManager::StartNPCText(eNPCType type, const String24& str, float dur, int arg5)
// (OG FUN_0045feb0, 0x0045feb0, 0x100/241 bytes)
// Begin displaying an NPC subtitle: fetch its two tag/colour records, drop any current text, resolve
// the localised wide string, stash the timer/type, build the on-screen text object, and pace the
// per-character reveal so the whole string is shown within (dur - leadIn).
void cNPCTextManager::StartNPCText(int type, const String24 &str, float dur, int arg5)
{
    cHUDPositions *tags = &gTheGameManager.m_hudMgr->hudPositions;
    sColourPair c0 = *(sColourPair *)tags->GetHUDPosition(10);
    sColourPair c1 = *(sColourPair *)tags->GetHUDPosition(11);
    RemoveNPCText();
    unsigned short *wstr = 0;
    ((cLocStringsManager *)gTheGameManager.m_localisationMgr)->GetString(str, wstr);
    timer = dur;
    npcType = type;
    text = renderer->CreateText(wstr, &c0, &c1, type, field6c, 2, arg5);
    float charTime = renderer->GetCharTime();
    int len = mywcslen(wstr);
    float flen = (float)len;
    float lead = dur - g_half52f408;
    if (flen * charTime > lead)
        renderer->SetCharTime(lead / flen);
}

// cNPCTextManager::StartNPCText(eNPCType type, int strId, float dur, int arg5)
// (OG FUN_0045ffb0, 0x0045ffb0, 0x9b/155 bytes)
// The int-keyed sibling of the String24 overload: resolves the localised text by string index and
// omits the per-character pacing tail (fixed reveal). Fetch tag/colour records, drop current text,
// resolve the wide string, stash timer/type, build the on-screen text object.
void cNPCTextManager::StartNPCText(int type, int strId, float dur, int arg5)
{
    cHUDPositions *tags = &gTheGameManager.m_hudMgr->hudPositions;
    sColourPair c0 = *(sColourPair *)tags->GetHUDPosition(10);
    sColourPair c1 = *(sColourPair *)tags->GetHUDPosition(11);
    RemoveNPCText();
    unsigned short *wstr = 0;
    ((cLocStringsManager *)gTheGameManager.m_localisationMgr)->GetString(strId, wstr);
    timer = dur;
    npcType = type;
    text = renderer->CreateText(wstr, &c0, &c1, type, field6c, 2, arg5);
}

// cNPCTextManager::DestroyNPCs(int ctx)  (OG FUN_004603e0, 0x004603e0, 0xbf/191 bytes)
// Tear down the jibber sounds loaded for a context: for each category whose jibber-mask bit is set,
// format each per-index sound name and, if the sound manager has it loaded, release it. Finishes by
// notifying the load helper.
void cNPCTextManager::DestroyNPCs(int ctx)
{
    unsigned int mask = GetJibberMask(ctx);
    ISoundManager *snd = FUN_004af2f0(1);
    sNPCName tmp;
    void **p = &gNPCJibberTableRaw[16];   // &gNPCJibberTable[5].fmtName (0x543720)
    int bitIdx = 5;
    do {
        if ((mask & (1 << bitIdx)) != 0) {
            int m = (int)p[-1] - 1;
            if (m >= 0) {
                int idx = m + 1;
                int n = idx;
                do {
                    npc_sprintf((char *)&tmp, gJibberFmt, (char *)p[0], idx);
                    int h = snd->FindSound(this, (char *)&tmp);
                    if (h != 0)
                        snd->ReleaseSound(h);
                    idx--;
                } while (--n != 0);
            }
        }
        p -= 3;
        bitIdx--;
    } while ((int)p >= (int)&gNPCJibberTableRaw[1]);   // &gNPCJibberTable[0].fmtName (0x5436e4)
    ((sNPCLoadHelper *)gTheGameManager.m_overlayTextureMgr)->Finish(ctx);
}

// cNPCTextManager::LoadNPCs(int ctx)  (OG FUN_00460190, 0x00460190, 0x242/578 bytes)
// Register every jibber sound for a context: for each category whose mask bit is set, format the
// per-index sound name and .vag path, marshal a sound-registration record (header, name, path,
// "Empty" placeholder, parameter block), and hand it to the sound manager.
void cNPCTextManager::LoadNPCs(int ctx)
{
    ((sNPCLoadHelper *)gTheGameManager.m_overlayTextureMgr)->Prep(ctx);
    unsigned int mask = GetJibberMask(ctx);
    ISoundManager *snd = FUN_004af2f0(1);
    String24 nameBuf;
    sDirName pathBuf;
    void **p = &gNPCJibberTableRaw[2];   // &gNPCJibberTable[0].altName (0x5436e8)
    int bitIdx = 0;
    do {
        if ((mask & (1 << bitIdx)) != 0) {
            int count = (int)p[-2];
            if (count > 0) {
                int i = 1;
                do {
                    npc_sprintf(nameBuf.d, gJibberFmt, (char *)p[-1], i);
                    const char *f = i < 10 ? gVoiceFmtLo : gVoiceFmtHi;
                    npc_sprintf(pathBuf.d, f, (char *)p[0], i);
                    sNPCSoundEntry desc;
                    *(sHdr6 *)desc.header = *(sHdr6 *)((char *)this + 0x10);
                    *(String24 *)desc.name = nameBuf;
                    *(sDirName *)desc.path = pathBuf;
                    desc.p0 = 1.0f; desc.p1 = 1.0f; desc.p2 = 1.0f;
                    desc.p3 = 0; desc.p4 = 0;
                    desc.p5 = 1; desc.p6 = 5;
                    desc.p7 = 30.0f; desc.p8 = 150.0f;
                    desc.p9 = 0; desc.p10 = 0; desc.p11 = 0; desc.p12 = 0; desc.p13 = 0;
                    desc.p14 = 0; desc.p15 = 0; desc.p16 = 0; desc.p17 = 0; desc.p18 = 0; desc.p19 = 0;
                    desc.emptyName = String24("Empty");
                    snd->RegisterSound(&desc, this, 0);
                    i++;
                } while (i - 1 < count);
            }
        }
        p += 3;
        bitIdx++;
    } while ((int)p < (int)gNPCInfoTable);   // < 0x543730 (end of the jibber table)
}
