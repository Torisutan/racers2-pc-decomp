// scPartitionerMobile.cpp — the mobile sweep-and-prune (PC reconstruction). PS2 oracle:
// scPartitionerMobile.cpp. Only the small, confidently-attributed forwarders are reconstructed here;
// the span-list Intersect/AddInfo/Update bodies are FP/spatial-heavy (see Unimplemented.cpp).
// See include/PartitionerMobile.h for layout/anchors. Backend: base.

#include "PartitionerMobile.h"
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys()->GetMemoryHigh (the scTestList node buffer)
#include "PartitionerInfo.h"   // scPartitionerInfo: tag @+0x8, minX/minZ/maxX/maxZ @+0x1c/0x20/0x24/0x28
#include "Partitioner.h"      // the complete scInfoList type: scTestList::GetObject/GetInfo forward to it

// The GetMemoryHigh() tag of the scTestList node buffer is a pooled literal, homed in
// src/data/StringConstants.cpp. ONE CHARACTER differs: ours ended in a COLON ("New scList32:",
// 0 occurrences image-wide), the image ends in a FULL STOP at 0x0054c0f0 (1 occurrence, pushed at
// 0x005078d2).
extern char g_newScList32_54c0f0[];   // 0x0054c0f0

// scTestList::scTestList(int capacity, scInfoList *master)  (OG 0x005078c0, 0x49 bytes) — allocate the sorted
// test-node buffer (capacity*8 bytes, "high" heap) and seed the list bookkeeping: head sentinel (0xffff), the
// buffer + its top guard (@+0x7fff8), a null cursor/count, and the master back-pointer @+0x1c.
scTestList::scTestList(int capacity, scInfoList *master)
{
    *(int *)((char *)this + 0x14) = capacity;
    cMemorySystem *sys = cMemorySystem::GetMemorySys();
    void *buf = sys->GetMemoryHigh(*(int *)((char *)this + 0x14) << 3, g_newScList32_54c0f0);
    *(void **)((char *)this + 0x8) = buf;
    *(int *)((char *)this + 0x4) = 0xffff;
    *(char **)((char *)this + 0xc) = (char *)buf + 0x7fff8;
    *(int *)((char *)this + 0x18) = 0;
    *(int *)((char *)this + 0x10) = 0;
    *(scInfoList **)((char *)this + 0x1c) = master;
}

// scXSpanList::scXSpanList(scInfoList *master, scNodeBuffer *buffer)  (OG 0x00507be0, 0x22 bytes) — construct the
// sweep-and-prune axis list: base scListPtr(buffer, NULL comparator), install the scXSpanList vtable (it overrides
// Update), then store the master back-pointer @+0x10.
scXSpanList::scXSpanList(scInfoList *master, scNodeBuffer *buffer)
    : scListPtr(buffer, 0)
{
    this->master = master;
}

// scZSpanList::scZSpanList(scInfoList *master, scNodeBuffer *buffer)  (OG 0x00507cb0, 0x22 bytes) — the Z-axis
// twin of scXSpanList's ctor (identical body, its own vtable 0x005375d4).
scZSpanList::scZSpanList(scInfoList *master, scNodeBuffer *buffer)
    : scListPtr(buffer, 0)
{
    this->master = master;
}

// scPartitionerMobile::scPartitionerMobile(int capacity, scNodeBuffer *pool, scInfoList *master)  (OG 0x00507d10,
// 0x46 bytes) — construct the mobile sweep-and-prune: the two axis span lists (X/Z, master+pool), two test lists
// (capacity+master), then store the master/pool back-pointers @+0x6c/+0x68.
scPartitionerMobile::scPartitionerMobile(int capacity, scNodeBuffer *pool, scInfoList *master)
    : xList(master, pool),
      zList(master, pool),
      tests0(capacity, master),
      tests1(capacity, master)
{
    this->master = master;
    this->pool = pool;
}

// scXSpanList::Remove(scNodePtr*)  (OG 0x00507ca0, 0x0d bytes) — forward to the base list Remove.
// scZSpanList::Remove is byte-identical and the OG ICF-FOLDS the pair onto this one address, which
// scPartitioner::RemoveMobile confirms by calling 0x00507ca0 for both the X (mobile+0) and Z
// (mobile+0x14) lists. Both are defined here so the source stays faithful to the two PS2 symbols
// (0x002cb580 / 0x002cb590); the linker's /OPT:ICF is what folds them, exactly as in the OG build.
void scXSpanList::Remove(scNodePtr *node)
{
    scListPtr::Remove(node);
}

