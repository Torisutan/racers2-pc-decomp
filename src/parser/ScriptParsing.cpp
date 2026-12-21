// Script Parsing.cpp — cEventList script parser (PC reconstruction).
// PS2 oracle: Script Parsing.cpp — cEventList::Build(), the Keyword* handlers,
//   GetNextEventTime(float,int) const, Barf(). Reads a text event-script buffer, tokenising each
//   field via cAsciiParser::GetNextString and dispatching keywords to handlers.
// Located on PC via cEventList::Build's anchor string "cEventList::Build ... temp_mem_bu" @0x5485eb
//   and the ~13 GetNextString call sites in the 0x47c---/0x47d--- cluster.
//
// NOTE: several small PC helpers here are inlined on PS2 (no LR2.MAP symbol); those keep an
//   [inferred] descriptive name + the OG address, per "never invent a PS2 identity".

// The engine op-new wrapper (OG 0x004a4190). Each sScriptEvent* struct used to declare its OWN class-scope
// `operator new`, which is one SYMBOL PER CLASS (??2sScriptEventX@@SAPAXI@Z); routing them all through the
// file-scope ::operator new is byte-identical at the call site (`push size; call <op new>` -- only the reloc
// target changes) and costs one symbol instead of ten.
extern void *operator new(unsigned int size);

#include "File.h"           // cFile (the script file), FileAccessType
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys()->GetMemory/FreeMemory
#include "MathsConstants.h"
#include "MiniFigConstants.h"

// --- cAsciiParser token API (defined in Ascii Parser.cpp / cAsciiParser::GetNextString) ---
#include "AsciiParser.h"   // cAsciiParser spine (GetNextString)
#include "EventList.h"     // cEventList (parser-state statics m_pCurrent/m_pEnd/m_Keyword/... used from here on)
#include "ScriptActor.h"   // cScriptActor -- the m_actors table GetActor scans
#include "Skeleton.h"      // cSkeleton (KeywordGlobal: an actor's skeleton, resolved by name)
#include "Foyer.h"         // cDirectionalObj (KeywordGlobal: the racer/mobile start markers)
#include "SoundInterface.h"  // cSoundInterface::GetSoundSystem, SfxAddSound / SfxGetSound (KeywordSetSound)
#include "InitSoundEffect.h" // sInitSoundEffect (KeywordSetSound)
#include "ScratchName.h"    // DAT_553888, the shared scratch name buffer (the init record's owner name)

extern "C" int strcmp(const char *, const char *);
#pragma intrinsic(strcmp)

// --- parser state: cEventList class statics (LR2.MAP m_pBuffer/m_pCurrent/m_pEnd/m_Keyword/m_TimeStamp;
// declared in EventList.h, defined in Scripted Event List.cpp, their oracle owner) ---

// The keyword lookup tables + cEventList::ValueForKey now live in their own TU
// (src/parser/ScriptKeyValuePairs.cpp = the OG "Script Key Value Pairs.cpp" .obj). This TU only
// *declares* ValueForKey (below, in cEventList) so its callers here can invoke it.

// cEventList — the script/event container. It is the `this` of Build() and the parsing helpers
// (Ghidra mislabels the __thiscall ecx as __fastcall). Full layout TODO; the parsing helpers below
// don't dereference `this` (they operate on the file-scope parser state + keyword tables), but they
// ARE members, so the calls thread `this` through ecx exactly as the OG does.
#include "EventList.h"   // cEventList god-object spine (this TU owns the parser/Keyword methods + layout)
#include "ScriptedEvents.h"   // sInitCinematicEvent
#include "PoolConstants.h"   // gRepeatWidthThreshold (0x0052fb5c = 0.0001f)   // cScriptedEvent (m_type +4, m_time +8): the objects in cEventList::events[]

