// PC vertex/index-buffer compiland; filename inferred from its isolated code band.
// A distinct PI initializer at 0x4e9410 precedes bodies 0x4e9420..0x4ea3e0;
// 0x4ea420 ends the band before AVI's initializer at 0x4ea430.
#include "PS2Renderer.h"
#include "Application.h"

extern int gDirectVertexAccess; // 0x00653010 [inferred], gates direct buffer access

// 0x004e9df0; PAL 0x227860 is a platform stub.
void cPS2VertexBuffer::SetModifiable(int value)
{
    if (m_modifiable != 1 || value != 0)
        m_modifiable = value;
}

// 0x004e9d80; PAL 0x227870 is a platform stub.
void cPS2VertexBuffer::SetDirectAccess(int value)
{
    m_bit0 = value;
    m_bit1 = value;
    if (gDirectVertexAccess == 0)
        m_bit1 = 0;
}

// 0x004e9fd0 [inferred PC-only name]. Translate source flags to a D3D8 FVF.
unsigned cPS2Renderer::GetVertexFVF(unsigned flags, int uvCount)
{
    unsigned fvf = uvCount << 8;
    if (flags & 1) fvf |= D3DFVF_XYZ;
    if (flags & 2) fvf |= D3DFVF_NORMAL;
    if (flags & 0x14) fvf |= D3DFVF_DIFFUSE;
    return fvf;
}

// 0x004ea000 [inferred PC-only name]. Keep the retail mask tests, including
// overlapping TEXn masks; this is not a switch on a decoded texture count.
int cPS2Renderer::GetFVFVertexSize(unsigned fvf)
{
    int size = 0;
    if (fvf & D3DFVF_XYZ) size = 12;
    if (fvf & D3DFVF_NORMAL) size += 12;
    if (fvf & D3DFVF_DIFFUSE) size += 4;
    if (fvf & D3DFVF_TEX1) return size + 8;
    if (fvf & D3DFVF_TEX2) return size + 16;
    if (fvf & D3DFVF_TEX3) return size + 24;
    if (fvf & D3DFVF_TEX4) return size + 32;
    if (fvf & D3DFVF_TEX5) return size + 40;
    if (fvf & D3DFVF_TEX6) return size + 48;
    if (fvf & D3DFVF_TEX7) return size + 56;
    if (fvf & D3DFVF_TEX8) size += 64;
    return size;
}

// 0x004e9540; PAL 0x223d40 tears down its platform storage differently.
void cPS2VertexBuffer::Delete()
{
    if (m_storage != 0) {
        m_storage->Release();
        m_storage = 0;
    }
}

// 0x004ea2f0 [inferred PC-only storage name]. The buffer is shared; release
// the D3D allocation and local copy when its reference count reaches zero.
void sPCVertexStorage::Release()
{
    if (buffer != 0 && --references < 1) {
        ReleaseHardwareBuffer();
        cApplication::GetApp()->v22(); // PC application slot +0x58; role not yet named
        cMemorySystem *memory = cMemorySystem::GetMemorySys();
        memory->FreeMemory(localCopy);
        localCopy = 0;
        allocated = 0;
    }
}

// 0x004ea340 [inferred PC-only name]; genuine IUnknown::Release dispatch.
void sPCVertexStorage::ReleaseHardwareBuffer()
{
    if (buffer != 0) {
        buffer->Release();
        buffer = 0;
    }
}

// 0x004e9770; PAL 0x224310 is a platform stub returning 1.
int cPS2VertexBuffer::Open(int first, int count, int write, int flags)
{
    if (m_openMode != 0)
        return 0;
    if (count == 0)
        count = GetNumVertices() - first;
    m_openFirst = first;
    m_openCount = count;
    m_openMode = write == 1 ? 2 : 1;
    if (m_bit1 == 1) {
        m_savedData = m_data;
        m_savedStride = GetVertexSize();
        m_data = m_storage->Lock(m_storageFirst + first, count, write, flags);
        size10 = m_storage->vertexSize;
        m_data -= size10 * first;
    }
    return 1;
}
