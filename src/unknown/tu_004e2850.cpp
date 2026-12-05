// tu_004e2850.cpp -- the PC/DX8 RENDER-SETUP CACHE (OG 0x004e2160..0x004e6360 cluster).
//
// IDENTITY (03.12.2026, replaces the cUnk4e2850 placeholder):
//   * Sole driver: cPS2Renderer::CreateRenderSetup(cRenderGroup&) (PC 0x004e24f0, cRenderer vtable slot 32).
//     It does `lea edi,[ebp+0x25148]` and calls Lookup / BuildRenderSetup with ecx = edi, so the cache is a
//     SUB-OBJECT of the renderer at +0x25148. The renderer instance itself is gMDRenderer (0x0058b140, see
//     include/PS2Renderer.h).
//   * The PS2 twin cPS2Renderer::CreateRenderSetup (0x00227530) is an 8-byte STUB: the whole cache is
//     PC-only, so no type or method here has an oracle name. Every name below is [inferred] from behaviour.
//   * The cache KEY is the render group's cTextureBlends::m_mapTypes bit mask (cRenderGroup +0x14).
//   * The static tables are DX8 STATE-COMMAND lists: type 1 = texture-stage state {state, value, stage}
//     (1 COLOROP .. 6 ALPHAARG2, 0xb TEXCOORDINDEX, 0x12 MIPFILTER, 0x18 TEXTURETRANSFORMFLAGS), type 0 =
//     render state {state, value} (0x3c TEXTUREFACTOR = -1, 0x8d/0x91 ...). D3DTSS/D3DRS numbering is the
//     DX8 SDK's; the per-entry meaning is read off those numbers, not attested by any LR2 symbol.
//
// BuildRenderSetup (OG 0x004e2850, 0x25a7 bytes): per map-type mask {0,1,2,3,0x11,0x200,0x201,0x205,0x241}
// fill the static command tables once (behind once-flag bits), allocate a setup, attach the tables to its
// stages and commit it through gMDRenderer.DrawCommitGeometry (Submit), rolling back on rejection.
//
// TABLE MODEL: the OG stores dword table entries + byte once-flags into a contiguous .bss region
// (~0x67bd00..0x67dc00). Modeled here as one file-scope int array `_lr2t` + the D/F/P/ACC macros -- this is
// still RAW (open item: model the tables as named sStateCmd arrays) and keeps BuildRenderSetup FLOOR-RAW.
//
// MATCH STATUS (BuildRenderSetup): FUNCTIONAL-EQUIVALENCE FLOOR (2026-07-07). Structurally + behaviorally
// exact (control-flow 98%; identical table stores, values, order, and callee sequence), but NOT
// byte-identical -- skeleton 39.7%. Floor class = global CONSTANT-HOISTING / register-coloring divergence,
// INVARIANT across all 5 VC6 backends: in the big fill blocks the OG hoists the constant set
// {0->esi,1->ebx,2->eax,3->edi,4->ecx,6->edx} and KEEPS `this` in ebp; every VC6 build spills `this` to free
// ebp for a constant, so every fill store re-colors and the frame differs.

#include "PS2Renderer.h"     // cPS2Renderer + gMDRenderer (0x0058b140)
#include "RenderGroup.h"     // cRenderGroup (the cache key lives in its cTextureBlends @+0x14)
#include "TextureBlends.h"   // cTextureBlend / cTextureBlends

typedef unsigned char u8;

extern int _lr2t[0x800];                 // config-table region, base = 0x67bd00
#define TBASE  0x67bd00
#define D(a)   (_lr2t[((a)-TBASE)>>2])                     // dword config entry (lvalue)
#define F(a)   (*((u8*)_lr2t + ((a)-TBASE)))               // byte once-flag (lvalue)
#define P(a)   ((sStateCmd*)((char*)_lr2t + ((a)-TBASE)))  // &config table base
#define RB(x)  ((const void*)(x))                          // registrar .rdata blob address
#define ACC(a) ((sStateCmd*)((char*)_lr2t + ((a)-TBASE)))  // walking 0x10-stride table entry

void Register(const void* blob);          // FUN_00519f5e  (__cdecl commit/register)

#include "RenderSetupCache.h"

// FUN_004e2730 -- cTextureBlend::operator=: member-wise 8-byte copy (dst = this in ecx, src at [esp+4], RET 4).
// Caller 0x004e2667 (cPS2Renderer::CreateRenderSetup, via cTextureBlends::RemoveMapType's inlined shift).
cTextureBlend &cTextureBlend::operator=(const cTextureBlend &o)
{
    m_mapType = o.m_mapType;
    m_state = o.m_state;
    return *this;
}

// FUN_004e2490 -- force D3DTSS_MIPFILTER (0x12) to 1 (D3DTEXF_POINT) on every texture-stage command of a
// stage's list. __fastcall(stage in ecx, used once then ecx reused for the hoisted const 1); RET 0.
// [name kept: label-neutral placeholder; behaviour per the DX8 state numbers]
void __fastcall PassForceState12(sRenderSetupStage *stage)
{
    for (sStateNode *n = stage->m_cmds; n != 0; n = n->next)
        if (n->cmd.type == 1 && n->cmd.state == 0x12)
            n->cmd.value = 1;
}

// FUN_004e4e60 -- sStateCmd::SetRenderState: {type=0, state, value}. Store order type-first.
void sStateCmd::SetRenderState(int s, int v) { type = 0; state = s; value = v; }

// FUN_004e4e80 -- sStateCmd::SetStageState: {type=1, state, value, stage}. OG store order is state(+4) first,
// THEN type=1(+0), then value(+8), stage(+0xc).
void sStateCmd::SetStageState(int s, int v, int st) { state = s; type = 1; value = v; stage = st; }

// FUN_004e24c0 -- cRenderSetupCache::Lookup(mapTypes): the cached setup for a map-type mask, or 0 when the
// slot is -1. __thiscall, RET 4. (The old model had `this` and the argument swapped: CreateRenderSetup passes
// ecx = renderer+0x25148 and pushes the render group's mask.)
sRenderSetup *cRenderSetupCache::Lookup(int mapTypes)
{
    signed char slot = m_setupOf[mapTypes];
    if (slot != -1)
        return &m_setups[slot];
    return 0;
}

// FUN_004e5ea0 -- prepend `node` to the stage's command list. __thiscall.
void sRenderSetupStage::Push(sStateNode *node)
{
    node->next = m_cmds;
    m_cmds = node;
}

// FUN_004e5e70 -- sRenderSetupStage::AddStageState(node, stage, state, value): fill `node` as a texture-stage
// state command and prepend it (this = the stage, passed through untouched). RET 0x10.
void sRenderSetupStage::AddStageState(sStateNode *node, int stage, int state, int value)
{
    node->cmd.state = state;
    node->cmd.stage = stage;
    node->cmd.type = 1;
    node->cmd.value = value;
    Push(node);
}

// FUN_004e5f30 -- cRenderSetupCache::Submit(s, rg, flag): hand the built setup to the renderer; on rejection
// (0) roll the pools back to Alloc's snapshot, mark the mask's slot -1 and return 0; else 1. __thiscall.
int cRenderSetupCache::Submit(sRenderSetup *s, cRenderGroup *rg, int flag)
{
    if (gMDRenderer.DrawCommitGeometry(s, rg, flag) == 0) {
        m_numSetups = m_savedSetups;
        m_numNodes = m_savedNodes;
        m_setupOf[rg->m_textureBlends.m_mapTypes] = -1;
        return 0;
    }
    return 1;
}

// FUN_004e5eb0 -- cRenderSetupCache::AttachTable(s, stage, tbl, n): copy n table commands into fresh pool
// nodes and prepend each onto stage `stage` of s.
void cRenderSetupCache::AttachTable(sRenderSetup *s, int stage, sStateCmd *tbl, int n)
{
    sRenderSetupStage *st = &s->m_stages[stage];
    if (n > 0) {
        do {
            m_nodes[m_numNodes].cmd = *tbl;
            int c2 = m_numNodes;
            m_numNodes = c2 + 1;
            st->Push(&m_nodes[c2]);
            tbl++;
            n--;
        } while (n != 0);
    }
}

extern "C" void *memset(void *, int, unsigned int);   // CRT (rep stosd)

// FUN_004e27c0 -- cRenderSetupCache::Alloc(mapTypes): claim the next setup, record its index for the mask,
// pre-fill its 4 stages ({8 x -1} decl row, m_cmds=0, m_maxDecl=0, m_2c=1) and m_numStages=0, snapshot the
// pool counters, bump the setup counter and return the setup.
sRenderSetup *cRenderSetupCache::Alloc(int mapTypes)
{
    m_setupOf[mapTypes] = (signed char)m_numSetups;
    int c = m_numSetups;
    sRenderSetup *s = &m_setups[c];
    s->m_numStages = 0;
    sRenderSetupStage *st = s->m_stages;
    int i = 4;
    do {
        st->m_cmds = 0;
        st->m_2c = 1;
        st->m_maxDecl = 0;
        memset(st->m_decl, 0xff, sizeof(st->m_decl));
        st++;
        i--;
    } while (i != 0);
    int cc = m_numSetups;
    int cc2 = m_numNodes;
    m_savedSetups = cc;
    m_savedNodes = cc2;
    m_numSetups = cc + 1;
    return &m_setups[cc];
}