// [inferred] cEventList::ScriptTokenNotEnd  (OG FUN_0047cee0, 0x0047cee0, 0x6c bytes; inlined on PS2 — no name)
// Read the next token; return true while it is NOT the "$end" block terminator (the OG literal at
// 0x00548610 is "$end" -- was "$$" here until tools/reloc_target_check.py VALUE-MISMATCH, 2026-11-30). Used as the read loop
// guard by the keyword handlers. A __thiscall member: callers load ecx = this (KeywordGlobal 0x0047d650).
int cEventList::ScriptTokenNotEnd()
{
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    return strcmp(cEventList::m_Keyword, "$end") != 0;
}

// cEventList::__NewEvent  (OG FUN_0047ccd0, 0x0047ccd0, 0x21 bytes; inlined on PS2 — no name)
// Append an event-object pointer to the list.
void cEventList::__NewEvent(void *ev)
{
    events[eventCount] = ev;
    eventCount++;
}

// 8-byte init block handed to the event constructors: { owner cEventList*, timestamp }.
struct sEventInit { cEventList *owner; float time; };

// A keyword event object (0x10 bytes; vtable @0x5333dc). operator new + ctor live in the 0x48---- TU.
struct sScriptEventA {
    char data[0x10];
    sScriptEventA(sEventInit *init);          // FUN_00480c10 (sets type=8, time, owner)
};

// cEventList::KeywordYesNo  (OG FUN_0047dcf0, 0x0047dcf0, 0x48 bytes; $yesno, Build case 0x1b).
// Create a yes/no event (type 8) stamped with the current owner+time and append it.
void cEventList::KeywordYesNo()
{
    sEventInit init;
    init.owner = this;
    init.time = cEventList::m_TimeStamp;
    __NewEvent(new sScriptEventA(&init));
}

// A second keyword event object (0x10 bytes; vtable @0x53346c, type 0x13; ctor in the 0x48---- TU).
struct sScriptEventB {
    char data[0x10];
    sScriptEventB(sEventInit *init);          // FUN_00480f90
};

// cEventList::KeywordSparkyMenu  (OG FUN_0047e0e0, 0x0047e0e0, 0x48 bytes; $sparkymenu, case 0x29).
// Same shape as KeywordYesNo with a different event type (0x13).
void cEventList::KeywordSparkyMenu()
{
    sEventInit init;
    init.time = cEventList::m_TimeStamp;
    init.owner = this;
    __NewEvent(new sScriptEventB(&init));
}

// cEventList::KeywordEffect  (OG FUN_0047dd40, 0x0047dd40, 0x2f bytes; $effect, Build case 0x1d).
// Read the effect sub-keyword and dispatch to the specific effect handler.
void cEventList::KeywordEffect()
{
    int kw = GetValue(1);
    switch (kw) {
    case 0x1e: KeywordFade();  break;   // FADE
    case 0x1f: KeywordShake(); break;   // SHAKE
    case 0x20: KeywordSmoke(); break;   // SMOKE
    }
}

// A third keyword event object (0x14 bytes; ctor FUN_00480e50 in the 0x48---- TU).
struct sScriptEventC {
    char data[0x14];
    sScriptEventC(void *init);                // FUN_00480e50
};

// Effect event objects (0x48---- TU): Fade (0x14, ctor FUN_00480c50), Shake (0x10, ctor FUN_00480ca0).
struct sScriptEventFade  { char data[0x14]; sScriptEventFade(void *);  };
struct sScriptEventShake { char data[0x10]; sScriptEventShake(sEventInit *); };

// cEventList::KeywordFade  (OG FUN_0047dd70, 0x0047dd70, 0x54 bytes; FADE effect).
void cEventList::KeywordFade()
{
    struct { cEventList *owner; float time; int keyword; } init;
    init.owner = this;
    init.time = cEventList::m_TimeStamp;
    init.keyword = GetValue(7);
    __NewEvent(new sScriptEventFade(&init));
}

// cEventList::KeywordShake  (OG FUN_0047ddd0, 0x0047ddd0, 0x49 bytes; SHAKE effect).
void cEventList::KeywordShake()
{
    sEventInit init;
    init.owner = this;
    init.time = cEventList::m_TimeStamp;
    __NewEvent(new sScriptEventShake(&init));
}

