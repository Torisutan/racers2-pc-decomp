// Memory.cpp — cMemorySystem engine heap allocator (PC reconstruction).
// PS2 oracle: Memory.cpp / class cMemorySystem.  Byte-match target.
// Reconstructed leaf-up; see include/memory.h for layout/anchors.

#include "MemorySystem.h"

// Engine error/log sink (OG FUN_004ab2a0, __cdecl). Declaration only — the call target
// and its string arg are masked in byte-matching.
extern void EngineError(const char *msg);
// The malloc-failure format is ONE pooled entry shared by BOTH callers (the OG pushes 0x00549af8 at
// 0x004a40b2 and again at 0x004a4132). Homed in src/data/StringConstants.cpp. Our text had a SPACE
// where the image has a COLON -- "Out of memory mallocing %d bytes" occurs 0 times in the whole
// image, "Out of memory mallocing:%d bytes" exactly once at 0x00549af8.
extern char g_oomMallocFmt549af8[];   // 0x00549af8

// CRT free (OG FUN_0051aca8, __cdecl) — used when the engine heap is shut down.
extern void crtFree(void *p);
extern void *crtMalloc(unsigned size);                    // OG FUN_0051ab6e (__cdecl CRT malloc)
extern void  EngineErrorf(const char *fmt, unsigned n);   // OG FUN_004ab3b0 (__cdecl, format+arg)
#include "Application.h"   // cApplication::GetApp() @0x0049a760 -- the canonical static getter

// cApplication::IsEditor() is virtual at vtable offset +0x14 (confirmed from the
// FUN_004a40d0/FUN_004a4050 call sites). Dispatched by that offset without modelling the
// full cApplication vtable. __fastcall passes `self` in ECX, matching __thiscall for a
// single-argument call (VC6 rejects the __thiscall keyword on a function-pointer typedef).
typedef int (__fastcall *tIsEditor)(void *self);

// Cached singleton pointer (OG DAT_00578ca0). File-scope, zero-initialized.
static cMemorySystem *pMemSys;

// Low-level aligned allocator, oracle name GetSystemMemory(unsigned int,unsigned int)
// (LR2.MAP:13549, compiland "Debug Helper.cpp") at 0x004e7b90, __cdecl (size, alignment).
// [declared-only] HERE: the definition lives in src/debug/DebugHandling.cpp, the TU this tree already
// uses for the 0x4e7bxx runtime-helper cluster (ShowFatalMessageBox 0x004e7b50 is rowed there, DONE).
// The previous local name alignedMalloc was repo-local; replaced by the attested oracle name.
extern void *GetSystemMemory(unsigned size, unsigned align);   // 0x004e7b90 [declared-only]
// Heap globals set by the ctor. DEFINED HERE as their single LR2.MAP owner: the oracle puts
// both in .sbss of Memory.cpp (gpHeapStart 0x003A279C, gHeapSize 0x003A27A0, 4 bytes each)
// and Memory.obj is this TU's OG compiland. .sbss is zero-initialised and the ctor below
// assigns both, so a plain zero-initialised definition is the OG shape -- not a stub.
void     *gpHeapStart;             // 0x00578c64  (PS2 .sbss 0x003A279C)
unsigned  gHeapSize;               // 0x00578c68  (PS2 .sbss 0x003A27A0)
// cApplication::memGetHeapSize() is virtual at vtable offset +0x4c on the GetApp() object.
typedef unsigned (__fastcall *tMemGetHeapSize)(void *self);