// scZSpanList::Remove(scNodePtr*)  (OG 0x00507ca0 after the ICF fold) [PS2 0x002cb590]
void scZSpanList::Remove(scNodePtr *node)
{
    scListPtr::Remove(node);
}

// scPartitionerMobile::Intersect()  (OG 0x00507d60, 0x26) -- run one broad-phase pass: let each span
// list fill a test list, then combine them.
//
// THE DECOMPILER SHOWED THIS AS THREE FREE CALLS TAKING `this + K`. IT IS THE OPPOSITE: all three are
// __thiscall on a DIFFERENT sub-object, each PASSING a sub-object pointer. The receivers are read
// straight out of the bytes and they land exactly on the layout this header already models:
//   ecx UNCHANGED FROM ENTRY   -> &xList   (xList is at +0x00, so `this` IS `&xList` -- no `lea` needed,
//                                           which is why the first call looks receiver-less)
//   `lea ecx,[esi+0x14]`       -> &zList
//   `mov ecx,edi`  (edi = +0x28) -> &tests0, reusing the `lea edi,[esi+0x28]` from the FIRST argument
// and the pushed argument is &tests0, &tests1, &tests1 in turn.
//
// This also PINS THE PC ADDRESSES of two PS2-attested symbols that had none: scXSpanList::Intersect
// (PS2 0x002cb9b0) is 0x00507ef0 and scZSpanList::Intersect (PS2 0x002cbc30) is 0x00507f80.
//
// `ret` with NO stack cleanup and no arguments of its own.
void scPartitionerMobile::Intersect()
{
    xList.Intersect(&tests0);
    zList.Intersect(&tests1);
    tests0.Combine507a80(&tests1);
}

// The four span-bound accessors and the info-tag accessor (OG 0x00507c10, 0x00507c90, 0x00507ce0,
// 0x00507cf0, 0x00507d00 -- 0xc bytes each, and all 12 of them are code; the next rowed function starts at
// the following 0x10, so the remaining 4 bytes are inter-function padding). All five are the
// same three instructions: load the node pointer, dereference node->item, read ONE field of the
// scPartitionerInfo it points at. The retail bytes differ ONLY in that field's displacement:
//   GetXmin    fld  dword ptr [ecx+1Ch]   (minX)     GetXmax  fld  dword ptr [ecx+24h]  (maxX)
//   GetZmin    fld  dword ptr [ecx+20h]   (minZ)     GetZmax  fld  dword ptr [ecx+28h]  (maxZ)
//   GetInfoTag mov  eax, dword ptr [ecx+8] (tag)
// The MIN-vs-MAX and X-vs-Z roles are NOT field-order guesswork -- see the CalculateBoundingSquare
// note in include/PartitionerMobile.h -- and each axis Intersect calls only its own pair.
//
// GetInfoTag is axis-neutral (an int, not a coordinate), so the X and Z bodies are identical and the
// OG ICF-FOLDS the pair onto the one address 0x00507d00. The fold is EVIDENCED, not assumed: the X
// Intersect body and the Z Intersect body both call that same address. Both members are defined so
// the source keeps the two PS2 symbols (GetXmin__11scXSpanListFP9scNodePtr style names, both
// address-less -- inlined on PS2), exactly like the Remove pair above.

float scXSpanList::GetXmin(scNodePtr *node)
{
    return ((scPartitionerInfo *)node->item)->minX;
}

// scXSpanList::GetXmax(scNodePtr*)  (OG 0x00507c90) -- the far X bound.
float scXSpanList::GetXmax(scNodePtr *node)
{
    return ((scPartitionerInfo *)node->item)->maxX;
}

// scZSpanList::GetZmin(scNodePtr*)  (OG 0x00507ce0) -- the near Z bound.
float scZSpanList::GetZmin(scNodePtr *node)
{
    return ((scPartitionerInfo *)node->item)->minZ;
}

// scZSpanList::GetZmax(scNodePtr*)  (OG 0x00507cf0) -- the far Z bound.
float scZSpanList::GetZmax(scNodePtr *node)
{
    return ((scPartitionerInfo *)node->item)->maxZ;
}

// scXSpanList::GetInfoTag(scNodePtr*)  (OG 0x00507d00) -- the master-list tag of the record.
int scXSpanList::GetInfoTag(scNodePtr *node)
{
    return ((scPartitionerInfo *)node->item)->tag;
}

// scZSpanList::GetInfoTag(scNodePtr*)  (OG 0x00507d00 after the ICF fold) -- the Z-axis twin.
int scZSpanList::GetInfoTag(scNodePtr *node)
{
    return ((scPartitionerInfo *)node->item)->tag;
}

