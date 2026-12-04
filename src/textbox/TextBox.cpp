// TextBox.cpp — cTextBoxManager value accessors (PC reconstruction). PS2 oracle: Text Box.cpp.
// See include/TextBox.h for layout/anchors. Backend: base.

#include "TextBox.h"
#include "GameData.h"   // gpGameData @0x0053e3bc — the per-player controller-mappings table base
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// cTextBoxManager::GetObjectSize()  (OG 0x00438e80, 6B) — sizeof cTextBoxManager (vtable slot). PS2 twin @0x340ce0.
int cTextBoxManager::GetObjectSize() { return 0x5c; }

// cTextBox::GetObjectSize()  (OG 0x004379f0, 6B) — sizeof cTextBox (vtable slot). PS2 twin @0x340d00.
int cTextBox::GetObjectSize() { return 0x18e0; }

// cTextBoxManager::GetDefaultTextBoxCharTime()  (OG 0x00439060, 7 bytes) — the default per-character
// reveal time (0.1s). PS2 returns the constant 0x3dcccccd.
float cTextBoxManager::GetDefaultTextBoxCharTime()
{
    return 0.1f;
}

// cTextBoxManager::OverrideTextBoxCharTime(float)  (OG 0x00439050, 0x10 bytes) — push a char-time
// override into the managed text box (@+0x58) at field +0x18dc.
void cTextBoxManager::OverrideTextBoxCharTime(float t)
{
    m_boxes[0]->m_charTime = t;
}

// cTextBoxManager::~cTextBoxManager()  (OG 0x00438eb0, 0x0b bytes) — the vtable (0x00530a68) store + tail-call
// (jmp) of the cObject base dtor 0x004a2ed0 are what an empty dtor on a real cObject subclass emits. The ??_G
// scalar deleting dtor (OG 0x00438e90) is compiler-generated from the virtual dtor.
cTextBoxManager::~cTextBoxManager()
{
}

// cTextBox::~cTextBox()  (OG 0x00437a20, 0x0b bytes) — vtable 0x00530a10 store + jmp ~cObject, compiler-emitted
// from the empty body. ??_G (OG 0x00437a00) is compiler-generated.
cTextBox::~cTextBox()
{
}

// cTextBoxManager::ShutDownObject()  (OG 0x00438fa0, 0x2a bytes; PS2 0x00340a70) — run the cObject base
// shutdown, then, if the pooled cTextBox (@+0x58) exists, shut it down (vtable slot 7) and delete it
// (`delete` = null test + scalar deleting dtor, slot 0), then null the slot. The pointer is re-read per guard.
// SHAPE (byte-matched 2026-10-18): the null-store is INSIDE the outer guard -- with a null pointer the OG jumps
// straight to the epilogue (insn#5 jz +25 -> pop esi), it does not fall through the second test to the store.
void cTextBoxManager::ShutDownObject()
{
    cObject::ShutDownObject();
    if (m_boxes[0] != 0)
    {
        m_boxes[0]->objSlot7();       // virtual ShutDownObject (cTextBox 0x00437a50)
        delete m_boxes[0];
        m_boxes[0] = 0;
    }
}

// cTextBox::InitialiseObject()  (OG 0x00437a30, 0x15 bytes; PS2 0x0033ecf0) — run the cObject base init, then
// seed this box's per-character time with the default (0.1f, copied from the pooled float const).
void cTextBox::InitialiseObject()
{
    cObject::InitialiseObject();
    m_charTime = gTextBoxDefaultCharTime;
}

// cTextBox::ShutDownObject()  (OG 0x00437a50, 0x6d bytes; PS2 0x0033ed20, vtable slot 7) — free this box's owned
// UI resources, then run the cObject base shutdown: the 4 text strings @+0xb8..+0xac (walked backward), the extra
// text string @+0xa8, and the 11 overlays @+0xa4..+0x78 (walked backward). Each slot is Free()'d and nulled iff set.
void cTextBox::ShutDownObject()
{
    cTextString **ts = &m_strings[3];
    int i = 4;
    do {
        if (*ts) { (*ts)->Free(); *ts = 0; }
        ts--;
        i--;
    } while (i != 0);
    cTextString **one = &m_extraString;
    if (*one) { (*one)->Free(); *one = 0; }
    cOverlay **ov = &m_overlays[10];
    int j = 11;
    do {
        if (*ov) { (*ov)->Free(); *ov = 0; }
        ov--;
        j--;
    } while (j != 0);
    cObject::ShutDownObject();
}