// cMemorySystem::cMemorySystem  (OG FUN_004a3f80, 0x004a3f80, 177 bytes)
// Allocate the engine heap (size from cApplication::memGetHeapSize, retrying smaller on
// failure), initialize the single free block, wire the free-list globals, then reserve and
// immediately free a (size-0x810) block to seed the low/high split.
cMemorySystem::cMemorySystem()
{
    field0c = 0;
    inFunction = 0;
    engineShutdown = 0;
    gpCurr = 0;

    void *app = cApplication::GetApp();
    unsigned size = (*(tMemGetHeapSize *)(*(char **)app + 0x4c))(app);
    heapStart = 0;
    void *mem;
    // NOTE: the OG keeps this retry loop FLAT (call/cmp/store/jnz-exit/sub/jmp-back); every
    // vendored toolchain PEELS the first iteration instead (~7 extra insns), identically for
    // for(;;)+break, while-with-call-condition, backward-goto, forward-goto-exit, and
    // field-condition shapes, across ALL 6 backends (incl. sp5fe-pack) — so the peel is in the
    // shared C1XX lowering / a sub-version canonicalization the OG's build didn't do.
    // Irreducible; everything else in the ctor byte-matches.
    for (;;) {
        mem = GetSystemMemory(size, 16);
        heapStart = mem;
        if (mem != 0)
            break;
        size -= 0x2000;
    }
    gpHeapStart = mem;
    gHeapSize = size;
    heapSize = size;
    field08 = (unsigned)heapStart;
    heapEnd = (char *)heapStart + size;
    blockCount = 1;
    InternalBlockInit((unsigned char *)heapStart, (unsigned char *)heapEnd, size);

    header *h = (header *)heapStart;
    gpHighHeaders = h;
    gpHeaders = h;
    gpCurr = h;
    h->link0 = 0;
    h->link1 = 0;
    freeSpace = h->size;

    void *reserved = InternalMalloc(size - 0x810, 1);
    if (reserved != 0) {
        InternalFree(reserved);
        cMemorySystem::MemorySystemOK = 1;
    }
}

// cMemorySystem::ReadAllMemory  (OG FUN_004a4530, 0x004a4530, 53 bytes)
// Debug memory-touch: walk the heap bounds via repeated inc/dec loops. Computes (dead)
// heapStart+heapSize and returns heapEnd-heapSize (== heapStart), twice; the caller discards the
// result. No memory side-effects. PS2 twin cMemorySystem::ReadAllMemory() @0x00200ca0 is an 8-byte
// EMPTY stub (body stripped on PS2) — identified by inventory (sole unaccounted cMemorySystem method)
// + caller passing the GetMemorySys() singleton, NOT by body-compare. TODO confirm intent.
//
// DEAD-CODE-ELIMINATION FLOOR (best CF 80%, skeleton ~44%, ours 18 vs OG 28 insns). The OG keeps a
// FIRST induction loop whose result (heapStart+heapSize) is immediately overwritten and never used —
// a dead loop the OG's C1XX kept but ALL 6 vendored backends strip via DCE, collapsing our body to a
// single loop. Same shared-lowering divergence class as this TU's ctor loop-peel and EnterFunction
// fused-compare floors. Cannot force VC6 to retain the dead register loop from clean C (a `volatile`
// x homes it to the stack; the OG keeps it in eax/edi). Down-counting do-while shape below reproduces
// the SECOND (returned) loop and the outer x2 correctly; the dead first loop is the irreducible gap.
int cMemorySystem::ReadAllMemory()
{
    unsigned n = heapSize;    // +0x10
    int r;
    unsigned i, j;
    int k;
    for (k = 0; k < 2; k++) {
        int x = (int)heapStart + 1;         // +0x00; dead
        if (n > 1) { i = n - 1; do { x++; } while (--i); }   // x = heapStart + n (unused)
        r = (int)heapEnd - 1;               // +0x04
        if (n > 1) { j = n - 1; do { r--; } while (--j); }   // r = heapEnd - n
    }
    return r;
}

// cMemorySystem::GetMemorySys  (OG FUN_004a3ed0, 0x004a3ed0, 65 bytes)
// Lazy singleton: cache the address of a function-local static instance (whose guarded
// construction the compiler emits) the first time through.
cMemorySystem *cMemorySystem::GetMemorySys()
{
    if (pMemSys == 0) {
        static cMemorySystem MemSys;   // guarded ctor + atexit dtor (compiler-generated)
        pMemSys = &MemSys;
    }
    return pMemSys;
}

// ::operator new  (OG FUN_004a4190, 0x004a4190, 23 bytes)
void *operator new(unsigned int size)
{
    return cMemorySystem::GetMemorySys()->GetMemoryHigh(size, "Memory for New");
}

// ::operator delete  (OG FUN_004a41b0, 0x004a41b0, 18 bytes)
void operator delete(void *ptr)
{
    cMemorySystem::GetMemorySys()->FreeMemory(ptr);
}