// ---------------------------------------------------------------------------
// scTest -- the candidate PAIR (4 bytes: obj0 @+0, obj1 @+2, the packed word at +0 is the key).
// Names: __ct__6scTestFv / __ct__6scTestFii / __lt__ / __ge__ / __eq__ / GetTest (MAP:10742/10745/
// 10746/10748/10749/10747), all in scPartitionerMobile.cpp, all PS2-INLINED (no addressed .text line,
// so ps2_addr is empty BY REASON OF INLINING). Extents below were re-measured from the RETAIL BYTES
// on 2026-10-17 and every one AGREES with the row pc_size.
//
// DEFINITION ORDER IS LOAD-BEARING. The three operators make six REAL `e8` calls to GetTest, so the
// original TU defeated /O2 inline expansion; defining GetTest AFTER every caller reproduces that
// (MSVC 6 cannot inline a body it has not seen yet in the TU). Do not reorder this block.
// ---------------------------------------------------------------------------

// scTest::scTest()  (OG 0x005077b0, 0xe bytes: `8b c1 | 66 c7 40 02 00 00 | 66 c7 00 00 00 | c3`).
// Zeroes BOTH 16-bit halves -- and in the OG the +2 half goes FIRST, which the store order below
// reproduces. No frame; `this` comes back in eax.
scTest::scTest()
{
    pair.obj1 = 0;
    pair.obj0 = 0;
}

// scTest::scTest(int)  (OG 0x005077c0, 0x13 bytes: `8b 44 24 04 | 56 | 8b f1 | 50 | e8 <rel32> |
// 8b c6 | 5e | c2 04 00`) -- the ONE-int constructor, and it stores NOTHING itself: it pushes the
// argument and calls the class's one-int mutator on `this` (ecx is `this` at entry and reaches the call
// untouched; esi is the callee-saved copy the body moves to eax at the end), then returns `this`. That
// call target is 0x0047c260 -- the /OPT:ICF fold representative for "store my argument at this+0" -- so
// the faithful source is a DELEGATION to Reset, and it has to stay a real call: Reset is declared in the
// class and defined out-of-line AFTER this ctor (see the order note at GetTest).
scTest::scTest(int value)
{
    Reset(value);
}

// scTest::scTest(int,int)  (OG 0x005077e0, 0x20 bytes) -- build the pair in CANONICAL ORDER: obj0 =
// the SMALLER argument, obj1 = the LARGER. The retail body loads arg1 into edx and arg2 into esi,
// runs `cmp esi,edx / jge skip` (so the swap window runs only when arg2 < arg1), swaps with the
// THREE-XOR triple `33 d6 | 33 f2 | 33 d6`, then stores +2 before +0 and `ret 8`.
// The xor triple is written literally because the OG's OPERAND ORDER is visible to the strict
// skeleton (`xor esi,edx` is not `xor edx,esi`); whether /O2 keeps it is exactly the risk leafscout1
// predicted for this row -- recorded, not assumed.
scTest::scTest(int first, int second)
{
    if (second < first)                    // retail: `cmp esi,edx` / `jge skip` -- the swap window
    {                                      // runs only when the SECOND argument is the smaller
        first ^= second;                   // retail triple: `33 d6` / `33 f2` / `33 d6`
        second ^= first;
        first ^= second;
    }
    pair.obj1 = (unsigned short)second;    // the LARGER  -- retail stores +2 FIRST (`66 89 70 02`)
    pair.obj0 = (unsigned short)first;     // the SMALLER -- then +0 (`66 89 10`)
}

// scTest::operator <(const scTest&) const  (OG 0x00507800, 0x24 bytes)
// scTest::operator>=(const scTest&) const  (OG 0x00507830, 0x24 bytes) -- same, SETGE
// scTest::operator ==(const scTest&) const  (OG 0x00507860, 0x24 bytes) -- same, SETE
// All three are one source shape three times: they differ ONLY in the setcc byte (0f 9c / 0f 9d /
// 0f 94) and in the two call displacements. Each calls GetTest twice, once per operand, and compares
// the two packed 32-bit keys; the retail bodies call the RIGHT operand first (MSVC evaluates
// right-to-left), which is what the plain expressions below do.
int scTest::operator <(const scTest &other) const
{
    return GetTest() < other.GetTest();
}

int scTest::operator >=(const scTest &other) const
{
    return GetTest() >= other.GetTest();
}

int scTest::operator ==(const scTest &other) const
{
    return GetTest() == other.GetTest();
}

