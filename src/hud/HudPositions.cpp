// HUD Positions.cpp — cHUDPositions, the HUD layout table embedded at cHUDManager+0x64.
// PS2 oracle: HUD Positions.cpp (LR2.MAP), which lists cHUDPositions::{InitialiseHUDPositions,
// GetHUDPosFileName, ReadHUDPositionsFromFile, ConvertStringToFloat, GetHUDPosition}.
//
// This TU was FOUND on 2026-07-31 while collapsing two invented names (cHUDItemSet::Get and
// sTagTable::GetTag) onto the attested cHUDPositions::GetHUDPosition — see include/Hud.h.
//
// PLATFORM NOTE, and it is the whole reason the two builds differ in size here: the PS2 GetHUDPosition
// is 0x98 bytes because it applies a 0.925 safe-area scale and, for entries flagged at +0x248, adds the
// overscan correction PS2_SCREEN_OFFSET (a file-local in the PS2 TU), returning a pointer to a static
// scratch pair. The PC has no overscan problem, so it returns the raw table record and is 10 bytes.
// That is a genuine behavioural difference between the builds, NOT an inlining or attribution artifact.

#include "Hud.h"   // cHUDPositions + sHUDPosition
#include "MathsConstants.h"
#include "Point.h"

// Screen border a television may hide, as a fraction of the screen. Names of the two floats [inferred].
static const float TV_SAFE_AREA = 0.925f;                                   // 0x00530728
static const float TV_SAFE_MARGIN = (1.0f - TV_SAFE_AREA) * 0.5f;           // 0x0056bb50
static const sPoint PS2_SCREEN_OFFSET(TV_SAFE_MARGIN, TV_SAFE_MARGIN);      // 0x0056bb48

// cHUDPositions::GetHUDPosition(eHUDPositionType)  (OG 0x0042dd40, 0x0a; PS2
// GetHUDPosition__13cHUDPositionsF16eHUDPositionType 0x00336f30) -- body-confirmed.
// The table is stored inline at `this` (m_positions, 8 bytes per entry); the PC returns the record itself.
sHUDPosition *cHUDPositions::GetHUDPosition(int type)
{
    return &m_positions[type];
}

#include "FileName.h"   // sDirectoryName -- the 0x80-byte buffer the OG builds on the stack

// The two cHUDPositions methods InitialiseHUDPositions calls. LR2.MAP names this class's five methods
// (InitialiseHUDPositions, GetHUDPosFileName, ReadHUDPositionsFromFile, ConvertStringToFloat,
// GetHUDPosition), and the call ORDER here is suggestive -- build a filename, then read the file --
// but order alone is not evidence, so both take POSITIONAL names rather than a pairing by
// elimination. A cast-only view adds no member, so cHUDPositions' layout is untouched.
struct cHUDPositionsFn {
    void Fn42da00(sDirectoryName &name);   // 0x0042da00 [declared-only, POSITIONAL -- unattested]
    void Fn42db40(sDirectoryName &name);   // 0x0042db40 [declared-only, POSITIONAL -- unattested]
};

// cHUDPositions::InitialiseHUDPositions()  (OG 0x0042d9c0, 0x32 bytes) -- default-construct an
// sDirectoryName on the stack (ctor 0x004a2360, a byte-verified row of src/file/FileSupportGeneric.cpp), then hand
// it to the two loader methods in turn. Bare `ret` = no arguments, matching include/Hud.h:38.
void cHUDPositions::InitialiseHUDPositions()
{
    sDirectoryName name;
    ((cHUDPositionsFn *)this)->Fn42da00(name);
    ((cHUDPositionsFn *)this)->Fn42db40(name);
}