// cTextBoxManager::EndAllTextBoxes()  (OG 0x00439030, 0x0f bytes) -- if the pooled text box is active, tail-call
// its End() to tear it down. Body-confirmed vs PS2 EndAllTextBoxes (0x340b50).
void cTextBoxManager::EndAllTextBoxes()
{
    cTextBox *tb = m_boxes[0];
    if (tb->m_active != 0)
        tb->End();
}

// cTextBox::EndJibber()  (OG 0x00438c90, 0x1f bytes; PS2 0x340430) -- stop the jibber speech object: if present,
// vcall its slot 0x38 (Stop) then null it; always clear the jibber-active flag.
void cTextBox::EndJibber()
{
    cTBJibber **j = &m_jibber;
    if (*j) {
        (*j)->Stop();
        *j = 0;
    }
    m_jibberActive = 0;
}

// cTextBox::End()  (OG 0x00438540, 0x72 bytes; PS2 0x33fa90) -- fully tear the box down: clear the active flag
// (+0x58), stop the jibber via EndJibber(), then free this box's owned UI resources (4 text strings @+0xb8, the
// extra @+0xa8, 11 overlays @+0xa4, all walked backward and nulled iff set). Same free-loops as ShutDownObject.
void cTextBox::End()
{
    m_active = 0;
    EndJibber();
    cTextString **ts = &m_strings[3];
    int i = 4;
    do {
        if (*ts) { (*ts)->Free(); *ts = 0; }
        ts--;
        i--;
    } while (i != 0);
    cTextString **one = &m_extraString;
    if (*one) { (*one)->Free(); *one = 0; }
    cOverlay **ov = &m_overlays[10];
    int j = 11;
    do {
        if (*ov) { (*ov)->Free(); *ov = 0; }
        ov--;
        j--;
    } while (j != 0);
}

// cTextBoxManager::StartTextBox(wstr, p1, p2, type, flags, a, b)  (OG 0x00438fd0, 0x57 bytes)
// Claim the first idle box in the pool @+0x58 (active flag @+0x58 == 0), open it via cTextBox::Begin
// with the caller's args, and hand back that box. Only one pooled box, so the scan runs at most once.
void *cTextBoxManager::StartTextBox(unsigned short *wstr, const void *p1, const void *p2,
                                    int type, int flags, int a, int b)
{
    cTextBox **pool = m_boxes;
    int i = 0;
    do {
        if ((*pool)->m_active == 0) {
            m_boxes[i]->Begin(wstr, p1, p2, type, flags, a, b);
            return m_boxes[i];
        }
        i++;
        pool++;
    } while (i < 1);
    return 0;
}

// cTextBox::CheckForButtonString(const unsigned short*, unsigned short*&)  (OG 0x00438ac0, 0x8e bytes;
// PS2 0x00340210) — check whether `text` begins with one of the 3 special button tokens; on a hit, look
// up the actual button string for this box's player (mappings record at gpGameData + player@+0x68 * 0xac
// + 0xb4) via cSecondaryManager::GetButtonString and hand it back through `out`, returning how many
// characters of `text` the token consumed. Returns 0 when no token matches.
// The token table holds `char*` while the text is widechar, so each compare sign-extends the char and
// zero-extends the wide char (the OG's `movsx eax,al` against a zero-extended `mov cx,[esi]`).
// Body-confirmed vs PS2 0x340210.
int cTextBox::CheckForButtonString(const unsigned short *text, unsigned short *&out)
{
    int idx = 0;
    const char **tbl = g_tbSpecialStrings;
    do {
        const char *s = *tbl;
        int n = 0;
        const unsigned short *p = text;
        while (*s != 0) {
            n++;
            unsigned short w = *p;
            p++;
            char c = *s;
            s++;
            if ((int)c != (int)w)
                goto next;
        }
        out = ((cTBSecondaryMgr *)gTheGameManager.m_secondaryMgr)->GetButtonString(
                  *(const sLegoControllerMappings *)((char *)gpGameData +
                      m_character * 0xac + 0xb4),
                  idx);
        return n;
    next:
        tbl++;
        idx++;
    // **LOOP ON THE SIGNED INDEX, NOT ON THE POINTER (`tbl < g_tbSpecialStrings + 3`).**
    // The OG's loop test is `cmp ebx,# / jge` -- a SIGNED predicate, which a POINTER comparison cannot
    // produce (pointer compares are unsigned: jb/jbe/ja/jae). The pointer form emitted `cmp ebp,12 / jb`.
    // Measured 25j, base: the predicted signed compare DID appear (`cmp ecx,3 / jl`) but the three scores
    // were INERT TO THE DIGIT, because `jl` vs the OG's `jge` is a polarity/branch-destination difference
    // (the 25h loop-rotation class) that the source cannot spell. KEPT ANYWAY: the operand TYPE is now
    // right on the evidence of signedness, and only rotation is left on this branch.
    } while (idx < 3);
    return 0;
}