// FUN_004e2750 -- cTextureBlends::RemoveMapType(v): find the stage whose m_mapType==v, shift the rest down
// over it (reloading m_count each iter), decrement m_count, then clear bit (1<<v) of m_mapTypes.
// __thiscall this=eax(preserved; ecx holds v then cl for the shift), v=[esp+4], RET 4.
void cTextureBlends::RemoveMapType(unsigned v)
{
    short n = m_count;
    for (short i = 0; i < n; i++) {
        if (m_blends[i].m_mapType == (int)v) {
            while (i < m_count - 1) {
                m_blends[i].m_mapType = m_blends[i + 1].m_mapType;
                m_blends[i].m_state = m_blends[i + 1].m_state;
                i++;
            }
            m_count--;
            break;
        }
    }
    m_mapTypes &= ~(1u << v);
}

// FUN_004e4ea0 -- sRenderSetupStage::SetDecl(val, idx): write val to decl slot idx and bump m_maxDecl.
void sRenderSetupStage::SetDecl(int val, int idx)
{
    m_decl[idx] = val;
    if (m_maxDecl < idx)
        m_maxDecl = idx;
}

// FUN_004e2850 -- see the file header.
int cRenderSetupCache::BuildRenderSetup(cRenderGroup *param_2, int param_3)
{
  int iVar1, iVar4, iVar5, uVar2;
  sRenderSetup *puVar3;
  sRenderSetup *rec;
  sStateNode *node;
  iVar1 = param_2->m_textureBlends.m_mapTypes;
  switch (iVar1) {
  case 0:
        rec = Alloc(0);
        rec->m_numStages = 1;
        iVar1 = m_numNodes;
        m_numNodes = iVar1 + 1;
        rec->m_stages[0].AddStageState(&m_nodes[iVar1],0,1,1);
        return 1;
      case 1:
        if ((F(0x67cee0) & 1) == 0) {
          F(0x67cee0) = F(0x67cee0) | 1;
          D(0x67ca78) = 1;
          D(0x67ca7c) = 1;
          D(0x67ca80) = 4;
          D(0x67ca84) = 0;
          D(0x67ca88) = 1;
          D(0x67ca8c) = 2;
          D(0x67ca90) = 2;
          D(0x67ca94) = 0;
          D(0x67ca98) = 1;
          D(0x67ca9c) = 3;
          D(0x67caa0) = 0;
          D(0x67caa4) = 0;
          D(0x67caa8) = 1;
          D(0x67caac) = 4;
          D(0x67cab0) = 4;
          D(0x67cab4) = 0;
          D(0x67cab8) = 1;
          D(0x67cabc) = 5;
          D(0x67cac0) = 2;
          D(0x67cac4) = 0;
          D(0x67cac8) = 1;
          D(0x67cacc) = 6;
          D(0x67cad0) = 0;
          D(0x67cad4) = 0;
          D(0x67cad8) = 1;
          D(0x67cadc) = 0x12;
          D(0x67cae0) = 2;
          D(0x67cae4) = 0;
          D(0x67cae8) = 1;
          D(0x67caec) = 1;
          D(0x67caf0) = 1;
          D(0x67caf4) = 1;
          D(0x67caf8) = 1;
          D(0x67cafc) = 4;
          D(0x67cb00) = 1;
          D(0x67cb04) = 1;
          Register(RB(0x4e4fc0));
        }
        puVar3 = Alloc(param_2->m_textureBlends.m_mapTypes);
        puVar3->m_numStages = 1;
        AttachTable(puVar3,0,P(0x67ca78),9);
        puVar3->m_stages[0].m_decl[0] = 0;
        if (puVar3->m_stages[0].m_maxDecl < 0) {
          puVar3->m_stages[0].m_maxDecl = 0;
        }
        uVar2 = Submit(puVar3,param_2,1);
        return uVar2;
      case 2:
        if ((F(0x67cee0) & 2) == 0) {
          F(0x67cee0) = F(0x67cee0) | 2;
          D(0x67cd10) = 1;
          D(0x67cd14) = 1;
          D(0x67cd18) = 4;
          D(0x67cd1c) = 0;
          D(0x67cd20) = 1;
          D(0x67cd24) = 2;
          D(0x67cd28) = 2;
          D(0x67cd2c) = 0;
          D(0x67cd30) = 1;
          D(0x67cd34) = 3;
          D(0x67cd38) = 0;
          D(0x67cd3c) = 0;
          D(0x67cd40) = 1;
          D(0x67cd44) = 4;
          D(0x67cd48) = 4;
          D(0x67cd4c) = 0;
          D(0x67cd50) = 1;
          D(0x67cd54) = 5;
          D(0x67cd58) = 2;
          D(0x67cd5c) = 0;
          D(0x67cd60) = 1;
          D(0x67cd64) = 6;
          D(0x67cd68) = 0;
          D(0x67cd6c) = 0;
          D(0x67cd70) = 1;
          D(0x67cd74) = 0x12;
          D(0x67cd78) = 2;
          D(0x67cd7c) = 0;
          D(0x67cd80) = 1;
          D(0x67cd84) = 0x18;
          D(0x67cd88) = 2;
          D(0x67cd8c) = 0;
          D(0x67cd90) = 1;
          D(0x67cd94) = 1;
          D(0x67cd98) = 1;
          D(0x67cd9c) = 1;
          D(0x67cda0) = 1;
          D(0x67cda4) = 4;
          D(0x67cda8) = 1;
          D(0x67cdac) = 1;
          Register(RB(0x4e4fb0));
        }
        if ((F(0x67cee0) & 4) == 0) {
          F(0x67cee0) = F(0x67cee0) | 4;
          D(0x67ca50) = 1;
          D(0x67ca54) = 0x18;
          D(0x67ca58) = 0;
          D(0x67ca5c) = 0;
          Register(RB(0x4e4fa0));
        }
        puVar3 = Alloc(param_2->m_textureBlends.m_mapTypes);
        puVar3->m_numStages = 2;
        AttachTable(puVar3,0,P(0x67cd10),10);
        AttachTable(puVar3,1,P(0x67ca50),1);
        puVar3->m_stages[0].m_decl[0] = 1;
        if (puVar3->m_stages[0].m_maxDecl < 0) {
          puVar3->m_stages[0].m_maxDecl = 0;
        }
        puVar3->m_stages[1].m_2c = 0;
        uVar2 = Submit(puVar3,param_2,1);
        return uVar2;
      case 3:
        if (param_3 == 1) {
          if ((F(0x67cee0) & 0x40) == 0) {
            F(0x67cee0) = F(0x67cee0) | 0x40;
            D(0x67c610) = 1;
            D(0x67c614) = 1;
            D(0x67c618) = 4;
            D(0x67c61c) = 0;
            D(0x67c620) = 1;
            D(0x67c624) = 2;
            D(0x67c628) = 2;
            D(0x67c62c) = 0;
            D(0x67c630) = 1;
            D(0x67c634) = 3;
            D(0x67c638) = 0;
            D(0x67c63c) = 0;
            D(0x67c640) = 1;
            D(0x67c644) = 4;
            D(0x67c648) = 4;
            D(0x67c64c) = 0;
            D(0x67c650) = 1;
            D(0x67c654) = 5;
            D(0x67c658) = 2;
            D(0x67c65c) = 0;
            D(0x67c660) = 1;
            D(0x67c664) = 6;
            D(0x67c668) = 0;
            D(0x67c66c) = 0;
            D(0x67c670) = 1;
            D(0x67c674) = 0x12;
            D(0x67c678) = 2;
            D(0x67c67c) = 0;
            D(0x67c680) = 1;
            D(0x67c684) = 1;
            D(0x67c688) = 7;
            D(0x67c68c) = 1;
            D(0x67c690) = 1;
            D(0x67c694) = 2;
            D(0x67c698) = 0;
            D(0x67c69c) = 1;
            D(0x67c6a0) = 1;
            D(0x67c6a4) = 3;
            D(0x67c6a8) = 0;
            D(0x67c6ac) = 1;
            D(0x67c6b0) = 1;
            D(0x67c6b4) = 4;
            D(0x67c6b8) = 7;
            D(0x67c6bc) = 1;
            D(0x67c6c0) = 1;
            D(0x67c6c4) = 5;
            D(0x67c6c8) = 0;
            D(0x67c6cc) = 1;
            D(0x67c6d0) = 1;
            D(0x67c6d4) = 6;
            D(0x67c6d8) = 0;
            D(0x67c6dc) = 1;
            D(0x67c6e0) = 1;
            D(0x67c6e4) = 0x12;
            D(0x67c6e8) = 2;
            D(0x67c6ec) = 1;
            D(0x67c6f0) = 1;
            D(0x67c6f4) = 0xb;
            D(0x67c6f8) = 2;
            D(0x67c6fc) = 2;
            D(0x67c700) = 1;
            D(0x67c704) = 1;
            D(0x67c708) = 4;
            D(0x67c70c) = 2;
            D(0x67c710) = 1;
            D(0x67c714) = 2;
            D(0x67c718) = 2;
            D(0x67c71c) = 2;
            D(0x67c720) = 1;
            D(0x67c724) = 3;
            D(0x67c728) = 2;
            D(0x67c72c) = 2;
            D(0x67c730) = 1;
            D(0x67c734) = 4;
            D(0x67c738) = 4;
            D(0x67c73c) = 2;
            D(0x67c740) = 1;
            D(0x67c744) = 5;
            D(0x67c748) = 2;
            D(0x67c74c) = 2;
            D(0x67c750) = 1;
            D(0x67c754) = 6;
            D(0x67c758) = 2;
            D(0x67c75c) = 2;
            D(0x67c760) = 1;
            D(0x67c764) = 0x12;
            D(0x67c768) = 2;
            D(0x67c76c) = 2;
            D(0x67c770) = 1;
            D(0x67c774) = 0xb;
            D(0x67c778) = 3;
            D(0x67c77c) = 3;
            D(0x67c780) = 1;
            D(0x67c784) = 1;
            D(0x67c788) = 2;
            D(0x67c78c) = 3;
            D(0x67c790) = 1;
            D(0x67c794) = 2;
            D(0x67c798) = 0;
            D(0x67c79c) = 3;
            D(0x67c7a0) = 1;
            D(0x67c7a4) = 3;
            D(0x67c7a8) = 0;
            D(0x67c7ac) = 3;
            D(0x67c7b0) = 1;
            D(0x67c7b4) = 4;
            D(0x67c7b8) = 2;
            D(0x67c7bc) = 3;
            D(0x67c7c0) = 1;
            D(0x67c7c4) = 5;
            D(0x67c7c8) = 0;
            D(0x67c7cc) = 3;
            D(0x67c7d0) = 1;
            D(0x67c7d4) = 6;
            D(0x67c7d8) = 0;
            D(0x67c7dc) = 3;
            D(0x67c7e0) = 1;
            D(0x67c7e4) = 0x12;
            D(0x67c7e8) = 2;
            D(0x67c7ec) = 3;
            D(0x67c7f0) = 1;
            D(0x67c7f4) = 0xb;
            D(0x67c7f8) = 4;
            D(0x67c7fc) = 4;
            D(0x67c800) = 1;
            D(0x67c804) = 1;
            D(0x67c808) = 4;
            D(0x67c80c) = 4;
            D(0x67c810) = 1;
            D(0x67c814) = 2;
            D(0x67c818) = 1;
            D(0x67c81c) = 4;
            D(0x67c820) = 1;
            D(0x67c824) = 3;
            D(0x67c828) = 0;
            D(0x67c82c) = 4;
            D(0x67c830) = 1;
            D(0x67c834) = 4;
            D(0x67c838) = 4;
            D(0x67c83c) = 4;
            D(0x67c840) = 1;
            D(0x67c844) = 5;
            D(0x67c848) = 1;
            D(0x67c84c) = 4;
            D(0x67c850) = 1;
            D(0x67c854) = 6;
            D(0x67c858) = 0;
            D(0x67c85c) = 4;
            D(0x67c860) = 1;
            D(0x67c864) = 0x12;
            D(0x67c868) = 2;
            D(0x67c86c) = 4;
            D(0x67c870) = 1;
            D(0x67c874) = 0xb;
            D(0x67c878) = 5;
            D(0x67c87c) = 5;
            D(0x67c8b4) = 4;
            D(0x67c908) = 4;
            D(0x67c934) = 4;
            D(0x67c938) = 4;
            D(0x67c9b4) = 4;
            D(0x67c880) = 1;
            D(0x67c884) = 1;
            D(0x67c888) = 7;
            D(0x67c88c) = 5;
            D(0x67c890) = 1;
            D(0x67c894) = 2;
            D(0x67c898) = 0x13;
            D(0x67c89c) = 5;
            D(0x67c8a0) = 1;
            D(0x67c8a4) = 3;
            D(0x67c8a8) = 3;
            D(0x67c8ac) = 5;
            D(0x67c8b0) = 1;
            D(0x67c8b8) = 7;
            D(0x67c8bc) = 5;
            D(0x67c8c0) = 1;
            D(0x67c8c4) = 5;
            D(0x67c8c8) = 0x13;
            D(0x67c8cc) = 5;
            D(0x67c8d0) = 1;
            D(0x67c8d4) = 6;
            D(0x67c8d8) = 3;
            D(0x67c8dc) = 5;
            D(0x67c8e0) = 1;
            D(0x67c8e4) = 0x12;
            D(0x67c8e8) = 2;
            D(0x67c8ec) = 5;
            D(0x67c8f0) = 1;
            D(0x67c8f4) = 0xb;
            D(0x67c8f8) = 6;
            D(0x67c8fc) = 6;
            D(0x67c900) = 1;
            D(0x67c904) = 1;
            D(0x67c90c) = 6;
            D(0x67c910) = 1;
            D(0x67c914) = 2;
            D(0x67c918) = 3;
            D(0x67c91c) = 6;
            D(0x67c920) = 1;
            D(0x67c924) = 3;
            D(0x67c928) = 3;
            D(0x67c92c) = 6;
            D(0x67c930) = 1;
            D(0x67c93c) = 6;
            D(0x67c940) = 1;
            D(0x67c944) = 5;
            D(0x67c948) = 3;
            D(0x67c94c) = 6;
            D(0x67c950) = 1;
            D(0x67c954) = 6;
            D(0x67c958) = 3;
            D(0x67c95c) = 6;
            D(0x67c960) = 1;
            D(0x67c964) = 0x12;
            D(0x67c968) = 2;
            D(0x67c96c) = 6;
            D(0x67c970) = 1;
            D(0x67c974) = 0xb;
            D(0x67c978) = 7;
            D(0x67c97c) = 7;
            D(0x67c980) = 1;
            D(0x67c984) = 1;
            D(0x67c988) = 2;
            D(0x67c98c) = 7;
            D(0x67c990) = 1;
            D(0x67c994) = 2;
            D(0x67c998) = 3;
            D(0x67c99c) = 7;
            D(0x67c9a0) = 1;
            D(0x67c9a4) = 3;
            D(0x67c9a8) = 3;
            D(0x67c9ac) = 7;
            D(0x67c9b0) = 1;
            D(0x67c9b8) = 2;
            D(0x67c9bc) = 7;
            D(0x67c9c0) = 1;
            D(0x67c9c4) = 5;
            D(0x67c9c8) = 3;
            D(0x67c9cc) = 7;
            D(0x67c9d0) = 1;
            D(0x67c9d4) = 6;
            D(0x67c9d8) = 3;
            D(0x67c9dc) = 7;
            D(0x67c9e0) = 1;
            D(0x67c9e4) = 0x12;
            D(0x67c9e8) = 2;
            D(0x67c9ec) = 7;
            D(0x67c9f0) = 1;
            D(0x67c9f4) = 0x18;
            D(0x67c9f8) = 2;
            D(0x67c9fc) = 1;
            D(0x67ca00) = 0;
            D(0x67ca04) = 0x3c;
            D(0x67ca08) = 0xffffffff;
            Register(RB(0x4e4f60));
          }
          if ((F(0x67cee0) & 0x80) == 0) {
            F(0x67cee0) = F(0x67cee0) | 0x80;
            D(0x67ca68) = 1;
            D(0x67ca6c) = 0x18;
            D(0x67ca70) = 0;
            D(0x67ca74) = 1;
            Register(RB(0x4e4f50));
          }
          puVar3 = Alloc(param_2->m_textureBlends.m_mapTypes);
          puVar3->m_numStages = 2;
          AttachTable(puVar3,0,P(0x67c610),0x40);
          AttachTable(puVar3,1,P(0x67ca68),1);
          puVar3->m_stages[0].m_decl[0] = 0;
          if (puVar3->m_stages[0].m_maxDecl < 0) {
            puVar3->m_stages[0].m_maxDecl = 0;
          }
          puVar3->m_stages[0].m_decl[1] = 1;
          if (puVar3->m_stages[0].m_maxDecl < 1) {
            puVar3->m_stages[0].m_maxDecl = 1;
          }
          puVar3->m_stages[1].m_2c = 0;
          return 1;
        }
        return 0;
  case 0x11:
      if (param_3 == 1) {
        if ((F(0x67cee0) & 0x20) == 0) {
          F(0x67cee0) = F(0x67cee0) | 0x20;
          D(0x67c120) = 1;
          D(0x67c124) = 1;
          D(0x67c128) = 4;
          D(0x67c12c) = 0;
          D(0x67c130) = 1;
          D(0x67c134) = 2;
          D(0x67c138) = 2;
          D(0x67c13c) = 0;
          D(0x67c140) = 1;
          D(0x67c144) = 3;
          D(0x67c148) = 0;
          D(0x67c14c) = 0;
          D(0x67c150) = 1;
          D(0x67c154) = 4;
          D(0x67c158) = 4;
          D(0x67c15c) = 0;
          D(0x67c160) = 1;
          D(0x67c164) = 5;
          D(0x67c168) = 2;
          D(0x67c16c) = 0;
          D(0x67c170) = 1;
          D(0x67c174) = 6;
          D(0x67c178) = 0;
          D(0x67c17c) = 0;
          D(0x67c180) = 1;
          D(0x67c184) = 0x12;
          D(0x67c188) = 2;
          D(0x67c18c) = 0;
          D(0x67c190) = 1;
          D(0x67c194) = 1;
          D(0x67c198) = 7;
          D(0x67c19c) = 1;
          D(0x67c1a0) = 1;
          D(0x67c1a4) = 2;
          D(0x67c1a8) = 0;
          D(0x67c1ac) = 1;
          D(0x67c1b0) = 1;
          D(0x67c1b4) = 3;
          D(0x67c1b8) = 0;
          D(0x67c1bc) = 1;
          D(0x67c1c0) = 1;
          D(0x67c1c4) = 4;
          D(0x67c1c8) = 7;
          D(0x67c1cc) = 1;
          D(0x67c1d0) = 1;
          D(0x67c1d4) = 5;
          D(0x67c1d8) = 0;
          D(0x67c1dc) = 1;
          D(0x67c1e0) = 1;
          D(0x67c1e4) = 6;
          D(0x67c1e8) = 0;
          D(0x67c1ec) = 1;
          D(0x67c1f0) = 1;
          D(0x67c1f4) = 0x12;
          D(0x67c1f8) = 2;
          D(0x67c1fc) = 1;
          D(0x67c200) = 1;
          D(0x67c204) = 0xb;
          D(0x67c208) = 2;
          D(0x67c20c) = 2;
          D(0x67c210) = 1;
          D(0x67c214) = 1;
          D(0x67c218) = 4;
          D(0x67c21c) = 2;
          D(0x67c220) = 1;
          D(0x67c224) = 2;
          D(0x67c228) = 2;
          D(0x67c22c) = 2;
          D(0x67c230) = 1;
          D(0x67c234) = 3;
          D(0x67c238) = 2;
          D(0x67c23c) = 2;
          D(0x67c240) = 1;
          D(0x67c244) = 4;
          D(0x67c248) = 4;
          D(0x67c24c) = 2;
          D(0x67c250) = 1;
          D(0x67c254) = 5;
          D(0x67c258) = 2;
          D(0x67c25c) = 2;
          D(0x67c260) = 1;
          D(0x67c264) = 6;
          D(0x67c268) = 2;
          D(0x67c26c) = 2;
          D(0x67c270) = 1;
          D(0x67c274) = 0x12;
          D(0x67c278) = 2;
          D(0x67c27c) = 2;
          D(0x67c280) = 1;
          D(0x67c284) = 0xb;
          D(0x67c288) = 3;
          D(0x67c28c) = 3;
          D(0x67c290) = 1;
          D(0x67c294) = 1;
          D(0x67c298) = 2;
          D(0x67c29c) = 3;
          D(0x67c2a0) = 1;
          D(0x67c2a4) = 2;
          D(0x67c2a8) = 0;
          D(0x67c2ac) = 3;
          D(0x67c2b0) = 1;
          D(0x67c2b4) = 3;
          D(0x67c2b8) = 0;
          D(0x67c2bc) = 3;
          D(0x67c2c0) = 1;
          D(0x67c2c4) = 4;
          D(0x67c2c8) = 2;
          D(0x67c2cc) = 3;
          D(0x67c2d0) = 1;
          D(0x67c2d4) = 5;
          D(0x67c2d8) = 0;
          D(0x67c2dc) = 3;
          D(0x67c2e0) = 1;
          D(0x67c2e4) = 6;
          D(0x67c2e8) = 0;
          D(0x67c2ec) = 3;
          D(0x67c2f0) = 1;
          D(0x67c2f4) = 0x12;
          D(0x67c2f8) = 2;
          D(0x67c2fc) = 3;
          D(0x67c300) = 1;
          D(0x67c304) = 0xb;
          D(0x67c308) = 4;
          D(0x67c30c) = 4;
          D(0x67c310) = 1;
          D(0x67c314) = 1;
          D(0x67c318) = 4;
          D(0x67c31c) = 4;
          D(0x67c320) = 1;
          D(0x67c324) = 2;
          D(0x67c328) = 1;
          D(0x67c32c) = 4;
          D(0x67c330) = 1;
          D(0x67c334) = 3;
          D(0x67c338) = 0;
          D(0x67c33c) = 4;
          D(0x67c340) = 1;
          D(0x67c344) = 4;
          D(0x67c348) = 4;
          D(0x67c34c) = 4;
          D(0x67c350) = 1;
          D(0x67c354) = 5;
          D(0x67c358) = 1;
          D(0x67c35c) = 4;
          D(0x67c360) = 1;
          D(0x67c364) = 6;
          D(0x67c368) = 0;
          D(0x67c36c) = 4;
          D(0x67c370) = 1;
          D(0x67c374) = 0x12;
          D(0x67c378) = 2;
          D(0x67c37c) = 4;
          D(0x67c380) = 1;
          D(0x67c384) = 0xb;
          D(0x67c388) = 5;
          D(0x67c3c4) = 4;
          D(0x67c418) = 4;
          D(0x67c444) = 4;
          D(0x67c448) = 4;
          D(0x67c4c4) = 4;
          D(0x67c38c) = 5;
          D(0x67c390) = 1;
          D(0x67c394) = 1;
          D(0x67c398) = 7;
          D(0x67c39c) = 5;
          D(0x67c3a0) = 1;
          D(0x67c3a4) = 2;
          D(0x67c3a8) = 0x13;
          D(0x67c3ac) = 5;
          D(0x67c3b0) = 1;
          D(0x67c3b4) = 3;
          D(0x67c3b8) = 3;
          D(0x67c3bc) = 5;
          D(0x67c3c0) = 1;
          D(0x67c3c8) = 7;
          D(0x67c3cc) = 5;
          D(0x67c3d0) = 1;
          D(0x67c3d4) = 5;
          D(0x67c3d8) = 0x13;
          D(0x67c3dc) = 5;
          D(0x67c3e0) = 1;
          D(0x67c3e4) = 6;
          D(0x67c3e8) = 3;
          D(0x67c3ec) = 5;
          D(0x67c3f0) = 1;
          D(0x67c3f4) = 0x12;
          D(0x67c3f8) = 2;
          D(0x67c3fc) = 5;
          D(0x67c400) = 1;
          D(0x67c404) = 0xb;
          D(0x67c408) = 6;
          D(0x67c40c) = 6;
          D(0x67c410) = 1;
          D(0x67c414) = 1;
          D(0x67c41c) = 6;
          D(0x67c420) = 1;
          D(0x67c424) = 2;
          D(0x67c428) = 3;
          D(0x67c42c) = 6;
          D(0x67c430) = 1;
          D(0x67c434) = 3;
          D(0x67c438) = 3;
          D(0x67c43c) = 6;
          D(0x67c440) = 1;
          D(0x67c44c) = 6;
          D(0x67c450) = 1;
          D(0x67c454) = 5;
          D(0x67c458) = 3;
          D(0x67c45c) = 6;
          D(0x67c460) = 1;
          D(0x67c464) = 6;
          D(0x67c468) = 3;
          D(0x67c46c) = 6;
          D(0x67c470) = 1;
          D(0x67c474) = 0x12;
          D(0x67c478) = 2;
          D(0x67c47c) = 6;
          D(0x67c480) = 1;
          D(0x67c484) = 0xb;
          D(0x67c488) = 7;
          D(0x67c48c) = 7;
          D(0x67c490) = 1;
          D(0x67c494) = 1;
          D(0x67c498) = 2;
          D(0x67c49c) = 7;
          D(0x67c4a0) = 1;
          D(0x67c4a4) = 2;
          D(0x67c4a8) = 3;
          D(0x67c4ac) = 7;
          D(0x67c4b0) = 1;
          D(0x67c4b4) = 3;
          D(0x67c4b8) = 3;
          D(0x67c4bc) = 7;
          D(0x67c4c0) = 1;
          D(0x67c4c8) = 2;
          D(0x67c4cc) = 7;
          D(0x67c4d0) = 1;
          D(0x67c4d4) = 5;
          D(0x67c4d8) = 3;
          D(0x67c4dc) = 7;
          D(0x67c4e0) = 1;
          D(0x67c4e4) = 6;
          D(0x67c4e8) = 3;
          D(0x67c4ec) = 7;
          D(0x67c4f0) = 1;
          D(0x67c4f4) = 0x12;
          D(0x67c4f8) = 2;
          D(0x67c4fc) = 7;
          D(0x67c500) = 0;
          D(0x67c504) = 0x3c;
          D(0x67c508) = 0xffffffff;
          Register(RB(0x4e4f70));
        }
        puVar3 = Alloc(param_2->m_textureBlends.m_mapTypes);
        puVar3->m_numStages = 1;
        AttachTable(puVar3,0,P(0x67c120),0x3f);
        puVar3->m_stages[0].m_decl[0] = 0;
        if (puVar3->m_stages[0].m_maxDecl < 0) {
          puVar3->m_stages[0].m_maxDecl = 0;
        }
        puVar3->m_stages[0].m_decl[1] = 4;
        if (0 < puVar3->m_stages[0].m_maxDecl) {
          return 1;
        }
        puVar3->m_stages[0].m_maxDecl = 1;
        return 1;
      }
      return 0;
  case 0x200:
    if ((F(0x67cee0) & 8) == 0) {
      F(0x67cee0) = F(0x67cee0) | 8;
      D(0x67c040) = 1;
      D(0x67c044) = 1;
      D(0x67c048) = 4;
      D(0x67c04c) = 0;
      D(0x67c050) = 1;
      D(0x67c054) = 2;
      D(0x67c058) = 2;
      D(0x67c05c) = 0;
      D(0x67c060) = 1;
      D(0x67c064) = 3;
      D(0x67c068) = 0;
      D(0x67c06c) = 0;
      D(0x67c070) = 1;
      D(0x67c074) = 4;
      D(0x67c078) = 4;
      D(0x67c07c) = 0;
      D(0x67c080) = 1;
      D(0x67c084) = 5;
      D(0x67c088) = 2;
      D(0x67c08c) = 0;
      D(0x67c090) = 1;
      D(0x67c094) = 6;
      D(0x67c098) = 0;
      D(0x67c09c) = 0;
      D(0x67c0a0) = 1;
      D(0x67c0a4) = 0x12;
      D(0x67c0a8) = 2;
      D(0x67c0ac) = 0;
      D(0x67c0b0) = 1;
      D(0x67c0b4) = 1;
      D(0x67c0b8) = 1;
      D(0x67c0bc) = 1;
      D(0x67c0c0) = 1;
      D(0x67c0c4) = 4;
      D(0x67c0c8) = 1;
      D(0x67c0cc) = 1;
      Register(RB(0x4e4f90));
    }
    if ((F(0x67cee0) & 0x10) == 0) {
      F(0x67cee0) = F(0x67cee0) | 0x10;
      D(0x67cd00) = 1;
      D(0x67cd04) = 0x18;
      D(0x67cd08) = 0;
      D(0x67cd0c) = 0;
      Register(RB(0x4e4f80));
    }
    puVar3 = Alloc(param_2->m_textureBlends.m_mapTypes);
    puVar3->m_numStages = 2;
    AttachTable(puVar3,0,P(0x67c040),9);
    AttachTable(puVar3,1,P(0x67cd00),1);
    puVar3->m_stages[0].m_decl[0] = 9;
    if (puVar3->m_stages[0].m_maxDecl < 0) {
      puVar3->m_stages[0].m_maxDecl = 0;
    }
    puVar3->m_stages[1].m_2c = 0;
    iVar4 = gMDRenderer.AreCubeTexturesAvailable();
    iVar1 = m_numNodes;
    if (iVar4 == 0) {
      m_numNodes = iVar1 + 1;
      uVar2 = 2;
      node = &m_nodes[iVar1];
    }
    else {
      m_numNodes = iVar1 + 1;
      uVar2 = 3;
      node = &m_nodes[iVar1];
    }
    puVar3->m_stages[0].AddStageState(node,0,0x18,uVar2);
    uVar2 = Submit(puVar3,param_2,1);
    return uVar2;
  case 0x201:
    if (param_3 != 1) {
      return 0;
    }
    if ((F(0x67c038) & 1) == 0) {
      F(0x67c038) = F(0x67c038) | 1;
      D(0x67d668) = 1;
      D(0x67d66c) = 1;
      D(0x67d670) = 4;
      D(0x67d674) = 0;
      D(0x67d678) = 1;
      D(0x67d67c) = 2;
      D(0x67d680) = 2;
      D(0x67d684) = 0;
      D(0x67d688) = 1;
      D(0x67d68c) = 3;
      D(0x67d690) = 0;
      D(0x67d694) = 0;
      D(0x67d698) = 1;
      D(0x67d69c) = 4;
      D(0x67d6a0) = 4;
      D(0x67d6a4) = 0;
      D(0x67d6a8) = 1;
      D(0x67d6ac) = 5;
      D(0x67d6b0) = 2;
      D(0x67d6b4) = 0;
      D(0x67d6b8) = 1;
      D(0x67d6bc) = 6;
      D(0x67d6c0) = 0;
      D(0x67d6c4) = 0;
      D(0x67d6c8) = 1;
      D(0x67d6cc) = 0x12;
      D(0x67d6d0) = 2;
      D(0x67d6d4) = 0;
      D(0x67d6d8) = 1;
      D(0x67d6dc) = 1;
      D(0x67d6e0) = 7;
      D(0x67d6e4) = 1;
      D(0x67d6e8) = 1;
      D(0x67d6ec) = 2;
      D(0x67d6f0) = 0;
      D(0x67d6f4) = 1;
      D(0x67d6f8) = 1;
      D(0x67d6fc) = 3;
      D(0x67d700) = 0;
      D(0x67d704) = 1;
      D(0x67d708) = 1;
      D(0x67d70c) = 4;
      D(0x67d710) = 7;
      D(0x67d714) = 1;
      D(0x67d718) = 1;
      D(0x67d71c) = 5;
      D(0x67d720) = 0;
      D(0x67d724) = 1;
      D(0x67d728) = 1;
      D(0x67d72c) = 6;
      D(0x67d730) = 0;
      D(0x67d734) = 1;
      D(0x67d738) = 1;
      D(0x67d73c) = 0x12;
      D(0x67d740) = 2;
      D(0x67d744) = 1;
      D(0x67d748) = 1;
      D(0x67d74c) = 0xb;
      D(0x67d750) = 2;
      D(0x67d754) = 2;
      D(0x67d758) = 1;
      D(0x67d75c) = 1;
      D(0x67d760) = 4;
      D(0x67d764) = 2;
      D(0x67d768) = 1;
      D(0x67d76c) = 2;
      D(0x67d770) = 2;
      D(0x67d774) = 2;
      D(0x67d778) = 1;
      D(0x67d77c) = 3;
      D(0x67d780) = 2;
      D(0x67d784) = 2;
      D(0x67d788) = 1;
      D(0x67d78c) = 4;
      D(0x67d790) = 4;
      D(0x67d794) = 2;
      D(0x67d798) = 1;
      D(0x67d79c) = 5;
      D(0x67d7a0) = 2;
      D(0x67d7a4) = 2;
      D(0x67d7a8) = 1;
      D(0x67d7ac) = 6;
      D(0x67d7b0) = 2;
      D(0x67d7b4) = 2;
      D(0x67d7b8) = 1;
      D(0x67d7bc) = 0x12;
      D(0x67d7c0) = 2;
      D(0x67d7c4) = 2;
      D(0x67d7c8) = 1;
      D(0x67d7cc) = 0xb;
      D(0x67d7d0) = 3;
      D(0x67d7d4) = 3;
      D(0x67d7d8) = 1;
      D(0x67d7dc) = 1;
      D(0x67d7e0) = 2;
      D(0x67d7e4) = 3;
      D(0x67d7e8) = 1;
      D(0x67d7ec) = 2;
      D(0x67d7f0) = 0;
      D(0x67d7f4) = 3;
      D(0x67d7f8) = 1;
      D(0x67d7fc) = 3;
      D(0x67d800) = 0;
      D(0x67d804) = 3;
      D(0x67d808) = 1;
      D(0x67d80c) = 4;
      D(0x67d810) = 2;
      D(0x67d814) = 3;
      D(0x67d818) = 1;
      D(0x67d81c) = 5;
      D(0x67d820) = 0;
      D(0x67d824) = 3;
      D(0x67d828) = 1;
      D(0x67d82c) = 6;
      D(0x67d830) = 0;
      D(0x67d834) = 3;
      D(0x67d838) = 1;
      D(0x67d83c) = 0x12;
      D(0x67d840) = 2;
      D(0x67d844) = 3;
      D(0x67d848) = 1;
      D(0x67d84c) = 0xb;
      D(0x67d850) = 4;
      D(0x67d854) = 4;
      D(0x67d858) = 1;
      D(0x67d85c) = 1;
      D(0x67d860) = 4;
      D(0x67d864) = 4;
      D(0x67d868) = 1;
      D(0x67d86c) = 2;
      D(0x67d870) = 1;
      D(0x67d874) = 4;
      D(0x67d878) = 1;
      D(0x67d87c) = 3;
      D(0x67d880) = 0;
      D(0x67d884) = 4;
      D(0x67d888) = 1;
      D(0x67d88c) = 4;
      D(0x67d890) = 4;
      D(0x67d894) = 4;
      D(0x67d898) = 1;
      D(0x67d89c) = 5;
      D(0x67d8a0) = 1;
      D(0x67d8a4) = 4;
      D(0x67d8a8) = 1;
      D(0x67d8ac) = 6;
      D(0x67d8b0) = 0;
      D(0x67d8b4) = 4;
      D(0x67d8b8) = 1;
      D(0x67d8bc) = 0x12;
      D(0x67d8c0) = 2;
      D(0x67d8c4) = 4;
      D(0x67d8c8) = 1;
      D(0x67d8cc) = 0xb;
      D(0x67d8d0) = 5;
      D(0x67d8d4) = 5;
      D(0x67d90c) = 4;
      D(0x67d960) = 4;
      D(0x67d98c) = 4;
      D(0x67d990) = 4;
      D(0x67da0c) = 4;
      D(0x67d8d8) = 1;
      D(0x67d8dc) = 1;
      D(0x67d8e0) = 7;
      D(0x67d8e4) = 5;
      D(0x67d8e8) = 1;
      D(0x67d8ec) = 2;
      D(0x67d8f0) = 0x13;
      D(0x67d8f4) = 5;
      D(0x67d8f8) = 1;
      D(0x67d8fc) = 3;
      D(0x67d900) = 3;
      D(0x67d904) = 5;
      D(0x67d908) = 1;
      D(0x67d910) = 7;
      D(0x67d914) = 5;
      D(0x67d918) = 1;
      D(0x67d91c) = 5;
      D(0x67d920) = 0x13;
      D(0x67d924) = 5;
      D(0x67d928) = 1;
      D(0x67d92c) = 6;
      D(0x67d930) = 3;
      D(0x67d934) = 5;
      D(0x67d938) = 1;
      D(0x67d93c) = 0x12;
      D(0x67d940) = 2;
      D(0x67d944) = 5;
      D(0x67d948) = 1;
      D(0x67d94c) = 0xb;
      D(0x67d950) = 6;
      D(0x67d954) = 6;
      D(0x67d958) = 1;
      D(0x67d95c) = 1;
      D(0x67d964) = 6;
      D(0x67d968) = 1;
      D(0x67d96c) = 2;
      D(0x67d970) = 3;
      D(0x67d974) = 6;
      D(0x67d978) = 1;
      D(0x67d97c) = 3;
      D(0x67d980) = 3;
      D(0x67d984) = 6;
      D(0x67d988) = 1;
      D(0x67d994) = 6;
      D(0x67d998) = 1;
      D(0x67d99c) = 5;
      D(0x67d9a0) = 3;
      D(0x67d9a4) = 6;
      D(0x67d9a8) = 1;
      D(0x67d9ac) = 6;
      D(0x67d9b0) = 3;
      D(0x67d9b4) = 6;
      D(0x67d9b8) = 1;
      D(0x67d9bc) = 0x12;
      D(0x67d9c0) = 2;
      D(0x67d9c4) = 6;
      D(0x67d9c8) = 1;
      D(0x67d9cc) = 0xb;
      D(0x67d9d0) = 7;
      D(0x67d9d4) = 7;
      D(0x67d9d8) = 1;
      D(0x67d9dc) = 1;
      D(0x67d9e0) = 2;
      D(0x67d9e4) = 7;
      D(0x67d9e8) = 1;
      D(0x67d9ec) = 2;
      D(0x67d9f0) = 3;
      D(0x67d9f4) = 7;
      D(0x67d9f8) = 1;
      D(0x67d9fc) = 3;
      D(0x67da00) = 3;
      D(0x67da04) = 7;
      D(0x67da08) = 1;
      D(0x67da10) = 2;
      D(0x67da14) = 7;
      D(0x67da18) = 1;
      D(0x67da1c) = 5;
      D(0x67da20) = 3;
      D(0x67da24) = 7;
      D(0x67da28) = 1;
      D(0x67da2c) = 6;
      D(0x67da30) = 3;
      D(0x67da34) = 7;
      D(0x67da38) = 1;
      D(0x67da3c) = 0x12;
      D(0x67da40) = 2;
      D(0x67da44) = 7;
      D(0x67da48) = 0;
      D(0x67da4c) = 0x3c;
      D(0x67da50) = 0xffffffff;
      Register(RB(0x4e4f40));
    }
    if ((F(0x67c038) & 2) == 0) {
      F(0x67c038) = F(0x67c038) | 2;
      D(0x67c600) = 1;
      D(0x67c604) = 0x18;
      D(0x67c608) = 0;
      D(0x67c60c) = 1;
      Register(RB(0x4e4f30));
    }
    puVar3 = Alloc(param_2->m_textureBlends.m_mapTypes);
    puVar3->m_numStages = 2;
    AttachTable(puVar3,0,P(0x67d668),0x3f);
    AttachTable(puVar3,1,P(0x67c600),1);
    puVar3->m_stages[0].m_decl[0] = 0;
    if (puVar3->m_stages[0].m_maxDecl < 0) {
      puVar3->m_stages[0].m_maxDecl = 0;
    }
    puVar3->m_stages[0].m_decl[1] = 9;
    if (puVar3->m_stages[0].m_maxDecl < 1) {
      puVar3->m_stages[0].m_maxDecl = 1;
    }
    puVar3->m_stages[1].m_2c = 0;
    iVar4 = gMDRenderer.AreCubeTexturesAvailable();
    iVar1 = m_numNodes;
    if (iVar4 == 0) {
      m_numNodes = iVar1 + 1;
      puVar3->m_stages[0].AddStageState(&m_nodes[iVar1],1,0x18,2);
      return 1;
    }
    node = &m_nodes[iVar1];
    break;
  case 0x241:
    iVar1 = gMDRenderer.IsMultiTextureAvailable();
    if (iVar1 == 1) {
      if ((F(0x67c038) & 4) == 0) {
        F(0x67c038) = F(0x67c038) | 4;
        D(0x67bd78) = 1;
        D(0x67bd7c) = 1;
        D(0x67bd80) = 4;
        D(0x67bd84) = 0;
        D(0x67bd88) = 1;
        D(0x67bd8c) = 2;
        D(0x67bd90) = 2;
        D(0x67bd94) = 0;
        D(0x67bd98) = 1;
        D(0x67bd9c) = 3;
        D(0x67bda0) = 0;
        D(0x67bda4) = 0;
        D(0x67bda8) = 1;
        D(0x67bdac) = 4;
        D(0x67bdb0) = 3;
        D(0x67bdb4) = 0;
        D(0x67bdb8) = 1;
        D(0x67bdbc) = 6;
        D(0x67bdc0) = 0;
        D(0x67bdc4) = 0;
        D(0x67bdc8) = 1;
        D(0x67bdcc) = 0x12;
        D(0x67bdd0) = 2;
        D(0x67bdd4) = 0;
        D(0x67bdd8) = 1;
        D(0x67bddc) = 1;
        D(0x67bde0) = 0x10;
        D(0x67bde4) = 1;
        D(0x67bde8) = 1;
        D(0x67bdec) = 2;
        D(0x67bdf0) = 2;
        D(0x67bdf4) = 1;
        D(0x67bdf8) = 1;
        D(0x67bdfc) = 3;
        D(0x67be00) = 1;
        D(0x67be04) = 1;
        D(0x67be08) = 1;
        D(0x67be0c) = 4;
        D(0x67be10) = 3;
        D(0x67be14) = 1;
        D(0x67be18) = 1;
        D(0x67be1c) = 6;
        D(0x67be20) = 3;
        D(0x67be24) = 1;
        D(0x67be28) = 1;
        D(0x67be2c) = 0x12;
        D(0x67be30) = 2;
        D(0x67be34) = 1;
        D(0x67be38) = 1;
        D(0x67be3c) = 1;
        D(0x67be40) = 1;
        D(0x67be44) = 2;
        D(0x67be48) = 1;
        D(0x67be4c) = 4;
        D(0x67be50) = 1;
        D(0x67be54) = 2;
        D(0x67be58) = 0;
        D(0x67be5c) = 0xf;
        D(0x67be60) = 0;
        D(0x67be68) = 0;
        D(0x67be6c) = 0x8d;
        D(0x67be70) = 1;
        D(0x67be78) = 0;
        D(0x67be7c) = 0x91;
        D(0x67be80) = 1;
        D(0x67be88) = 4;
        D(0x67be8c) = 0x3c;
        Register(RB(0x4e4f20));
      }
      if ((F(0x67c038) & 8) == 0) {
        F(0x67c038) = F(0x67c038) | 8;
        D(0x67c560) = 0;
        D(0x67c564) = 0x8d;
        D(0x67c568) = 0;
        D(0x67c570) = 0;
        D(0x67c574) = 0x91;
        D(0x67c578) = 0;
        D(0x67c580) = 1;
        D(0x67c584) = 0x18;
        D(0x67c588) = 0;
        D(0x67c58c) = 1;
        Register(RB(0x4e4f10));
      }
      puVar3 = Alloc(param_2->m_textureBlends.m_mapTypes);
      puVar3->m_numStages = 2;
      AttachTable(puVar3,0,P(0x67bd78),0x12);
      AttachTable(puVar3,1,P(0x67c560),3);
      puVar3->m_stages[0].m_decl[0] = 0;
      if (puVar3->m_stages[0].m_maxDecl < 0) {
        puVar3->m_stages[0].m_maxDecl = 0;
      }
      puVar3->m_stages[0].m_decl[1] = 9;
      if (puVar3->m_stages[0].m_maxDecl < 1) {
        puVar3->m_stages[0].m_maxDecl = 1;
      }
      puVar3->m_stages[1].m_2c = 0;
      iVar4 = gMDRenderer.AreCubeTexturesAvailable();
      iVar1 = m_numNodes;
      if (iVar4 == 0) {
        m_numNodes = iVar1 + 1;
        uVar2 = 2;
        node = &m_nodes[iVar1];
      }
      else {
        m_numNodes = iVar1 + 1;
        uVar2 = 3;
        node = &m_nodes[iVar1];
      }
      puVar3->m_stages[0].AddStageState(node,1,0x18,uVar2);
      iVar1 = Submit(puVar3,param_2,0);
      if (iVar1 == 1) {
        return 1;
      }
    }
    if ((F(0x67c038) & 0x10) == 0) {
      F(0x67c038) = F(0x67c038) | 0x10;
      D(0x67daa0) = 4;
      D(0x67dacc) = 4;
      D(0x67da98) = 1;
      D(0x67da9c) = 1;
      D(0x67daa4) = 0;
      D(0x67daa8) = 1;
      D(0x67daac) = 2;
      D(0x67dab0) = 2;
      D(0x67dab4) = 0;
      D(0x67dab8) = 1;
      D(0x67dabc) = 3;
      D(0x67dac0) = 0;
      D(0x67dac4) = 0;
      D(0x67dac8) = 1;
      D(0x67dad0) = 3;
      D(0x67dad4) = 0;
      ACC(0x67dad8)->SetStageState(6,3,0);
      ACC(0x67dae8)->SetStageState(0x12,2,0);
      ACC(0x67daf8)->SetStageState(1,1,1);
      ACC(0x67db08)->SetStageState(4,1,1);
      ACC(0x67db18)->SetRenderState(0xf,0);
      ACC(0x67db28)->SetRenderState(0x8d,1);
      ACC(0x67db38)->SetRenderState(0x91,1);
      D(0x67db48) = 5;
      D(0x67db4c) = 0x3c;
      Register(RB(0x4e4f00));
    }
    if ((F(0x67c038) & 0x20) == 0) {
      F(0x67c038) = F(0x67c038) | 0x20;
      ACC(0x67c0d0)->SetStageState(1,2,0);
      ACC(0x67c0e0)->SetRenderState(0x1b,1);
      ACC(0x67c0f0)->SetRenderState(0x13,5);
      ACC(0x67c100)->SetRenderState(0x14,6);
      D(0x67c110) = 6;
      D(0x67c114) = 0x3c;
      Register(RB(0x4e4ef0));
    }
    if ((F(0x67c038) & 0x40) == 0) {
      F(0x67c038) = F(0x67c038) | 0x40;
      ACC(0x67d228)->SetRenderState(0x8d,0);
      ACC(0x67d238)->SetRenderState(0x91,0);
      ACC(0x67d248)->SetStageState(0x18,0,0);
      Register(RB(0x4e4ee0));
    }
    puVar3 = Alloc(param_2->m_textureBlends.m_mapTypes);
    puVar3->m_numStages = 3;
    AttachTable(puVar3,0,P(0x67da98),0xc);
    AttachTable(puVar3,1,P(0x67c0d0),5);
    AttachTable(puVar3,2,P(0x67d228),3);
    puVar3->m_stages[0].SetDecl(0,0);
    puVar3->m_stages[1].SetDecl(9,0);
    puVar3->m_stages[2].m_2c = 0;
    iVar5 = gMDRenderer.AreCubeTexturesAvailable();
    iVar1 = m_numNodes;
    if (iVar5 == 0) {
      uVar2 = 2;
      m_numNodes = iVar1 + 1;
    }
    else {
      uVar2 = 3;
      m_numNodes = iVar1 + 1;
    }
    puVar3->m_stages[1].AddStageState(&m_nodes[iVar1],0,0x18,uVar2);
    uVar2 = Submit(puVar3,param_2,1);
    return uVar2;
  case 0x205:
    if (param_3 != 1) {
      return 0;
    }
    if ((F(0x67c038) & 0x80) == 0) {
      F(0x67c038) = F(0x67c038) | 0x80;
      ACC(0x67cf38)->SetStageState(1,4,0);
      ACC(0x67cf48)->SetStageState(2,2,0);
      ACC(0x67cf58)->SetStageState(3,0,0);
      ACC(0x67cf68)->SetStageState(4,4,0);
      ACC(0x67cf78)->SetStageState(5,2,0);
      ACC(0x67cf88)->SetStageState(6,0,0);
      ACC(0x67cf98)->SetStageState(0x12,2,0);
      ACC(0x67cfa8)->SetStageState(1,7,1);
      ACC(0x67cfb8)->SetStageState(2,0x13,1);
      ACC(0x67cfc8)->SetStageState(3,3,1);
      ACC(0x67cfd8)->SetStageState(4,7,1);
      ACC(0x67cfe8)->SetStageState(5,0x13,1);
      ACC(0x67cff8)->SetStageState(6,3,1);
      ACC(0x67d008)->SetStageState(0x12,2,1);
      ACC(0x67d018)->SetStageState(1,4,2);
      ACC(0x67d028)->SetStageState(2,2,2);
      ACC(0x67d038)->SetStageState(3,2,2);
      ACC(0x67d048)->SetStageState(4,4,2);
      ACC(0x67d058)->SetStageState(5,3,2);
      ACC(0x67d068)->SetStageState(6,3,2);
      ACC(0x67d078)->SetStageState(1,2,3);
      ACC(0x67d088)->SetStageState(2,0x22,3);
      ACC(0x67d098)->SetStageState(4,2,3);
      ACC(0x67d0a8)->SetStageState(5,3,3);
      ACC(0x67d0b8)->SetStageState(1,4,4);
      ACC(0x67d0c8)->SetStageState(2,1,4);
      ACC(0x67d0d8)->SetStageState(3,0,4);
      ACC(0x67d0e8)->SetStageState(4,4,4);
      ACC(0x67d0f8)->SetStageState(5,1,4);
      ACC(0x67d108)->SetStageState(6,0,4);
      ACC(0x67d118)->SetStageState(1,7,5);
      ACC(0x67d128)->SetStageState(2,0,5);
      ACC(0x67d138)->SetStageState(3,0,5);
      ACC(0x67d148)->SetStageState(4,7,5);
      ACC(0x67d158)->SetStageState(5,3,5);
      ACC(0x67d168)->SetStageState(6,3,5);
      ACC(0x67d178)->SetStageState(1,4,6);
      ACC(0x67d188)->SetStageState(2,3,6);
      ACC(0x67d198)->SetStageState(3,3,6);
      ACC(0x67d1a8)->SetStageState(4,4,6);
      ACC(0x67d1b8)->SetStageState(5,3,6);
      ACC(0x67d1c8)->SetStageState(6,3,6);
      ACC(0x67d1d8)->SetStageState(1,2,7);
      ACC(0x67d1e8)->SetStageState(2,3,7);
      ACC(0x67d1f8)->SetStageState(4,2,7);
      ACC(0x67d208)->SetStageState(5,3,7);
      ACC(0x67d218)->SetRenderState(0x3c,0xffffffff);
      Register(RB(0x4e4ed0));
    }
    if ((F(0x67ca60) & 1) == 0) {
      F(0x67ca60) = F(0x67ca60) | 1;
      ACC(0x67db58)->SetStageState(0x18,0,1);
      Register(RB(0x4e4ec0));
    }
    puVar3 = Alloc(param_2->m_textureBlends.m_mapTypes);
    puVar3->m_numStages = 2;
    AttachTable(puVar3,0,P(0x67cf38),0x2f);
    AttachTable(puVar3,1,P(0x67db58),1);
    puVar3->m_stages[0].SetDecl(0,0);
    puVar3->m_stages[0].SetDecl(9,1);
    puVar3->m_stages[1].m_2c = 0;
    iVar4 = gMDRenderer.AreCubeTexturesAvailable();
    iVar1 = m_numNodes;
    if (iVar4 == 0) {
      m_numNodes = iVar1 + 1;
      puVar3->m_stages[0].AddStageState(&m_nodes[iVar1],1,0x18,2);
      return 1;
    }
    node = &m_nodes[iVar1];
    break;
  default:
    return 0;
  }
  m_numNodes = iVar1 + 1;
  puVar3->m_stages[0].AddStageState(node,1,0x18,3);
  return 1;
}

