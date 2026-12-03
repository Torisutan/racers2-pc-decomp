// Unique Blocks.cpp — cLegoUniqueBlocks indexed getters (PC reconstruction).
// PS2 oracle: Unique Blocks.cpp. See include/UniqueBlocks.h for layout/anchors. Backend: base.

#include "UniqueBlocks.h"
#include "Models.h"   // cModelTracker::DeleteModel (0x4a7a70), sModelDelDtor = ~cModel (0x4a7ba0)

// gModelTracker (0x00579168) now comes from Models.h, included above -- it is declared at its
// attested home rather than re-declared per TU.

// cLegoUniqueBlocks::GetObjectSize()  (OG 0x00409180, 6B) — sizeof cLegoUniqueBlocks (vtable slot). PS2 twin
// cLegoUniqueBlocks::GetObjectSize @0x2c2810. `mov eax,imm; ret` is opt/backend-invariant.
int cLegoUniqueBlocks::GetObjectSize() { return 0x27a10; }
#include <string.h>


// cLegoUniqueBlocks::AddName(const sUniqueBlockDataFromUBFile&)  (OG 0x004047b0, 0x80) -- append a record
// at slot N: clear the active flag (+0x1fc), copy the 0x80-byte name (+0x200), store the type (+0x284) and
// the three brick attributes (+0x328/+0x32c/+0x330), zero the world mask (+0x334), then bump the count.
//
// THE PARAMETER IS `sUniqueBlockDataFromUBFile`, NOT `sUniqueBlockData`. The oracle carries BOTH types and
// keeps them in disjoint places -- sUniqueBlockData* goes to RotateUniqueModel/GridAlignUniqueModel/
// CentreUniqueModel (owner "Unique Modifier.cpp"), while sUniqueBlockDataFromUBFile goes to
// ParseUniqueBricksLine and AddName (owner "Unique Blocks.cpp", this file). They are distinct types that
// merely share a 0x90 shape, and this function is on the parser's side of that line: its ONLY caller
// (InitialiseObject, below) fills an sUniqueBlockDataFromUBFile via ParseUniqueBricksLine and hands it
// straight here. The wrong declaration forced that caller to write `AddName(*(const sUniqueBlockData *)&nm)`
// -- a cast that existed purely to bridge the bad signature, and which is now gone.
//
// The two bit-casts below are NOT that kind of workaround: `scale` and `offset` are genuinely floats in the
// parsed record (ParseUniqueBricksLine writes SCA/OFF as floats), and AddName copies their BIT PATTERNS into
// the record without touching the FPU -- the OG emits plain `mov` for all four fields. Reading them through
// `*(const int*)&` is what expresses that, and it keeps the integer moves.
void cLegoUniqueBlocks::AddName(const sUniqueBlockDataFromUBFile& data)
{
    int n = m_numBlocks;
    m_blocks[n].active = 0;
    memcpy(m_blocks[n].name, data.name, 0x80);
    m_blocks[n].type = data.dirIndex;
    *(int *)&m_blocks[n].scale = *(const int*)&data.scale;
    m_blocks[n].ori = data.ori;
    *(int *)&m_blocks[n].offset = *(const int*)&data.offset;
    m_blocks[n].worldMask = 0;
    m_numBlocks = m_numBlocks + 1;
}

// cLegoUniqueBlocks::IsBlockActive(int)  (OG 0x004048e0, 0x30 bytes)
int cLegoUniqueBlocks::IsBlockActive(int idx)
{
    if (idx >= m_numBlocks)
        FatalError("invalid name ID in uniqueblocknames");
    return m_blocks[idx].active;
}

// cLegoUniqueBlocks::GetBrickScale(int)  (OG 0x00404920, 0x30 bytes)
float cLegoUniqueBlocks::GetBrickScale(int idx)
{
    if (idx >= m_numBlocks)
        FatalError("invalid name ID in uniqueblocknames");
    return m_blocks[idx].scale;
}

// cLegoUniqueBlocks::GetBrickOriIndex(int)  (OG 0x00404960, 0x30 bytes)
int cLegoUniqueBlocks::GetBrickOriIndex(int idx)
{
    if (idx >= m_numBlocks)
        FatalError("invalid name ID in uniqueblocknames");
    return m_blocks[idx].ori;
}