// cTextBox::SplitUpText(unsigned short *, const sPoint &)  (OG 0x004385c0, 0x378; PS2
// SplitUpText__8cTextBoxFPUsRC6sPoint 0x33fb50) -- body-confirmed. Word-wrap `text` into the box's line
// array (+0xc0, up to 0x18 lines of 0x100 bytes) and return the height the wrapped text needs.
//
// The source text is streamed through a 0x100-wide chunk buffer (CopyOverText refills it), so the scan
// pointer can run off the end mid-word and has to be topped up. Two escapes interrupt the scan and are
// handled by REDIRECTING the read pointer at a substitution string and remembering where to resume:
//   * "XXX"  -> the current character's name (gpGameData table, stride 0x14, wide name at +4)
//   * '~...' -> a controller-button glyph string, via CheckForButtonString
// While redirected (`inButton`) the chunk is NOT refilled and a NUL means "end of substitution, resume",
// not "end of text" -- which is why both of those tests are guarded by the flag.
//
// Words accumulate into g_tbWord and are flushed to the current line on a space or a forced break; the
// break test compares the running LINE width against the available width while the WORD still fits, so a
// word too long to ever fit is not spun on forever.
float cTextBox::SplitUpText(unsigned short *text, const sPoint &size)
{
    if (text == 0)
        return 0.0f;

    cFont *font  = (cFont *)gTheGameManager.m_fontMgr->m_fonts[0];
    float  avail = ((size.x - (g_tbTextOffset[0] + g_tbTextOffset[0])) - g_tbHeadOffset) - g_tbHeadSize;
    float  lineH = *(float *)((char *)font + 0x20) * *(float *)((char *)font + 0x18) + g_tbLineGap;
    float  spaceW = *(float *)((char *)font + 0x28) * *(float *)((char *)font + 0x14);

    int consumed, written;
    CopyOverText(text, g_tbCharBuffer, 0x100, consumed, written);

    int wordCount = 0;
    m_numLines = 0;
    unsigned short *src    = text + consumed;
    unsigned short *dst    = m_lines[0];
    unsigned short *wp     = g_tbWord;
    unsigned short *p      = g_tbCharBuffer;
    float lineW  = 0.0f;
    float wordW  = 0.0f;
    float charW  = 0.0f;
    unsigned short *resume = 0;
    // int, NOT bool: the OG stores and tests these as DWORDS (`mov dword ptr [esp+80],1` / `test ecx,ecx`),
    // where bool gives byte stores and `test cl,cl`. Same lever as cStoryManager::ActivateCheat.
    int inButton = 0, brk = 0, done = 0;

    while (1) {
        if (p[0] != 0x58 || p[1] != 0x58 || p[2] != 0x58 || inButton) {
            if (*p == 0x7e && !inButton) {
                unsigned short *out = 0;
                int n = CheckForButtonString(p, out);
                if (n != 0) {
                    resume = p + n;
                    inButton = 1;
                    p = out;
                    goto endIter;
                }
            }
            unsigned short  c = *p;
            unsigned short *q = p;
            if (c == 0) {
                if (inButton) {
                    inButton = 0;
                    p = resume;
                    goto endIter;
                }
                brk = 1;
                done = 1;
            } else if (c == 0x5c && p[1] == 0x6e) {
                brk = 1;
                q = p + 2;
            } else if (c == 10) {
                q = p + 1;
            }
            c = *q;
            if (c == 0x20 || brk) {
                if (0 < wordCount) {
                    *dst = 0x20;
                    dst++;
                }
                *wp = 0;
                for (wp = g_tbWord; *wp != 0; wp++) {
                    *dst = *wp;
                    dst++;
                }
                lineW = lineW + spaceW;
                wp = g_tbWord;
                wordCount++;
                wordW = 0.0f;
            } else {
                if (c == 0x5f || c == 10)
                    *q = 0x20;
                int len = 1;
                if (font->GetCharacterWidth(q, len, charW) != 0) {
                    wordW = charW + wordW;
                    lineW = charW + lineW;
                    if (lineW > avail && wordW <= avail)
                        brk = 1;
                }
                int n = len;
                if (0 < n) {
                    do {
                        *wp = *q;
                        q++;
                        wp++;
                        n--;
                    } while (n != 0);
                }
                q--;
            }
            if (brk) {
                if (m_numLines < 0x18) {
                    *dst = 0;
                    int line = m_numLines + 1;
                    lineW = wordW;
                    m_numLines = line;
                    wordCount = 0;
                    brk = 0;
                    dst = m_lines[line];
                } else {
                    done = 1;
                }
            }
            p = q + 1;
            if ((int)(p - g_tbCharBuffer) >= written) {
                if (done)
                    break;
                if (!inButton) {
                    CopyOverText(src, g_tbCharBuffer, 0x100, consumed, written);
                    p = g_tbCharBuffer;
                    src = src + consumed;
                }
                continue;
            }
        } else {
            resume = p + 3;
            inButton = 1;
            p = (unsigned short *)((char *)gpGameData + m_character * 0x14 + 4);
        }
    endIter:
        if (done)
            break;
    }

    int lines = m_numLines;
    if (m_maxLines < lines)
        lines = m_maxLines;
    return (float)(lines + 1) * lineH + g_tbTextOffset[1];
}

