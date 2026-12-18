// PC vertex/index-buffer compiland; filename inferred from its isolated code band.
// A distinct PI initializer at 0x4e9410 precedes bodies 0x4e9420..0x4ea3e0;
// 0x4ea420 ends the band before AVI's initializer at 0x4ea430.
#include "PS2Renderer.h"
#include "Application.h"
#include <string.h>
#include "FMemcpy.h"
#include "MathsConstants.h"

#include "VertexBuffers.h"   // gDirectVertexAccess @0x00653010
#include "RenderGroup.h"     // cRenderGroup (FinaliseRenderGroup)

// 0x004e9ef0 [inferred PC-only name, after sPCVertexStorage::CreateHardwareBuffer]. Create the 16-bit
// write-only index buffer on first use; always reports success.
int cPS2PrimitiveBuffer::CreateHardwareBuffer()
{
    if (m_d3dBuffer != 0)
        return 1;
    gMDRenderer.pDevice->CreateIndexBuffer(numIndices * 2, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16,
                                           D3DPOOL_DEFAULT, &m_d3dBuffer);
    return 1;
}

// 0x004e9f20. The index-buffer wrapper owns one IDirect3DIndexBuffer8 reference.
void cPS2PrimitiveBuffer::ReleaseHardwareBuffer()
{
    if (m_d3dBuffer != 0) {
        m_d3dBuffer->Release();
        m_d3dBuffer = 0;
    }
}

// 0x004e9f40 [inferred PC-only name, after sPCVertexStorage::Upload]. Copy the CPU indices into the
// hardware buffer (the engine's fmemcpy, inlined).
void cPS2PrimitiveBuffer::Upload()
{
    BYTE *data;
    if (m_d3dBuffer->Lock(0, numIndices * 2, &data, 0) == D3D_OK) {
        fmemcpy(data, indexBase, numIndices * 2);
        m_d3dBuffer->Unlock();
    }
}
// 0x004ea3e0 [inferred]. Shared CPU index storage releases its allocation on
// the last reference, after notifying the application resource tracker.
void sPCBufferAllocation::Release()
{
    if (data != 0 && --references < 1) {
        cApplication::GetApp()->eMemUsedWillChange();
        cMemorySystem *memory = cMemorySystem::GetMemorySys();
        memory->FreeMemory(data);
        data = 0;
    }
}

// 0x004e9db0 cPS2Renderer::FinaliseRenderGroup(cRenderGroup&) -- PS2 0x2274e0 is an empty platform stub; the
// PC body builds the bump-map directions for a group whose blend mask has map type 3, flags the group when its
// vertex buffer reports bit 2, then creates the render setup (slots 33 / 32).
void cPS2Renderer::FinaliseRenderGroup(cRenderGroup &group)
{
    if (group.m_textureBlends.m_mapTypes & 8)
        CreateBumpMapDirections(group);
    if (group.fc->GetFlags() & 4)
        group.m_flag9 = 1;
    CreateRenderSetup(group);
}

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
        cApplication::GetApp()->eMemUsedWillChange();   // slot 22 (+0x58)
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

// 0x004ea220 [inferred PC-only storage name]; retry without DISCARD on failure.
char *sPCVertexStorage::Lock(int first, int count, int write, int discard)
{
    DWORD flags = 0;
    if (lockState != 0)
        return 0;
    lockState = write == 1 ? 2 : 1;
    if (discard == 1 && write == 1)
        flags = D3DLOCK_DISCARD;
    BYTE *data;
    if (buffer->Lock(vertexSize * first, vertexSize * count, &data, flags) == D3D_OK)
        return (char *)data;
    flags &= ~D3DLOCK_DISCARD;
    return buffer->Lock(vertexSize * first, vertexSize * count, &data, flags) == D3D_OK ? (char *)data : 0;
}

// 0x004ea2d0 [inferred PC-only storage name].
void sPCVertexStorage::Unlock()
{
    if (lockState != 0) {
        buffer->Unlock();
        lockState = 0;
    }
}

// 0x004ea130 [inferred PC-only storage name]; dynamic usage follows renderer settings.
int sPCVertexStorage::CreateHardwareBuffer()
{
    DWORD usage;
    if (dynamic == 1)
        usage = gMDRenderer.vertexBufferUsage | D3DUSAGE_DYNAMIC;
    else
        usage = D3DUSAGE_WRITEONLY;
    if (buffer != 0)
        return 1;
    return gMDRenderer.pDevice->CreateVertexBuffer(totalBytes, usage, fvf, D3DPOOL_DEFAULT, &buffer) == D3D_OK;
}