// [inferred] cEventList::GetActor  (OG 0x0047d070, 0x31 bytes; inlined on PS2)
// Read a category-5 ($player) keyword and return the index of the actor whose m_actorType matches, or -1.
// The plain indexed loop over m_actors/m_numActors is byte-identical (2026-12-06); the earlier
// "LICM transposition, not steerable" 90.9% was the raw this+0x6c/+0x70 pointer-walk form.
int cEventList::GetActor()
{
    int key = ValueForKey(5);
    for (int i = 0; i < m_numActors; i++) {
        if (m_actors[i].m_actorType == key)
            return i;
    }
    return -1;
}

// cEventList::GetNextEventTime(float t, int type) const  (OG 0x0047d0b0, 0x4e bytes; PS2 0x2dbdb0) — scan the
// collected-event pointer array (@this+0x5b8, count @+0x9b8) for the first event of category `type` (@event+4)
// whose timestamp (@event+8) is strictly past `t`; return that timestamp, else the default @this+0x9c0.
// Written as the PS2 twin's plain `for` over events[i]: VC6 rotates it into the OG's `test count/jle` guard +
// pointer walker itself, and places the found-return after the loop exit exactly as the OG does (a
// hand-written do-while put that return block in the wrong order: 97.1% vs byte-identical).
float cEventList::GetNextEventTime(float t, int type) const
{
    for (int i = 0; i < eventCount; i++) {
        cScriptedEvent *event = (cScriptedEvent *)events[i];
        if (event->m_type == type && event->m_time > t)
            return event->m_time;
    }
    return m_endTime;
}

// [inferred] cEventList::GetVector  (OG FUN_0047d040, 0x0047d040, 0x27 bytes; inlined on PS2 — no name)
// Read three consecutive float tokens into out[0..2].
void cEventList::GetVector(float *out)
{
    out[0] = (float)GetFloat();
    out[1] = (float)GetFloat();
    out[2] = (float)GetFloat();
}

// cEventList::KeywordTime  (OG FUN_0047dce0, 0x0047dce0, 0xc bytes; $time, Build case 0x01).
// Set the current event timestamp from the next token.
void cEventList::KeywordTime()
{
    cEventList::m_TimeStamp = (float)GetFloat();
}

// A 24-byte name value (ctors in the 0x4a---- TU): default zeroes it, char* copies a string in.
struct sName {
    char d[0x18];
    sName();            // FUN_004a2170 — zero 24 bytes
    sName(char *src);   // FUN_004a2130 — zero + copy
};

// Same 24-byte layout with no ctors (so a plain local emits no construction), plus Set() = FUN_004a2130
// returning `this` — lets ScriptReadName feed the freshly-built name straight into RegisterName.
struct sNameBuf {
    char d[0x18];
    void *Set(char *src);   // FUN_004a2130
};

// Sound event object (0x14 bytes; ctor FUN_00480400).
struct sScriptEventSound { char data[0x14]; sScriptEventSound(void *); };

// cEventList::KeywordSound  (OG FUN_0047db60, 0x0047db60, 0xca bytes; $sound, Build case 0x02).
// Parse a sound name, search the loaded-sound table (this+0x74, stride 0xa8, count this+0x5b4) for a
// 24-char name match, and on hit create a sound event carrying the found index.
void cEventList::KeywordSound()
{
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    sName name(cEventList::m_Keyword);                          // FUN_004a2130 (zero + copy)
    int count = m_numSounds;
    sEventListSound *entry = m_sounds;
    for (int i = 0; i < count; i++) {
        int j = 0;
        while (entry->name.d[j] == name.d[j]) {
            if (name.d[j] == '\0' || ++j >= 0x18) {
                struct { cEventList *owner; float time; int index; } init;
                init.owner = this;
                init.time = cEventList::m_TimeStamp;
                init.index = i;
                __NewEvent(new sScriptEventSound(&init));
                return;
            }
        }
        entry++;
    }
}

// $subtitle event init block (matches ctor FUN_00480880's reads): owner,time,keyword, embedded name, float.
struct sSubtitleInit {
    cEventList *owner;   // @0x00
    float       time;    // @0x04
    int         keyword; // @0x08
    sName       name;    // @0x0c (24 bytes)
    float       f;       // @0x24
};