extern "C" int __cdecl sprintf(char *buf, const char *fmt, ...);   // 0x00519f9f (CRT)
extern void *operator new(unsigned int size);                      // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; }     // placement new

// The runtime-filled .data owner-name buffer at 0x00553888 — NOT a string literal. The same buffer is passed
// by cCheckPointSupervisor::InitialiseObject 0x004bc050 and the two Race*.cpp InitialiseObjects.
extern char g_ownerName553888[];   // 0x00553888

// cTextBoxManager::InitialiseObject()  (OG 0x00438ec0, 0xe0 bytes; vtable slot 4) — first time through, build
// the pooled cTextBox into +0x58 from an sInitCObject descriptor named "Text Box 0", run its own
// InitialiseObject (vtable slot 4) and mark it with flag 0x400000; then the cObject base init.
//
// SIZE 0xe0 RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x00438f9f and cTextBoxManager::ShutDownObject starts
// immediately at 0x00438fa0 — NO padding at all, so the usual "scan to the `90` run" rule gives nothing here;
// the next tracked function's address is what closes it.
//
// FOURTH INSTANCE OF THE sInitCObject SHAPE (13p cCheckPointSupervisor, 13q cStartOfRace + cRaceManager).
// Two things are new, and the second one was NOT guessable from the listing:
//
// (1) THE NAME IS OVERWRITTEN. The descriptor is built with the placeholder "NoName", copied, and then the
//     copy's `name` member is replaced by a String24 built from a sprintf'd "Text Box %d". The third String24
//     ctor call and the fourth `rep movsd` are that replacement, not a third string in the descriptor.
//
// (2) **THE BODY IS A LOOP WITH A CONSTANT TRIP COUNT OF ONE**, which VC6 folds into straight-line code:
//     the back edge is gone and `i` is constant-folded into the sprintf argument (`push 0`) and into the
//     +0x58 store. The PS2 twin 0x340860 shows it plainly as `do { ... } while (i < 1)` over a pool slot,
//     with `this` advancing by 4 per iteration. WITHOUT the loop this function cannot be matched: the frame
//     is 0x98 = 24 + 24 + 0x34 + 0x34 with NO room for the scratch buffer or the third String24, because
//     both are LOOP-BODY locals that VC6 packs onto the two dead descriptor temporaries at +0x10 and +0x28.
//     Three straight-line spellings were tried first and all came out one or two 24-byte slots too large
//     (0xb0 / 0xb0 / 0x94); the packing is a consequence of scope, not something a cast can spell.
//
// THE ORACLE NAMES THE CTOR PARAMETER `sInitTextBox`, NOT sInitCObject: the twin calls
// __ct__8cTextBoxFP12sInitTextBox. The layout is identical (0x34 = int + two String24) and this TU builds it
// with sInitCObject, which is what makes the codegen right; whether sInitTextBox is a derived class, a
// typedef, or a separate declaration of the same shape is UNRESOLVED. Recorded rather than guessed.
void cTextBoxManager::InitialiseObject()
{
    if ((m_objControl & 0x800000) == 0) {
        sInitCObject init(2, String24("NoName"), String24(g_ownerName553888));
        sInitCObject arg = init;
        int i = 0;
        do {
            char buf[20];
            sprintf(buf, "Text Box %d", i);
            arg.name = String24(buf);
            void *mem = ::operator new(0x18e0);
            cTextBox *box = mem ? new (mem) cTextBox(&arg) : 0;
            m_boxes[i] = box;
            m_boxes[i]->objSlot4();   // virtual InitialiseObject (cTextBox 0x00437a30)
            unsigned int *f = &m_boxes[i]->m_objControl;
            *f = (*f & 0xffbfffff) | 0x400000;
            i++;
        } while (i < 1);
    }
    cObject::InitialiseObject();                      // cObject::InitialiseObject 0x004a2f10
}