// 0x004ea1e0 [inferred PC-only storage name]; return the pre-allocation cursor.
void sPCVertexStorage::AllocateVertices(int count, int *first, char **data)
{
    int start = usedVertices;
    *first = start;
    *data = localCopy + start * vertexSize;
    usedVertices += count;
    freeBytes -= count * vertexSize;
    ++references;
}

// 0x004e94b0; PAL 0x223bf0 attests the interface; PC uses a fixed buffer pool.
cVertexBuffer *cPS2Renderer::CreateVertexBuffer(unsigned flags, int vertices, int uvCount, int dynamic)
{
    if (cApplication::GetApp()->IsEditor())
        dynamic = 1;
    for (int i = 0; i < 5000; ++i) {
        if (vertexBuffers[i].m_storage == 0) {
            cPS2VertexBuffer *result = &vertexBuffers[i];
            if (TryAllocateVertexBuffer(flags, vertices, uvCount, dynamic, result) == 0)
                result->Setup(flags, vertices, uvCount, dynamic);
            return result;
        }
    }
    return 0;
}

// 0x004e9810; PAL 0x224190 is a platform stub. Ordinary memcpy retains
// the operation but not PC's guarded word/byte-copy macro code generation.
void cPS2VertexBuffer::Close(int write)
{
    if (m_openMode != 0) {
        if (m_bit1 == 1) {
            m_storage->Unlock();
            m_data = m_savedData;
            size10 = m_savedStride;
            m_openMode = 0;
            return;
        }
        if (write == 1 && m_storage->buffer != 0) {
            char *destination = m_storage->Lock(m_storageFirst + m_openFirst, m_openCount, 1, 0);
            if (destination != 0) {
                int storageStride = m_storage->vertexSize;
                if (GetVertexSize() == storageStride) {
                    int bytes = GetVertexSize() * m_openCount;
                    char *source = GetVertexOffset(m_openFirst);
                    memcpy(destination, source, bytes);
                } else {
                    char *source = GetVertexOffset(m_openFirst);
                    int sourceStride = GetVertexSize();
                    int destinationStride = m_storage->vertexSize;
                    for (int i = 0; i < m_openCount; ++i) {
                        memcpy(destination, source, sourceStride);
                        source += sourceStride;
                        destination += destinationStride;
                    }
                }
                m_storage->Unlock();
            }
            ++m_revision;
        }
        m_openMode = 0;
    }
}

// 0x004ea180 [inferred PC-only storage name]; copy the allocated portion.
void sPCVertexStorage::Upload()
{
    char *destination = Lock(0, usedVertices, 1, 0);
    if (destination != 0) {
        memcpy(destination, localCopy, vertexSize * usedVertices);
        Unlock();
    }
}

// 0x004e9420 [inferred PC-only helper]; find compatible space in an existing storage.
int cPS2Renderer::TryAllocateVertexBuffer(unsigned flags, int vertices, int uvCount, int dynamic, cPS2VertexBuffer *buffer)
{
    unsigned fvf = gMDRenderer.GetVertexFVF(flags, uvCount);
    int bytes = gMDRenderer.GetFVFVertexSize(fvf) * vertices;
    sPCVertexStorage *storage = vertexStorage;
    for (int i = 0; i < 128; ++i, ++storage) {
        if (storage->allocated != 0 && storage->freeBytes >= bytes &&
            dynamic == storage->dynamic && fvf == storage->fvf) {
            buffer->AttachStorage(storage, flags, vertices, uvCount, dynamic);
            return 1;
        }
    }
    return 0;
}

// 0x004e9640 [inferred PC-only helper]. Availability is an integer boolean
// query; PC preserves its normalization before testing the result.
sPCVertexStorage *cPS2Renderer::AllocateVertexStorage(unsigned flags, int vertices, int uvCount, int dynamic)
{
    sPCVertexStorage *storage = vertexStorage;
    for (int i = 0; i < 128; ++i, ++storage) {
        if (storage->IsFree() == 1)
            break;
    }
    storage->Allocate(flags, vertices, uvCount, dynamic);
    if (field_c7ed4 == 1)
        storage->CreateHardwareBuffer();
    return storage;
}