// Subtitle event object (0x30 bytes; ctor FUN_00480880, embeds the 24-byte name at +5).
struct sScriptEventSubtitle {
    char data[0x30];
    sScriptEventSubtitle(sSubtitleInit *init);
};

// cEventList::KeywordSubtitle  (OG FUN_0047dc30, 0x0047dc30, 0xaa bytes; $subtitle, Build case 0x03).
void cEventList::KeywordSubtitle()
{
    sSubtitleInit init;                       // default-ctor zeroes init.name (FUN_004a2170)
    init.time = cEventList::m_TimeStamp;
    init.owner = this;
    init.keyword = GetValue(0);
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    init.name = sName(cEventList::m_Keyword);          // FUN_004a2130 temp + 24-byte copy
    init.f = (float)GetFloat();
    __NewEvent(new sScriptEventSubtitle(&init));
}

// Cross-TU name registry (0x4a---- TU): resolve/register a name within a category, returning an id.
extern cObject *RegisterName(void *name, int category, int zero);   // FUN_004a37f0 (__cdecl; PC-factored cObject::GetcObject entry)

// [inferred] cEventList::ScriptReadName  (OG FUN_0047cf50, 0x0047cf50, 0x42 bytes; inlined on PS2 — no name):
// read a token, build a name object, resolve it to an id within `category`. __thiscall member (callers load ecx = this).
cObject *cEventList::ScriptReadName(int category)
{
    sNameBuf name;                         // no ctor call; built inline by Set below
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    return RegisterName(name.Set(cEventList::m_Keyword), category, 0);
}

// Smoke event object (0x14 bytes; ctor FUN_00480f40).
struct sScriptEventSmoke { char data[0x14]; sScriptEventSmoke(void *); };

// cEventList::KeywordSmoke  (OG FUN_0047de20, 0x0047de20, 0x54 bytes; SMOKE effect).
void cEventList::KeywordSmoke()
{
    struct { cEventList *owner; float time; cObject *val; } init;
    init.owner = this;
    init.time = cEventList::m_TimeStamp;
    init.val = ScriptReadName(1);
    __NewEvent(new sScriptEventSmoke(&init));
}

// Spinner (0x18, ctor FUN_00480cf0) and RenderSleep (0x18, ctor FUN_00480e90) event objects.
struct sScriptEventSpinner     { char data[0x18]; sScriptEventSpinner(void *); };
struct sScriptEventRenderSleep { char data[0x18]; sScriptEventRenderSleep(void *); };

// cEventList::KeywordSpinner  (OG FUN_0047de80, 0x0047de80, 0x5e bytes; $spinner, Build case 0x22).
void cEventList::KeywordSpinner()
{
    struct { cEventList *owner; float time; cObject *name; float f; } init;
    init.owner = this;
    init.time = cEventList::m_TimeStamp;
    init.name = ScriptReadName(1);
    init.f = (float)GetFloat();
    __NewEvent(new sScriptEventSpinner(&init));
}

// |x| as the OG spells it: clear bit 31 of the float's own stack slot (`fabs()` would emit the x87 fabs).
static inline float ScriptAbs(float v)
{
    int bits = *(int *)&v & 0x7fffffff;
    return *(float *)&bits;
}

// Cinematic event object (0x7c bytes; ctor cCinematicEvent::cCinematicEvent(sInitCinematicEvent&) 0x00480480).
struct sScriptEventCinematic { char data[0x7c]; sScriptEventCinematic(sInitCinematicEvent *); };