// scTest::GetTest() const  (OG 0x005078b0, 0x3 bytes: `8b 01 | c3`) -- returns the WHOLE 32-bit word
// at +0, i.e. both 16-bit halves packed, which is the value the three operators order on. LAST
// DEFINITION ON PURPOSE: see the order note above.
int scTest::GetTest() const
{
    return packed;
}

// scTest::GetObj0() const  (OG 0x00507890, 0x6 bytes: `33 c0 | 66 8b 01 | c3`) and
// scTest::GetObj1() const  (OG 0x005078a0, 0x7 bytes: `33 c0 | 66 8b 41 02 | c3`) -- read ONE 16-bit
// half and zero-extend it into eax. The `xor eax,eax` BEFORE the word load is the whole argument for the
// return type: it is MSVC 6 zero-extending to 32 bits, which only an `int` return asks for -- with
// `unsigned short` the optimizer proves the high half is dead and drops the xor, which is a real byte
// diff (measured both ways under the pinned variant, not reasoned about). GetTest (0x005078b0) loads the
// whole word instead. Fv, bare `ret`, no frame. Both rows are PS2-INLINED (MAP:10750 / MAP:10751 attest
// only the address-less symbols), so their ps2_addr is empty BY REASON OF INLINING.
int scTest::GetObj0() const
{
    return pair.obj0;
}

int scTest::GetObj1() const
{
    return pair.obj1;
}

// scTest::Reset(int)  (Reset__6scTestFi, MAP:10744) -- store the packed key. This symbol has NO PC
// ADDRESS OF ITS OWN: its body is byte-identical to every "store my single argument at this+0" thiscall
// setter in the image, so the OG build's /OPT:ICF folded it onto 0x0047c260 (ledger row
// cScriptActor::SetSkeleton: `8b 44 24 04 | 89 01 | c2 04 00`), and that folded address is exactly what
// scTest::scTest(int) calls. INFERRED from the MAP plus the callee, NOT attested by an addressed line:
// Reset__6scTestFi is the only int-taking scTest mutator in this compiland and status.json rows no
// separate PC address for it. DEFINED AFTER ITS CALLER ON PURPOSE -- MSVC 6 cannot inline a body it has
// not seen yet in the TU, which is what keeps the ctor's `e8` a call. Do not move it above the ctor.
void scTest::Reset(int value)
{
    packed = value;
}

// scTestList::GetObject(int) const  (OG 0x00507bc0, 0x10 bytes: `8b 44 24 04 | 8b 49 1c | 50 |
// e8 d3d5feff | c2 04 00`) and scTestList::GetInfo(int) const (OG 0x00507bd0, 0x10 bytes, byte-equal
// but for the call displacement) -- forward the index to the MASTER scInfoList held at +0x1c. The two
// callees are the rowed, blessed scInfoList::GetObject (0x004f51a0) and scInfoList::GetInfo
// (0x004f5190). The pair is SELF-CHECKING: mask the displacement and the two bodies are equal, so the
// class is decided entirely by the call target. +0x1c is where the blessed ctor 0x005078c0 stores the
// master, and it is read with the same `(char *)this + 0x1c` idiom that ctor uses.
void *scTestList::GetObject(int index) const
{
    return (*(scInfoList **)((char *)this + 0x1c))->GetObject(index);
}

void *scTestList::GetInfo(int index) const
{
    return (*(scInfoList **)((char *)this + 0x1c))->GetInfo(index);
}

// FoundValue(int,int*,int*)  (OG 0x00507d90, 0x24 bytes) -- a FREE function of this compiland: no
// `this` (all three arguments come off the stack) and a bare `ret`; the single call site, inside
// MergeMatchingValues(int*,int*,int*,int*,int*), cleans `add esp,0xc`, which pins the three-dword arity.
// Scan [begin, end) for `value` and report 1 on a hit, 0 when the range is empty or exhausted. The
// retail shape is a for-loop whose entry test is peeled -- `8b 44 24 08 | 8b 4c 24 0c | 3b c1 | 74 0f |
// 8b 54 24 04 | 39 10 | 74 0a | 83 c0 04 | 3b c1 | 75 f5 | 33 c0 | c3 | b8 01 00 00 00 | c3` -- note the
// VALUE is loaded once, into edx, AFTER the entry test, and the back edge jumps to the compare rather
// than to the load, so the source must not re-derive it per iteration.
int FoundValue(int value, int *begin, int *end)
{
    for (int *scan = begin; scan != end; ++scan)
    {
        if (*scan == value)
        {
            return 1;
        }
    }
    return 0;
}