// cLegoUniqueBlocks::GetBrickOffset(int)  (OG 0x004049a0, 0x30 bytes)
float cLegoUniqueBlocks::GetBrickOffset(int idx)
{
    if (idx >= m_numBlocks)
        FatalError("invalid name ID in uniqueblocknames");
    return m_blocks[idx].offset;
}

// cLegoUniqueBlocks::GetWorldMask(int)  (OG 0x004049e0, 0x30 bytes)
int cLegoUniqueBlocks::GetWorldMask(int idx)
{
    if (idx >= m_numBlocks)
        FatalError("invalid name ID in uniqueblocknames");
    return m_blocks[idx].worldMask;
}

// cLegoUniqueBlocks::GetName(int, tBrickType&)  (OG 0x00404830, 0x3e bytes)
char* cLegoUniqueBlocks::GetName(int idx, int& outType)
{
    if (idx >= m_numBlocks)
        FatalError("invalid name ID in uniqueblocknames");
    outType = m_blocks[idx].type;
    return m_blocks[idx].name;
}

// cLegoUniqueBlocks::GetUniqueIDFromName(const sFileName&)  (OG 0x00404870, 0x70 bytes)
// Linear search: return the index of the record whose name matches, else -1.
int cLegoUniqueBlocks::GetUniqueIDFromName(const char* name)
{
    for (int i = 0; i < m_numBlocks; i++) {
        if (strcmp(m_blocks[i].name, name) == 0)
            return i;
    }
    return -1;
}