// cEventList::KeywordCinematic  (OG FUN_0047d420, 0x0047d420, 0x22a bytes; PS2 0x2dc3f0; $cinematic, Build case 0x05).
// Fill a cinematic init record from sub-keywords until $end; a zero direction defaults to the position.
void cEventList::KeywordCinematic()
{
    sInitCinematicEvent init;
    init.time = cEventList::m_TimeStamp;
    init.owner = this;
    while (ScriptTokenNotEnd()) {
        switch (ValueForKey(1)) {
        case 0x06: {
            init.type = GetValue(3);
            int object = (int)ScriptReadName(0);
            if (object == 0)
                object = GetActor();
            init.object = object;
            if (init.type != 4) {
                int target = (int)ScriptReadName(0);
                if (target == 0)
                    target = GetActor();
                init.target = target;
            }
            break;
        }
        case 0x07:
            init.zoomType = GetValue(2);
            if (init.zoomType == 6 || init.zoomType == 8)
                init.zoomValue = (float)GetFloat();
            break;
        case 0x08:
            init.endTime = (float)GetFloat();
            break;
        case 0x23:
            init.f38 = (float)GetFloat();
            break;
        case 0x0b:
            init.mode = 9;
            GetVector(&init.objPos.x);
            break;
        case 0x0c:
            GetVector(&init.objDir.x);
            break;
        case 0x0d:
            GetVector(&init.targetOffset.x);
            break;
        default:
            UnknownKeyword();
            break;
        }
    }
    int zero = 0;
    if (ScriptAbs(0.0f - init.objDir.x) <= gRepeatWidthThreshold &&
        ScriptAbs(0.0f - init.objDir.y) <= gRepeatWidthThreshold &&
        ScriptAbs(0.0f - init.objDir.z) <= gRepeatWidthThreshold)
        zero = 1;
    if (zero)
        init.objDir = init.objPos;
    __NewEvent(new sScriptEventCinematic(&init));
}
// Mobile event objects built by $mobile (ctors in Scripted Events.cpp). PS2 init-record names
// sInitMobilePositionEvent / sInitMobileMotionEvent / sInitMobileFadeEvent (from the ctor manglings).
struct sInitMobilePositionEvent { cEventList *owner; float time; cObject *mobile; cObject *source; };
struct sInitMobileMotionEvent   { cEventList *owner; float time; int linker; cObject *mobile; cObject *spline; int mode; float duration; };
struct sInitMobileFadeEvent     { cEventList *owner; float time; cObject *mobile; int fade; };
struct sScriptEventMobilePosition { char data[0x18]; sScriptEventMobilePosition(sInitMobilePositionEvent *); }; // 0x00480dc0
struct sScriptEventMobileMotion   { char data[0x24]; sScriptEventMobileMotion(sInitMobileMotionEvent *); };     // 0x00480d40
struct sScriptEventMobileFade     { char data[0x18]; sScriptEventMobileFade(sInitMobileFadeEvent *); };         // 0x00480fd0

// cEventList::KeywordMobile  (OG FUN_0047dee0, 0x0047dee0, 0x13a bytes; PS2 0x2dd940; $mobile, Build case 0x25).
// Name the mobile, then read sub-keywords until $end: position (0x19), motion (0x1a), fade (0x1e).
void cEventList::KeywordMobile()
{
    cObject *mobile = ScriptReadName(1);
    while (ScriptTokenNotEnd()) {
        switch (ValueForKey(1)) {
        case 0x19: {
            sInitMobilePositionEvent init;
            init.time = cEventList::m_TimeStamp;
            init.owner = this;
            init.mobile = mobile;
            init.source = ScriptReadName(1);
            __NewEvent(new sScriptEventMobilePosition(&init));
            break;
        }
        case 0x1a: {
            sInitMobileMotionEvent init;
            init.time = cEventList::m_TimeStamp;
            init.owner = this;
            init.linker = GetInt();
            init.mobile = mobile;
            init.spline = ScriptReadName(1);
            init.mode = GetInt();
            init.duration = (float)GetFloat();
            __NewEvent(new sScriptEventMobileMotion(&init));
            break;
        }
        case 0x1e: {
            sInitMobileFadeEvent init;
            init.time = cEventList::m_TimeStamp;
            init.owner = this;
            init.mobile = mobile;
            init.fade = GetInt();
            __NewEvent(new sScriptEventMobileFade(&init));
            break;
        }
        default:
            UnknownKeyword();
            break;
        }
    }
}
// cEventList::KeywordRenderSleep  (OG FUN_0047e080, 0x0047e080, 0x5e bytes; $rendersleep, case 0x28).
void cEventList::KeywordRenderSleep()
{
    struct { cEventList *owner; float time; cObject *name; int val; } init;
    init.time = cEventList::m_TimeStamp;
    init.owner = this;
    init.name = ScriptReadName(1);
    init.val = GetInt();
    __NewEvent(new sScriptEventRenderSleep(&init));
}