// 0x004e1e60. [inferred] Movie setup; PC-only DX8 operation, no PAL twin.
void cPS2Renderer::PrepareMovieTexture(int mode)
{
    PrepareDefaultTexture();
    BindTextureHandle(0, stageTexPool[mode + 1]);
    SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
    SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
}

// 0x004e1fa0. [inferred] DX8 default texture modulation, PC-only.
void cPS2Renderer::PrepareDefaultTexture()
{
    BindTextureHandle(0, stageTexPool[0]);
    SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_POINT);
    SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}

// 0x004e1f20. PAL 0x002245e0; PC map 3 also depends on the device setup mode.
int cPS2Renderer::DoesMapTypeUseAlphaChannel(int mapType)
{
    switch (mapType) {
    case 2: return 1;
    case 3: return IsDotProduct3Available() != 1;
    default: return 0;
    }
}

// 0x004e1f50. PAL 0x00227500 is constant; the PC backend excludes maps 1/9.
int cPS2Renderer::DoesMapTypeHaveCoordSet(int mapType)
{
    switch (mapType) {
    case 1: case 9: return 0;
    case 3: return IsDotProduct3Available() != 1;
    default: return 1;
    }
}

// 0x004e1f80. PAL 0x00227510 is constant; only PC map 3 modifies vertices.
int cPS2Renderer::DoesMapTypeModifyVertices(int mapType)
{
    switch (mapType) {
    case 1: case 9: return 0;
    case 3: return 1;
    default: return 0;
    }
}

