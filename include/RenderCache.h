#ifndef LR2_RENDERCACHE_H
#define LR2_RENDERCACHE_H

#include "RenderEnums.h"

// [inferred] Record layout from PC cache Add methods (0x4bd770..0x4bd830).
struct sRenderCacheItem {
    eRenderType type;
    sRenderCacheItem *next;
    void *context;
    void *object;
};

// LR2.MAP names all four classes and their methods. PC has a leading vptr;
// PAL places it at the end. Three 0x28-byte objects occupy renderer+4..+0x7c.
struct cRenderCache {
    virtual void Add(eRenderType, void *, void *, int) = 0;
    virtual void Render() = 0;

    sRenderCacheItem **lookupTable; // +04
    sRenderCacheItem **orderTable;  // +08
    sRenderCacheItem *pool;         // +0c
    int field10;                   // +10, role not yet recovered
    int field14;                   // +14, sorting shift
    int capacity;                  // +18
    int tableSize;                 // +1c
    int count;                     // +20
    int groupCount;                // +24

    cRenderCache();                // PC 0x4abdb0, PAL 0x207480
    void Initialise(int, int, int, int); // PC 0x4bd5f0
    void Shutdown();                    // PC 0x4bd6d0
    void Clear();                       // PC 0x4bd710, PAL 0x2f6120
};

struct cSortedRenderCache : cRenderCache {
    virtual void Add(eRenderType, void *, void *, int); // PC 0x4bd770
    virtual void Render();                            // PC 0x4bd870
};

struct cGroupedRenderCache : cRenderCache {
    virtual void Add(eRenderType, void *, void *, int); // PC 0x4bd7c0
    virtual void Render();                            // PC 0x4bd8c0
};

struct cShadowRenderCache : cRenderCache {
    virtual void Add(eRenderType, void *, void *, int); // PC 0x4bd830
    virtual void Render();                            // PC 0x4bd900
};

typedef char RenderCacheSizeCheck[(sizeof(cRenderCache) == 0x28) ? 1 : -1];
typedef char RenderCacheItemSizeCheck[(sizeof(sRenderCacheItem) == 0x10) ? 1 : -1];

#endif