// cEventList::KeywordJibber  (OG FUN_0047e020, 0x0047e020, 0x54 bytes; $jibber, Build case 0x26).
// Reads a sub-keyword (category 8), builds a 0x14-byte jibber event {time, keyword}, appends it.
void cEventList::KeywordJibber()
{
    struct { cEventList *owner; float time; int keyword; } init;
    init.time = cEventList::m_TimeStamp;
    init.owner = this;
    init.keyword = GetValue(8);
    __NewEvent(new sScriptEventC(&init));
}

// cEventList::KeywordGlobal  (OG FUN_0047d650, 0x0047d650, 0x22c bytes; PS2 KeywordGlobal__10cEventListFv 0x2dca20)
// The $global block: list-wide settings read until "$end". PS2 tests the keywords as an if-chain in the reverse
// order; the PC switch lays the cases out in this (source) order. +0x68 holds the trigger object if the name resolves, else the matching actor's index.
void cEventList::KeywordGlobal()
{
    while (ScriptTokenNotEnd()) {
        switch (ValueForKey(1)) {
        case 0x18:
            cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 1, 1, 1);
            m_name = String24(cEventList::m_Keyword);
            break;
        case 8:
            m_endTime = (float)GetFloat();
            break;
        case 9: {
            m_cutScene = 1;
            m_racerStart = (cDirectionalObj *)ScriptReadName(1);
            Matrix mat;
            mat = m_racerStart->m_orientation;
            float x = mat.m[2];
            m_racerStartDir.x = x;
            float y = mat.m[5];
            m_racerStartDir.y = y;
            float z = mat.m[8];
            m_racerStartDir.z = z;
            break;
        }
        case 10:
            m_restoreRacer = 1;
            m_mobileStart = (cDirectionalObj *)ScriptReadName(1);
            break;
        case 0x11: {
            cSkeleton *skel = (cSkeleton *)ScriptReadName(0);
            m_actors[m_numActors].SetSkeleton(skel);
            if (skel == 0)
                m_actors[m_numActors].m_actorType = ValueForKey(5);
            cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
            if (strcmp(cEventList::m_Keyword, "CB_IDLE") != 0)
                m_actors[m_numActors].m_animName = String24(cEventList::m_Keyword);
            else
                m_actors[m_numActors].m_animName = String24("IDLE_LOOP");
            m_numActors++;
            break;
        }
        case 0x13:
            KeywordSetSound();
            break;
        case 0x1c:
            m_restoreCamera = 1;
            break;
        case 0x21:
            m_continuationScript = GetValue(6);
            break;
        case 0x27:
            m_skipEnabled = 0;
            break;
        case 0x0e:
            m_triggerIndex = (unsigned int)ScriptReadName(0);
            if (m_triggerIndex == 0)
                m_triggerIndex = GetActor();
            break;
        case 0x2a:
            m_jumpPoint = GetInt();
            break;
        case 0x2b:
            m_fadeOnEnd = 0;
            break;
        default:
            UnknownKeyword();
            break;
        }
    }
}

