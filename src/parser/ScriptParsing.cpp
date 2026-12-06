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

// --- cAsciiParser token API (defined in Ascii Parser.cpp / cAsciiParser::GetNextString) ---
#include "AsciiParser.h"   // cAsciiParser spine (GetNextString)
#include "EventList.h"     // cEventList (parser-state statics m_pCurrent/m_pEnd/m_Keyword/... used from here on)

extern "C" int strcmp(const char *, const char *);
#pragma intrinsic(strcmp)

// --- parser state: cEventList class statics (LR2.MAP m_pBuffer/m_pCurrent/m_pEnd/m_Keyword/m_TimeStamp;
// declared in EventList.h, defined in Scripted Event List.cpp, their oracle owner) ---

// [inferred] ScriptTokenNotEnd  (OG FUN_0047cee0, 0x0047cee0, 0x6c bytes; inlined on PS2 — no name)
// Read the next token; return true while it is NOT the "$end" block terminator (the OG literal at
// 0x00548610 is "$end" -- was "$$" here until tools/reloc_target_check.py VALUE-MISMATCH, 2026-11-30). Used as the read loop
// guard by the keyword handlers.
int ScriptTokenNotEnd()
{
    cAsciiParser::GetNextString(cEventList::m_pCurrent, cEventList::m_pEnd, cEventList::m_Keyword, 0, 1, 1);
    return strcmp(cEventList::m_Keyword, "$end") != 0;
}

// The keyword lookup tables + cEventList::ValueForKey now live in their own TU
// (src/parser/ScriptKeyValuePairs.cpp = the OG "Script Key Value Pairs.cpp" .obj). This TU only
// *declares* ValueForKey (below, in cEventList) so its callers here can invoke it.

// cEventList — the script/event container. It is the `this` of Build() and the parsing helpers
// (Ghidra mislabels the __thiscall ecx as __fastcall). Full layout TODO; the parsing helpers below
// don't dereference `this` (they operate on the file-scope parser state + keyword tables), but they
// ARE members, so the calls thread `this` through ecx exactly as the OG does.
#include "EventList.h"   // cEventList god-object spine (this TU owns the parser/Keyword methods + layout)
#include "ScriptedEvents.h"   // cScriptedEvent (m_type +4, m_time +8): the objects in cEventList::events[]

// cEventList::__NewEvent  (OG FUN_0047ccd0, 0x0047ccd0, 0x21 bytes; inlined on PS2 — no name)
// Append an event-object pointer to the list.
void cEventList::__NewEvent(void *ev)
{
    events[eventCount] = ev;
    eventCount++;
}

// cEventList::m_TimeStamp (0x00572f90) holds a FLOAT (KeywordTime writes it via fstp), but the event
// handlers bit-copy it into their init blocks as a plain dword (int copy, matching the OG).

// 8-byte init block handed to the event constructors: { owner cEventList*, timestamp }.
struct sEventInit { cEventList *owner; int time; };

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
    struct { cEventList *owner; int time; int keyword; } init;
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

// [inferred] cEventList::GetActor  (OG FUN_0047d070, 0x0047d070, 0x30 bytes; inlined on PS2)
// Read a category-5 ($player) keyword and find its row in the table at this+0x6c (count this+0x70,
// stride 0x25 dwords, key at entry[+4]); return the row index, or -1.
int cEventList::GetActor()
{
    // Guarded do-while: the OG DOES emit the `test edx,edx / jle` count<=0 guard (@0x47d084) and inits the
    // row pointer (`mov ecx,[esi+0x6c]; add ecx,4`) INSIDE the guarded block, after the test — so `p` must be
    // declared after the `if (count > 0)` guard, not before the loop (byte-match, base).
    // base 90.9% NEAR-MATCH (2-insn transposition): the OG emits the `test count/jle` guard THEN inits the row
    // pointer (`mov ecx,[esi+0x6c]; add ecx,4`) after it; MSVC's LICM hoists that invariant p-init BEFORE the
    // guard here. Adding an explicit `if(count<=0)return` guard splits the -1 exit (2 returns) and drops CF to
    // 80%; a guarded do-while restructures the loop worse (74%). Best-achievable source shape. Not steerable.
    int key = ValueForKey(5);
    int count = *(int *)((char *)this + 0x70);
    int i = 0;
    int *p = (int *)(*(int *)((char *)this + 0x6c) + 4);
    while (i < count) {
        if (*p == key)
            return i;
        i++;
        p += 0x25;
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
    *(float *)&cEventList::m_TimeStamp = (float)GetFloat();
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
    int count = *(int *)((char *)this + 0x5b4);
    char *entry = (char *)this + 0x74;
    for (int i = 0; i < count; i++) {
        int j = 0;
        while (entry[j] == name.d[j]) {
            if (name.d[j] == '\0' || ++j >= 0x18) {
                struct { cEventList *owner; int time; int index; } init;
                init.owner = this;
                init.time = cEventList::m_TimeStamp;
                init.index = i;
                __NewEvent(new sScriptEventSound(&init));
                return;
            }
        }
        entry += 0xa8;
    }
}

// $subtitle event init block (matches ctor FUN_00480880's reads): owner,time,keyword, embedded name, float.
struct sSubtitleInit {
    cEventList *owner;   // @0x00
    int         time;    // @0x04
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
extern int RegisterName(void *name, int category, int zero);   // FUN_004a37f0 (__cdecl)

// [inferred] ScriptReadName  (OG FUN_0047cf50, 0x0047cf50, 0x42 bytes; inlined on PS2 — no name):
// read a token, build a name object, resolve it to an id within `category`. __stdcall(int)->int.
int __stdcall ScriptReadName(int category)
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
    struct { cEventList *owner; int time; int val; } init;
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
    struct { cEventList *owner; int time; int name; float f; } init;
    init.owner = this;
    init.time = cEventList::m_TimeStamp;
    init.name = ScriptReadName(1);
    init.f = (float)GetFloat();
    __NewEvent(new sScriptEventSpinner(&init));
}

// cEventList::KeywordRenderSleep  (OG FUN_0047e080, 0x0047e080, 0x5e bytes; $rendersleep, case 0x28).
void cEventList::KeywordRenderSleep()
{
    struct { cEventList *owner; int time; int name; int val; } init;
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
    struct { cEventList *owner; int time; int keyword; } init;
    init.time = cEventList::m_TimeStamp;
    init.owner = this;
    init.keyword = GetValue(8);
    __NewEvent(new sScriptEventC(&init));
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
    cFile f(scriptName, kFileRead, 0);              // FUN_004a21b0 (ctor + open)
    int size = f.Size();                            // FUN_004a22c0
    cEventList::m_pBuffer = (char *)cMemorySystem::GetMemorySys()->GetMemory(size, "cEventList::Build - temp mem buffer");
    f.Read(cEventList::m_pBuffer, size, 1);                 // FUN_004a2290
    cEventList::m_pEnd = cEventList::m_pBuffer + size - 1;
    cEventList::m_pCurrent = cEventList::m_pBuffer;
    cEventList::m_TimeStamp = 0;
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
