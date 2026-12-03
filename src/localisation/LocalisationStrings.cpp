// Localisation Strings.cpp — cLocalisationStringsManager (PC reconstruction). Byte-match target.
// PS2 oracle: Localisation Strings.cpp (LR2.MAP). Backend sp5/8966 /O2 (File/Debug/Timing cohort).
// See include/Localisation.h for the PC cluster map + how the TU was located.

#include "Localisation.h"

// strcmp used as an MSVC intrinsic (inline 2-bytes-at-a-time compare), as the OG emits it inside
// the GetString(String24&) binary search.
extern "C" int strcmp(const char *a, const char *b);
#pragma intrinsic(strcmp)

// strcpy/strcat as MSVC intrinsics (inline repne-scasb strlen + rep-movs), as SetFileExtension emits
// them; sprintf is the out-of-line CRT call (FUN_00519f9f).
extern "C" char *strcpy(char *dst, const char *src);
extern "C" char *strcat(char *dst, const char *src);
#pragma intrinsic(strcpy, strcat)
extern "C" int sprintf(char *buf, const char *fmt, ...);

// Local view of the engine file used by Initialise. Same 24-byte layout as cFile, but with the
// destructor (FUN_004a22d0) that Initialise's scoped locals invoke — kept isolated here so File.h's
// dtor-less cFile (relied on by the Script Parsing.cpp Build match) is untouched. Members are extern
// (declared, not defined); the match harness normalizes call targets.
struct sLocFile {
    char pad[24];
    sLocFile(const char *name, FileAccessType type, int *result);  // FUN_004a21b0
    int  Size();                                                   // FUN_004a22c0
    void Read(void *buf, int size, int count);                     // FUN_004a2290
    void CloseFile();                                              // FUN_004a22b0
    ~sLocFile();                                                   // FUN_004a22d0
};

// cLocalisationStringsManager()  (OG FUN_004b7550, 0x004b7550; PS2 0x2e7f50)
// Zero every pointer/count field, default-construct the base filename (sDirectoryName sub-object at
// +0x08, ctor FUN_004a2360), and prime the "Not A String" fallback: build a 24-byte String24 from the
// literal and widen its chars into defaultStr.
cLocalisationStringsManager::cLocalisationStringsManager()
    : extArray(0), count(0)   // zeroed via the init list -> emitted BEFORE name's sub-object ctor,
{                             //   matching the OG's `xor ebx,ebx; mov [f],ebx ...; call name::ctor`.
    maxStringSize = 0;
    stringsBuffer = 0;
    stringCount = 0;
    loadedData = 0;
    stringsBase = 0;
    orderTable = 0;

    String24 src("Not A String");         // 24-byte temp (FUN_004a2130: zero + copy)
    const char *s = src.d;
    unsigned short *d = defaultStr;
    char c;
    do {
        c = *s;
        *d = c;                           // widen char -> u16
        ++d;
        ++s;
    } while (c != '\0');
}

// GetString(int index, unsigned short*& out)  (OG FUN_004b78c0, 0x004b78c0, 0x4f bytes; PS2 0x2e83f0)
// Resolve a string id to its wide (unsigned short) string. In range: index into the loaded offset
// table (each entry `stride` bytes; the offset dword sits at the end of entry `index+1`), scale by 2
// and add the wide-string pool base. Out of range: return the "Not A String" fallback. Always 1.
int cLocalisationStringsManager::GetString(int index, unsigned short *&out)
{
    if (index >= 0 && index < stringCount) {
        out = stringsBase + *(int *)(loadedData + stride * (index + 1) - 4);
        return 1;
    }
    out = defaultStr;
    return 1;
}