// cMemorySystem::FindBestBlock  (OG FUN_004a44f0, 0x004a44f0, 25 bytes)
// Walk the free list from *ppList via link1, return the first block whose size
// is >= want (unsigned), or null if the list ends first.  `this` is unused.
header *cMemorySystem::FindBestBlock(header **ppList, unsigned want)
{
    header *p = *ppList;
    do {
        if (p->size >= want)
            return p;
        p = p->link1;
    } while (p != 0);
    return p;   // null
}

// cMemorySystem::FindBestBlockHigh  (OG FUN_004a44c0, 0x004a44c0, 42 bytes)
// Walk the high free list from *ppList via link0 (header+0), wrapping back to
// gpHighHeaders at the end, until a block of size >= want is found or the walk
// returns to the starting node (full circle => null).  `this` unused.
//
// Byte-match under pack/8943 /O2 (17/17). NOTE: reference gpHighHeaders DIRECTLY in the wrap
// branch (no explicit `wrap` local) — that lets the compiler hoist it into esi with `want` in
// edx, matching the OG's register allocation. Forcing a `wrap` local reverses esi/edx.
header *cMemorySystem::FindBestBlockHigh(header **ppList, unsigned want)
{
    header *head = *ppList;
    header *p = head;
    do {
        if (p->size >= want)
            return p;
        p = p->link0;
        if (p == 0)
            p = gpHighHeaders;
    } while (p != head);
    return 0;
}

// cMemorySystem::InternalFixgpCurr  (OG FUN_004a4480, 0x004a4480, 57 bytes)
// Re-seat gpCurr onto a valid node of the address-ordered high free list. Walk from
// gpHighHeaders via link0; snap gpCurr to the node it falls at/after, or to the last
// node if it runs off the end.  void / no args; `this` unused.
//
// Snaps gpCurr onto the address-ordered high free list. Behaviorally exact.
// Near-miss under pack/8943 /O2: 22 vs 24 insns (~70%). pack MERGES the two advance-branches
// and shares the return tail; the OG keeps them separate (an extra jmp + duplicated ret block)
// and tests `eax` where pack tests `ecx`. Tried do-while / for(;;) / inline-link0 / goto-CFG —
// pack always over-merges the branches. A code-generator layout choice not controllable from C.
void cMemorySystem::InternalFixgpCurr()
{
    header *node = gpHighHeaders;
    header *cur  = gpCurr;
    header *prev;
    do {
        header *next = node->link0;
        if (next != 0) {
            if (cur >= node && cur < next) {
                gpCurr = node;
                return;
            }
        } else {
            if (node >= cur) {
                gpCurr = node;
                return;
            }
        }
        prev = node;
        node = next;
    } while (node != 0);
    gpCurr = prev;
}

// cMemorySystem::InternalBlockInit  (OG FUN_004a4510, 0x004a4510, 30 bytes)
// Initialize a free block header: set its size (in 16-byte units) and null both links.
// `end` (second arg) and `this` are unused.
void cMemorySystem::InternalBlockInit(unsigned char *blk, unsigned char * /*end*/, unsigned int n)
{
    header *h = (header *)blk;
    h->size  = n >> 4;
    h->link0 = 0;
    h->link1 = 0;
}

// cMemorySystem::EnterFunction  (OG FUN_004a3f30, 0x004a3f30, 33 bytes)
// Re-entrancy guard: entering while already inside is a reentrancy bug -> log it, then
// mark inside.
//
// FUNCTIONAL-EQUIVALENCE FLOOR (single-instruction codegen divergence): 85.7%, ours 10
// insns vs OG 11. The OG materializes the guard load then compares (`mov eax,[esi+1c];
// cmp eax,1`); ALL 6 vendored backends (incl. sp5/8966 — the old "needs 8966" theory is
// disproven) fuse it to `cmp [esi+1c],1`. A local temp and a volatile read both fold back
// to the fused form; a 1-case `switch` DOES materialize the load but lowers the case test
// as `dec eax` (sub/dec switch chain), 90.9% — rejected as an implausible source shape.
// (The sibling ExitFunction byte-matches because its `== 0` test compiles to `mov;test`.)
void cMemorySystem::EnterFunction()
{
    if (inFunction == 1)
        EngineError("Thread overlap, make this wait till its ok");
    inFunction = 1;
}