// cEventList::KeywordSetSound  (OG FUN_0047d8e0, 0x0047d8e0, 0x27a bytes; PS2 KeywordSetSound__10cEventListFv 0x2dcf70)
// A $global sound: the next sound record takes the id token, then its keywords until "$end" (owner object,
// file, flag 0x15); it is then registered with the sound system (owner = the list when none is named) and its
// effect fetched back. The init record is sInitSoundEffect (sibling: cWeaponPickups 0x2e0800 builds it alike).
void cEventList::KeywordSetSound()
{
    sEventListSound *sound = &m_sounds[m_numSounds++];
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    sound->name = String24(cEventList::m_Keyword);

    while (ScriptTokenNotEnd()) {
        switch (ValueForKey(1)) {
        case 0x15:
            sound->loaded = 1;
            break;
        case 0x16: {
            cObject *owner = ScriptReadName(0);
            sound->owner = owner ? owner : this;
            sound->hasOwner = owner != 0;
            break;
        }
        case 0x14:
            cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 1, 1, 1);
            sound->fileName = sFileName(cEventList::m_Keyword);
            break;
        default:
            UnknownKeyword();
            break;
        }
    }

    cSoundInterface *sys = cSoundInterface::GetSoundSystem(1);
    sInitSoundEffect init(sound->name, sound->fileName, String24(DAT_553888), 1);
    init.m_flagsD8 = sound->hasOwner;
    init.m_flagsF0 = sound->loaded;
    sys->SfxAddSound(&init, sound->owner, 0);
    sound->emitter = sys->SfxGetSound(sound->owner, &sound->name);
}

// cEventList::ValueForKey is DEFINED in src/parser/ScriptKeyValuePairs.cpp (its real OG .obj --
// "Script Key Value Pairs.cpp", PS2 0x2dde30). Declared in cEventList above for callers here.

// cEventList::GetValue  (OG FUN_0047d000, 0x0047d000, 0x31 bytes; inlined on PS2)
// Read the next token, then classify it as a keyword id within the given category.
int cEventList::GetValue(int category)
{
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    return ValueForKey(category);
}

extern "C" int atoi(const char *s);      // FUN_0051a226
extern "C" double atof(const char *s);   // FUN_0051a2c2

// [inferred] GetInt  (OG FUN_0047cfd0, 0x0047cfd0, 0x28 bytes; inlined on PS2 — no name)
// Read the next token and parse it as an integer.
int cEventList::GetInt()
{
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    return atoi(cEventList::m_Keyword);
}

// [inferred] GetFloat  (OG FUN_0047cfa0, 0x0047cfa0, 0x28 bytes; inlined on PS2 — no name)
// Read the next token and parse it as a float (returned in st0).
double cEventList::GetFloat()
{
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    return atof(cEventList::m_Keyword);
}

// cEventList::Build  (OG FUN_0047cd00, 0x0047cd00, 0x179 bytes; PS2 0x2DBAE0) — the parse driver.
// Open the script file (name at this+0xa40) into a temp buffer, then loop reading tokens and
// dispatching each keyword to its handler; free the buffer and close the file at the end.
void cEventList::Build()
{
    cFile f(scriptName.name, kFileRead, 0);         // FUN_004a21b0 (ctor + open)
    int size = f.Size();                            // FUN_004a22c0
    cEventList::m_pBuffer = (char *)cMemorySystem::GetMemorySys()->GetMemory(size, "cEventList::Build - temp mem buffer");
    f.Read(cEventList::m_pBuffer, size, 1);                 // FUN_004a2290
    cEventList::m_pEnd = cEventList::m_pBuffer + size - 1;
    cEventList::m_pCurrent = cEventList::m_pBuffer;
    cEventList::m_TimeStamp = 0.0f;
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    while (cEventList::m_Keyword[0] != '\0') {
        switch (ValueForKey(1)) {
        case 0x00: KeywordGlobal();      break;   // $global
        case 0x01: KeywordTime();        break;   // $time
        case 0x02: KeywordSound();       break;   // $sound
        // Build's case bodies are emitted in WRITTEN order and the OG wrote these three
        // 5,4,3 (blocks at 0x0047cdca Cinematic / 0x0047cdd3 Actor / 0x0047cddc Subtitle),
        // so the emitted call sequence is a byte fact: do NOT re-sort these ascending.
        case 0x05: KeywordCinematic();   break;   // $cinematic
        case 0x04: KeywordActor();       break;   // $actor
        case 0x03: KeywordSubtitle();    break;   // $subtitle
        case 0x1b: KeywordYesNo();       break;   // $yesno
        case 0x1d: KeywordEffect();      break;   // $effect
        case 0x22: KeywordSpinner();     break;   // $spinner
        case 0x25: KeywordMobile();      break;   // $mobile
        case 0x26: KeywordJibber();      break;   // $jibber
        case 0x28: KeywordRenderSleep(); break;   // $rendersleep
        case 0x29: KeywordSparkyMenu();  break;   // $sparkymenu
        default:   UnknownKeyword();     break;
        }
        cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    }
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(cEventList::m_pBuffer);                              // FUN_004a3ed0 + FUN_004a4150
    // f teardown = scope-exit ~cFile (ICF twin of CloseFile) at the closing brace.
}