// GetString(const String24& key, unsigned short*& out)  (OG FUN_004b7910, 0x004b7910, 0xa1 bytes;
// PS2 0x2e8450). Binary-search the sorted order table (+0xd0) for `key` (inline strcmp), then hand
// the found id to GetString(int) for the actual resolution. Returns 1 (passthrough).
// BYTE-MATCH 64/64 under sp5/O2 (cracked 63% -> 100% on the 2026-07-02 floor pass). The whole
// residual was the LOOP FORM: `do { if (lo>hi) break; ... } while (found == -1)` makes c2
// constant-fold the first lo>hi head test into a `js` + restructure; the head-controlled
// `while (found == -1) { if (lo > hi) break; ... }` lets the constant-true first found-test
// vanish instead, leaving the OG's exact layout (head `jg` exit + latch `cmp found,-1; jz` back,
// found spilled via `or edx,-1`). Same while-over-do-while lever as SetUpOrderLookupTable/
// cEventList::GetActor (named LookupCat5Index until t1202) — the old "reg-alloc floor, not
// source-fixable" diagnosis was wrong.
int cLocalisationStringsManager::GetString(const String24 &key, unsigned short *&out)
{
    int lo = 0;
    int hi = stringCount - 1;
    int found = -1;
    while (found == -1) {
        if (lo > hi)
            break;
        int mid = ((hi - lo) >> 1) + lo;
        sLocOrderEntry *e = &((sLocOrderEntry *)orderTable)[mid];
        int cmp = strcmp((const char *)&key, e->key);
        if (cmp == 0)
            found = e->index;
        else if (cmp < 0)
            hi = mid - 1;
        else
            lo = mid + 1;
    }
    return GetString(found, out);
}

// Initialise(const sDirectoryName& fname, const char* extSrc, int count)  (OG FUN_004b75c0,
// 0x004b75c0, 0x17c bytes; PS2 0x2e8020). Copy the base filename, build the extension array, size
// the string buffer to the largest language file, load file 0's table, and allocate the order table.
void cLocalisationStringsManager::Initialise(const sDirectoryName &fname, const char *extSrc, int count)
{
    name = fname;                       // 128-byte struct copy (rep movsd)
    this->count = count;
    extArray = (char *)cMemorySystem::GetMemorySys()->GetMemoryHigh(
                   count * 4, "Localisation - File extension array space");

    // Copy the `count` extension strings (4-byte-strided source and destination).
    const char *src = extSrc;
    char *dst = extArray;
    for (int i = 0; i < count; ++i) {
        strcpy(dst, src);
        src += 4;
        dst += 4;
    }

    // Size the string buffer to the largest of the `count` language files.
    maxStringSize = 0;
    for (int j = 0; j < count; ++j) {
        SetFileExtension(j);
        sLocFile f((char *)&name, kFileRead, 0);
        int sz = f.Size();
        if (sz > maxStringSize)
            maxStringSize = sz;
    }
    // Split ms out so GetMemorySys() is called before maxStringSize (a field) is loaded/pushed.
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    stringsBuffer = ms->GetMemoryHigh(maxStringSize, "Localisation strings buffer");

    // Load file 0's table into the buffer, then allocate the order table from its record count.
    SetFileExtension(0);
    sLocFile f((char *)&name, kFileRead, 0);
    int iStack;
    f.Read(&iStack, 4, 1);
    iStack = iStack * 4 + 8;
    f.Read(stringsBuffer, iStack + 4, 1);
    f.CloseFile();
    int m = *(int *)((char *)stringsBuffer + iStack);
    orderTable = cMemorySystem::GetMemorySys()->GetMemoryHigh(m * 8, "Localisation strings order lookup");
}

// LoadLocalisationFile(int idx, void* data, int stride)  (OG FUN_004b77b0, 0x004b77b0, 0x10f bytes;
// PS2 0x2e82a0). Load a localisation table into the string buffer: when data==0 read it from the
// idx-th language file, else copy (maxStringSize+3)/4 dwords from data. Then parse the header (count
// at buf[0], stringCount at buf[n+3]), fix up each string's packed offset entry, publish loadedData/
// stringsBase, and rebuild the order table.
void cLocalisationStringsManager::LoadLocalisationFile(int idx, void *data, int strideArg)
{
    stride = strideArg;   // subsequent reads use the field (this->stride), as the OG does
    if (data) {
        int *src = (int *)data;
        int *dst = (int *)stringsBuffer;
        int i = 0;
        while (i < (maxStringSize + 3) >> 2) {
            *dst = *src;
            ++i;
            ++src;
            ++dst;
        }
    } else {
        SetFileExtension(idx);
        sLocFile f((char *)&name, kFileRead, 0);
        int sz = f.Size();
        f.Read(stringsBuffer, sz, 1);
        f.CloseFile();
    }

    int *buf = (int *)stringsBuffer;
    int n = buf[0];
    int *p = buf + n + 3;
    stringCount = *p;
    ++p;
    loadedData = (char *)p;
    for (int i = 0; i < stringCount; ++i) {
        p = (int *)((char *)p + stride - 4);
        *p = *p - (stringCount - i) * stride;
        *p = *p + stride - 4;
        *p = *p >> 1;
        ++p;
    }
    stringsBase = (unsigned short *)p;
    SetUpOrderLookupTable();
}