// cLegoUniqueBlocks::ShutDownObject()  (OG 0x00404420, 0x2d bytes; slot 7; PS2 0x002c1f20) — release the
// loaded unique-block models, destroy + free the collision database (@+0x27a04) if present, then run the
// cObject base teardown. cBrickCollisionData has a non-virtual dtor, so the delete is the explicit
// ~cBrickCollisionData()/op-delete pair (a direct RealDtor call, not a ??_G thunk).
void cLegoUniqueBlocks::ShutDownObject()
{
    ShutDownUniqueModelBlocks();
    cBrickCollisionData *cd = m_collision;
    delete cd;   // non-virtual dtor -> ~cBrickCollisionData() + op delete (RealDtor 0x403510, op delete 0x4a41b0)
    cObject::ShutDownObject();                      // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

extern "C" char *strupr(char *s);   // 0x0052ded6 (CRT)
#pragma intrinsic(strcmp)

// cLegoUniqueBlocks::ParseUniqueBricksLine(char *&, char *, sUniqueBlockDataFromUBFile *, int)
// (OG 0x00404450, 0x347; PS2 0x2c1f70) -- body-confirmed. Parse ONE line of the unique-bricks text file
// and advance the cursor past it; returns non-zero once the cursor has reached `end`.
//
// A line is `<model path> [SCA <f>] [ORI <n>] [OFF <f>]`. The path scan copies characters into out->name
// until it sees the ".MD2" extension (matched case-insensitively by looking BACK three characters), while
// tracking the last two backslashes so the final directory component can be lifted out afterwards. That
// component is upper-cased in a static scratch buffer and matched against gBrickDirNames to give
// out->dirIndex (-1 when unknown).
//
// The attribute scan is a hand-rolled tokenizer with no separators: a three-letter tag switches which of
// three accumulators subsequent digits feed, and each numeric accumulator carries its own "past the
// decimal point" state (0 = off, 1 = integer part, >1 = fraction), so a '.' just increments the state and
// the fraction multiplier decays by 0.1 per digit. Only OFF honours a leading minus.
int cLegoUniqueBlocks::ParseUniqueBricksLine(char *&p, char *end, sUniqueBlockDataFromUBFile *out, int skip)
{
    // ARM ORDER: the comment case is written FIRST because it is the OG's FALL-THROUGH (the opening test
    // is `jnz` to the main body). Writing `if (*p != '#') { main } ... comment` instead -- which is how the
    // PC decompiler RENDERS it -- inverts the layout and cascades through the whole function. The twin has
    // it this way round; a decompiler's arm order is layout, not source.
    if (*p == '#') {
        do {
            if (p >= end)
                break;
            p = p + 1;
        } while (*p != '\n');
        p = p + 1;
        out->name[0] = 0;
        return p >= end;
    }

    char *dirStart = p;
    char *dirEnd   = p - 1;
    int   n        = 0;
    int   scanning = 1;
    do {
        out->name[n] = *p;
        char *q = p;
        // The extension test reads BACKWARDS from the cursor, so it fires on the '2' of ".md2".
        if (q[-3] == '.' && (q[-2] == 'm' || q[-2] == 'M')
                         && (q[-1] == 'd' || q[-1] == 'D') && *q == '2')
            scanning = 0;
        if (*q == '\\') {
            dirStart = dirEnd + 1;
            dirEnd = q;
        }
        p = q + 1;
        n++;
        if (p >= end || *p == '\n') {
            p = q + 2;
            out->name[0] = 0;
            return p >= end;
        }
    } while (scanning);
    out->name[n] = 0;

    if (skip == 0) {
        int k = 0;
        for (; dirStart < dirEnd; dirStart++) {
            gUBDirName[k] = *dirStart;
            k++;
        }
        gUBDirName[k] = 0;
        strupr(gUBDirName);

        out->dirIndex = -1;
        char *name = gBrickDirNames[0];
        k = 0;
        do {
            if (strcmp(gUBDirName, name) == 0) {
                out->dirIndex = k;
                break;
            }
            name += 0x18;
            k++;
        } while (name < gBrickDirNames[6]);

        int   oriMode  = 0;
        char  c        = *p;
        int   scaMode  = 0;
        int   offMode  = 0;
        float offAcc   = 0.0f;
        float sign     = 1.0f;
        int   oriAcc   = 0;
        float offStep  = 1.0f;
        float scaAcc   = 1.0f;
        float scaStep  = 1.0f;
        // The '\r' test is HOISTED into the loop condition and the other two stay inside. Writing all
        // three inside a `while (1)` -- which is how the twin renders it -- was TRIED and scored 4 points
        // WORSE (41.9 -> 37.8). MSVC does not rotate its way back to the OG shape from that spelling.
        while (c != '\r') {
            char *q = p;
            c = *q;
            if (c == '\n' || q >= end)
                break;
            if (c == 'S' && q[1] == 'C' && q[2] == 'A') {
                oriMode = 0; scaMode = 1; offMode = 0;
                scaStep = 1.0f; scaAcc = 0.0f;
            }
            if (c == 'O') {
                if (q[1] == 'R' && q[2] == 'I') {
                    scaMode = 0; oriMode = 1; offMode = 0;
                }
                if (q[1] == 'F' && q[2] == 'F') {
                    scaMode = 0; oriMode = 0; offMode = 1;
                    offStep = 1.0f;
                }
            }
            if (scaMode != 0) {
                if (c < '0' || '9' < c) {
                    if (c == '.')
                        scaMode = scaMode + 1;
                } else if (scaMode == 1) {
                    scaAcc = scaAcc * 10.0f + (float)(c - '0');
                } else {
                    scaStep = scaStep * 0.1f;
                    scaAcc = (float)(c - '0') * scaStep + scaAcc;
                }
            }
            if (oriMode && '/' < c && c < ':')
                oriAcc = c - '0' + oriAcc * 10;
            if (offMode != 0) {
                if (c < '0' || '9' < c) {
                    if (c == '.')
                        offMode = offMode + 1;
                    else if (c == '-')
                        sign = -1.0f;
                } else if (offMode == 1) {
                    offAcc = offAcc * 10.0f + (float)(c - '0');
                } else {
                    offStep = offStep * 0.1f;
                    offAcc = (float)(c - '0') * offStep + offAcc;
                }
            }
            p = q + 1;
            c = q[1];
        }
        out->scale  = scaAcc;
        out->ori    = oriAcc;
        out->offset = sign * offAcc * sign;
        p = p + 2;
    } else {
        char c = *p;
        while (c != '\n' && p < end) {
            p = p + 1;
            c = *p;
        }
        p = p + 1;
    }
    return p >= end;
}


// cLegoUniqueBlocks::UpdateObject(float)  (OG 0x004047a0, 0x5; PS2 0x002c2480, 0x8) -- vtable slot 6.
// A do-nothing per-frame tick. The ENTIRE OG body is `33 c0 c2 04 00` = xor eax,eax; ret 4, and the PS2
// twin is `jr ra` + a delay slot zeroing $v0 -- the same `return 0`. Placed here because PS2 emission
// order is ParseUniqueBricksLine, UpdateObject, AddName.
int cLegoUniqueBlocks::UpdateObject(float)
{
    return 0;
}


#include "File.h"           // cFile -- ctor 0x004a21b0 / Size 0x004a22c0 / Read 0x004a2290 / CloseFile 0x004a22b0
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / GetMemoryHigh / FreeMemory

extern void *operator new(unsigned int size);              // 0x004a4190
inline void *operator new(unsigned int, void *p) { return p; }

// The GetMemoryHigh allocation tag for the whole-file scratch buffer.
extern char g_strTempUbNames[];   // 0x0053e308  "temp buffer for ubnames"

// cLegoUniqueBlocks::InitialiseObject()  (OG 0x00404300, 0x115, vtable slot 4; PS2 0x2c1dd0) -- chain the
// cObject base init, clear the record count, then read the unique-bricks text file into one high-heap
// buffer, parse it line by line into the record table, free the buffer, build the collision database if
// this world wants one, and load the unique-block models.
//
// SIZE 0x115 RE-DERIVED AND CONFIRMED (the row said "end not determined"): `ret` at 0x00404414, eleven
// `90` bytes, next function (ShutDownObject) at 0x00404420.
//
// NOT the sInitCObject vein: no EBP frame at all (ESP-relative, `sub esp,0xac`), no String24 ctor, and the
// only `operator new` is the 0x100c collision-database allocation at the very end.
//
// THE FRAME ARITHMETIC NAMES EVERY LOCAL, EXACTLY: 0xac = 4 (`p`) + 24 (the cFile) + 0x90 (the parse
// record) -- [esp+0x10], [esp+0x14]..[esp+0x2b], [esp+0x2c]..[esp+0xbb]. That is what proves the record is
// a whole sUniqueBlockDataFromUBFile and not a bare 0x80 name buffer.
//
// AND THAT IS WHY sUniqueBlockDataFromUBFile DERIVES FROM sFileName. The OG constructs the record with
// `lea ecx,[esp+0x2c]; call 0x004a2360` -- the sFileName default ctor -- which a struct starting with a
// plain `char name[0x80]` would never emit. The twin calls `__ct__9sFileNameFv` on the same address it
// then passes to ParseUniqueBricksLine, so the 0x80-byte buffer is an sFileName SUBOBJECT at offset 0.
//
// ParseUniqueBricksLine IS __cdecl HERE, and that is not a liberty: four pushes, no ECX, `add esp,0x10`.
// Cross-checked against the callee itself, which ends in a bare `ret` (0x00404796), not `ret 0x10`. The
// header declaration is now `static` to match.
//
// BRANCH-ARM ORDER = FALL-THROUGH: `test eax,eax / jz` on +0x1f4 falls through into the allocating path,
// so the source is `if (want != 0) { ...new... } else { ...0... }`. The twin spells it the other way
// round (`if (x == 0) ... else ...`), which would emit `jnz`.
void cLegoUniqueBlocks::InitialiseObject()
{
    cObject::InitialiseObject();             // cObject::InitialiseObject 0x004a2f10 (non-virtual view)

    m_numBlocks = 0;

    cFile file(m_ubFileName.name, kFileRead, 0);
    int   size = file.Size();
    char *buf  = (char *)cMemorySystem::GetMemorySys()->GetMemoryHigh(size + 0x40, g_strTempUbNames);
    file.Read(buf, size, 1);
    file.CloseFile();

    char *p   = buf;
    char *end = buf + size - 1;
    *end = 0;

    sUniqueBlockDataFromUBFile nm;
    int r;
    do {
        r = ParseUniqueBricksLine(p, end, &nm, 0);
        if (nm.name[0] != 0)
            AddName(nm);
    } while (r == 0);

    cMemorySystem::GetMemorySys()->FreeMemory(buf);

    if (m_useCollision != 0) {
        void *mem = ::operator new(0x100c);
        m_collision = mem ? new (mem) cBrickCollisionData(this) : 0;
    } else {
        m_collision = 0;
    }

    InitialiseUniqueModelBlocks(m_modelMode);
}

// File-scope constant initialiser (OG 0x00404a30, 0xf bytes) -- fld [0x0052f3e8] / fadd st(0),st(0) /
// fstp [0x00553a4c] / ret. 0x0052f3e8 was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x00553a4c. `fadd st(0),st(0)` is x + x, never x * 2.0f; the PC
// cannot fold it because pi is an extern const.
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
// The owning .obj is settled by CONTAINMENT: this sits between two byte-DONE rows of this file,
// 0x004049e0 and 0x00404e00.
extern float g_pi52f3e8;
extern float g_twopi553a4c;

void InitConst553a4c() { g_twopi553a4c = g_pi52f3e8 + g_pi52f3e8; }