// cTextBoxManager::SetTextSpeed(float)  (OG 0x00439040, 0x10; PS2 SetTextSpeed__15cTextBoxManagerFf
// 0x00340ba0) -- a PURE FORWARDER: hand the speed straight to the pooled cTextBox at +0x58.
//
// SIZE CORRECTED THIS TICK, 0xd -> 0x10. The row carried 0xd, which stops one instruction short: four
// instructions (mov eax,[esp+4] / mov ecx,[ecx+88] / push eax / call) sum to exactly 0xd, and a
// __thiscall taking one stack argument CANNOT end on a `call` -- it still owes its own `ret 4`. That
// `c2 04 00` sits at 0x0043904d, and the already-rowed OverrideTextBoxCharTime starts at 0x00439050,
// so the extent is exactly 0x10 with NO padding (the row also claimed three 0x90 bytes; there are none).
//
// The callee is a DIRECT call, not a vcall, so it is declared non-virtually (cTextBox::SetTextSpeed). The 14x PS2/PC
// size ratio the row flags as its weak point is explained by exactly this: the PS2 side does the work
// this forwarder delegates.
void cTextBoxManager::SetTextSpeed(float f)
{
    m_boxes[0]->SetTextSpeed(f);
}

// --- cTextBox::GetRandomJibber(int, int&)  (OG 0x00438d60, 0xe5 bytes) -------------------------
// PS2 GetRandomJibber__8cTextBoxFiRi @0x003405f0 (LR2.MAP:4366 symbol row + LR2.MAP:18660 .text row,
// owner Text Box.cpp, PS2 size 0x188). Picks the jibber sound for NPC index `idx`, sprintf's a
// "<Name><n>" key, and hands it to the sound manager's slot 17; THAT vcall's EAX IS the return.
//
// The views below are TU-local externs over .data addresses (link gaps, the documented per-TU
// convention). None of them is a new definition.
#include "Random.h"          // cRandomWrapper::GetRandomWrapper 0x004b99b0 -- the draw is INLINED here

// NPCInfo records (stride 0x14) at 0x00543730 -- the SAME struct spelling and the SAME extern name as
// src/npctext/NPCText.cpp:96-100, so this mints no second symbol for one object.
struct sNPCInfo { int jibberBit; char pad[0x10]; };
extern sNPCInfo gNPCInfoTable[];   // 0x00543730 (LR2.MAP:20732 .data NPCInfo, NPC.cpp, 0x4ec = 63 x 0x14)

// JibberInfo at 0x005436e0 -- 6 records x 12 bytes {count, fmtName, altName}. The 6-record BOUND is
// ORACLE-ATTESTED: LR2.MAP:20701 `00382BE0 00000048 .data JibberInfo (NPC.cpp)`, 0x48 = 72 = 6*12, so the
// dword triple at 0x00543728 is NOT a 7th record. Measured rows: 0 Berg, 1 GenFemale, 2 GenMale,
// 3 Martian, 4 Warrior, 5 Angry.
// THE STRIDE-12 STRUCT VIEW IS LOAD-BEARING FOR THE BYTES: the OG folds the index once into
// `lea edi,[eax+eax*2] / shl edi,2` and then reads [edi+disp] for BOTH the count (+0) and the fmtName
// (+4). Indexing the flat `void *gNPCJibberTableRaw[18]` view (NPCText.cpp:114, same address) instead
// emits `imul`/SIB-scaled forms and misaligns the whole block. UNIQUE extern name because the type --
// and therefore the mangled symbol -- genuinely differs from that flat view.
struct sJibberInfo { int count; char *fmtName; char *altName; };
extern sJibberInfo gJibberInfo[];  // 0x005436e0  [name: LR2.MAP:20701 `JibberInfo` (NPC.cpp)]
extern char gJibberFmt[];          // 0x00541b50  "%s%d"  (defined at src/data/StringConstants.cpp:15)
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)
#include "NPCText.h"               // g_npcTextMgr @0x00554490 -- the sound OWNER arg of the slot-17 vcall