// SetUpOrderLookupTable()  (OG FUN_004b7a60, 0x004b7a60, 0xf2 bytes; PS2 0x2e8600)
// Insertion-sort the loaded string keys into the order table: for each key (walking loadedData by
// stride), binary-search its sorted insert position among the [0,i) already-placed entries (inline
// strcmp), shift the tail up, and store {key, i}.
// NEAR-MATCH 97.6% skel / 100% CF under sp5 (cracked 60.6% -> 97.6% on the 2026-07-02 floor pass).
// Three source-shape keys: (1) bare head-controlled `while (pos < hi)` — the old `if(i>0) do..while`
// PEELED the first bsearch iteration with pos=0 folded in; (2) strcmp arg order is
// (table-key, search-key) — the s1 operand is the one the intrinsic walks in ESI (the old
// (key, table) order was also a LATENT SORT-DIRECTION INVERSION vs the OG and vs GetString's
// ascending lookup); (3) an EXPLICIT `if (pos >= hi) break;` at the body end makes the rotated
// latch collapse to the OG's `jge EXIT; jmp HEAD` (without it c2 emits `jl HEAD; jmp EXIT`).
// Sole residual = ONE ModRM byte: the `key += stride` field load is colored ESI (ours) vs EDX (OG);
// invariant under temp-local/operand-swap/increment-clause/interleave shapes and across
// sp5/base/rtm (pack drops to 96.5%). Documented 1-insn reg-coloring floor; no golden.
void cLocalisationStringsManager::SetUpOrderLookupTable()
{
    char *key = (char *)loadedData;
    for (int i = 0; i < stringCount; ++i) {
        int pos = 0;
        int hi = i;
        while (pos < hi) {
            int mid = ((hi - pos) >> 1) + pos;
            int cmp = strcmp(((sLocOrderEntry *)orderTable)[mid].key, key);
            if (cmp == 0) {
                pos = mid;
                break;
            }
            if (cmp < 0)
                pos = mid + 1;
            else
                hi = mid;
            if (pos >= hi)
                break;
        }
        for (int j = i - 1; j >= pos; --j)
            ((sLocOrderEntry *)orderTable)[j + 1] = ((sLocOrderEntry *)orderTable)[j];
        ((sLocOrderEntry *)orderTable)[pos].key = key;
        ((sLocOrderEntry *)orderTable)[pos].index = i;
        key += stride;
    }
}

// SetFileExtension(int extIdx)  (OG FUN_004b79c0, 0x004b79c0, 0xa0 bytes; PS2 0x2e8580)
// Point the base filename at the extIdx-th extension (a 4-byte entry in extArray). If `name` already
// has an extension, overwrite it in place (strcpy onto the existing extension pointer); otherwise
// format ".<ext>" into a scratch buffer and append it (strcat). strcpy/strcat inline; sprintf calls.
void cLocalisationStringsManager::SetFileExtension(int extIdx)
{
    char *ext = (char *)((sFileName &)name).GetFileExtension();
    if (ext) {
        strcpy(ext, extArray + extIdx * 4);
    } else {
        char local[12];
        sprintf(local, ".%s", extArray + extIdx * 4);
        strcat((char *)&name, local);
    }
}

// Destroy()  (OG FUN_004b7740, 0x004b7740, 0x69 bytes; PS2 0x2e8210)
// Release the three owned heap buffers (each via GetMemorySys()->FreeMemory, guarded on non-null)
// and clear the counts. Frees in order: order table, string buffer, extension array.
void cLocalisationStringsManager::Destroy()
{
    // Split `ms = GetMemorySys()` into its own statement so the object (GetMemorySys) is evaluated
    // before the argument is (re)loaded — matching the OG teardown eval-order (banked Build lesson).
    if (orderTable) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory(orderTable);
        orderTable = 0;
    }
    if (stringsBuffer) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory(stringsBuffer);
        stringsBuffer = 0;
    }
    if (extArray) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory(extArray);
        extArray = 0;
    }
    count = 0;
    stringCount = 0;
}
