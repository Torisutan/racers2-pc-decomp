// Skin Process.cpp -- CPU vertex skinning and render-buffer updates.
#include "SkinProcess.h"
#include "Bone.h"
#include "File.h"
#include "MemorySystem.h"
#include "Models.h"
#include "RenderGroup.h"
#include "Skeleton.h"
#include "VisualizationObjectsInternal.h"
#include "MathsConstants.h"

// 0x004e7f10, PAL 0x00227b90. SKN0 stores each array's byte length separately.
cRenderSkin::cRenderSkin(cModel *m, cFile &file)
{
    skel = 0;
    model = m;
    field08 = 1;
    file.Read(&vertexCount, sizeof(vertexCount), 1);
    int nbytes;
    file.Read(&nbytes, sizeof(nbytes), 1);
    cMemorySystem *memory = cMemorySystem::GetMemorySys();
    verts = (sBlendVertex *)memory->GetMemoryHigh(nbytes, "blend vertices");
    file.Read(verts, nbytes, 1);

    file.Read(&groupCount, sizeof(groupCount), 1);
    groups = new sSkinLookup[groupCount];
    sSkinLookup *group = groups;
    for (int i = 0; i < groupCount; i++) {
        file.Read(&group->vertexCount, sizeof(group->vertexCount), 1);
        file.Read(&nbytes, sizeof(nbytes), 1);
        memory = cMemorySystem::GetMemorySys();
        group->lookup = (short *)memory->GetMemoryHigh(nbytes, "BlendVertex lookup array");
        file.Read(group->lookup, nbytes, 1);
        memory = cMemorySystem::GetMemorySys();
        group->positions = (Vector *)memory->GetMemoryHigh(group->vertexCount * sizeof(Vector), "Vector positions");
        group++;
    }
}

// 0x004e8030, PAL 0x00227d10.
cRenderSkin::~cRenderSkin()
{
    int n = groupCount;
    sSkinLookup *group = groups + n - 1;
    for (; n > 0; n--, group--) {
        cMemorySystem *memory = cMemorySystem::GetMemorySys();
        memory->FreeMemory(group->positions);
        memory = cMemorySystem::GetMemorySys();
        memory->FreeMemory(group->lookup);
    }
    delete[] groups;
    cMemorySystem *memory = cMemorySystem::GetMemorySys();
    memory->FreeMemory(verts);
}

// cRenderSkin::ProcessBlendVertices()  (OG 0x004e8090, 0x21f; PS2 ProcessBlendVertices__11cRenderSkinFv
// 0x227de0) -- re-blend every skinned vertex into its object-space position, once per pose change.
//
// Two passes over a 3072-byte stack frame:
//   1. Decompose the skeleton into a flat pair of arrays -- each bone's quaternion converted to a 3x3
//      Matrix (via Matrix::operator=(const Quaternion&) 0x004a4d30) and its translation copied out. 64
//      bones max, which is where 64*0x24 + 64*0xc = 0xc00 of frame comes from.
//   2. For each vertex, transform influence 0 by its bone and, when the vertex has more than one
//      influence, scale that by the influence's 8.8 fixed-point weight and accumulate the rest.
//
// The single-influence case deliberately skips the weight multiply entirely rather than multiplying by a
// stored 1.0 -- the OG branches on `1 < count`, so a one-bone vertex costs three multiply-adds and no
// scaling at all.
void cRenderSkin::ProcessBlendVertices()
{
    if (dirty != 0) {
        dirty = 0;

        Vector trans[64];
        Matrix rots[64];

        // The bone walk is biased to &bone->pos (+0x3c) and reaches the quaternion at -0x10, which is what
        // the OG does: the translation is the field driving the loop, the rotation is the side effect.
        cBone *b = skel->m_animBuf;
        Vector *t = trans;
        Matrix *r = rots;
        for (int n = skel->m_animBufSize; 0 < n; n--) {
            *r = b->rot;
            r++;
            t->x = b->pos.x;
            t->y = b->pos.y;
            t->z = b->pos.z;
            b++;
            t++;
        }

        // x/y/z/w are declared ONCE here and reused by both the outer transform and the accumulation loop.
        // That is not a stylistic choice: the OG reserves 3100 bytes of frame against 3072 of array, i.e.
        // 28 bytes = SEVEN float slots (ox, oy, oz, x, y, z, w). Re-reading v->inf[k].pos.* inline instead
        // spills only three and leaves the frame 16 bytes short.
        sBlendVertex *v = verts;
        for (int i = vertexCount; 0 < i; i--) {
            int   k  = v->inf[0].bone;
            float ox = rots[k].m[0] * v->inf[0].pos.x + rots[k].m[1] * v->inf[0].pos.y
                     + rots[k].m[2] * v->inf[0].pos.z + trans[k].x;
            float oy = rots[k].m[3] * v->inf[0].pos.x + rots[k].m[4] * v->inf[0].pos.y
                     + rots[k].m[5] * v->inf[0].pos.z + trans[k].y;
            float oz = rots[k].m[6] * v->inf[0].pos.x + rots[k].m[7] * v->inf[0].pos.y
                     + rots[k].m[8] * v->inf[0].pos.z + trans[k].z;

            if (1 < v->count) {
                int c = v->count;
                float w = (float)v->inf[0].weight * 0.00390625f;
                ox = ox * w;
                oy = oy * w;
                oz = oz * w;
                sBlendInfluence *p = v->inf;
                while (c = c - 1, 0 < c) {
                    int j = p[1].bone;
                    float u = (float)p[1].weight * 0.00390625f;
                    ox = (rots[j].m[0] * p[1].pos.x + rots[j].m[1] * p[1].pos.y
                        + rots[j].m[2] * p[1].pos.z + trans[j].x) * u + ox;
                    oy = (rots[j].m[3] * p[1].pos.x + rots[j].m[4] * p[1].pos.y
                        + rots[j].m[5] * p[1].pos.z + trans[j].y) * u + oy;
                    oz = (rots[j].m[6] * p[1].pos.x + rots[j].m[7] * p[1].pos.y
                        + rots[j].m[8] * p[1].pos.z + trans[j].z) * u + oz;
                    p++;
                }
            }

            v->out.x = ox;
            v->out.y = oy;
            v->out.z = oz;
            v++;
        }
    }
}

// 0x004e82b0, PAL 0x00228070. The model's first detail level supplies the
// destination buffers. Each group has a signed index for every destination vertex.
void cRenderSkin::UpdateModel()
{
    cRenderGroup *renderGroup = model->m_detailLevels->groups;
    sSkinLookup *skinGroup = groups;
    for (int i = groupCount; i > 0; i--) {
        int count = skinGroup->vertexCount;
        cVertexBuffer *buffer = renderGroup->fc;
        buffer->SetDirectAccess(1);
        if (buffer->Open(0, count, 1, 0) == 1) {
            sBlendVertex *vertices = verts;
            short *lookup = skinGroup->lookup;
            buffer->SetVertex(0);
            unsigned char *dest = (unsigned char *)buffer->GetVector();
            int stride = buffer->GetVertexSize();
            for (int j = count; j > 0; j--) {
                *(Vector *)dest = vertices[*lookup].out;
                lookup++;
                dest += stride;
            }
            buffer->Close(1);
        }
        buffer->SetDirectAccess(0);
        renderGroup++;
        skinGroup++;
    }
}