// Slot-17 view of the GetSoundSystem(1) singleton. PC has NO vtable header dword, so slot 17 = +0x44.
// include/SoundInterface.h leaves vp17 as inert padding, so reaching +0x44 through the spine would need a
// shared-header edit; the per-TU view (src/npctext/NPCText.cpp:126-137) is the documented convention in
// that header's own comment. UNIOUE name so it cannot collide with that TU-local `ISoundManager`.
// THE RETURN TYPE IS cTBJibber * HERE (and only here) because this function's own return IS this vcall's
// EAX: both callers store it at this+0x70 (`89 46 70` @0x00438c72 / 0x00438d36) and dereference it.
struct cTBJibberSndMgr {
    virtual void vp00(); virtual void vp01(); virtual void vp02(); virtual void vp03();
    virtual void vp04(); virtual void vp05(); virtual void vp06(); virtual void vp07();
    virtual void vp08(); virtual void vp09(); virtual void vp10(); virtual void vp11();
    virtual void vp12(); virtual void vp13(); virtual void vp14(); virtual void vp15();
    virtual void vp16();
    virtual cTBJibber *FindSound(void *owner, const char *name);   // slot 17 (vtable +0x44)
};
extern "C" cTBJibberSndMgr *FUN_004af2f0(int);   // 0x004af2f0 cSoundInterface::GetSoundSystem(int)

// FRAME: exactly ONE local. `sub esp,0x18` and the String24 lives at T-0x1c = [esp+0xc] after the three
// prologue pushes plus the late `push ebx`; a1 = [esp+0x28], a2 = [esp+0x2c]. `this` is ESI only until the
// join at 0x00438dbd, where ESI is REASSIGNED to a2, so `this` dies after its single +0x64 read and `io`
// is re-read from memory at every use (3 loads + 1 store, NEVER cached). ONE epilogue; the `type == 2` arm
// is a FORCED TABLE INDEX (`b805000000 mov eax,5` + `eb3a jmp`), not a return. No x87 anywhere, and zero
// F7: there is NO division and NO modulo in this function.
cTBJibber *cTextBox::GetRandomJibber(int idx, int &io)
{
    cTBJibberSndMgr *snd = FUN_004af2f0(1);

    // Which JibberInfo record: an angry override; a per-NPC GENDER pick for the two special ids; else the
    // NPC's stored jibber bit. The 61/62 arm folds to `gpRaceData + idx*0x344 - 0xc3b4`, which IS
    // `(idx - 0x3d)*0x344 + 0x380` = session record (idx-61) field +0x3C, NULL-TESTED: null -> 1
    // (JibberGenFemale), non-null -> 2 (JibberGenMale). The stored jibberBit 2 at ids 61/62 is
    // deliberately OVERRIDDEN by this branch -- that is the whole point of it.
    int jib;
    if (m_npcType == 2) {
        jib = 5;                                              // JibberAngry
    } else if (idx == 61 || idx == 62) {
        jib = 1 + (gpRaceData->m_players[idx - 61].m_characterId != 0);
    } else {
        jib = gNPCInfoTable[idx].jibberBit;
    }

    // Count, minus one when the caller supplied a floor so the re-roll cannot land on the same index.
    int count = gJibberInfo[jib].count;
    if (io >= 0)
        count--;

    // The draw, INLINED from the shared pool -- GetRandomWrapper() only returns the pool pointer.
    // Stream b1 (@+0x34, the 0xc-byte short stream {multiplier +0, increment +4, STATE +8}).
    // NO MODULO: a `%`, a logical final shift or an unsigned multiply is a BEHAVIOUR change.
    int *b1 = (int *)((char *)cRandomWrapper::GetRandomWrapper() + 0x34);
    b1[2] = b1[2] * b1[0] + b1[1];
    int state = b1[2];
    int v = (int)(((unsigned)state >> 8) * (unsigned)count) >> 24;

    // ... and bump past the floor the caller gave us. Both this and the `count-1` above RE-READ io; the
    // store is the only write to it.
    if (io >= 0 && v >= io)
        v++;
    io = v;

    String24 name;
    sprintf(name.d, gJibberFmt, gJibberInfo[jib].fmtName, io + 1);
    void *owner = gTheGameManager.m_npcTextMgr;
    return snd->FindSound(owner, name.d);
}