#include "GenMobile.h"   // cGeneralMobile (its cMobilePhysics part is what an actor is linked to)

// The init records of the events $actor makes. Names [inferred], after sInitMobilePositionEvent and its fellows above.
struct sInitAnimationEvent {
    cEventList   *owner;       // +0x00
    float         time;        // +0x04
    cScriptActor *actor;       // +0x08
    String24      name;        // +0x0c
    float         duration;    // +0x24
    float         speed;       // +0x28
};
struct sInitExpressionEvent    { cEventList *owner; float time; cScriptActor *actor; int expression; float blend; };
struct sInitActorPositionEvent { cEventList *owner; float time; cScriptActor *actor; cObject *marker; };
struct sInitActorMotionEvent   { cEventList *owner; float time; cScriptActor *actor; cObject *spline; };
struct sInitActorLink          { cEventList *owner; float time; cScriptActor *actor; cMobilePhysics *mobile; Vector offset; };

// cEventList::KeywordActor()  (OG 0x0047d100, 0x317 bytes with its two jump tables; PS2 0x002dbe30; $actor) -- name
// the actor, then read sub-keywords until $end: animation (0x12), expression (0x17), position (0x19), motion (0x1a),
// link to a mobile (0x24).
void cEventList::KeywordActor()
{
    int actor = GetInt();
    while (ScriptTokenNotEnd()) {
        switch (ValueForKey(1)) {
        case 0x12: {
            sInitAnimationEvent init;
            init.time = cEventList::m_TimeStamp;
            init.owner = this;
            init.actor = &m_actors[actor];
            cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
            if (strcmp(cEventList::m_Keyword, "CB_IDLE") != 0)
                init.name = String24(cEventList::m_Keyword);
            else
                init.name = String24("IDLE_LOOP");
            init.duration = (float)GetFloat();
            init.speed = (float)GetFloat();
            __NewEvent(new cAnimationEvent((sInitScriptedEvent &)init));
            break;
        }
        case 0x17: {
            sInitExpressionEvent init;
            init.time = cEventList::m_TimeStamp;
            init.owner = this;
            init.actor = &m_actors[actor];
            init.expression = GetValue(4);
            init.blend = (float)GetFloat();
            if (actor != 0)
                init.actor->SetFaceTexturesRequired();
            __NewEvent(new cExpressionEvent((sInitScriptedEvent &)init));
            break;
        }
        case 0x19: {
            sInitActorPositionEvent init;
            init.time = cEventList::m_TimeStamp;
            init.owner = this;
            init.actor = &m_actors[actor];
            init.marker = ScriptReadName(1);
            __NewEvent(new cActorPositionEvent((sInitScriptedEvent &)init));
            break;
        }
        case 0x1a: {
            sInitActorMotionEvent init;
            init.time = cEventList::m_TimeStamp;
            init.owner = this;
            init.actor = &m_actors[actor];
            init.spline = ScriptReadName(1);
            __NewEvent(new cActorMotionEvent((sInitScriptedEvent &)init));
            break;
        }
        case 0x24: {
            sInitActorLink init;
            init.time = cEventList::m_TimeStamp;
            init.owner = this;
            init.actor = &m_actors[actor];
            init.mobile = (cGeneralMobile *)ScriptReadName(1);
            GetVector(&init.offset.x);
            __NewEvent(new cActorLinkEvent((sInitActorLinkEvent &)init));
            break;
        }
        default:
            UnknownKeyword();
            break;
        }
    }
}