// cMemorySystem::ExitFunction  (OG FUN_004a3f60, 0x004a3f60, 32 bytes)
// Re-entrancy guard: exiting while not inside is a mismatch -> log it, then mark outside.
void cMemorySystem::ExitFunction()
{
    if (inFunction == 0)
        EngineError("Exiting function without entering???");
    inFunction = 0;
}

// cMemorySystem::InternalMalloc  (OG FUN_004a41d0, 0x004a41d0, 375 bytes)
// Allocate `size` bytes from the low (high==0) or high (high!=0) free list. `n` is the
// block-unit count including the 16-byte header. FindBest{Block,BlockHigh} locates a fit;
// then either the whole block is unlinked (exact fit, leftover <= 1) or the block is split.
// Blocks are threaded on two lists via link0/link1 with heads gpHighHeaders / gpHeaders and
// a rolling cursor gpCurr. Returns the user pointer (block + 16).
void *cMemorySystem::InternalMalloc(unsigned size, unsigned high)
{
    unsigned n = ((size + 15) >> 4) + 1;

    header *block;
    if (high)
        block = FindBestBlockHigh(&gpCurr, n);
    else
        block = FindBestBlock(&gpHeaders, n);
    if (block == 0)
        return 0;

    size = block->size;                 // dead param reused as the block-size cache (homes in its arg slot)
    unsigned leftover = size - n;
    if (leftover <= 1) {
        // Exact fit: take the whole block out of both lists.
        if (high) {
            header *nx = gpCurr->link0;
            gpCurr = nx;
            if (nx == 0)
                gpCurr = gpHighHeaders;
        } else {
            InternalFixgpCurr();
        }
        if (block->link1 != 0)
            block->link1->link0 = block->link0;
        else
            gpHighHeaders = block->link0;
        if (block->link0 != 0)
            block->link0->link1 = block->link1;
        else
            gpHeaders = block->link1;
        block->link0 = 0;
        block->link1 = 0;
        if (block == gpCurr)
            InternalFixgpCurr();
        blockCount--;
        freeSpace -= size;
        return (char *)block + 16;
    }

    if (high) {
        // High split: carve the remainder at block+n and re-thread the lists to it;
        // the head (block) becomes the allocation.
        header *rem = (header *)((char *)block + n * 16);
        rem->size = block->size - n;
        rem->link0 = block->link0;
        rem->link1 = block->link1;
        block->size = n;
        block->link0 = 0;
        block->link1 = 0;
        if (rem->link1 != 0)
            rem->link1->link0 = rem;
        else
            gpHighHeaders = rem;
        if (rem->link0 != 0)
            rem->link0->link1 = rem;
        else
            gpHeaders = rem;
        gpCurr = rem;
        header *nx = rem->link0;
        gpCurr = nx;
        if (nx == 0)
            gpCurr = gpHighHeaders;
        freeSpace -= n;
        return (char *)block + 16;
    } else {
        // Low split: shrink the block to the remainder; carve the tail as the allocation.
        block->size = leftover;
        header *tail = (header *)((char *)block + leftover * 16);
        tail->size = n;
        tail->link0 = 0;
        tail->link1 = 0;
        freeSpace -= n;
        return (char *)tail + 16;
    }
}

// cMemorySystem::FreeMemory  (OG FUN_004a4150, 0x004a4150, 57 bytes)
// Free-side wrapper: if the engine heap is shut down, hand the pointer to the CRT;
// otherwise guard the free with Enter/ExitFunction around InternalFree.
void cMemorySystem::FreeMemory(void *ptr)
{
    if (engineShutdown) {
        crtFree(ptr);
        return;
    }
    EnterFunction();
    InternalFree(ptr);
    ExitFunction();
}

// cMemorySystem::SetEngineShutDown  (OG FUN_004a4040, 0x004a4040, 8 bytes)
// Called from ShutdownEngineCore (0x004f6367). Sets the field0c flag.
// TODO: confirm the PS2 name and how field0c (+0x0c) relates to the CRT-fallback flag
// engineShutdown (+0x20) checked by the alloc/free wrappers.
void cMemorySystem::SetEngineShutDown()
{
    field0c = 1;
}

