#ifndef LR2_RENDERSETUPCACHE_H
#define LR2_RENDERSETUPCACHE_H

#include <d3d8.h>

// PC-only DX8 cache. Names inferred; layouts from 0x4e24c0/4e27c0/4e5eb0.
struct cRenderGroup;

// One DX8 state command as stored in the static tables (0x10 bytes). [names inferred]
struct sStateCmd {
    int type;    // +0x00 0 = render state, 1 = texture-stage state
    int state;   // +0x04 D3DRS_* / D3DTSS_*
    int value;   // +0x08
    int stage;   // +0x0c texture stage (type 1 only)
    void SetStageState(int state, int value, int stage);   // 0x004e4e80
    void SetRenderState(int state, int value);              // 0x004e4e60
};

// A command copied into the cache's node pool and linked into a stage's list (0x14 bytes).
struct sStateNode {
    sStateCmd   cmd;     // +0x00
    sStateNode *next;    // +0x10
};

// One stage of a setup (0x30 bytes): a declaration slot row, the command list and bookkeeping.
struct sRenderSetupStage {
    int         m_decl[8];   // +0x00 slot values, 0xffffffff = unused (Alloc pre-fills)
    sStateNode *m_cmds;      // +0x20 command list head (prepend order)
    int         m_24;        // +0x24 [role unknown]
    int         m_maxDecl;   // +0x28 highest m_decl index in use
    int         m_2c;        // +0x2c Alloc sets 1; some setups clear it on stage 1/2 [role unknown]
    void Push(sStateNode *node);                                         // 0x004e5ea0
    void AddStageState(sStateNode *node, int stage, int state, int value); // 0x004e5e70
    void SetDecl(int val, int idx);                                      // 0x004e4ea0
};

// One cached setup (0xc4 bytes): four stages and how many of them are used.
struct sRenderSetup {
    sRenderSetupStage m_stages[4];   // +0x00
    int               m_numStages;   // +0xc0 (ProcessAndRenderGeometry loops this many passes)
    sRenderSetup();                  // PC 0x004abeb0 [inferred type name]
};

// PC-only map capabilities, filled by Initialise and read by map selection.
// [inferred names] 0x4e1c30 walks priorities at stride 8; 0x4e1dd0 checks
// colour/alpha operations at stride 0x1c.
struct sMapCapability {
    int available;
    unsigned int priority;
};

struct sMapTextureStage {
    D3DTEXTUREOP colourOp;
    DWORD colourArg1, colourArg2;
    D3DTEXTUREOP alphaOp;
    DWORD alphaArg1, alphaArg2;
    int flags;
};

// The cache, embedded in cPS2Renderer at +0x25148.
struct cRenderSetupCache {
    sRenderSetup m_setups[32];      // +0x0000
    sStateNode   m_nodes[256];      // +0x1880
    signed char  m_setupOf[0x800];  // +0x2c80 setup index per map-type mask, -1 = rejected
    int          m_numSetups;       // +0x3480
    int          m_numNodes;        // +0x3484
    int          m_savedSetups;     // +0x3488 snapshot taken by Alloc, restored by Submit on rejection
    int          m_savedNodes;      // +0x348c
    sMapCapability m_mapCapabilities[10]; // +0x3490
    sMapTextureStage m_mapStages[10];     // +0x34e0

    int IsTextureOperationAvailable(D3DTEXTUREOP op); // PC 0x004e1c80 [inferred]
    void Initialise(); // PC 0x004e1960 [inferred]
    int AreMapOperationsAvailable(int mapType); // PC 0x004e1dd0 [inferred]
    unsigned int RemoveHighestPriorityMap(unsigned int mapTypes); // PC 0x004e1c30 [inferred]
    sRenderSetup *Lookup(int mapTypes);                                       // 0x004e24c0
    sRenderSetup *Alloc(int mapTypes);                                        // 0x004e27c0
    void AttachTable(sRenderSetup *s, int stage, sStateCmd *tbl, int n);      // 0x004e5eb0
    int  Submit(sRenderSetup *s, cRenderGroup *rg, int flag);                 // 0x004e5f30
    int  BuildRenderSetup(cRenderGroup *rg, int param_3);                     // 0x004e2850
};

// Known extent from the map-stage array. Further cache fields remain unmodelled.
typedef char RenderSetupCacheSizeCheck[(sizeof(cRenderSetupCache) == 0x35f8) ? 1 : -1];

#endif