// PC 0x004e1960. PC-only DX8 map setup; no PAL twin. Names inferred.
void cRenderSetupCache::Initialise()
{
    memset(m_setupOf, -1, sizeof(m_setupOf));
    for (int i = 0; i < 10; ++i) {
        m_mapCapabilities[i].available = 0;
        m_mapCapabilities[i].priority = 1;
    }
    m_mapCapabilities[0].priority = 1;
    m_mapCapabilities[5].priority = 2;
    m_mapCapabilities[7].priority = 3;
    m_mapCapabilities[6].priority = 7;
    m_mapCapabilities[4].priority = 5;
    m_mapCapabilities[1].priority = 6;
    m_mapCapabilities[9].priority = 4;
    m_mapCapabilities[2].priority = 8;
    m_mapCapabilities[3].priority = 9;
    m_mapCapabilities[0].available = 1;
    m_mapStages[0].colourOp = D3DTOP_MODULATE;
    m_mapStages[0].colourArg1 = D3DTA_TEXTURE;
    m_mapStages[0].colourArg2 = D3DTA_DIFFUSE;
    m_mapStages[0].alphaOp = D3DTOP_MODULATE;
    m_mapStages[0].alphaArg1 = D3DTA_TEXTURE;
    m_mapStages[0].alphaArg2 = D3DTA_DIFFUSE;
    m_mapStages[0].flags = 0;
    if (!(gMDRenderer.pCurObject->caps.DevCaps & D3DDEVCAPS_SEPARATETEXTUREMEMORIES)) {
        m_mapStages[4].alphaOp = D3DTOP_SELECTARG2;
        m_mapStages[4].colourOp = D3DTOP_ADDSIGNED;
        m_mapStages[4].colourArg1 = D3DTA_TEXTURE;
        m_mapStages[4].colourArg2 = D3DTA_CURRENT;
        m_mapStages[4].alphaArg1 = D3DTA_TEXTURE;
        m_mapStages[4].alphaArg2 = D3DTA_CURRENT;
        m_mapStages[4].flags = 0;
        if (AreMapOperationsAvailable(4))
            m_mapCapabilities[4].available = 1;
        m_mapStages[8].colourOp = D3DTOP_SUBTRACT;
        m_mapStages[8].colourArg1 = D3DTA_TEXTURE | D3DTA_COMPLEMENT;
        m_mapStages[8].colourArg2 = D3DTA_CURRENT | D3DTA_COMPLEMENT;
        m_mapStages[8].alphaOp = D3DTOP_SELECTARG2;
        m_mapStages[8].alphaArg1 = D3DTA_TEXTURE;
        m_mapStages[8].alphaArg2 = D3DTA_CURRENT;
        m_mapStages[8].flags = 0;
        if (AreMapOperationsAvailable(8))
            m_mapCapabilities[8].available = 1;
        m_mapStages[1].colourOp = D3DTOP_ADDSMOOTH;
        m_mapStages[1].colourArg1 = D3DTA_TEXTURE;
        m_mapStages[1].colourArg2 = D3DTA_CURRENT;
        m_mapStages[1].alphaOp = D3DTOP_SELECTARG2;
        m_mapStages[1].alphaArg1 = D3DTA_TEXTURE;
        m_mapStages[1].alphaArg2 = D3DTA_CURRENT;
        m_mapStages[1].flags = 2;
        if (!AreMapOperationsAvailable(1))
            m_mapStages[1].colourOp = D3DTOP_ADDSIGNED;
        if (AreMapOperationsAvailable(1))
            m_mapCapabilities[1].available = 1;
        m_mapStages[2].colourOp = D3DTOP_MODULATEALPHA_ADDCOLOR;
        m_mapStages[2].colourArg1 = D3DTA_TEXTURE;
        m_mapStages[2].colourArg2 = D3DTA_CURRENT;
        m_mapStages[2].alphaOp = D3DTOP_SELECTARG2;
        m_mapStages[2].alphaArg1 = D3DTA_TEXTURE;
        m_mapStages[2].alphaArg2 = D3DTA_CURRENT;
        m_mapStages[2].flags = 0;
        if (AreMapOperationsAvailable(2))
            m_mapCapabilities[2].available = 1;
        m_mapStages[5].colourOp = D3DTOP_MODULATE;
        m_mapStages[5].colourArg1 = D3DTA_TEXTURE;
        m_mapStages[5].colourArg2 = D3DTA_CURRENT;
        m_mapStages[5].alphaOp = D3DTOP_SELECTARG2;
        m_mapStages[5].alphaArg1 = D3DTA_TEXTURE;
        m_mapStages[5].alphaArg2 = D3DTA_CURRENT;
        m_mapStages[5].flags = 0;
        if (AreMapOperationsAvailable(5))
            m_mapCapabilities[5].available = 1;
        m_mapStages[6].colourOp = D3DTOP_BLENDTEXTUREALPHA;
        m_mapStages[6].colourArg1 = D3DTA_TEXTURE;
        m_mapStages[6].colourArg2 = D3DTA_CURRENT;
        m_mapStages[6].alphaOp = D3DTOP_SELECTARG1;
        m_mapStages[6].alphaArg1 = D3DTA_TEXTURE;
        m_mapStages[6].alphaArg2 = D3DTA_CURRENT;
        m_mapStages[6].flags = 0;
        if (AreMapOperationsAvailable(6))
            m_mapCapabilities[6].available = 1;
        m_mapStages[7].colourOp = D3DTOP_BLENDFACTORALPHA;
        m_mapStages[7].colourArg1 = D3DTA_TEXTURE;
        m_mapStages[7].colourArg2 = D3DTA_CURRENT;
        m_mapStages[7].alphaOp = D3DTOP_SELECTARG2;
        m_mapStages[7].alphaArg1 = D3DTA_TEXTURE;
        m_mapStages[7].alphaArg2 = D3DTA_CURRENT;
        m_mapStages[7].flags = 0;
        if (AreMapOperationsAvailable(7))
            m_mapCapabilities[7].available = 1;
    }
}

