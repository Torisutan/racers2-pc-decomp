// IntrusiveList.cpp -- a small singly-linked intrusive list/queue container (LR2, PC).
// Cluster 0x4a18d0-0x4a20d0 (fresh vein picked from the golden-sweep catalogue). No confident PS2
// class name yet -> local/descriptive names. Nodes are intrusive: node.next @+4, node.data @+8.
// The list head is @+0; the container also holds a growth constant (=10) @+0xc. Backend base.
//
// Node:  +0x00 field0 (unread here) | +0x04 next | +0x08 data
// List:  +0x00 head | +0x04 f4 | +0x08 f8 | +0x0c growth(=10) | +0x10 f10 | +0x14 f14

struct sListNode {
    void      *field0;   // +0x00
    sListNode *next;     // +0x04
    void      *data;     // +0x08
};

struct cList {
    sListNode *head;     // +0x00
    void      *f4;       // +0x04
    void      *f8;       // +0x08
    int        growth;   // +0x0c
    void      *f10;      // +0x10
    void      *f14;      // +0x14

    void  Init(int unused);   // FUN_004a1ca0 (__thiscall; the OG RET 4s an ignored arg)
    void  Clear();            // FUN_004a1d20
};

extern "C" {

// FUN_004a1d80 -- return a node's payload (null-safe). __stdcall.
void *__stdcall List_GetData(sListNode *n)
{
    if (n == 0)
        return n;
    return n->data;
}

// FUN_004a1d60 -- pop the head node off a list and return its payload (null-safe). __stdcall.
void *__stdcall List_PopHead(cList *list)
{
    sListNode *h = list->head;
    if (h == 0)
        return h;
    list->head = h->next;
    return h->data;
}


} // extern "C"

// FUN_004a1ca0 -- reset the list container: clear the links, restore the growth constant (10).
// NOT BLESSED (floor 11.8%): the OG moves this->eax and zero-stores via a shared xor'd register
// (mov eax,ecx; xor ecx,ecx; mov [eax+off],ecx ...); our member-fn form stores immediates via ecx.
// Also RET 4 (an ignored stack arg) -- exact signature unconfirmed. Left as a reconstruction sketch.
void cList::Init(int)
{
    head = 0;
    f4 = 0;
    f8 = 0;
    growth = 10;
    f10 = 0;
    f14 = 0;
}

// FUN_004a1d20 -- free every node then zero the head/f4/f8 fields.
void cList::Clear()
{
    sListNode *n = head;
    while (n != 0) {
        sListNode *cur = n;
        n = n->next;
        delete cur;
    }
    f8 = 0;
    f4 = 0;
    head = 0;
}

// -------------------------------------------------------------------------------------------------
// Second class in this .obj (0x004a1ea0-0x004a2100): a 0x48-byte COM-adjacent container that owns a
// singly-linked node list @ +0x08 (nodes intrusive via next @ +0x04) plus two flags @ +0x20/+0x28.
// The .obj also carries GUID-compare (rep cmpsd vs the IID @ 0x00538288) and a CoTaskMemFree wrapper
// (FUN_004a20d0) -- so this is likely a COM interface/handle registry. No confident PS2 name yet ->
// local/descriptive `cGuidItemList`. TODO confirm class + field names.

// This class is the library's CMediaType (strmbase, mtype.cpp): the DX8 SDK build of the library has every function of this file
// byte for byte. The file goes away once its rows are marked as library code [open: intrusivelist-is-strmbase].
#include "BaseVideoRenderer.h"   // FreeMediaType 0x004a20d0, CopyMediaType 0x004a2070

struct cGuidItemList {
    void      *v00;      // +0x00
    void      *v04;      // +0x04
    sListNode *nodes;    // +0x08  head of the owned node list (freed in the dtor)
    void      *v0c;      // +0x0c
    void      *v10;      // +0x10
    void      *v14;      // +0x14
    void      *v18;      // +0x18
    void      *v1c;      // +0x1c
    int        flag20;   // +0x20  (Init -> 1)
    void      *v24;      // +0x24
    int        flag28;   // +0x28  (Init -> 1)
    void      *v2c;      // +0x2c
    void      *v30;      // +0x30
    void      *v34;      // +0x34
    void      *v38;      // +0x38
    void      *v3c;      // +0x3c
    void      *v40;      // +0x40
    void      *v44;      // +0x44        (0x48 bytes total = 18 dwords)

    cGuidItemList();                         // FUN_004a1ed0
    cGuidItemList(const cGuidItemList &rhs); // FUN_004a1f00
    cGuidItemList &operator=(const cGuidItemList &rhs); // FUN_004a1ee0
    void Init();                             // FUN_004a1f20
    void FreeNodes();                        // FUN_004a1ea0 (free-walk the node list)
    void Cleanup();                          // FUN_004a1ec0 (CoTaskMemFree wrapper forward)
};

// FUN_004a1ec0 -- forward `this` to the CoTaskMemFree cleanup helper.
void cGuidItemList::Cleanup()
{
    FreeMediaType(*(AM_MEDIA_TYPE *)this);
}

// FUN_004a1ed0 -- default ctor: zero-Init the object, return this.
cGuidItemList::cGuidItemList()
{
    Init();
}

// FUN_004a1f00 -- copy ctor: delegate to operator=.
cGuidItemList::cGuidItemList(const cGuidItemList &rhs)
{
    *this = rhs;
}

#include <string.h>

// FUN_004a1ee0 -- operator=: self-assign guard, then release-and-deep-copy from rhs. Returns *this.
cGuidItemList &cGuidItemList::operator=(const cGuidItemList &rhs)
{
    if (&rhs != this) {
        FreeMediaType(*(AM_MEDIA_TYPE *)this);
        CopyMediaType((AM_MEDIA_TYPE *)this, (const AM_MEDIA_TYPE *)&rhs);
    }
    return *this;
}

// FUN_004a1f20 -- zero-Init the whole object (rep stosd 0x12 dwords) then raise flags @+0x20/+0x28.
void cGuidItemList::Init()
{
    memset(this, 0, sizeof(cGuidItemList));
    flag28 = 1;
    flag20 = 1;
}

// FUN_004a1ea0 -- free every node on the owned list (next @+0x04); no field fix-up afterwards.
void cGuidItemList::FreeNodes()
{
    sListNode *n = nodes;
    while (n != 0) {
        sListNode *cur = n;
        n = n->next;
        delete cur;
    }
}
