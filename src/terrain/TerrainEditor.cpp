// TerrainEditor.cpp — cTerrain2 editor slice (the "Terrain Editor.cpp" .obj, PC ~0x004f6df0..0x004f6xxx,
// between AnimPlayer.cpp and Water.cpp; audited BY ADDRESS). PS2 twin: cTerrain2 editor methods.
// Fields accessed by raw offset (F macro), matching the other cTerrain2 slices. Backend: base.
#include "Terrain2.h"
#include "Application.h"     // GetApp() / cApplication::IsEditor (slot 5) — the editor guard
#include "MemorySystem.h"    // cMemorySystem::GetMemorySys (0x4a3ed0) / GetMemoryHigh (0x4a4050)
#include "FileName.h"        // sFileName / sDirectoryName::GetFileName / MakeNameTemporary — eWriteDataToDisk

#define F(o)  (*(int *)((char *)this + (o)))

extern char s_PreOffsetTerrainHeightData[];   // 0x0054b920 "Pre-Offset Terrain Height Data"
extern char s_ModData_hmd[];                  // 0x0054a9e0 "ModData.hmd" (measured: 11 chars, no "hmd" dir)

// cFile as eWriteDataToDisk uses it: NO scope destructor (the OG closes explicitly via CloseFile, never runs a
// scope-exit ~cFile), so it is a raw 24-byte local with explicit ctor/method calls. Distinct name (dup ratchet).
struct cFileWriteView {
    char pad[0x18];
    void Ctor(const char *name, int type, int *result);   // 0x004a21b0 cFile::cFile
    void Write(const void *buf, int size);                 // 0x004a4b00 cFile::Write
    void CloseFile();                                      // 0x004a22b0 cFile::CloseFile
};

// cTerrain2::eInitEditorData()  (OG 0x004f6df0, 0xb4 bytes; PS2 0x00306460) — editor-only. When running in
// the editor, allocate a w*h*2-byte "pre-offset" height buffer (@+0x4a8c) and fill it: for every grid cell
// (idx = w*y + x) store clamp[0,0xffff] of the raw heightmap sample (u16 @+0x4a78, stride 8) minus the
// per-cell offset (s16 @+0x4a88, stride 2). Body-confirmed == PS2 eInitEditorData.
void cTerrain2::eInitEditorData()
{
    if (cApplication::GetApp()->IsEditor() != 0) {
        F(0x4a8c) = (int)cMemorySystem::GetMemorySys()->GetMemoryHigh(
            F(0x15c) * F(0x160) * 2, s_PreOffsetTerrainHeightData);
        int x = 0;
        if (F(0x15c) > 0) {
            do {
                int y = 0;
                if (F(0x160) > 0) {
                    do {
                        int idx = F(0x15c) * y + x;
                        int val = (int)(unsigned short)*(unsigned short *)(F(0x4a78) + idx * 8)
                                - (int)*(short *)(F(0x4a88) + idx * 2);
                        if (val < 0)
                            val = 0;
                        else if (val > 0xffff)
                            val = 0xffff;
                        y++;
                        *(short *)(F(0x4a8c) + idx * 2) = (short)val;
                    } while (y < F(0x160));
                }
                x++;
            } while (x < F(0x15c));
        }
    }
}

// cTerrain2::eWriteDataToDisk(int mode)  (OG 0x004f6eb0, 0x93 bytes; PS2 editor slice) — write the terrain's
// pre-offset height buffer (@+0x4a88) to "ModData\hmd" under the terrain's data directory (@+0xb4). When mode!=0
// clears the temp-name flag (@+0x4adc); when that flag is set, the output name is made temporary. Body == PS2.
void cTerrain2::eWriteDataToDisk(int mode)
{
    if (mode != 0)
        F(0x4adc) = 0;
    sFileName fn;
    ((sDirectoryName *)((char *)this + 0xb4))->GetFileName(fn, s_ModData_hmd);
    if (F(0x4adc) != 0)
        fn.MakeNameTemporary();
    int size = F(0x160) * F(0x15c) * 2;
    cFileWriteView f;
    f.Ctor((const char *)&fn, 1, 0);
    f.Write(*(const void **)((char *)this + 0x4a88), size);
    f.CloseFile();
}