// 0x004e1c80. [inferred] PC-only D3D texture-operation capability query.
int cRenderSetupCache::IsTextureOperationAvailable(D3DTEXTUREOP op)
{
    DWORD mask = 0;
    switch (op) {
    case D3DTOP_DISABLE: mask = D3DTEXOPCAPS_DISABLE; break;
    case D3DTOP_SELECTARG1: mask = D3DTEXOPCAPS_SELECTARG1; break;
    case D3DTOP_SELECTARG2: mask = D3DTEXOPCAPS_SELECTARG2; break;
    case D3DTOP_MODULATE: mask = D3DTEXOPCAPS_MODULATE; break;
    case D3DTOP_MODULATE2X: mask = D3DTEXOPCAPS_MODULATE2X; break;
    case D3DTOP_MODULATE4X: mask = D3DTEXOPCAPS_MODULATE4X; break;
    case D3DTOP_ADD: mask = D3DTEXOPCAPS_ADD; break;
    case D3DTOP_ADDSIGNED: mask = D3DTEXOPCAPS_ADDSIGNED; break;
    case D3DTOP_ADDSIGNED2X: mask = D3DTEXOPCAPS_ADDSIGNED2X; break;
    case D3DTOP_SUBTRACT: mask = D3DTEXOPCAPS_SUBTRACT; break;
    case D3DTOP_ADDSMOOTH: mask = D3DTEXOPCAPS_ADDSMOOTH; break;
    case D3DTOP_BLENDDIFFUSEALPHA: mask = D3DTEXOPCAPS_BLENDDIFFUSEALPHA; break;
    case D3DTOP_BLENDTEXTUREALPHA: mask = D3DTEXOPCAPS_BLENDTEXTUREALPHA; break;
    case D3DTOP_BLENDFACTORALPHA: mask = D3DTEXOPCAPS_BLENDFACTORALPHA; break;
    case D3DTOP_BLENDTEXTUREALPHAPM: mask = D3DTEXOPCAPS_BLENDTEXTUREALPHAPM; break;
    case D3DTOP_BLENDCURRENTALPHA: mask = D3DTEXOPCAPS_BLENDCURRENTALPHA; break;
    case D3DTOP_PREMODULATE: mask = D3DTEXOPCAPS_PREMODULATE; break;
    case D3DTOP_MODULATEALPHA_ADDCOLOR: mask = D3DTEXOPCAPS_MODULATEALPHA_ADDCOLOR; break;
    case D3DTOP_MODULATECOLOR_ADDALPHA: mask = D3DTEXOPCAPS_MODULATECOLOR_ADDALPHA; break;
    case D3DTOP_MODULATEINVALPHA_ADDCOLOR: mask = D3DTEXOPCAPS_MODULATEINVALPHA_ADDCOLOR; break;
    case D3DTOP_MODULATEINVCOLOR_ADDALPHA: mask = D3DTEXOPCAPS_MODULATEINVCOLOR_ADDALPHA; break;
    case D3DTOP_BUMPENVMAP: mask = D3DTEXOPCAPS_BUMPENVMAP; break;
    case D3DTOP_BUMPENVMAPLUMINANCE: mask = D3DTEXOPCAPS_BUMPENVMAPLUMINANCE; break;
    case D3DTOP_DOTPRODUCT3: mask = D3DTEXOPCAPS_DOTPRODUCT3; break;
    }
    return (gMDRenderer.pCurObject->caps.TextureOpCaps & mask) != 0;
}

// 0x004e6380. [inferred] Query DOTPRODUCT3 through the embedded setup cache.
int cPS2Renderer::IsDotProduct3Available()
{
    return renderSetupCache.IsTextureOperationAvailable(D3DTOP_DOTPRODUCT3);
}

// PC 0x004e1dd0; PC-only DX8 map setup, names inferred.
int cRenderSetupCache::AreMapOperationsAvailable(int mapType)
{
    if (IsTextureOperationAvailable(m_mapStages[mapType].colourOp) &&
        IsTextureOperationAvailable(m_mapStages[mapType].alphaOp))
        return 1;
    return 0;
}

// PC 0x004e1c30; discard the enabled map with the highest priority value.
// The PC compares unsigned priorities and chooses the later map on ties.
unsigned int cRenderSetupCache::RemoveHighestPriorityMap(unsigned int mapTypes)
{
    unsigned int selected = 0;
    unsigned int priority = 0;
    for (unsigned int i = 0; i < 10; ++i) {
        if (priority <= m_mapCapabilities[i].priority && (mapTypes & (1 << i))) {
            priority = m_mapCapabilities[i].priority;
            selected = i;
        }
    }
    return mapTypes & ~(1 << selected);
}