// cMemorySystem::GetMemory  (OG FUN_004a40d0, 0x004a40d0, 126 bytes)
// Public low-heap allocate: CRT malloc if shut down; otherwise guard InternalMalloc(_,0)
// with Enter/ExitFunction and, on failure, emit diagnostics (an extra line in the editor).
// `name` is unused (kept for the ABI / RET 8).
void *cMemorySystem::GetMemory(unsigned size, char *name)
{
    if (engineShutdown)
        return crtMalloc(size);
    EnterFunction();
    unsigned aligned = (size + 15) & ~15u;
    void *p = InternalMalloc(aligned, 0);
    void *app = cApplication::GetApp();
    if ((*(tIsEditor *)(*(char **)app + 0x14))(app)) {   // IsEditor
        if (p != 0) goto done;
        EngineError("Out of memory");
    } else {
        if (p != 0) goto done;
    }
    EngineErrorf(g_oomMallocFmt549af8, aligned);
done:
    ExitFunction();
    return p;
}

// cMemorySystem::InternalFree  (OG FUN_004a4350, 0x004a4350, 301 bytes)
// Return a block (ptr-0x10) to the address-ordered doubly-linked free list (link0=next,
// link1=prev, head gpHighHeaders/gpHeaders) and coalesce with an adjacent predecessor
// (`node`) and/or successor (`next`). Blocks are sized in 16-byte units at header+8.
void cMemorySystem::InternalFree(void *ptr)
{
    unsigned blkSize = ((unsigned *)ptr)[-2];   // *(ptr - 8) == block->size
    header *block = (header *)((char *)ptr - 0x10);

    // Find the insertion point: walk while `next` is at/below `block` in address order.
    header  *node = gpHighHeaders;
    header  *next = node->link0;
    header **pp   = &gpHighHeaders;
    freeSpace += blkSize;                        // OG interleaves this update after the head load
    while (block >= next && next != 0) {
        pp   = (header **)node;
        node = node->link0;
        next = node->link0;
    }

    if (block <= node) {
        block->link0 = node;
        block->link1 = node->link1;
        *pp = block;
        node->link1 = block;
    } else {
        block->link1 = node;
        block->link0 = next;
        node->link0 = block;
        if (next != 0)
            next->link1 = block;
        else
            gpHeaders = block;
    }
    blockCount++;

    header *nodeEnd  = (header *)((char *)node  + node->size  * 16);
    header *blockEnd = (header *)((char *)block + block->size * 16);
    if (nodeEnd == block) {
        // Predecessor `node` is adjacent before `block`: merge block into node.
        if (blockEnd == next) {
            // ...and `next` is adjacent too: triple merge node+block+next.
            node->link0 = next->link0;
            if (next->link0 != 0)
                next->link0->link1 = node;
            node->size = node->size + block->size + next->size;
            blockCount -= 2;
        } else {
            node->link0 = block->link0;
            if (block->link0 != 0)
                block->link0->link1 = node;
            node->size = node->size + block->size;
            blockCount -= 1;
        }
        if (node->link0 == 0) {
            gpHeaders = node;
            InternalFixgpCurr();
            return;
        }
    } else {
        if (blockEnd == next) {
            // Successor `next` adjacent after `block`: merge next into block.
            block->link0 = next->link0;
            if (next->link0 != 0)
                next->link0->link1 = block;
            else
                gpHeaders = block;
            block->size = block->size + next->size;
            blockCount -= 1;
        } else if (blockEnd == node) {
            block->link0 = node->link0;
            if (node->link0 != 0)
                node->link0->link1 = block;
            else
                gpHeaders = block;
            block->size = block->size + node->size;
            blockCount -= 1;
        }
    }
    InternalFixgpCurr();
}

// cMemorySystem::GetMemoryHigh  (OG FUN_004a4050, 0x004a4050, 126 bytes)
// Mirror of GetMemory but allocates from the high heap: InternalMalloc(aligned, 1).
void *cMemorySystem::GetMemoryHigh(unsigned size, char *name)
{
    if (engineShutdown)
        return crtMalloc(size);
    EnterFunction();
    unsigned aligned = (size + 15) & ~15u;
    void *p = InternalMalloc(aligned, 1);
    void *app = cApplication::GetApp();
    if ((*(tIsEditor *)(*(char **)app + 0x14))(app)) {   // IsEditor
        if (p != 0) goto done;
        EngineError("Out of memory");
    } else {
        if (p != 0) goto done;
    }
    EngineErrorf(g_oomMallocFmt549af8, aligned);
done:
    ExitFunction();
    return p;
}
