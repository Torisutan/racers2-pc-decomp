"""Generalised t319/t320 play: enumerate a compiland from LR2.MAP's PS2 SIZE TABLE and diff vs the ledger.

Usage: compiland_set.py "Bonus Vortex.cpp" "Bonusgame AI.cpp" ...

The size table is the AUTHORITATIVE per-compiland function list. Lines look like
  003129A0 0000006C .text   cBonusPickup::~cBonusPickup()\t(Bonus Game Pickups.cpp)

⚠ t319: a BARE-NAME diff produces FALSE "unrowed" entries, because the ledger spells thunks with a
suffix (`... [@88@ MI adjustor thunk]`). So for every oracle name we print the EXACT matching ps2_name
of each ledger hit, and we match on the bare Class::Method both ways.
"""
import json, io, sys, re
sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding='ascii', errors='replace')

MAP = r"C:\Games\decompLR2.rep\docs\reference\LR2.MAP"
ST = r"C:\Games\decompLR2.rep\docs\evidence\_audit\status.json"

# ---------------------------------------------------------------------------------------------------
# KNOWN NON-WORK: oracle names with NO distinct PC body. Added t327.
#
# ⚠ WHY THIS LIST HAS TO LIVE HERE. The standing rule was "record the fold in the owning row's notes or
# the diff re-picks it" -- but this diff joins on `ps2_name`, and a fold is recorded on a row carrying a
# DIFFERENT class's name, which the join never reaches. So the note alone does NOT stop the re-pick.
# Every entry below was settled by reading vtable slots / references_to, never by comparing bytes.
#
# Each value is (hub_or_reason, why). A hub address means the body is shared; PS2-ONLY means the PC
# build has no such function at all.
KNOWN_NON_WORK = {
    # ---- t1190: Renderer.cpp CLOSES. Its last two symbols are header inlines with no PC body.
    # Both are (func,multidef); both sit in a PC tiling that is FLUSH, leaving only 0x90 padding
    # where a body would have to be. The PS2 call counts point OPPOSITE ways, which is why each
    # gets its own argument rather than a shared one.
    'fmemclear(void*,int)':
        ('INLINED',
         't1190 no standalone PC body. (1) ORACLE KIND TAG: LR2.MAP marks `fmemclear__FPvi` '
         '**(func,multidef)** - declared inline, emitted out of line by the PS2 compiler only. '
         '(2) THERE IS PHYSICALLY NO ROOM ON PC, which is a measurement and not an argument from '
         'absence: the Renderer.cpp PS2 run tiles against the PC bodies in order, and fmemclear '
         'falls between cGroupedRenderCache::Render (PC 0x004bd8c0 + 0x3d, ending 0x004bd8fd) and '
         'cShadowRenderCache::Render (PC 0x004bd900). The gap is THREE bytes and they are '
         '`90 90 90` - pure padding. '
         '(3) THE PS2 SIDE SHOWS IT IS REAL THERE: 10 jal call sites, so the PC inlined all of '
         'them rather than the symbol being vestigial. The scan is controlled - '
         'cRenderer::SetOptions in the same compiland returns 2 sites, so a count can come out '
         'non-zero. '
         '(4) THE PC-SIDE POSITIVE ACCOUNT: the role is occupied. cRenderCache::Initialise '
         '(0x004bd5f0) and cRenderCache::Clear (0x004bd710) - both byte-DONE with blessed '
         'goldens - each contain the game\'s HAND-WRITTEN INLINE `__asm` memset (the DIRECT '
         'eax=0 variant: mov eax,0 / shr ecx,2 / jecxz / rep stosd / and ecx,3 / rep stosb), '
         'recorded in those goldens\' own match notes. That expansion IS this function, inlined. '
         'NOT CLAIMED: that all 10 PS2 sites correspond to PC sites, or that every PC inline copy '
         'is byte-identical to the others.'),
    'cTextureBind::cTextureBind()':
        ('INLINED',
         't1190 no standalone PC body. (1) ORACLE KIND TAG: LR2.MAP marks `__ct__12cTextureBindFv` '
         '**(func,multidef)**, the header-inline tag. '
         '(2) NO ROOM ON PC: in the same in-order tiling it falls between '
         'cMultiFrameTexture::cMultiFrameTexture (PC 0x004be2f0 + 0x25, ending 0x004be315) and '
         'cMaterial::cMaterial (PC 0x004be320). The gap is ELEVEN bytes, all `90` - pure padding, '
         'and the PS2 body is 0x10. '
         '(3) IT IS UNCALLED EVEN ON PS2: **ZERO jal/j sites** image-wide, against 2 for '
         'cRenderer::SetOptions in the same compiland on the same scan - so the out-of-line copy '
         'is an unused emitted COMDAT even there, and the PC simply never emitted one. A '
         '16-byte default constructor is the shape that always inlines at its construction sites. '
         'NOT CLAIMED: WHERE cTextureBind objects are constructed on PC is not established here - '
         'the exclusion rests on the kind tag, the flush tiling and the zero call count, not on '
         'having found the inlined copies.'),
    # ---- t1187: scTriangle.cpp. The SECOND of the three Add*Collision header inlines.
    # t1185 treated the plane case as a one-off. It is the RULE in this compiland: the PC
    # inlined two of the three adders into fill-helpers and kept the third out of line.
    'scColl::AddEdgeCollision(const scVertex*,const scVertex*,const scTriangle*)':
        ('INLINED',
         't1187 no standalone PC body. (1) ORACLE KIND TAG: LR2.MAP marks '
         'AddEdgeCollision__6scCollFPC8scVertexPC8scVertexPC10scTriangle **(func,multidef)** - '
         'the header-inline tag - as it does both siblings. '
         '(2) THE PC BODY THAT SWALLOWED IT IS ROWED, so this is a positive account and not an '
         'argument from absence: 0x0050bc70 (0x22e). **THE RECORD ADDRESS IS THE DECIDER:** the '
         'oracle at 0x0022B380 returns `param_1 + i*0x13 + 0xb4` in int units = byte offset '
         '+0x2D0 + i*0x4C, and 0x0050bc70 writes its record at `param_8 + 0x2d0 + i*0x4c`. Same '
         'base, same stride - and distinct from the PLANE records at +0xc50 that the sibling '
         'helper 0x0050ba00 writes, so the two inlinings cannot be confused with each other. '
         'Also shared: the `edgeCount +0x1A94 < 0x20` cap, the +0x2C0 free-list pop, the two '
         'vertex pointers stored into the 0x10-byte edge record, and the FindEdge / '
         'FindPlaneWithEdge guard pair. '
         '(3) IT THEN KEEPS GOING, which is why it is not the symbol: the PC body fills the '
         'collision record (flags at +0x4a, the packed triangle index, a six-field vertex lerp, '
         'a normalise and a final scalar) where the oracle returns the record pointer for its '
         'caller to fill. '
         '(4) THE SIGNATURE SETTLES IT AND IS MEASURED: the mangled name declares THREE '
         'parameters; 0x0050bc70 is __cdecl with EIGHT stack arguments, scColl LAST. '
         'NOT CLAIMED: the sibling AddPointCollision is NOT covered by this entry - it has a real '
         'standalone PC body, rowed at 0x0050b910, and is the only one of the three that stayed '
         'out of line on both platforms.'),
    # ---- t1185: scTriangle.cpp. ONE header-inline symbol the PC compiler inlined away.
    # The PC and PS2 compilers split the SAME source lines at different boundaries, so there is
    # no 1:1 body to row. Recorded here rather than as a ps2_name on 0x0050ba00, because a row
    # would assert a body match that does not exist.
    'scColl::AddPlaneCollision(const scTriangle*)':
        ('INLINED',
         't1185 no standalone PC body. (1) ORACLE KIND TAG: LR2.MAP marks '
         'AddPlaneCollision__6scCollFPC10scTriangle **(func,multidef)** - the header-inline tag - '
         'as it does its two siblings AddPointCollision and AddEdgeCollision. '
         '(2) THE PC BODY THAT SWALLOWED IT IS ROWED, so this is a positive account and not an '
         'argument from absence: 0x0050ba00 (0x1c2) reproduces the PS2 body at 0x0022B0B0 step '
         'for step - the `planeCount +0x1A90 < 0x10` cap, the three-vertex loop calling FindPoint '
         '(0x0050bc00) and FindEdgeWithPoint (0x0050bbd0) and evicting each hit, the plane-array '
         '+0x280 scan comparing a dot product against 0.99, and the allocate-and-append tail '
         'through the free-list head +0x2C8 with the record at +0xc50 + i*0x4C. '
         '(3) IT THEN KEEPS GOING, which is exactly why it is not the symbol: PS2 '
         'AddPlaneCollision RETURNS the record pointer for its caller to fill, while 0x0050ba00 '
         'fills the record itself and returns 1/0. The PS2 inlined the filling helper into '
         'scTriangle::Intersect(const scSphere&,float,scColl&) const and kept AddPlaneCollision '
         'out of line; the PC did the opposite. '
         '(4) THE SIGNATURE SETTLES IT AND IS MEASURED: the mangled name declares ONE parameter, '
         'but 0x0050ba00 is __cdecl with SIX stack arguments (scColl LAST). At its only call site '
         '0x0050b5eb, ECX is PUSHED as an ordinary argument instead of carrying `this`, the '
         'caller cleans 24 bytes with `add esp,0x18`, and the body ends `ret 0`. A __thiscall '
         'member taking one parameter can be none of those. '
         'NOT CLAIMED: its two (func,multidef) siblings are NOT covered by this entry - '
         'AddPointCollision has a real standalone PC body, rowed at 0x0050b910, and '
         'AddEdgeCollision is still unrowed and still open work.'),
    # ---- t1180: IDX File System.cpp. NINE PS2-hardware symbols plus ONE inlined helper.
    # The compiland is deliberately NOT added to PS2_ONLY_COMPILANDS: one of its symbols
    # (cPS2IDXInterface::Decompress, 0x004e7bb0) IS on the PC, so a file-level 'no PC
    # counterpart' claim would be measurably false. See each entry for its own argument.
    'EE_CommandLoop(unsigned int,void*,int)':
        ('PS2-ONLY',
         't1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be. **THIS SYMBOL IS PS2 HARDWARE BY CONSTRUCTION** and cannot exist on the PC: it runs on the Emotion Engine as a command pump for the IOP-side IDX thread; the EE/IOP split is PS2 silicon.'),
    'EE_IDX_Thread()':
        ('PS2-ONLY',
         't1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be. **THIS SYMBOL IS PS2 HARDWARE BY CONSTRUCTION** and cannot exist on the PC: an Emotion Engine thread entry. The PC has no EE and no such thread.'),
    'cFileSystemSif::cFileSystemSif()':
        ('PS2-ONLY',
         't1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be. **THIS SYMBOL IS PS2 HARDWARE BY CONSTRUCTION** and cannot exist on the PC: SIF is the PS2\'s Sub-system InterFace, the EE<->IOP bus; the compiland\'s gSifClient global is its client handle. There is no SIF on the PC and no sceSifInit import.'),
    'cPS2IDXInterface::OpenDiscFile(const sFileName&,int&)':
        ('PS2-ONLY',
         't1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be. **THIS SYMBOL IS PS2 HARDWARE BY CONSTRUCTION** and cannot exist on the PC: DVD access through the PS2 disc driver, alongside IdxCacheStartSector / IdxCacheEndSector. The PC opens files with CreateFileA.'),
    'cPS2IDXInterface::ReadDisc(int,int*,int,int)':
        ('PS2-ONLY',
         't1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be. **THIS SYMBOL IS PS2 HARDWARE BY CONSTRUCTION** and cannot exist on the PC: raw sector reads via the PS2 disc driver and pDmaPacketBuffer DMA packets. The PC reads with ReadFile.'),
    'cPS2IDXInterface::SetAudioStream(const sFileName&,int)':
        ('PS2-ONLY',
         't1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be. **THIS SYMBOL IS PS2 HARDWARE BY CONSTRUCTION** and cannot exist on the PC: PS2 streaming audio off the disc, with the Play/Pause/StopAudioStream trio and UNLOCK_DiscAccess beside it.'),
    'cPS2IDXInterface::~cPS2IDXInterface()':
        ('PS2-ONLY',
         't1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be. **THIS SYMBOL IS PS2 HARDWARE BY CONSTRUCTION** and cannot exist on the PC: the destructor of the PS2-hardware implementation class itself; no PC object is of this type, so nothing constructs or destroys one.'),
    'cIDXFileSystemInterface::~cIDXFileSystemInterface()':
        ('PS2-ONLY',
         't1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be. **THIS SYMBOL IS PS2 HARDWARE BY CONSTRUCTION** and cannot exist on the PC: the abstract interface\'s destructor. NOT CLAIMED that the interface is meaningless on the PC - only that the PC implements file access through cFile/cFileCat instead, and no rowed PC function belongs to cIDXFileSystemInterface.'),
    'cIDXFileSystemInterface::GetIDXFileSystem()':
        ('PS2-ONLY',
         't1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be. **THIS SYMBOL IS PS2 HARDWARE BY CONSTRUCTION** and cannot exist on the PC: the factory returning the singleton PS2 implementation (its Interface$1650 / init$1652 local statics are in this same compiland). The PC has no instance to return.'),
    'cPS2IDXInterface::lCopyMemory(unsigned char*,unsigned char*,unsigned int)':
        ('INLINED',
         't1180 **INLINED, and this one is NOT a platform exclusion** - it is the only member of the IDX File System.cpp residue that is platform-independent, a plain byte copy (unsigned char*, unsigned char*, unsigned int). **THE EVIDENCE IS THE PC DECOMPRESSOR\'S CALL LIST: it is EMPTY.** cPS2IDXInterface::Decompress is rowed at 0x004e7bb0 (0x20c) and init_decode.call_targets finds ZERO calls in it, while the PS2 body of the same function is the natural and only caller of lCopyMemory. So MSVC expanded the copy in place. NOT CLAIMED: that the PC copy is instruction-for-instruction the PS2 loop - the row records Decompress as REIMPLEMENTED at 84.1% with its residual localised to the multi-byte backref block, and that is where such a copy would live. t1180 IDX File System.cpp. **THE COMPILAND IS NOT WHOLLY PS2-ONLY, WHICH IS WHY THESE ARE LISTED INDIVIDUALLY RATHER THAN VIA PS2_ONLY_COMPILANDS:** exactly ONE of its 42 addressed symbols reached the PC - cPS2IDXInterface::Decompress, rowed at 0x004e7bb0 (0x20c, REIMPLEMENTED 84.1%, src/file/IDXFileSystem.cpp). A file-level exclusion would assert \'no PC counterpart\' and that is measurably false. **THE STRUCTURAL EVIDENCE: THERE IS NO CONTIGUOUS PC RUN FOR THIS TU.** 0x004e7bb0 sits alone between cObjectList::DoNetworkStoreRecall, ShowFatalMessageBox, GetSystemMemory and cSurfaceManager::GetpSurface - unrelated functions. This project\'s own rule is that the unit is a CONTIGUOUS ADDRESS RANGE, so a lone function means the PC linked ONE routine from this source and nothing else: the platform-independent decompressor, without the hardware. **THE PC-SIDE POSITIVE ACCOUNT, MEASURED, NOT INFERRED FROM NAMES:** the PC binary imports Win32 CreateFileA / ReadFile / SetFilePointer / CloseHandle / GetFileSize and contains NEITHER sceSifInit NOR sceCdRead; and the file-I/O role is filled by the cFile / cFileCat family - 21 rowed functions, all byte-DONE, with cFile::OpenFile 0x004a21f0 chaining through cFileCat::GetFileCat, cFileCat::OpenReleaseFile and cFileCat::RegisterFileForReading. The role is occupied by different classes, so these symbols have nothing to be.'),
    # ---- t1162: Game Control.cpp's LAST TWO entries, both constructors, both INLINED.
    # This CLOSES Game Control.cpp. t1019 explicitly deferred the first of these ("left for a
    # tick that can look at it properly"); this is that tick.
    # ⭐⭐ THE METHOD THAT WORKED, AND IT IS REUSABLE: a constructor that builds a fixed-size
    # ARRAY member does not vanish when it is inlined -- MSVC6 hands the job to the toolchain
    # helper `vector constructor iterator` (0x00401020), and the call site pushes the element
    # COUNT and the element SIZE as literal immediates. So the PS2 loop bounds become PC
    # push-immediates, and the search is an exact-value search, not a similarity search.
    # An index of all 81 vector-ctor-iterator sites in .text, keyed on (count, size), located
    # both of these outright; only 5 sites carry (0x24, 0x14) and only 2 carry (0x19, 0x18).
    'sBrickCreationWrapper::sBrickCreationWrapper()':
        ('INLINED',
         't1162 no standalone PC body; expanded at FIVE separate sites. '
         '(1) THE ORACLE SAYS SO DIRECTLY: LR2.MAP tags __ct__21sBrickCreationWrapperFv as '
         '**(func,multidef)** - the header-inline kind tag - and carries a .mwcats discarded '
         'duplicate in Network Control.cpp. '
         '(2) THE PS2 BODY IS A SHAPE WITH TWO LITERAL NUMBERS IN IT. PS2 0x002B5D40, 0x2c: '
         'addiu r2,r4,0x24 / addiu r3,r4,0x2f4 / addiu r2,r2,0x14 / backward branch - a loop over '
         'the member array at +0x24..+0x2f4 with stride 0x14, i.e. 36 elements of 20 bytes, since '
         '0x2f4 - 0x24 = 0x2d0 = 0x24 * 0x14 exactly. '
         '(3) THE PC CALL-TREE SEARCH WAS RUN AND IT FOUND THEM (not an argument from absence). '
         'Of 81 vector constructor iterator sites in .text, exactly FIVE push count=0x24 and '
         'size=0x14 - both numbers bit-exact against the PS2 loop - all five with the same trivial '
         'element ctor 0x00409190: 0x00407118 and 0x0040715d in cGameManager::cGameManager, '
         '0x00411083 in cStoryManager::cStoryManager, 0x00467ccf in cCarBuilderManager::Initialise, '
         'and 0x00493633 in cNetworkControl::cNetworkControl. '
         '⭐ THE ORACLE PREDICTED THE FIFTH ONE: the only .mwcats duplicate is filed under Network '
         'Control.cpp, and cNetworkControl::cNetworkControl is exactly where the PC expansion '
         'appears. That is the oracle and the PC binary agreeing on WHICH compiland inlined it. '
         '(4) NO SHARED OUT-OF-LINE BODY EXISTS: all five hosts are large, already-rowed, '
         'independently named functions, and none of them is a thin forwarder to a common ctor. '
         'The two sites inside cGameManager::cGameManager sit under outer loops of 0x28 and 0x8 '
         'iterations, i.e. arrays OF wrappers, each wrapper ctor expanded in place.'),
    'cBestTimes::cBestTimes()':
        ('INLINED',
         't1162 no standalone PC body; all three of its loops are expanded inside ONE function, '
         'cGameManager::cGameManager(sInitGameManager*) at PC 0x00406fa0. '
         '(1) THE ORACLE SAYS SO DIRECTLY: LR2.MAP tags __ct__10cBestTimesFv as **(func,multidef)**. '
         '(It carries ZERO .mwcats duplicates, consistent with a single instantiating compiland.) '
         '(2) THE PS2 BODY, 0x002B5D70, 0xa0: three near-identical loops, each calling '
         'jal 0x00324FB0 = sPlayerName::sPlayerName() and then storing lui 0xbf80 = -1.0f at +0x14 '
         'of an 0x18-stride element, over +0..+0x258, +0x258..+0x4b0 and +0x4b0..+0x708. '
         '0x258 = 0x19 * 0x18, so each array is 25 records of 24 bytes. '
         '(3) THE PC SIDE MATCHES ON FOUR INDEPENDENT NUMBERS. cGameManager::cGameManager does '
         'lea ebp,[esi+0x374] (the cBestTimes subobject) and then: array 1 FULLY INLINE at '
         '0x004070c0 - call the element ctor, mov dword ptr [ebx+0x14],0xbf800000, add ebx,0x18, '
         'dec eax, jnz, with the count 0x19 in [esp+0x14]; array 2 at 0x004070e9 as '
         'push 0x004071a0 / push 0x19 / lea ecx,[ebp+0x258] / push 0x18 / push ecx / call the '
         'iterator; array 3 at 0x004070fe as push 0x004071a0 / push 0x19 / add ebp,0x4b0 / '
         'push 0x18 / push ebp / call the iterator. The stride 0x18, the count 0x19, and BOTH base '
         'displacements 0x258 and 0x4b0 are bit-exact against the PS2 loop bounds. '
         '(4) THE ELEMENT CTOR IS THE PS2 LOOP BODY LIFTED OUT, AND IT IS NOW ROWED. 0x004071a0 '
         '(0x13, newly rowed this tick) is push esi / mov esi,ecx / call 0x0040aef0 / '
         'mov dword ptr [esi+0x14],0xbf800000 / mov eax,esi / pop esi / ret, and 0x0040aef0 is the '
         'rowed sPlayerName::sPlayerName() carrying ps2_addr 0x00324fb0 - the exact jal target in '
         'the PS2 body. MSVC6 had to materialise it only because the iterator helper takes a '
         'FUNCTION POINTER; the first loop, which needs no pointer, was inlined outright. '
         '(5) CLOSED-SET CROSS-CHECK ON THE THREE ARRAYS: the oracle gives cBestTimes exactly '
         'three accessor families - GetBestLapTime/SetBestLapTime, GetBestRaceTime/SetBestRaceTime, '
         'GetBestBonusTime/SetBestBonusTime - one per array, and the -1.0f is the no-time sentinel.'),
    # ---- t1161: the THREE destructors t1160 withheld, now settled -- Game Control.cpp's
    # destructor family is complete at 5 of 5, all NOT-EMITTED, all on the same evidence.
    # ⛔⛔ WHY t1160 COULD NOT DO IT, AND IT WAS THE INSTRUMENT: t1160 located a class's PC
    # vtable by CLUSTERING its rowed methods and walking back to a table start. That is a
    # STATISTICAL anchor, and it failed twice -- for cReverbAreaManager it walked back to
    # 0x00531188 and reported "0 own-class slots, not its table", when the real table is
    # 0x00531248, 0xc0 further on.
    # ⭐⭐ A CONSTRUCTOR STORES ITS CLASS'S VPTR. That is a DEFINITIONAL anchor and it was
    # available the whole time: cPauseModeDetector::cPauseModeDetector (0x00407f00) stores
    # 0x0052f63c and cReverbAreaManager::cReverbAreaManager (0x0043d720) stores 0x00531248.
    # One instruction each, no statistics.
    # For cLegoPauseDetector, which has no rowed constructor, its single rowed method
    # UpdateObject (0x0040b4e0) appears in EXACTLY ONE vtable slot, 0x0052f604; taking that as
    # slot 6 (its index in the other four tables) gives base 0x0052f5ec, and slots 1, 4 and 7
    # then land simultaneously on cObject::StoreSubFrameState, cObject::InitialiseObject and
    # cObject::ShutDownObject -- a wrong base does not produce three simultaneous hits on the
    # expected base methods.
    # ALL THREE TABLES HOLD 0x004534e0 AT SLOT 0 -- the shared base scalar-deleting destructor
    # (cObject::~cObject() [??_G], 0x1e bytes, in 55 vtable slots image-wide). A class whose
    # slot 0 is the base ??_G destroys as a plain cObject, so no derived destructor was emitted.
    # The PS2 bodies are the trivial re-seat-own-vptr-and-call-base form measured at t1160.
    'cPauseModeDetector::~cPauseModeDetector()':
        ('NOT-EMITTED',
         't1161 no PC body. PS2 0x002B7970, 0x60, storing __vt 0x0039CB60. Its PC vtable is '
         '0x0052f63c -- read straight out of its own constructor at 0x00407f00, which stores that '
         'address as the vptr -- and slot 0 holds the shared base ??_G 0x004534e0.'),
    'cLegoPauseDetector::~cLegoPauseDetector()':
        ('NOT-EMITTED',
         't1161 no PC body. PS2 0x002B7EC0, 0x70 (the 0x70 variant: it stores a second vptr for '
         'its extra base before the same tail). Its PC vtable is 0x0052f5ec, located from its one '
         'rowed method UpdateObject at the single slot 0x0052f604 and confirmed by slots 1/4/7 '
         'landing on cObject::StoreSubFrameState / InitialiseObject / ShutDownObject. Slot 0 '
         'holds the shared base ??_G 0x004534e0.'),
    'cReverbAreaManager::~cReverbAreaManager()':
        ('NOT-EMITTED',
         't1161 no PC body. PS2 0x002B7F90, 0x60, storing __vt 0x003A04D0. Its PC vtable is '
         '0x00531248 -- read out of its own constructor at 0x0043d720 -- with TWO anchors, since '
         'slot 6 also holds its own UpdateObject at 0x0043d8d0. Slot 0 holds the shared base ??_G '
         '0x004534e0. (t1160 mislocated this table at 0x00531188 by clustering and wrongly '
         'reported the class as unresolvable.)'),
    # ---- t1160: two of Game Control.cpp's five unrowed destructors, settled together.
    # LR2.MAP gives Game Control.cpp FIVE destructors of 0x60/0x70 for classes that live
    # elsewhere (cPauseModeDetector, cLegoPauseDetector, cKillSphereSupervisor,
    # cReverbAreaManager, cCollisionSFXManager) -- the .obj that instantiated them, not the
    # .obj that declares the class.
    # ⭐ THE FOUR 0x60 BODIES DIFFER IN EXACTLY ONE WORD, AT +0x20, AND IT IS THE VPTR:
    #     cPauseModeDetector    addiu -> 0x0039CB60 = cPauseModeDetector::__vt
    #     cKillSphereSupervisor addiu -> 0x0039CEC0 = cKillSphereSupervisor::__vt
    #     cReverbAreaManager    addiu -> 0x003A04D0 = cReverbAreaManager::__vt
    #     cCollisionSFXManager  addiu -> 0x003A0EA0 = cCollisionSFXManager::__vt
    # So each is the trivial destructor that only re-seats its own vptr and calls the base.
    # ⛔ THAT IS WHY THEY CANNOT ICF-FOLD (unlike t1159's InitialiseObject pair, which carried
    # no class constant): each body holds a different address. Yet the PC has no body for them
    # AT ALL -- because MSVC6 did not emit them, the vptr re-seat being dead on a destruction
    # path. Measured from the PC vtables, NOT assumed:
    #   cKillSphereSupervisor -> table 0x00535d18, identified by TWO own-class slots (slot 4
    #     InitialiseObject 0x004b5490, slot 7 ShutDownObject 0x004b54c0). Slot 0 holds
    #     0x004534e0.
    #   cCollisionSFXManager  -> table 0x00531120, identified by THREE own-class slots (slot 4
    #     InitialiseObject 0x0043ca10, slot 7 ShutDownObject 0x0043cc80, slot 20 GetObjectSize
    #     0x0043ca00). Slot 0 holds 0x004534e0.
    # And 0x004534e0 is the SHARED BASE scalar-deleting destructor -- it is `cObject::~cObject()
    # [scalar deleting destructor]`, 0x1e bytes, calling cObject::~cObject() then operator
    # delete, and it appears in **55** vtable slots image-wide. A class whose slot 0 is the base
    # ??_G destroys as a plain cObject: there is no derived destructor to reconstruct.
    # ⚠ THE OTHER THREE ARE NOT BANKED. cReverbAreaManager's candidate table has ZERO own-class
    # slots, so it is not that class's vtable and the question is open; cPauseModeDetector and
    # cLegoPauseDetector have one rowed method each, which is not enough to find a table. Three
    # answers were available and two were taken.
    'cKillSphereSupervisor::~cKillSphereSupervisor()':
        ('NOT-EMITTED',
         't1160 no PC body. The PS2 body (0x002B7F30, 0x60) is the trivial destructor that only '
         'stores its own __vt (0x0039CEC0) and calls the base -- byte-identical to three sibling '
         'destructors except that one word. On the PC its vtable (0x00535d18, identified by its '
         'own InitialiseObject at slot 4 and ShutDownObject at slot 7) holds the SHARED base '
         'scalar-deleting destructor 0x004534e0 at slot 0, which is used by 55 vtables and '
         'destroys as a plain cObject. MSVC6 did not emit the derived destructor.'),
    'cCollisionSFXManager::~cCollisionSFXManager()':
        ('NOT-EMITTED',
         't1160 no PC body, same evidence as cKillSphereSupervisor above. PS2 0x002B94D0, 0x60, '
         'storing __vt 0x003A0EA0. Its PC vtable 0x00531120 is identified by THREE own-class '
         'slots (InitialiseObject, ShutDownObject, GetObjectSize) and holds the shared base '
         '??_G 0x004534e0 at slot 0.'),
    # ---- t1154: Network.cpp CLOSED (its last four entries). A CLASS-LEVEL fact, measured over
    # the whole class rather than the four the residue happened to surface.
    # cNetworkManager has **34 .text symbols in LR2.MAP, and every single one is a STUB.**
    # Decoded exhaustively, they collapse to FIVE distinct instruction patterns:
    #     size 0x8  x14   jr ra / nop                         -> return void
    #     size 0x8  x9    jr ra / <MMI, rd=v0, rs=rt=zero>    -> return 0
    #     size 0x8  x7    jr ra / li v0,1                     -> return 1
    #     size 0xc  x3    sw zero,0(a2) / jr ra / li v0,1     -> zero one out-param, return 1
    #     size 0xc  x1    sw zero,0(t1) / jr ra / <v0 = 0>    -> zero one out-param, return 0
    # ZERO of the 34 do anything else.  The PS2 build ships the networking INTERFACE with empty
    # bodies, so there is no PS2 implementation to correlate a PC body against.
    # ⭐ WHY ONLY FOUR OF THE 34 EVER APPEARED AS RESIDUE: the residue metric drops oracle
    # symbols of PS2 size <= 8 as too small to be work.  These four are 0xc purely because they
    # zero an out-parameter before returning -- ONE extra instruction.  The filter split a
    # completely homogeneous stub class 30/4, and the four are not different in kind from the
    # thirty it already excludes.
    # ⚠ WHAT THIS DOES NOT SAY: that the PC lacks networking.  The PC build uses DirectPlay and
    # may well have real implementations; they are simply not reachable FROM THIS ORACLE, because
    # the oracle body is empty.  Anything found on the PC side here is PC-only work, not a
    # correlation target, and must be driven from the PC side.
    'cNetworkManager::GetDevices(cNetworkDeviceDescription*,int&)':
        ('PS2-STUB-CLASS',
         't1154 the PS2 body is `sw zero,0(a2) / jr ra / li v0,1` -- it zeroes the count '
         'out-parameter and returns 1. All 34 cNetworkManager methods are stubs of this kind '
         '(30 of size 8, 4 of size 0xc); nothing in the class is implemented on PS2, so there is '
         'no oracle behaviour to reconstruct.'),
    'cNetworkManager::GetServiceProviders(cNetworkProviderDescription*,int&)':
        ('PS2-STUB-CLASS',
         't1154 byte-identical stub to GetDevices: `sw zero,0(a2) / jr ra / li v0,1`. See the '
         'class census in the header comment above.'),
    'cNetworkManager::GetSessions(cNetworkSessionDescription*,int&)':
        ('PS2-STUB-CLASS',
         't1154 byte-identical stub to GetDevices: `sw zero,0(a2) / jr ra / li v0,1`. See the '
         'class census in the header comment above.'),
    'cNetworkManager::TransmitMessage(unsigned char*,int,int,int,unsigned int&)':
        ('PS2-STUB-CLASS',
         't1154 stub: `sw zero,0(t1) / jr ra / <v0 = 0>` -- zeroes the message-id out-parameter '
         'and returns 0. The delay-slot word 0x70001628 is an EE MMI-class instruction with '
         'rd = v0 and rs = rt = zero, i.e. the compiler\'s zeroing idiom; it is read by FIELD '
         'here, not by mnemonic, and the claim made is only that it writes v0 from two zero '
         'registers.'),
    # ---- t1153: Lego Car.cpp CLOSED (its last three entries), all one shape.
    # These are the sInit* header constructors. The oracle says so DIRECTLY, twice over:
    #   (a) the kind column marks each **(func,multidef)** - the header-inline tag; and
    #   (b) LR2.MAP lists the DISCARDED DUPLICATES by compiland in `.mwcats_` sections, so the
    #       count of .obj files that emitted each one is readable: sInitCObject copy ctor 3,
    #       sInitMobilePhysics copy ctor 3, sInitAtomPhysics(Vector,Quaternion,f,f,i) ELEVEN
    #       (Minifigs, Lego Car Bricks, Lego Weapons, Weapon Slizer, Weapon CorkScrew, Weapon
    #       Bloodhound, Lego Mech Racer and more). EE-gcc emitted one copy per TU and the linker
    #       kept Lego Car.cpp's; that is what a header inline looks like in this map.
    # ⭐ AND THE PC SIDE WAS SEARCHED, NOT ASSUMED (t1153): every table body that builds one of
    # these structs was decoded (tools/init_decode.py) and its call tree read. 31 bodies perform
    # a >=2-part struct copy, and EVERY ONE OF THEM DOES IT WITH `rep movsd` INLINE. Their only
    # calls are String24::String24(const char*) x73, sDirectoryName::sDirectoryName(const char*)
    # x31, String24::String24() x5, and the receiving object's own constructor. There is no
    # shared sInit* copy-constructor call anywhere in the vein, which is what an out-of-line PC
    # body would have produced. Directly observed at t1144 in 0x0045b8c0 before it was measured
    # here at scale.
    'sInitCObject::sInitCObject(const sInitCObject&)':
        ('INLINED',
         't1153 header inline. LR2.MAP kind tag (func,multidef) with 2 discarded .mwcats copies '
         'beside the kept Lego Car.cpp one. On the PC every sInitCObject copy is emitted INLINE '
         'as `rep movsd` -- measured over the 31 table bodies that build one, whose only calls '
         'are the String24/sDirectoryName constructors and the receiving object ctor. No PC '
         'out-of-line body exists to row.'),
    'sInitMobilePhysics::sInitMobilePhysics(const sInitMobilePhysics&)':
        ('INLINED',
         't1153 header inline, same evidence as the sInitCObject copy constructor above: '
         '(func,multidef) with 2 discarded .mwcats duplicates, and the PC inlines the copy. '
         'A member-wise copy of a POD-ish init struct is exactly what MSVC6 expands in place.'),
    'sInitAtomPhysics::sInitAtomPhysics(const Vector&,const Quaternion&,float,float,int)':
        ('INLINED',
         't1153 header inline, and the clearest of the three: (func,multidef) with TEN discarded '
         '.mwcats duplicates (Minifigs.cpp, Lego Car Bricks.cpp, Lego Weapons.cpp, Weapon '
         'Slizer.cpp, Weapon CorkScrew.cpp, Weapon Bloodhound.cpp, Lego Mech Racer.cpp among '
         'them) against the one kept in Lego Car.cpp -- eleven .obj files emitted the same '
         'header body. The PC builds these structs inline; no out-of-line body exists to row.'),
    # t1046 -- Race Start.cpp CLOSED (its last entry). A new shape: the CLASS LAYER ITSELF IS ABSENT
    # from the PC build, which is why every route tried at t1041 found nothing.
    'cRaceStartPos::~cRaceStartPos()':
        ('PC-CLASS-LAYER-ABSENT',
         't1046 no PC body because cRaceStartPos HAS NO PC VTABLE - the derived layer does not exist '
         'in the PC build, so there is no slot 0 to hold a destructor. '
         '(1) WHY EVERY ROUTE FAILED AT t1041, now explained rather than merely observed: zero rowed '
         'PC methods (--anchors NO-ROWS), and its __vt 0x0039CAF0 (0x5c = 2 EGCS header words + 21 '
         'slots) has NO pure slots, so the t1040 abstract route does not apply either. Both tools '
         'were right; the class simply is not there. '
         '(2) ON PS2 IT IS VTABLE-DISPATCHED: reading __vt 0x0039CAF0 directly gives 21 slots with '
         'slot 0 = 0x002b59c0, the destructor itself, and slot 20 = cRaceStartPos::GetObjectSize '
         '0x002b5a40. Zero jal callers, consistent with slot-0 dispatch. '
         '(3) THE CONSTRUCTION PATH IS ROWED ON BOTH SIDES AND SHOWS THE MISSING LAYER DIRECTLY. '
         'PS2 cRegisterRaceStartPos::MakeGameObj 0x002B58C0 allocates 0x74 and stores THREE vptrs in '
         'order: __vt__cPositionalObj, then __vt__cDirectionalObj, then __vt__cRaceStartPos - the '
         'textbook base-to-derived chain, the LAST store being the real class. Its PC twin '
         '0x0040ecb0 (0x80, IDENTIFIED) allocates THE SAME 0x74 and contains only TWO .rdata '
         'constants: 0x0052f848 at +0x52 and 0x0052f7f4 at +0x72. **The third store is absent.** '
         '(4) AND BOTH PC STORES ARE IDENTIFIED, so this is not a case of not recognising the third '
         'table: 0x0052f848 is a 21-slot table whose slot 20 is cPositionalObj::GetObjectSize '
         '0x0040ed40, and 0x0052f7f4 is a 21-slot table whose slot 20 is cDirectionalObj::'
         'GetObjectSize 0x0040ed50. They are ADJACENT (the first ends exactly where the second '
         'begins, and the second ends on a float), both match a 0x5c __vt, and BOTH GetObjectSize '
         'rows are byte-DONE with PS2 addresses from another TU - so both classes are genuine and '
         'oracle-attested, not mis-namings of cRaceStartPos. '
         '(5) THE SAME 0x74 ALLOCATION on both sides means the object LAYOUT is unchanged - the PC '
         'keeps the fields (including the +0x70 write) and simply leaves the object as a '
         'cDirectionalObj. It is the vtable layer, not the data, that is missing.'),
    # ═══ t1045 -- CinematicCamera.cpp CLOSED (3 entries). All three destructors fold onto cObject's
    # own ??_G 0x004534e0, and ALL THREE TABLES ARE LOCATED AND CONTIGUOUS:
    #     0x00532310  cCinematicCamera      22 slots   (__vt 0x60 = 2 hdr + 22)  -> ends 0x00532368
    #     0x00532368  cCinematicTarget      20 slots   (__vt 0x58 = 2 hdr + 20)  -> ends 0x005323b8
    #     0x005323b8  cNULLCinematicCamera  22 slots   (__vt 0x60 = 2 hdr + 22)  -> ends 0x00532410
    # Every length matches the oracle EXACTLY and each table's end is the next one's start, so the
    # three are mutually bounding - a stronger check than any one of them alone. Each base is
    # falsification-tested at exactly ONE .text storing site. All three PS2 destructors have the
    # identical callee set {cObject::~cObject 0x00216170, operator delete}, matching slot 0.
    #
    # ⭐ HOW THE TABLES WERE FOUND, given the census called this class PARTIAL: cCinematicCamera's
    # InitialiseObject and ShutDownObject each occur TWICE in .rdata, so the multi-anchor rule
    # (which requires a UNIQUE occurrence) correctly refused to solve a base from them. But the two
    # occurrences are consistent - 0x00532320-0x10 and 0x0053232c-0x1c both give 0x00532310, and the
    # second pair both give 0x005323b8 - i.e. the duplication is the DERIVED class inheriting them,
    # not noise. CanFilmPosition and HasTrackSpline occur ONCE each, at slots 20 and 21 of the first
    # table, which names it.
    'cCinematicCamera::~cCinematicCamera()':
        ('0x004534e0',
         't1045 no PC body of its own - slot 0 of its vtable 0x00532310 holds cObject\'s own ??_G. '
         'THE TABLE NAMES ITSELF with FOUR of the class\'s own overrides: slot 4 InitialiseObject '
         '0x0045b3d0, slot 7 ShutDownObject 0x0045b4a0, slot 20 CanFilmPosition 0x0045b4c0, slot 21 '
         'HasTrackSpline 0x0045b3c0 - so the majority tally (which says cObject 6, cTexture 5, '
         'cCinematicCamera 4, i.e. the BASE again) is not relied on. 22 slots against __vt 0x60. '
         'PS2 callee set {cObject::~cObject, operator delete}.'),
    'cCinematicTarget::~cCinematicTarget()':
        ('0x004534e0',
         't1045 no PC body of its own - slot 0 of its vtable 0x00532368 holds cObject\'s own ??_G. '
         'The table is 20 slots, matching __vt 0x58 = 2 EGCS header words + 20, and it is bounded on '
         'BOTH sides by the other two CinematicCamera.cpp tables (it begins exactly where '
         'cCinematicCamera\'s ends and ends exactly where cNULLCinematicCamera\'s begins). One '
         '.text storing site. PS2 callee set {cObject::~cObject, operator delete}.'),
    'cNULLCinematicCamera::~cNULLCinematicCamera()':
        ('0x004534e0',
         't1045 no PC body of its own - slot 0 of its vtable 0x005323b8 holds cObject\'s own ??_G. '
         '22 slots against __vt 0x60, ending at 0x00532410. It carries cCinematicCamera\'s '
         'InitialiseObject and ShutDownObject at slots 4 and 7 - INHERITED, which is exactly why '
         'those two methods occur twice in .rdata and why the multi-anchor rule declined them. One '
         '.text storing site. PS2 callee set {cObject::~cObject, operator delete} (its body is 0x70 '
         'rather than 0x60, the only one of the three that differs, and it still folds to the same '
         'hub - the extra PS2 bytes are not a PC distinction).'),
    # ═══ t1043 -- scInterface Implementation.cpp CLOSED (2 entries) ═══════════════════════════════
    'ciCollisionSystem::~ciCollisionSystem()':
        ('0x004b96d0',
         't1043 no PC body of its own - it folds onto the ??_G of its BASE, cCollisionSystem, which '
         't1040 rowed at 0x004b96d0. '
         '(1) THE TABLE IS LOCATED BY THE t1009 WINDOW SCAN and named by SEVEN of its own overrides. '
         'ciCollisionSystem was PARTIAL in the t1032 census (7 methods occur in .rdata but none is '
         'slot-mapped, so no base could be SOLVED); the window scan needs no slot map. Its table is '
         '0x00535fa0 and reads: slot 1 FindCollision 0x004f4e40, slot 2 GetClosestMobiles, slot 3 '
         'RayIntersect, slot 4 UpdatePosition, slot 5 UpdateBox, slot 6 ClearAll, slot 7 RestObject '
         '- every one a ciCollisionSystem method. A table with seven of the class\'s OWN methods '
         'needs no majority tally. '
         '(2) THE LENGTH MATCHES THE ORACLE: exactly 8 slots (slot 8 is already the next table, '
         '0x00535fc0), against LR2.MAP ciCollisionSystem::__vt size 0x28 = 10 words = 2 EGCS header '
         'words + 8. '
         '(3) FALSIFICATION: the base is stored at exactly ONE .text site, 0x004b9600, inside '
         'InitCollisionSystem() 0x004b95e0 - the factory that builds it. '
         '(4) SLOT 0 IS 0x004b96d0, and ZERO PS2 jal callers - vtable-reached only. The folded body '
         'restores 0x00535fc0, the BASE\'s table, which is the standard trivial-derived-destructor '
         'shape where MSVC elides the redundant derived vptr store because the base destructor '
         'overwrites it immediately (same account as cForceContact at t1018/t1020). '
         '⭐ NOTE the pair: 0x00535fa0 (this concrete class, 8 real slots) sits IMMEDIATELY BEFORE '
         '0x00535fc0 (the abstract base, 1 real + 7 purecall), and both have 0x004b96d0 in slot 0.'),
    'scBoundingVolume::scBoundingVolume(const Vector&,const Vector&)':
        ('INLINED',
         't1043 no PC body - a 0x174 geometry constructor folded into its call sites. '
         '(1) scBoundingVolume has NO __vt in LR2.MAP and no rowed methods, so both vtable routes '
         'correctly decline; this is settled entirely from the caller side. '
         '(2) THREE PS2 jal sites in THREE callers, all with rowed PC twins, blocked=0. '
         '(3) TWO OF THE THREE HAVE ZERO UNROWED CALLEES: cCollisionShell::ResetBoundingBox '
         '0x004d7910 (0x2af, 3 callees) and cCollisionShell::cCollisionShell(cTerrain2*) 0x004d7be0 '
         '(0x2cf, 5 callees). Neither calls any out-of-line body. '
         '(4) ⚠ THE THIRD TWIN\'S THREE UNROWED CALLEES WERE READ, not dismissed by the caller-set '
         'argument (the t1041 rule - MSVC can inline at some sites and still outline at others). '
         'cCollisionObject::SetupAsRay 0x004d8460 calls 0x00404100 (0x19 - sets three dwords from '
         'three arguments, a Vector Set), 0x0043d1d0 (0x21 - scales a 3-float vector by a scalar) '
         'and 0x0043d230 (0x21 - component-wise subtraction of two 3-float vectors). All three are '
         'tiny Vector arithmetic helpers; none is a 0x174 two-Vector-reference constructor, and the '
         'SIZES alone (0x19/0x21/0x21 against a PS2 0x174) rule them out before the bodies do.'),
    # ═══ t1042 -- TGA Reader.cpp CLOSED (2 entries), and cBitmap has NO __vt at all ═══════════════
    # Neither vtable route applies here and the tool says so correctly: --anchors reports NO-ROWS
    # (cBitmap has zero rowed methods) and --abstract reports "NO __vt in LR2.MAP -- not a virtual
    # class". cBitmap is a plain data holder; both entries are settled from the caller side.
    'cBitmap::GetMipMapData(int,int)':
        ('INLINED',
         't1042 no PC body - folded into the one PC helper that needs it. '
         '(1) FOUR PS2 jal sites in TWO callers, both with rowed PC twins, blocked=0. '
         '(2) THE FIRST TWIN SETTLES IT BY SIZE ALONE: cTGABitmap::~cTGABitmap is PC 0x004f5a00 and '
         'is **FIVE BYTES**, with ZERO callees of any kind. On PS2 that destructor calls '
         'GetMipMapData TWICE (sites 0x00211284, 0x002112a8); five bytes cannot contain a call, let '
         'alone two. '
         '(3) THE SECOND TWIN WAS ALREADY READ AT t1022: cTGABitmap::GetPixelColor 0x004f5cc0 (0x7b) '
         'has 2 callees, ZERO unrowed, and its decompiled body calls exactly 0x004f5c40 '
         '(GetBitmapData) and 0x004ab2a0 (Fatal) - no GetMipMapData. On PS2 it calls GetMipMapData '
         'twice (0x002115ec, 0x002116f8). '
         '(4) AND THE MECHANISM IS VISIBLE, from the t1023 reading: PS2 GetMipMapData returns '
         'this->data when numMips < 2 and otherwise walks the mip levels; PC GetBitmapData '
         '0x004f5c40 reads *(int*)(this+4) - the data pointer - DIRECTLY, i.e. the fast path inlined '
         'with no loop. Same source construct, different lowering.'),
    'cBitmap::ChangeTo4BitIfPossible()':
        ('PS2-ONLY-CALLER',
         't1042 no PC body, and unusually the reason is that its ONLY caller does not exist on PC. '
         '(1) EXACTLY ONE PS2 jal site (0x002248e0), inside '
         'cPS2Renderer::UploadTexture(int,cTGABitmap&,eMapType,const char*) in PS2 Renderer '
         'Setup.cpp. screen_findable reports it as blocked=1 / "no usable twin" - correctly, because '
         'there is no PC twin to have. '
         '(2) cPS2Renderer HAS ZERO ROWED PC ROWS. The class does not exist in the PC build, which '
         'matches the established cPS2* platform-prefix convention already recorded in this dict for '
         'cPS2VideoInterface (PS2 Play Movie.c). The PC texture path is DirectX via cRenderer. '
         '(3) ⚠ AND THE PC PATH WAS CHECKED FOR A CALLER OF ITS OWN rather than assumed absent - '
         'this is the part that could have been skipped and should not be. A PS2-only caller means '
         'no CORRESPONDING call site, not that the PC never needs the function. Both PC texture '
         'entry points have EXHAUSTED callee sets with ZERO unrowed callees: '
         'cRenderer::CreateTGATexture 0x004bfb50 (0x18e, 4 callees) and cTexture::LoadMIPFile '
         '0x004bfa60 (0xe4, 2 callees). Nothing out of line exists for either to call. '
         '(4) 4-bit palette reduction is a PS2 VRAM economy; the PC has no equivalent constraint.'),
    # t1041 -- Car.cpp CLOSED (its last entry).
    'sInitAtomPhysics::sInitAtomPhysics(const sInitAtomPhysics&)':
        ('INLINED',
         't1041 no PC body - a POD copy constructor MSVC folds into every site. '
         '(1) THE ORACLE SAYS SO DIRECTLY: __ct__16sInitAtomPhysicsFRC16sInitAtomPhysics is tagged '
         '**(func,multidef)** - the header-inline kind tag - with .mwcats copies in Lego Car.cpp and '
         'Minifigs.cpp. '
         '(2) THIRTY-NINE PS2 jal sites, so absence on the PC side is meaningful rather than a thin '
         'sample. The callers split in two: THREE rowed .text twins, and a long tail of '
         '__sinit_*.cpp static initializers (Minifigs, Lego Weapons, Weapon Bloodhound, Lego Mech '
         'Racer, Actor Factory, Lego Berg Racer, Weapon Icespikes...). The __sinit callers have NO '
         'ROWED TWIN by nature - their PC counterparts are dynamic-initializer bodies reached only '
         'through the CRT table - so they can neither confirm nor refute, and are not leaned on. '
         '(3) TWO OF THE THREE REAL TWINS HAVE **ZERO** UNROWED CALLEES: cLegoCar::InitialiseObject '
         '0x004409a0 (0x1b54, 15 distinct callees) and cLegoCar::CreateALegoCar 0x00443360 (0x330, '
         '3 callees). A 0x1b54 body making 15 calls is a large sample in which an out-of-line copy '
         'constructor would have to appear, and it does not. '
         '(4) ⚠ THE THIRD TWIN HAS THREE UNROWED CALLEES, AND ALL THREE WERE READ AND REJECTED ON '
         'THEIR BODIES rather than dismissed by the caller-set argument alone (the t1037 rule - '
         'MSVC can inline at some sites and still emit an out-of-line copy for others, so "the other '
         'twins do not call it" is not by itself enough): cCarBrickManager::InitialiseObject '
         '0x0043eb90 calls 0x0043eac0, which ZEROES 17 dwords - a clear, not a copy, since a copy '
         'constructor must READ a source; 0x0043f1c0, a component-wise MINIMUM of two 3-float '
         'vectors; and 0x0043f200, its MAXIMUM counterpart - a bounding-box expansion pair. None is '
         'a copy constructor. '
         'NOTE the sibling in Lego Car.cpp, sInitAtomPhysics::sInitAtomPhysics(const Vector&,const '
         'Quaternion&,float,float,int) (ps2 0x00283C30, 0x4c, sites=14 twins=2), is ALSO '
         '(func,multidef) and screens EMPTY, but is NOT banked here - it is a different overload in '
         'a different TU and gets its own evidence.'),
    # ═══ t1038 -- CinematicDirector.cpp CLOSED (2 entries) ════════════════════════════════════════
    #
    # ⛔⛔ TOOL DEFECT FOUND AND FIXED HERE: vtable_owner's slot test required `w % 16 == 0`, but
    # MSVC fills a PURE-VIRTUAL slot with `_purecall`, which lives in the statically-linked CRT and
    # is NOT 16-aligned. So the reader reported "table ends here" at the FIRST pure slot and EVERY
    # ABSTRACT-BASE TABLE READ AS ONE SLOT. cCinematicGameInterface's table read as 1 slot; with
    # purecall accepted it reads exactly SIX, matching the oracle __vt 0x20 = 2 header words + 6.
    # `_purecall` = 0x0051a08f, identified by frequency: 241 occurrences in .rdata, and the tool now
    # DETECTS it (most frequent non-16-aligned .text-range value) rather than hard-coding it.
    # ⭐ This also explains t1031: the hunt for a purecall signature in Sound Engine.cpp found nothing
    # because it was scanning for 16-ALIGNED code pointers. Sound Engine's hold may be re-openable.
    'cCinematicGameInterface::~cCinematicGameInterface()':
        ('0x0045c340',
         't1038 no PC body of its own - it folds onto the DERIVED class\'s byte-DONE ??_G. '
         '(1) TWO TABLES exist, and the ownership rule separates them: 0x00532488 is stored by '
         'cCinematicGameInterfaceLR2::cCinematicGameInterfaceLR2() at site 0x0045c334, so it is the '
         'DERIVED class\'s (6 slots: ??_G, two shared stubs, then GetNumViewports / '
         'GetViewportCamera / BuildShotList, all rowed to LR2). 0x005324a0 is stored by '
         'cCinematicGameInterfaceLR2::~cCinematicGameInterfaceLR2() at 0x0045c34b - a destructor '
         'restoring a vptr - and per the t1019 rule the table a ??_G restores belongs to that '
         'class, i.e. 0x005324a0 is the ABSTRACT BASE\'s. '
         '(2) THE BASE TABLE IS PROVABLY ABSTRACT AND THE ORACLE SIZE MATCHES EXACTLY: slot 0 is the '
         'destructor and slots 1-5 are all _purecall 0x0051a08f. Six slots against LR2.MAP\'s '
         'cCinematicGameInterface::__vt 0x0039BC20 size 0x20 = 2 EGCS header words + 6. '
         '(3) SLOT 0 IS 0x0045c340, which is rowed and **byte-DONE** as '
         'cCinematicGameInterfaceLR2::~cCinematicGameInterfaceLR2() [scalar deleting destructor] - '
         'so the base\'s destructor is an ICF fold onto the derived one, and the body it folds to is '
         'gate-verified. '
         '(4) ZERO PS2 jal callers, and the PS2 callee set is {operator delete} alone - the '
         'base-class-own-destructor shape, with nothing above it to chain to.'),
    'sCinematicShot::operator =(const sCinematicShot&)':
        ('INLINED',
         't1038 no PC body - the struct assignment is folded into its single call site. '
         '(1) THE ORACLE SAYS SO DIRECTLY: __as__14sCinematicShotFRC14sCinematicShot is tagged '
         '**(func,multidef)**, the header-inline kind tag. '
         '(2) EXACTLY ONE PS2 jal site (0x00279290), in cCinematicDirector::SetViewportState(int,int). '
         '(3) THAT TWIN IS BYTE-DONE AND MAKES **ZERO CALLS AT ALL**: PC 0x0045bc10, 0x87, DONE, '
         'src/cinematicdirector/CinematicDirector.cpp, with 0 distinct callees. Not merely "no '
         'unrowed callee" - no callee of any kind, so there is nothing it could be calling, and a '
         'green golden verifies that at instruction level. '
         '(4) The PS2 body itself makes no J/JAL either - it is a pure 0xc0 field copy, exactly the '
         'shape MSVC flattens into the caller. Same lowering as t1021 sBrickCreationWrapper::'
         'operator= and t1035 sOverlayProps::operator=.'),
    # ═══ t1037 -- Snow.cpp CLOSED (3 entries), three DIFFERENT shapes in one TU ═══════════════════
    #
    # ⚠ TOOL CAVEAT THAT MATTERS HERE: screen_findable's unrowed_callees DELIBERATELY DROPS the
    # statically-linked CRT (targets >= 0x00510000). So "0 unrowed callees" does NOT rule out a CRT
    # call, and for a float-conversion helper that is exactly the thing one must rule out. Checked
    # separately: NONE of the twins below calls anything >= 0x00510000, so the conversion is emitted
    # INLINE (fld/fistp), not as a __ftol call.
    'cWorldSnowManager::~cWorldSnowManager()':
        ('0x004534e0',
         't1037 no PC body of its own - vtable slot 0 holds cObject\'s own ??_G. '
         '(1) THE BASE IS SOLVED AND FALSIFICATION-TESTED: 0x00532af4, from two agreeing cObject-map '
         'anchors (InitialiseObject 0x0046e9b0 at +0x10, ShutDownObject 0x0046eb00 at +0x1c), and it '
         'has exactly ONE .text storing site - inside cWorldSnowManager::cWorldSnowManager(sInitSnow*) '
         '0x0046e920. A constructor storing its own class\'s vptr is the ownership rule, so the base '
         'is confirmed by the class itself rather than by position. '
         '(2) THE TABLE NAMES ITSELF: slots 4 and 7 are the class\'s own overrides. '
         '(3) SLOT 0 IS 0x004534e0, and the PS2 callee set is exactly {cObject::~cObject 0x00216170, '
         'operator delete} - the trivial-destructor-folded-into-the-base pattern.'),
    'FloatToInt(float)':
        ('INLINED',
         't1037 no PC body - MSVC emits the float->int conversion inline at every site. '
         '(1) THIRTEEN PS2 jal sites across ELEVEN distinct callers, all with rowed PC twins, '
         'blocked=0 - so absence on the PC side is meaningful rather than an artefact of a thin '
         'sample. (2) TWO of those twins have FULLY EXHAUSTED callee sets with ZERO unrowed callees: '
         'cWeaponOilslick::InitialiseObject 0x004889f0 (1 callee) and cBonusVortex::InitialiseObject '
         '0x00439680 (5 callees). Both call FloatToInt on PS2 and call no unrowed body at all on PC. '
         '(3) AND IT IS NOT A CRT CALL EITHER, which the callee tool alone could not have told me '
         'because it filters the CRT out: a direct scan of those twins\' e8 targets finds NOTHING at '
         'or above 0x00510000. So the conversion is inline fld/fistp - the documented OG behaviour '
         'where `(int)float` inlines instead of calling __ftol. This is compiler output, not a '
         'missing game function.'),
    'cRandqfloat::GetScaledRand(float)':
        ('INLINED',
         't1037 no PC body - the LCG is folded into its callers. '
         '(1) FOURTEEN PS2 jal sites in THREE distinct callers, all with rowed PC twins. (2) TWO of '
         'the three have ZERO unrowed callees - cExplosionSmokingDebris::GetNewParticle 0x00472900 '
         '(4 callees) and cClouds::InitialiseObject 0x0046aab0 (6 callees) - and both call '
         'GetScaledRand on PS2. No shared out-of-line PC body can exist for them to reach. '
         '⚠ TWO CANDIDATES WERE CHECKED AND REJECTED, so they are not re-proposed later. The third '
         'twin, cWorldSnow::SetupParticles 0x0046e770, DOES have two unrowed callees: '
         'FUN_0046d9e0 (0x3c) is a linear-congruential RNG returning a scaled float - '
         'state[0x14]*state[0x24]+state[0x18], store the seed, convert and scale - which is exactly '
         'GetScaledRand\'s SHAPE, and FUN_0046e650 (0x11c) generates a random direction vector by '
         'three such steps. Neither is the counterpart: the OTHER TWO twins call neither of them, so '
         'neither can be the body shared by all three PS2 call sites. They are snow-local helpers.'),
    # t1035 -- Overlay.cpp: TWO of its four entries. The sOverlayProps pair is airtight; the
    # cTextString pair is held below with its measured facts.
    'sOverlayProps::operator =(const sOverlayProps&)':
        ('INLINED',
         't1035 no PC body - one PS2 caller, and its PC twin is BYTE-DONE with an exhausted callee '
         'set. (1) PS2 0x0022DFF0 (0xc8) has exactly ONE jal caller, '
         'cOverlayManager::GetOverlay(const sOverlayProps&) at site 0x0022dfbc. (2) That twin is PC '
         '0x004b33b0, **DONE**, and only 0x35 bytes - 53 bytes cannot contain a 0xc8 struct '
         'assignment as a call plus anything else. (3) Its callee set is EXHAUSTED: 2 distinct '
         'callees, ZERO unrowed. A green golden means the absence of a call to any out-of-line '
         'operator= is verified at instruction level. Same lowering as t1021\'s '
         'sBrickCreationWrapper::operator= - MSVC folds the member-wise copy into the caller.'),
    'sOverlayProps::sOverlayProps()':
        ('INLINED',
         't1035 no PC body - both callers exhausted. (1) PS2 0x0022DE40 (0xc0) has FOUR jal sites in '
         'TWO distinct callers, both with rowed PC twins and blocked=0. (2) BOTH twins have ZERO '
         'unrowed callees: cOverlayManager::cOverlayManager(sInitCObject*) 0x004b30c0 (3 callees, 0 '
         'unrowed) and cEffectScreenFades::ScreenFade(int,float) 0x00478dd0 (4 callees, 0 unrowed). '
         'Nothing out of line exists for either to call. (3) The struct is a plain props aggregate '
         'built on the stack at its use sites - FUN_004b2d40 shows the shape, filling a 0x34-byte '
         'init struct inline before calling the manager ctor.'),
    # ✅ t1036 -- the t1035 HOLD IS RESOLVED and Overlay.cpp is CLOSED. The one unaccounted vptr
    # store, 0x004b2dc2, is inside an ATEXIT-REGISTERED TEARDOWN LOOP:
    #   0x004b2da0  FUN_004b2da0 (0xc)  ->  atexit(0x004b2db0) via the CRT registrar 0x00519f5e
    #   0x004b2db0  MOV EAX, 0x6794e4            <- a global cTextString array in .data
    #   0x004b2dba  ...loop body...
    #   0x004b2dc0  MOV dword ptr [EAX], 0x535ca0  <- the vptr store (its IMMEDIATE is 0x004b2dc2)
    #   0x004b2dc6  JNZ 0x004b2dba
    # ⭐ GHIDRA DEFINED NO FUNCTION THERE BECAUSE NOTHING **CALLS** IT - the loop is reached only
    # through the atexit table, so no flow reaches it from any call site. "Undefined bytes" was the
    # symptom of an atexit body, not of dead code. The registrar is confirmed independently: 0x00519f5e
    # has EXACTLY 237 direct call sites, matching the documented lazily-initialised-static count.
    'cTextString::cTextString()':
        ('INLINED',
         't1036 no PC body. (1) ZERO PS2 jal callers. (2) The class IS virtual, so its constructor '
         'MUST store the vptr - and `--refs 0x00535ca0` finds exactly THREE .text sites, ALL now '
         'accounted for: 0x004b3248 inside cOverlayManager::cOverlayManager (rowed 0x004b30c0, 3 '
         'callees, ZERO unrowed), 0x004b3346 inside cOverlayManager::~cOverlayManager (rowed '
         '0x004b3330, 2 callees, ZERO unrowed), and 0x004b2dc2 in the atexit teardown loop described '
         'above. None is a standalone constructor, and no unrowed callee exists anywhere for one to '
         'hide in. So construction is inlined at the manager\'s ctor and in the array loop.'),
    'cTextString::~cTextString()':
        ('INLINED',
         't1036 no PC body, and unusually it has NO DISPATCH ROUTE EITHER. (1) ZERO PS2 jal callers. '
         '(2) THE DESTRUCTOR IS NOT VIRTUAL: LR2.MAP gives cTextString::__vt 0x0039B570 size 0x14 = '
         '2 EGCS header words + EXACTLY THREE SLOTS, and the PC table 0x00535ca0 holds precisely '
         'CalcStringWidth / Update / Render - slot 3 is already the next table '
         '(cOverlayManager\'s ??_G). There is no destructor slot. So it is neither called nor '
         'dispatched. (3) The teardown that does exist is INLINE: cOverlayManager::~cOverlayManager '
         'stores the vptr at 0x004b3346 with zero unrowed callees, and the global array is torn down '
         'by the atexit loop at 0x004b2db0. '
         '⭐ THE ORACLE __vt SIZE DID DOUBLE DUTY HERE - it confirmed t1034\'s corrected base '
         '(3 slots, exactly the three methods found) AND proved the destructor is non-virtual.'),
    # ⛔ (superseded t1036, kept for the reasoning) HOLD -- cTextString ctor/dtor. Measured at t1035:
    #   * BOTH have ZERO PS2 jal callers, AND cTextString's destructor IS NOT VIRTUAL: LR2.MAP gives
    #     cTextString::__vt 0x0039B570 size 0x14 = 2 EGCS header words + EXACTLY THREE SLOTS, and
    #     the PC table 0x00535ca0 holds exactly CalcStringWidth / Update / Render (slot 3 is already
    #     the next table, cOverlayManager's). There is no destructor slot to dispatch through.
    #   * THE CLASS IS VIRTUAL, so its ctor must store the vptr, and `--refs 0x00535ca0` finds THREE
    #     .text sites: 0x004b3248 inside cOverlayManager::cOverlayManager (rowed, 0 unrowed callees)
    #     and 0x004b3346 inside cOverlayManager::~cOverlayManager (rowed, 0 unrowed callees) - both
    #     consistent with the ctor/dtor being INLINED there.
    #   * ⚠ BUT THE THIRD SITE, 0x004b2dc2, IS IN NO FUNCTION AT ALL. Ghidra returns "not found";
    #     it lies between FUN_004b2d40 (ends 0x004b2d9b) and the rowed 0x004b2de0. Undefined bytes
    #     holding a vptr store could be an unanalysed body, so the exclusion is NOT claimed while
    #     that site is unaccounted. FUN_004b2d40 was checked and is NOT the ctor - it is a factory
    #     that fills a 0x34-byte init struct from the string "Global Overlay Manager" and calls
    #     cOverlayManager::cOverlayManager.
    # ═══ t1033 -- Explosion Manager.cpp CLOSED (5 entries). ONE shared argument, five entries. ════
    # All five are effect-renderer CONSTRUCTORS, all INLINED into cExplosionManager::Initialise.
    #
    # ⛔⛔ FIRST, A TOOL DEFECT THIS TICK FOUND AND FIXED - t1032's sweep called three of these
    # classes ANCHORABLE WITH WRONG BASES. vtable_owner applied the cObject slot map unconditionally,
    # but these are cEffectRenderer-family (methods are Initialise/Update/Render/RenderDirectly/
    # Shutdown - NO `*Object` suffix, NO destructor, and slot 0 is Initialise, not a ??_G).
    # cExplosionHotFragments was the dangerous case: Render (+0x30) and RenderDirectly (+0x34) are
    # ADJACENT IN BOTH MAPS, so BOTH anchors solved to the SAME wrong base and "2 method(s) agree"
    # read as confirmation. ⭐ ANY TWO METHODS WHOSE RELATIVE SPACING IS MAP-INVARIANT WILL AGREE ON
    # A WRONG BASE - agreement tests the arithmetic, not the hierarchy. The tool now scores EVERY
    # map, prefers the one with more agreeing anchors, prints the runner-up, and reports
    # AMBIGUOUS-MAP on a tie. Corrected bases (and anchor counts): Fireball 0x00532de0 (3),
    # HotFragments 0x00532dc8 (4), ScreenFlash 0x00532d80 (4) - each MORE than the wrong reading had.
    # ⭐ INDEPENDENT PROOF THE OLD BASES WERE WRONG: `--refs 0x00532da0` finds ZERO .text sites -
    # nothing stores it, because it is not a table start. Each corrected base has exactly one.
    #
    # THE SHARED ACCOUNT, which covers all five:
    #  (1) ALL FIVE PS2 CONSTRUCTORS HAVE ZERO JAL CALLERS (0x002EFC80/CB0/D10/DD0/E00), so on PS2
    #      they are already inlined at their construction sites.
    #  (2) THE PC MANAGER STORES SIX VPTRS INLINE. cExplosionManager::Initialise 0x00473250 (0x846)
    #      contains six distinct .rdata constants - 0x00532d68, d80, d98, db0, dc8, de0 - EXACTLY
    #      0x18 apart, i.e. six consecutive 6-slot effect tables. Three are positively identified by
    #      anchored methods (Fireball, HotFragments, ScreenFlash).
    #  (3) ITS CALLEE LIST IS EXHAUSTED: 14 distinct callees, exactly ONE unrowed - 0x00473ab0 - and
    #      that one is positively a DIFFERENT class's constructor: it calls base ctor 0x004bce10 and
    #      stores TWO vptrs (*this = 0x00532e48, this[0x16] = 0x00532df8), the MI cGeneralMobile-
    #      family shape, not a single-vptr effect renderer. Nothing is left over to be one of these.
    #  (4) THE ORACLE CENSUS CLOSES: LR2.MAP has eight cExplosion* constructors; cExplosionManager
    #      (PC 0x004731f0), cExplosionBlastRing (0x00473b80) and cExplosionSmokingDebris
    #      (0x00473be0) are ALREADY ROWED, and the remaining five are exactly these residue entries.
    #  ⚠ cExplosionSparks and cExplosionCampFire have NO rowed methods at all, so their individual
    #    tables are NOT identified among 0x00532d68/d98/db0. They are excluded by (1)+(3) - the
    #    caller's callee list is exhausted, so no out-of-line ctor exists for them either - NOT by
    #    naming their table. That distinction is deliberate; do not later "confirm" them by slot.
    'cExplosionFireball::cExplosionFireball()':
        ('INLINED', 't1033 vptr 0x00532de0 (cEffectRenderer map, 3 agreeing anchors) is stored '
                    'INLINE at 0x0047341e inside cExplosionManager::Initialise; no out-of-line PC '
                    'ctor exists. See the shared account at the head of this dict.'),
    'cExplosionHotFragments::cExplosionHotFragments()':
        ('INLINED', 't1033 vptr 0x00532dc8 (cEffectRenderer map, 4 agreeing anchors) stored INLINE '
                    'at 0x0047348b. ⚠ t1032 had this class at the WRONG base 0x00532da0 with two '
                    'falsely-agreeing anchors; see the shared account.'),
    'cExplosionScreenFlash::cExplosionScreenFlash()':
        ('INLINED', 't1033 vptr 0x00532d80 (cEffectRenderer map, 4 agreeing anchors) stored INLINE '
                    'at 0x00473613. See the shared account.'),
    'cExplosionSparks::cExplosionSparks()':
        ('INLINED', 't1033 zero PS2 jal callers, and cExplosionManager::Initialise - the only place '
                    'these are built - has an EXHAUSTED callee list (14 callees, 1 unrowed, and that '
                    'one is a different MI class\'s ctor). Its own table is NOT identified among the '
                    'three unattributed effect bases 0x00532d68/d98/db0; the exclusion rests on the '
                    'exhausted caller, not on a slot.'),
    'cExplosionCampFire::cExplosionCampFire()':
        ('INLINED', 't1033 same argument as cExplosionSparks - zero PS2 jal callers plus the '
                    'exhausted callee list of cExplosionManager::Initialise. Table not individually '
                    'identified; exclusion does not rest on one.'),
    # ═══ t1032 ANCHORABILITY CENSUS OF THE WHOLE REMAINING RESIDUE ═══════════════════════════════
    # `vtable_owner.py --anchors-sweep` probes every live residue class for whether the vtable route
    # can reach it at all. Verdict over 81 live entries / 49 distinct classes:
    #     ANCHORABLE      12   a base is SOLVED and agreed by >=1 slot-mapped method
    #     PARTIAL          4   methods occur in .rdata but none is slot-mapped (t1009 window scan)
    #     DISAGREE         0
    #     NOT-ANCHORABLE  11   rowed methods exist but NONE is virtual on PC
    #     NO-ROWS         22   no rowed methods at all
    # ⭐ TWO THIRDS OF THE REMAINING RESIDUE (33/49) CANNOT BE REACHED BY THE VTABLE ROUTE. That is
    # why the recent ticks have been getting harder, and it is a reason to pick targets from the
    # ANCHORABLE list rather than by TU entry count. The 12: cCar, cCollisionSFXManager,
    # cExplosionFireball, cExplosionHotFragments, cExplosionScreenFlash, cKillSphereSupervisor,
    # cLegoPauseDetector, cMenuManager, cReverbAreaManager, cStartLights, cTextString,
    # cWorldSnowManager. Re-run the sweep rather than trusting this list once rows change.
    #
    # t1032 -- one exclusion taken from that list.
    'cCar::~cCar()':
        ('0x0042f3a0',
         't1032 no PC body of its own - vtable slot 0 holds cGeneralMobileFadable\'s ??_G (t1019). '
         '(1) THE TABLE IS SOLVED BY TWO AGREEING SLOT-MAPPED ANCHORS: cCar::InitialiseObject '
         '0x004c7cb0 at +0x10 and cCar::UpdateObject 0x004c7d20 at +0x18 both give base 0x005366d0, '
         'and both appear in .rdata exactly once. '
         '⚠ A THIRD rowed method, cCar::GetCameraMode, occurs in EIGHT tables and was correctly '
         'EXCLUDED from base-solving by the multi-anchor rule (it requires a unique occurrence) - a '
         'shared/inherited method is a fold-hub-grade anchor and would have been useless. '
         '(2) THE TABLE NAMES ITSELF: slots 4 and 6 are cCar\'s own overrides. '
         '(3) SLOT 0 IS 0x0042f3a0. '
         '(4) ⚠ AND THE CALLEE SET LOOKS LIKE A MISMATCH UNTIL THE DESCENT IS CHECKED. PS2 '
         'cCar::~cCar 0x002212C0 calls {cGeneralMobile::~cGeneralMobile 0x00303680, operator '
         'delete}, NOT Fadable\'s destructor - yet the PC hub restores FADABLE\'s two vptrs. Slot 12 '
         'of this table is cGeneralMobileFadable::Render 0x004bcf60, so cCar DOES descend from '
         'Fadable; EGCS simply inlined Fadable\'s trivial destructor into cCar\'s, so the PS2 call '
         'goes straight to cGeneralMobile. The PC fold preserves the same chain. '
         '⭐ NOTE THE CONSEQUENCE, which is the mirror of t1028: cCar and cMechSkeleton have '
         'DIFFERENT PS2 callee sets (cGeneralMobile vs cGeneralMobileFadable) and fold onto the SAME '
         'hub, while at t1028 two destructors of the SAME size and shape folded onto different ones. '
         'Callee sets alone predict neither. ONLY THE VTABLE SLOT DECIDES.'),
    # ✅✅ t1039 -- THE SOUND ENGINE HOLD IS OVERTURNED AND THE TU IS CLOSED. Both entries are now
    # ROWED IDENTIFICATIONS, not exclusions:
    #     0x004af3f0  cSoundInterface::~cSoundInterface() [scalar deleting destructor]  0x20
    #     0x004b0370  cSoundEffect::~cSoundEffect()       [scalar deleting destructor]  0x20
    # The t1031 refusal below was SOUND ON ITS EVIDENCE but rested on one leg that was structurally
    # incapable of succeeding: "a _purecall signature was looked for and not found". That scan was
    # looking for 16-ALIGNED code pointers, and _purecall (0x0051a08f) is NOT 16-aligned - the same
    # defect t1038 found truncating every abstract-base table at its first pure slot.
    # ⭐ WITH THE READER FIXED, ABSTRACT BASES ARE FOUND BY SCANNING .rdata FOR RUNS OF _purecall.
    # cSoundEffect's table 0x00535b8c is {dtor + 15 purecall} = 16 slots against __vt 0x48 = 2+16;
    # cSoundInterface's 0x00535a9c is {dtor, bare-ret stub, value stub, bare-ret stub, 38 purecall}
    # = 42 slots against __vt 0xB0 = 2+42, and those three stubs sit exactly where PS2's
    # Suspend / IsSuspended / Restore do. Both bodies restore their OWN vptr (the t1019 rule).
    # ⭐ LESSON: a refusal is only as good as its weakest leg, and "I looked and did not find it" is
    # worth re-testing the moment the instrument that looked is repaired.
    #
    # ⛔ (superseded t1039, kept for the reasoning) HOLD -- Sound Engine.cpp is NOT ANCHORABLE.
    # t1031 investigated it fully and banked NOTHING; the dead ends are written down so the next
    # attempt does not repeat them.
    #   * BOTH destructors are cSoundEffect::~cSoundEffect (ps2 0x002CDD10, 0x4c) and
    #     cSoundInterface::~cSoundInterface (ps2 0x002CE190, 0x4c), and BOTH have ZERO jal callers,
    #     so they are vtable-reached only. The vtable route is the ONLY route, and it is closed.
    #   * THEY ARE NOT THE USUAL SHAPE. Every destructor closed t1028-t1030 called a BASE destructor
    #     plus operator delete. These call operator delete and NOTHING else - the shape of a base
    #     class's own destructor, with nothing above it to chain to. cSoundEffect/cSoundInterface are
    #     the platform-abstract bases; the PS2 concretes are cPS2SoundEffect/cPS2SoundInterface.
    #   * cSoundEffect HAS ZERO ROWED PC METHODS. No anchor of any kind exists.
    #   * cSoundInterface HAS TWO ROWED, BYTE-DONE METHODS AND STILL NO ANCHOR: GetReverbType
    #     0x0043dcd0 and GetSoundSystem 0x004af2f0 occur NOWHERE in .rdata, so neither is virtual on
    #     PC and neither can pin a table. ⭐ "HAS ROWED METHODS" IS NOT "HAS ANCHORS".
    #   * ITS PS2 VTABLE IS NO HELP EITHER. cSoundInterface::__vt 0x0039D380 (0xB0) reads:
    #     2 EGCS header words, slot 0 = 0x002ce190 (this destructor, confirming slot 0), slots 1-3 =
    #     0x002a2490/0x002a24a0/0x002a2480 = Suspend/IsSuspended/Restore, all EIGHT-BYTE stubs in
    #     Secondaries.cpp that fold onto shared hubs on PC (the t1019 fold-hub anchor problem), and
    #     slots 4+ are ALL NULL - pure virtual. There is nothing distinctive left to match on.
    #   * A _purecall signature was looked for and not found: the most-repeated .rdata code pointers
    #     are all the known fold sinks (0x00403910 x731, 0x004038d0 x704, 0x00403930 x385, ...).
    # t1030 -- Waterfalls.cpp CLOSED. Both destructors fold onto the SAME hub, which is worth
    # stating because the two preceding TUs did the opposite.
    #
    # ⚠ "TWO DTORS IN ONE TU -> TWO DIFFERENT HUBS" WAS NEVER A RULE. t1028 (Lego Mech Racer.cpp)
    # and t1029 (Lego Berg Racer.cpp) each split their pair across 0x0042f3a0 and 0x004534e0, and
    # both entries warn against inferring one from the other. Here both go to 0x004534e0. The
    # correct generalisation is only the warning itself: READ EACH CLASS'S OWN SLOT 0.
    #
    # ⭐ METHOD NOTE - MULTI-ANCHOR BASE SOLVING, stronger than the standing two-anchor rule. Instead
    # of picking two anchors, scan .rdata for EVERY rowed method of the class and require them all to
    # solve to ONE base under the cObject slot map (slot4 +0x10, slot6 +0x18, slot7 +0x1c,
    # slot12 +0x30, slot13 +0x34). cWaterFall gave FIVE agreeing anchors and cSteamPoint THREE, and
    # disagreement would have been visible immediately instead of silently picking a wrong window.
    'cWaterFall::~cWaterFall()':
        ('0x004534e0',
         't1030 no PC body of its own - vtable slot 0 holds cObject\'s own ??_G, the 55-way fold hub. '
         '(1) THE TABLE IS PINNED BY FIVE AGREEING ANCHORS. Every rowed cWaterFall method that '
         'appears in .rdata appears EXACTLY ONCE, and all five solve to the same base 0x005368fc: '
         'InitialiseObject 0x004ce500 at +0x10, UpdateObject 0x004ce6c0 at +0x18, ShutDownObject '
         '0x004ce5f0 at +0x1c, Render 0x004cfc00 at +0x30, RenderDirectly 0x004cfcf0 at +0x34. '
         '(2) THE TABLE NAMES ITSELF: slots 4, 6 and 7 are the class\'s OWN overrides, so this does '
         'not rest on the majority tally (which would say cObject, the base). '
         '(3) SLOT 0 IS 0x004534e0 and the PS2 callee set is exactly {cObject::~cObject 0x00216170, '
         'operator delete} - the trivial-destructor-folded-into-the-base pattern. '
         '(4) SIZE AGREES: LR2.MAP gives cWaterFall::__vt 0x0039F5E0 size 0x58 = 22 words = 2 EGCS '
         'header words + 20 slots, the standard cObject-family table length.'),
    'cSteamPoint::~cSteamPoint()':
        ('0x004534e0',
         't1030 no PC body of its own - same hub as its compiland partner, established separately. '
         '(1) THREE AGREEING ANCHORS solve to base 0x0053696c: InitialiseObject 0x004d02e0 at +0x10, '
         'ShutDownObject 0x004d0400 at +0x1c, RenderDirectly 0x004d0940 at +0x34. Each occurs '
         'exactly once in .rdata. '
         '(2) THE TABLE NAMES ITSELF: slots 4, 6 and 7 are cSteamPoint::InitialiseObject, '
         '::UpdateObject and ::ShutDownObject. '
         '(3) SLOT 0 IS 0x004534e0, and the PS2 callee set is exactly {cObject::~cObject, operator '
         'delete}. '
         '(4) cSteamPoint::__vt 0x0039F580 is also 0x58 = 2 header + 20 slots. '
         'NOTE: this class and cWaterFall reaching the SAME hub was CHECKED, not inherited - the '
         'partner entry above was established from its own five anchors.'),
    # t1029 -- Lego Berg Racer.cpp CLOSED. The twin of the Mech pair, and t1028 left it as an
    # explicit LEAD-NOT-VERDICT. Checked per class; the answer came out the SAME as Mech, and the
    # check is what makes that a finding rather than an assumption (t1017: five siblings with
    # identical callee sets folded onto DIFFERENT hubs).
    #
    # ⚠ AND THE TWO CLASSES NEEDED TWO DIFFERENT BINDINGS - neither route works for both:
    #   * cMechSkeleton (t1028) had NO constructor symbol, so its table was named by the class's OWN
    #     override in slot 15 (ProcessMessage).
    #   * cBergSkeleton has a BYTE-DONE constructor, but its table contains NO cBergSkeleton-
    #     qualified method at all - the tally is cObject 3, cSkeleton 3, cGeneralMobileFadable 2,
    #     cWalkerSkeleton 2, and nothing of its own - because cBergSkeleton::ProcessMessage is an
    #     8-byte PS2 stub that folds onto a shared stub instead of occupying a slot with its own
    #     body. The own-override route is simply unavailable here.
    'cBergSkeleton::~cBergSkeleton()':
        ('0x0042f3a0',
         't1029 no PC body of its own - vtable slot 0 holds the shared scalar deleting destructor '
         '0x0042f3a0, which t1019 established is cGeneralMobileFadable\'s ??_G. '
         '(1) THE TABLE IS BOUND BY THE OWNERSHIP RULE FROM A BYTE-DONE CONSTRUCTOR, which is the '
         'strongest binding available: cBergSkeleton::cBergSkeleton(sInitSkeleton&) is rowed DONE at '
         'PC 0x0043e0c0 and stores TWO vptrs - *this = 0x00531370 and this[0x16] = 0x00531320, i.e. '
         'primary plus a secondary at +0x58. Byte-matched means that store is verified at '
         'instruction level, not inferred. '
         '(2) THE +0x58 IS CORROBORATED FROM THE ORACLE SIDE: 0x58 = 88 decimal and LR2.MAP attests '
         '@88@__dt__13cBergSkeletonFv at PS2 0x00361040, so the class is MI with its second base '
         'subobject at exactly that offset. Per t999 no slot INDEX beyond slot 0 is claimed. '
         '(3) SLOT 0 OF 0x00531370 IS 0x0042f3a0, and the callee sets correspond: the PS2 body calls '
         '{cGeneralMobileFadable::~cGeneralMobileFadable 0x0021f970, operator delete}, and the PC hub '
         'restores Fadable\'s two vptrs then calls cGeneralMobile\'s real destructor - the '
         'trivial-derived-destructor shape where MSVC elides the redundant derived vptr store. '
         '(4) DESCENT CORROBORATED IN THE TABLE: slot 12 is cGeneralMobileFadable::Render 0x004bcf60. '
         '⚠ NOTE the table carries NO cBergSkeleton method of its own, so this entry does NOT rest on '
         'an own-override; it rests on the byte-DONE ctor. Do not later "confirm" it by looking for '
         'one.'),
    'cLegoBergRacer::~cLegoBergRacer()':
        ('0x004534e0',
         't1029 no PC body of its own - vtable slot 0 holds cObject\'s own ??_G, the 55-way fold hub. '
         '(1) OWNERSHIP RULE FROM A BYTE-DONE CONSTRUCTOR: cLegoBergRacer::cLegoBergRacer'
         '(sInitLegoRacer*) is rowed DONE at PC 0x0043e0e0; it calls its base ctor 0x004484b0 and '
         'then stores 0x005313c4. '
         '(2) THE TABLE CONFIRMS ITSELF INDEPENDENTLY: slots 4, 6 and 7 are '
         'cLegoBergRacer::InitialiseObject 0x0043e100, ::UpdateObject 0x0043e370 and '
         '::ShutDownObject 0x0043e330 - three of the class\'s OWN overrides. So this one has BOTH '
         'bindings, unlike its skeleton partner. '
         '(3) SLOT 0 IS 0x004534e0 = cObject::~cObject [scalar deleting destructor], and the PS2 '
         'callee set is exactly {cObject::~cObject 0x00216170, operator delete} - a trivial '
         'destructor folded into the base\'s. '
         'NOTE the same pairing as Lego Mech Racer.cpp: the two destructors in this one compiland '
         'fold onto TWO DIFFERENT hubs. The racer goes to cObject\'s, the skeleton to '
         'cGeneralMobileFadable\'s.'),
    # t1028 -- Lego Mech Racer.cpp CLOSED. Two destructors in ONE TU folding onto TWO DIFFERENT
    # hubs, and a control that refuted the obvious shortcut before the target was read.
    #
    # ⛔ THE SHORTCUT THAT FAILED: cMechSkeleton::~cMechSkeleton is 0xa4, the SAME size as
    # cWalkerSkeleton::~cWalkerSkeleton and cLegoSkeleton::~cLegoSkeleton, both excluded at t930,
    # same naming pattern, same TU shape. Running ps2_calls on the BANKED one first as a control
    # showed the two are not the same: cWalkerSkeleton calls cGeneralMobile::~cGeneralMobile
    # (0x00303680) while cMechSkeleton calls cGeneralMobileFadable::~cGeneralMobileFadable
    # (0x0021f970) -- a DIFFERENT BASE CLASS. Same size, same shape, different hierarchy.
    'cMechSkeleton::~cMechSkeleton()':
        ('0x0042f3a0',
         't1028 no PC body of its own - vtable slot 0 holds the shared scalar deleting destructor '
         '0x0042f3a0, which t1019 established is cGeneralMobileFadable\'s ??_G. '
         '(1) THE PC TABLE IS LOCATED AND CONFIRMED BY THIS CLASS\'S OWN OVERRIDE. cMechSkeleton has '
         'only 2 rowed methods so vtable_pair --find-pc is below its floor; the t1009 fallback finds '
         'both in .rdata exactly once and 8 bytes apart (ProcessMessage 0x004466c0 at 0x00531744, '
         'SpecialCameraControl 0x00446350 at 0x0053174c), and the table start is 0x00531708 - the '
         'nearest referenced .rdata address below them. Slot 15 is cMechSkeleton::ProcessMessage, '
         'the class\'s OWN override, which is what names the table: the majority tally says cObject, '
         'the BASE, and would have misnamed it. '
         '(2) DESCENT CORROBORATED IN THE SAME TABLE: slot 12 is cGeneralMobileFadable::Render '
         '0x004bcf60, matching the PS2 destructor\'s call to Fadable\'s destructor. '
         '(3) SLOT 0 IS 0x0042f3a0, and the callee correspondence is exact: the PS2 body calls '
         '{cGeneralMobileFadable::~cGeneralMobileFadable, operator delete}, and the PC hub restores '
         'Fadable\'s two vptrs then calls cGeneralMobile\'s real destructor - the trivial-derived-dtor '
         'shape where MSVC elides the redundant derived vptr store because the base dtor overwrites '
         'it immediately (same account as cForceContact at t1018/t1020). '
         '(4) The class is MI - LR2.MAP attests @88@__dt__13cMechSkeletonFv at PS2 0x003317F0 - so no '
         'slot INDEX is claimed here beyond slot 0, per t999.'),
    'cLegoMechRacer::~cLegoMechRacer()':
        ('0x004534e0',
         't1028 no PC body of its own - vtable slot 0 holds cObject\'s own ??_G, the 55-way fold hub. '
         '(1) THE TABLE IS ESTABLISHED BY THE OWNERSHIP RULE, from a BYTE-DONE constructor: '
         'cLegoMechRacer::cLegoMechRacer 0x00445ef0 (DONE, ps2_addr 0x0032fc40) calls its base ctor '
         'and then stores 0x0053175c. A constructor installs its own class\'s vtable, and this one is '
         'byte-matched, so the binding is verified at instruction level rather than inferred. '
         '(2) THE TABLE CONFIRMS ITSELF: slots 4, 6 and 7 are cLegoMechRacer::InitialiseObject, '
         '::UpdateObject and ::ShutDownObject - three of the class\'s OWN overrides. '
         '(3) SLOT 0 IS 0x004534e0 = cObject::~cObject [scalar deleting destructor], and the PS2 '
         'body\'s callee set is exactly {cObject::~cObject 0x00216170, operator delete} - a trivial '
         'destructor folded into the base\'s, the standard class-(d) pattern. '
         'NOTE the pairing: this TU\'s OTHER destructor folds onto 0x0042f3a0, not this hub. Two '
         'destructors, one compiland, two different hubs - do not infer one from the other.'),
    # ⭐ LEAD for Lego Berg Racer.cpp (2 entries, the SAME shape): measured at t1028,
    # cBergSkeleton::~cBergSkeleton (ps2 0x00360510, 0xa4) calls {cGeneralMobileFadable::
    # ~cGeneralMobileFadable, operator delete} and cLegoBergRacer::~cLegoBergRacer (ps2 0x00360F90,
    # 0x70) calls {cObject::~cObject, operator delete} -- IDENTICAL to the Mech pair above.
    # ⛔ THAT IS A LEAD, NOT A VERDICT. t1017 is the standing counter-example: cSkeleton and its four
    # siblings had identical callee sets, the same base and the same zero-caller shape, and folded
    # onto a DIFFERENT hub. Read each Berg class's OWN vtable slot 0 before banking either.
    # t1026 -- Control Generic.cpp: ONE of its two entries. The TU does NOT close; see the HOLD note
    # under this entry for cControlInterface::SetPaused(int), which was investigated and refused.
    'cControlData::ClearData()':
        ('INLINED',
         't1026 no PC body - a 60-byte struct clear that MSVC folds into every call site, and in at '
         'least one place replaces outright with a zero-initialised static. '
         '(1) THE PS2 BODY IS SMALL AND MECHANICAL: cControlData::ClearData 0x0021CCB0 is 0x3c. '
         '(2) THE WIDEST CALLER SAMPLE IN THE RESIDUE: 14 jal sites across TEN distinct callers, '
         'ALL TEN with rowed PC twins (blocked=0), and the intersection of their unrowed PC callees '
         'is EMPTY. '
         '(3) FIVE OF THOSE TWINS ARE BYTE-DONE, AND EACH HAS **ZERO** UNROWED CALLEES - so this is '
         'not "I could not find it", it is "their callee sets are fully accounted and none of them '
         'calls any unrowed body at all": cController::GetLastUsedData 0x004b7eb0 (1 callee), '
         'cRegisterCarAIObject::MakeGameObj 0x00455c70 (2), cRegisterMechAIObject::MakeGameObj '
         '0x004598e0 (2), cRegisterBergAIObject::MakeGameObj 0x00453450 (1), '
         'cSecondaryControls::ReadButtons 0x0042b330 (2). A green golden means the absence of a call '
         'is verified at instruction level, not read off a listing. '
         '(4) AND THE MECHANISM IS VISIBLE IN ONE OF THEM. Our byte-matched '
         'cController::GetLastUsedData returns `&nullData`, a FUNCTION-LOCAL STATIC of type '
         'sNullControlData - zero-initialised by the loader, so nothing needs clearing at runtime. '
         'PS2 instead calls ClearData on its null datum, and LR2.MAP carries exactly that object in '
         'this compiland: NullData$537, 0x003879B0, 4 bytes, .rodata. Same source construct, '
         'different lowering.'),
    # ✅✅✅ t1047 -- THE WHOLE HOLD BELOW IS SUPERSEDED. cControlInterface::SetPaused(int) IS FOUND:
    # **PC 0x004b8f40, 0xeb, now ROWED** (Ghidra entry 0x004b8f40, end_address 0x004b902a). It calls
    # cControlInterface::GetTime 0x004b8460 - a rowed method of its own class - and its two byte-DONE
    # PC callers are cPauseMode's pause-enter/pause-exit one-shots 0x004bb7a0 and 0x004bb7f0, which
    # call it with 1 and 0; PS2 SetPaused likewise has exactly two jal sites, both in
    # cPauseMode::UpdatePauseMode. Two calls per side, same logical place.
    # ⛔⛔ AND IT IS INSIDE THE RANGE t1027 DECLARED EMPTY. That note said "Ghidra defines NO function
    # ENTRY between 0x004b86f0 and 0x004b9030" - a generalisation from TWO probes (0x004b8f10, which
    # is inside PollInputDevice's non-contiguous body, and 0x004b9030). 0x004b8f40 was never probed.
    # ⭐ WHAT ACTUALLY FOUND IT: reading what the PC does INSTEAD. Three ticks tried table and gap
    # routes; the byte-DONE UpdatePauseMode contains no SetPaused call, so the question became what
    # REPLACED it - and both of its one-shot dispatchers call one int-taking function.
    # The reasoning below is kept because its individual measurements were sound; only the
    # conclusion was wrong.
    #
    # ⛔ (superseded t1047) HOLD -- cControlInterface::SetPaused(int) (ps2 0x0021EEB0, 0x35c):
    # Generic.cpp entry and is NOT banked. t1026 investigated and refused it, and the refusal is
    # written down so the next tick does not repeat the walk:
    #   * Rank alignment LOOKED perfect: PC order matches PS2 order for every rowed method in the
    #     TU, and SetPaused is the ONLY unclaimed symbol between PollInputDevice and ReplayAllowed,
    #     against a 0x380 PC gap for a 0x35c PS2 body -- a 1-for-1 tiling on the arithmetic.
    #   * IT IS NOT A GAP. Ghidra attributes 0x004b8f00 -- the first 16-aligned address after the
    #     ledger's end for PollInputDevice (0x004b86f0 + 0x80d = 0x004b8efd) -- to the function
    #     ENTRY 0x004b86f0, i.e. PollInputDevice itself. measure_extent reports CONFIRMED from
    #     0x004b8f00, 0x004b9030, 0x004b9080 and more, but three of those walks all terminate at the
    #     SAME 0x004b918d, which is the t1023 signature of MID-BODY starts. No verified function
    #     entry exists in that range, so nothing there can be claimed.
    #   * ✅✅ t1044 -- THE VTABLE ROUTE IS NOW DEFINITIVELY EXCLUDED, which retires the last open
    #     avenue. cControlInterface's PC vtable IS located (the t1009 window scan: its four
    #     .rdata-occurring methods sit at four CONSECUTIVE words 0x00535f84/f88/f8c/f90, the table
    #     ends at slot 4, and LR2.MAP cControlInterface::__vt 0x0039A6D0 size 0x18 = 2 EGCS header
    #     words + 4 slots matches EXACTLY; falsified by one storing site at 0x004b94b8 inside
    #     __sinit_Control Interface.cpp). Those four slots are InitialiseThread, ShutdownThread,
    #     LockControlInterface, UnlockControlInterface. **SetPaused IS NOT AMONG THEM** - the class
    #     has only four virtuals and SetPaused is not one, so it is not vtable-dispatched and no slot
    #     read can ever reach it. Combined with the zero-caller finding below, SetPaused has NO
    #     remaining route: not called, not dispatched, and not in a gap that can be entered.
    #     ⭐ ALSO: the PS2 __vt is ALL ZEROS - cControlInterface is a fully PURE abstract interface on
    #     PS2 - which is why those four PC implementations carry [inferred] names permanently: there
    #     is no PS2 implementation for the oracle to name. Do not re-search them.
    #   * THE ONE PS2 CALLER IS ACCOUNTED FOR AND DOES NOT CALL IT. Both jal sites are in
    #     cPauseMode::UpdatePauseMode, whose PC twin 0x004bb850 is BYTE-DONE at 0x9d -- 157 bytes,
    #     far too small to have absorbed an 860-byte function, and our reconstruction of it calls
    #     no such thing. So there is no PC call site to trace back from either.
    #   * ✅ THAT OPEN QUESTION IS ANSWERED (t1027): the ledger's 0x80d is CORRECT, not short.
    #     Ghidra reports PollInputDevice as entry 0x004b86f0, end_address 0x004b8efc, CONTIGUOUS.
    #     And a TRAILING JUMP TABLE (4 consecutive .text pointers) begins at 0x004b8efc, which is
    #     what makes the following region misread as code. audit_jump_tables.py's convention census
    #     says the extent belongs on the EXCLUDING side: among rows byte-gate-verified against an OG
    #     slice, SIX exclude their trailing table and ZERO include it. So t1026's phantom gap is a
    #     jump table plus undefined bytes, not a missing function's slot.
    #   * ⚠ t1035 CORRECTION TO THE SENTENCE BELOW: `functions get` returns the CONTAINING function
    #     or ERRORS if no function contains the address -- it does NOT return "the entry at-or-
    #     before" as t1027 recorded. Verified t1035: 0x004b3100 -> its container, 0x004b2d50 -> its
    #     container, 0x004b2dc2 -> "not found" (a genuine gap). So t1027's query of 0x004b8f10
    #     returning PollInputDevice means that address IS INSIDE PollInputDevice's body, i.e. the
    #     body is NON-CONTIGUOUS past end_address 0x004b8efc -- not that the region is undefined.
    #     The extent verdict (0x80d, excluding the trailing jump table) is UNAFFECTED; it rests on
    #     Ghidra's end_address plus the 6-0 DONE-row convention, not on this.
    #   * VERIFIED ENTRIES in that region, from Ghidra rather than from a scan -- t1026 had none,
    #     which is exactly why it could not proceed. No function ENTRY exists between 0x004b86f0
    #     and 0x004b9030; then 0x004b9030 (ends 0x004b903c), 0x004b9040 (ends 0x004b90ab),
    #     0x004b90b0 (ends 0x004b918d), 0x004b9190 (ends 0x004b9276), then the rowed ReplayAllowed
    #     0x004b9280. All four are UNROWED and none is 0x35c-shaped; 0x004b8efd..0x004b902f is the
    #     table plus code Ghidra has not defined. A later tick should start from these four entries.
    # t1025 -- Menu Box.cpp CLOSED. A ctor/dtor pair, both INLINED, and both accounted for by
    # EXHAUSTING the single caller's callee list rather than by arguing from absence. The screen's
    # CANDIDATE for the dtor (0x004c1d30) was WRONG, and its own WEAK flag said so.
    'cMenuBoxManager::cMenuBoxManager()':
        ('INLINED',
         't1025 no PC body - six zero-stores that MSVC folds into its only call site. '
         '(1) THE PS2 BODY IS TRIVIAL: __ct__15cMenuBoxManagerFv 0x0031A2A0 (0x2c) is a loop that '
         'zeroes SIX dwords and returns this. Nothing else. '
         '(2) EXACTLY ONE PS2 CALLER, and it has a rowed PC twin: cSecondaryManager::'
         'InitialiseObject (jal site 0x002a162c) -> PC 0x004270a0, 0x3cf. So cMenuBoxManager is a '
         'sub-object cSecondaryManager owns, not a global - there is no dynamic initializer to look '
         'in. '
         '(3) THE TWIN\'S CALLEE LIST IS EXHAUSTED, which is what makes this a positive account '
         'rather than an absence: 27 distinct callees, of which TEN are operator new 0x004a4190 and '
         'only TWO are unrowed. BOTH unrowed ones are identified as something else - 0x004c1d30 is '
         'a lazily-initialised function-local static accessor (guard byte DAT_0067a3e4 & 1, '
         'construct, atexit 0x00519f5e, return &DAT_0067a3e0 - the documented 237-site shape), and '
         '0x00429400 is a save-game loader that builds a "Saved Games"/"GameSave" path and reads '
         '0x9df0 bytes. Neither can be a cMenuBoxManager constructor. '
         '⚠ DO NOT re-derive the object size from the ctor: it zeroes 6 dwords, but no `push 0x18` '
         'appears anywhere in the PC twin, so 24 bytes is what the ctor CLEARS, not sizeof. The '
         'allocation sizes actually pushed in that body are 0x8/0xc/0x10/0x28/0x3c/0x48 plus two '
         'wider ones; which of them is this object is NOT determined here and is not needed.'),
    'cMenuBoxManager::~cMenuBoxManager()':
        ('INLINED',
         't1025 no PC body - the destructor is EMPTY, so MSVC emits nothing at all and `delete p` '
         'becomes a bare operator delete at the call site. '
         '(1) THE PS2 BODY IS EMPTY: __dt__15cMenuBoxManagerFv 0x0031A2D0 (0x44) is exactly '
         '`if (this && flag > 0) operator delete(this); return this;` - the EGCS combined '
         'destructor with its deleting flag and NO member teardown whatsoever. A non-virtual class '
         'with an empty destructor and no destructible members needs no PC function: the compiler '
         'calls operator delete directly. '
         '(2) EXACTLY ONE PS2 CALLER with a rowed twin: cSecondaryManager::ShutDownObject (jal site '
         '0x002a18b0) -> PC 0x00427480, 0x253. '
         '(3) AND THE TWIN SHOWS EXACTLY THAT SHAPE: NINE direct calls to operator delete '
         '0x004a41b0, with no intervening destructor call. Its callee list is exhausted too - 12 '
         'distinct callees, ONE unrowed, and that one is 0x004c1d30, the same function-local-static '
         'accessor the constructor entry names, which is called from BOTH Initialise and ShutDown '
         'and is therefore neither a constructor nor a destructor. '
         '(4) THE SCREEN PROPOSED 0x004c1d30 AS THIS DESTRUCTOR and it is refuted here. '
         'screen_findable flagged it WEAK ("twin makes 12 calls -- a broad caller makes a singleton '
         'cheap") and the flag was right: a lone unrowed callee of a wide caller is a coincidence of '
         'arithmetic, not a candidate. Reading the body settled it in one step.'),
    # t1021 -- Car Builder.cpp CLOSED. Not a fold this time but an INLINE, and the strongest kind
    # of positive account available in this project: the PC-side twin is BYTE-DONE and green, so
    # the claim "there is no call here" is verified at instruction level rather than argued.
    'sBrickCreationWrapper::operator =(const sBrickCreationWrapper&)':
        ('INLINED',
         't1021 no PC body - MSVC collapses the whole enclosing struct copy into one rep movsd, so '
         'this member operator= has no out-of-line existence at all. '
         '(1) THE ORACLE SAYS SO DIRECTLY. LR2.MAP tags '
         '__as__21sBrickCreationWrapperFRC21sBrickCreationWrapper as **(func,multidef)** - the '
         'header-inline kind tag - with .mwcats copies in Secondaries.cpp and Story Control.cpp. '
         'This is a per-symbol inlining signal, not an inference from call-graph absence. '
         '(2) IT IS CALLED A LOT ON PS2, SO ABSENCE ON PC IS MEANINGFUL. screen_findable.py '
         '--callers 0x0026D990 lists 10 jal sites in 7 distinct callers, ALL SEVEN of which have a '
         'rowed PC twin (blocked=0). The intersection of those twins\' unrowed PC callees is '
         'EMPTY: there is no shared out-of-line PC body that any of them call. Seven independent '
         'twins agreeing is a far larger sample than most exclusions get. '
         '(3) POSITIVE PC-SIDE ACCOUNT, AND IT IS BYTE-DONE. cStoryManager::SaveStoryData is PC '
         '0x00411740 (0x14, DONE, src/story/StoryControl.cpp) and calls this operator on PS2 at '
         '0x0034d344. Its PC body contains NO call whatever - it is a flat block copy of 0x78d '
         'dwords, and 0x78d * 4 = 0x1e34 = sizeof(sStoryData), so the copy is of the ENCLOSING '
         'struct, not of the wrapper. The reconstruction is one line, '
         '`*(sStoryData*)((char*)this + 0x1e34) = *(sStoryData*)this;`, and it byte-matches. '
         'cStoryManager::SetLoadedStoryData (PC 0x00411700, 0x3f, DONE) is the same story with the '
         'same POD assignment. So PS2 does a structured field-by-field copy that calls the member '
         'operator=, and the PC toolchain flattens the entire object into one rep movsd. '
         '(4) sBrickCreationWrapper is a POD struct (s-prefix, no vtable anywhere in LR2.MAP), '
         'which is what permits the flattening. '
         'NOT CLAIMED HERE: the sibling sBrickCreationWrapper::sBrickCreationWrapper() (ps2 '
         '0x002B5D40, 0x2c, Game Control.cpp) is ALSO (func,multidef) and screens as EMPTY, but on '
         'sites=1 twins=1 - a single twin is not the same evidence as seven, and Game Control.cpp '
         'has six other entries anyway. Left for a tick that can look at it properly. '
         '**SETTLED AT t1162 -- see the sBrickCreationWrapper::sBrickCreationWrapper() entry at the '
         'head of this dict. The evidence t1019 wanted was not another twin: it was the element '
         'COUNT and SIZE that the PS2 loop bounds imply, searched for as literal push-immediates at '
         'the PC vector-constructor-iterator sites. Five sites, all bit-exact.**'),
    # t1020 -- the THIRD and last tenant of the 0x0044b3b0 fold, closing Base Force Objects.cpp.
    # The three classes that fold onto that hub turn out to be exactly the three levels of one
    # hierarchy: cPassiveForceObject (owner, t1019) <- cReactiveForceObject (here) <- cForceContact
    # (t1018). Each has a trivial destructor, so all three ICF-merge into the base's ??_G.
    'cReactiveForceObject::~cReactiveForceObject()':
        ('0x0044b3b0',
         't1020 no PC body of its own - its vtable slot 0 holds the shared scalar deleting '
         'destructor at 0x0044b3b0, whose owner is this class\'s BASE, cPassiveForceObject. '
         '(1) THE TABLE LENGTH MATCHES ON BOTH SIDES, QUANTITATIVELY. LR2.MAP gives '
         'cReactiveForceObject::__vt at 0x0039ABD0 size 0x0C = 3 words = 2 EGCS header words + '
         'EXACTLY ONE SLOT. The PC table at 0x005368e0 is exactly ONE slot long. '
         '(2) AND THE PC TABLE IS BOUND TO THIS CLASS BY THE ORACLE\'S OWN CONSTRUCTOR STORE ORDER, '
         'not by position or resemblance. PS2 __ct__13cForceContactFv runs: '
         'cPassiveForceObject::cPassiveForceObject() / [this+0xbc]=0 / vptr=__vt__cReactiveForceObject '
         '/ vptr=__vt__cForceContact. The PC static-array construction loop at 0x004e66c0 runs, in '
         'the same four steps: call 0x004cd7c0 (= cPassiveForceObject::cPassiveForceObject, rowed, '
         'ps2_addr 0x00212390) / puVar1[0x2f]=0 (= +0xbc) / *puVar1=0x005368e0 / *puVar1=0x00536ca4. '
         'The third store is therefore cReactiveForceObject\'s vtable. NOTE this independently '
         're-confirms t1018\'s identification of 0x00536ca4 as cForceContact\'s table, which was '
         'reached by an entirely different route (two anchor slots). '
         '(3) SLOT 0 IS THE FOLD HUB 0x0044b3b0, now rowed as '
         'cPassiveForceObject::~cPassiveForceObject() [scalar deleting destructor], 0x20. '
         '(4) THE CALLEE SETS MATCH: PS2 cReactiveForceObject::~cReactiveForceObject 0x00212BC0 '
         '(0x60) makes exactly ONE call, JAL 0x002006a0 operator delete; the PC hub makes exactly '
         'one, operator delete 0x004a41b0. The BASE\'s destructor 0x002129C0 has the IDENTICAL '
         'single-callee set - which is precisely why the two bodies fold. '
         '(5) THE FOLD IS EXPLAINED BY THE KIND TAG: __dt__20cReactiveForceObjectFv is '
         '(func,multidef), a header inline, with .mwcats copies in Force Objects.cpp and Object '
         'Motion.cpp. '
         '(6) A trivial DERIVED destructor whose body restores the BASE vptr is correct codegen, not '
         'a defect: MSVC elides the redundant store of the derived vptr immediately before the base '
         'destructor overwrites it. Same account as cForceContact at t1018/t1019.'),
    # t1019 -- the thread t1018 wrote down instead of chasing. The fold hub 0x0044b3b0 turns out
    # NOT to belong to cForceContact at all; cForceContact merely folds onto it. The owner is the
    # BASE class, and naming it closes this destructor too.
    'cPassiveForceObject::~cPassiveForceObject()':
        ('0x0044b3b0',
         't1019 no PC body of its own - it IS the fold hub 0x0044b3b0, and this class is the hub\'s '
         'OWNER rather than one of its tenants. '
         '(1) THE VPTR THE HUB RESTORES IS THIS CLASS\'S. 0x0044b3b0 restores 0x00531adc, and the '
         'PC table at 0x00531adc is exactly ONE slot long, holding 0x0044b3b0 itself. '
         '(2) THE ORACLE GIVES THE SAME LENGTH INDEPENDENTLY: cPassiveForceObject::__vt at 0x0039ABE0 '
         'is 0x0C = 3 words = 2 EGCS header words + EXACTLY ONE SLOT. A one-slot table on both sides '
         'is a quantitative match, not a resemblance. '
         '(3) THE CONSTRUCTOR STORES IT. cPassiveForceObject::cPassiveForceObject is rowed at '
         '0x004cd7c0 with ps2_addr 0x00212390, matching the oracle, and its body stores 0x00531adc. '
         'A constructor stores its OWN class\'s vptr - this is identity from a rowed, oracle-joined '
         'name, not from bytes; the byte scan only located the site. '
         '(4) THE OTHER TWO STORING SITES CORROBORATE FROM THE ORACLE SIDE. They are '
         'cLegoWheel::~cLegoWheel 0x0044b360 and cContactForceController::~cContactForceController '
         '0x004e6740, and LR2.MAP lists .mwcats___dt__19cPassiveForceObjectFv in Lego Wheel.cpp and '
         'Force Objects.cpp - exactly those two TUs. Derived destructors restoring the base vptr is '
         'the expected shape, and the oracle predicted which TUs would do it. '
         '(5) THE FOLD IS EXPLAINED BY THE KIND TAG: __dt__19cPassiveForceObjectFv is '
         '(func,multidef), a header inline, so every TU emitting it produces an identical body and '
         'the linker merges them. '
         '(6) ELIMINATION: the only other class whose destructor touches this vptr with a vtable of '
         'its own is cContactForceController, whose __vt is 0x5C = 21 slots - it cannot be the '
         'one-slot table. '
         'NOTE the consequence for t1018: cForceContact\'s slot 0 points at this body, but the body '
         'restores the BASE vptr. That is correct codegen for a trivial derived destructor (MSVC '
         'elides the redundant store of the derived vptr immediately before the base dtor overwrites '
         'it), so t1018\'s exclusion of cForceContact stands unchanged - only the OWNERSHIP moves.'),
    # t1018 -- GROUP B, closed by two DIFFERENT arguments. t1015 shelved both because the capacity
    # route could not work on their ranges; the vtable route settles them, and it settles them
    # separately - one has a vtable and one has none at all.
    'cLegoCollisionEffects::~cLegoCollisionEffects()':
        ('NO-VTABLE-NO-CALLERS',
         't1018 no PC body, and this is the textbook form of the exclusion pattern - zero callers, '
         'zero loaded-data references, and a POSITIVE PC-side account that there is no slot for it '
         'to occupy. '
         '(1) ZERO jal callers on PS2. (2) ZERO LOADED-DATA REFERENCES, checked the t1010 way '
         'rather than counted: the address occurs twice in the ELF and BOTH occurrences are in '
         '.symtab and .mwcats - toolchain metadata. NEITHER is in `main`, the only loaded PROGBITS '
         'section. (3) THE CLASS HAS NO VTABLE AT ALL. LR2.MAP carries no cLegoCollisionEffects '
         '__vt in .vtables, and the class is not multiple-inheritance. So the destructor is not '
         'virtual, cannot be reached through a slot, and nothing calls it directly either - the '
         'exclusion pattern\'s "no vtable slot to dispatch through" case exactly. '
         '(4) AND ITS WHOLE ORACLE FOOTPRINT IS THIS ONE SYMBOL: cLegoCollisionEffects has exactly '
         'ONE .text symbol in LR2.MAP, this destructor. A class whose only out-of-line function is '
         'a destructor nothing calls is one the PC compiler inlines away entirely.'),
    'cForceContact::~cForceContact()':
        ('0x0044b3b0',
         't1018 no PC body of its own - its vtable slot 0 holds a SHARED scalar deleting destructor '
         'at 0x0044b3b0. '
         '(1) ZERO jal callers on PS2, but unlike its Group B partner this one IS virtual: its '
         'address appears in `main` because PS2 cForceContact::__vt 0x0039AC50 holds it. That '
         'vtable is 0x18 = 6 words = 2 EGCS header words + FOUR slots: [0] ~cForceContact, '
         '[1] GetSpecialType, [2] PreparePhysics, [3] UpdatePhysics. '
         '(2) THE PC TABLE IS LOCATED AND TWO ANCHOR SLOTS AGREE. cForceContact has only 2 rowed '
         'methods, so vtable_pair --find-pc correctly refuses; the t1009 fallback - scanning .rdata '
         'for a window holding those two - finds the table at 0x00536ca4. Slot 2 is 0x004fba30 = '
         'cForceContact::PreparePhysics and slot 3 is 0x004fbab0 = cForceContact::UpdatePhysics, '
         'both rowed, in the oracle\'s order. The class is NOT multiple-inheritance, so the index '
         'mapping is valid and slot 0 is the destructor. '
         '(3) SLOT 0 IS 0x0044b3b0, AND ITS BODY IS A TEXTBOOK MSVC ??_G: mov al,[esp+4] to read '
         'the deleting flag, mov esi,ecx, mov dword ptr [esi],0x00531adc to restore a vptr, then a '
         'conditional call to 0x004a41b0 = operator delete. '
         '(4) THE CALLEE SETS MATCH: PS2 cForceContact::~cForceContact 0x00213B40+0x70 calls '
         'exactly ONE function, operator delete, and this body calls exactly one, operator delete. '
         '(5) IT IS A SHARED FOLD, recorded as such rather than named: three .rdata slots point at '
         '0x0044b3b0 - 0x00531adc, 0x005368e0 and 0x00536ca4 - so one body serves several tables. '
         'The vptr it restores, 0x00531adc, is itself one of those three referring addresses. '
         'RESOLVED t1019: that self-verifying shape does identify the owner, and the owner is '
         'cPassiveForceObject (one-slot table on both sides, and its constructor stores the vptr) - '
         'see this dict\'s cPassiveForceObject::~cPassiveForceObject entry. So THIS class is a '
         'TENANT of the fold, not its owner; the exclusion above is unaffected, since what it needs '
         'is that slot 0 holds no body of cForceContact\'s own. Its extent is also AMBIGUOUS '
         '(strict 0x9ef, loose 0x20) and it is NOT rowed by this entry - only named as the slot '
         'occupant.'),
    # t1017 -- A FIFTH member of the destructor-fold family, and it folds onto a DIFFERENT hub.
    'cSkeleton::~cSkeleton()':
        ('0x0042f3a0',
         't1017 no PC body of its own - it FOLDS onto 0x0042f3a0, and NOT onto the 0x00473b10 that '
         'the four t1012-t1014 entries use. That distinction is the whole point of this entry. '
         '(1) ZERO jal callers on PS2 - virtual, reached through a vtable slot. (2) PS2 '
         'cSkeleton::~cSkeleton 0x002209C0+0x88 calls exactly cGeneralMobile::~cGeneralMobile() '
         'then operator delete - the SAME two-callee signature as the four already-excluded '
         'siblings, which is precisely why assuming the same fold target would have been wrong. '
         '(3) THERE ARE TWO cGeneralMobile DESTRUCTOR HUBS AND THEY ARE DISJOINT PER CLASS. '
         '0x00473b10 (0x1e, byte-DONE) is cGeneralMobile OWN ??_G and appears at NINE .rdata '
         'addresses. 0x0042f3a0 (0x2b, IDENTIFIED) is the vtable-RESTORING form - its own row '
         'records it as an ICF fold hub occupying slot 0 of TEN vtables across six classes, '
         'restoring 0x005308d0/0x00530880 before calling cGeneralMobile::~cGeneralMobile - and it '
         'appears at TEN. Scanning the two class regions: the cWeaponBloodhound region holds '
         '0x00473b10 at 0x005335e0 and NOT 0x0042f3a0; the cSkeleton region holds 0x0042f3a0 at '
         '0x00536550 and NOT 0x00473b10. Each class carries exactly one hub, so the fold target is '
         'DETERMINED by measurement rather than inherited from the family. '
         '(4) THE HUB HAS THE MATCHING CALLEE SET: 0x0042f3a0 calls 0x004bcea0 = '
         'cGeneralMobile::~cGeneralMobile() then 0x004a41b0 = operator delete, the same two the '
         'PS2 destructor makes. '
         '(5) NO SLOT INDEX IS CLAIMED. cSkeleton is multiple-inheritance (@88@ thunks exist for '
         'UpdatePhysics and PreparePhysics), so per t999 the PS2 unified vtable does not index-map '
         'onto the MSVC per-base tables; presence of the hub in this class own table region is the '
         'claim, not its position. '
         'THE CAPACITY ARGUMENT WAS TRIED AND FAILED, RECORDED SO NOBODY RETRIES IT: Skeleton.cpp '
         'spans 0x2f995 with FORTY-FOUR non-padding gaps at or above 0x88, so tu_range.py '
         'correctly refuses it. This exclusion rests on the vtable hub, not on the range.'),
    # t1012 -- TWO MORE ICF FOLDS, onto the cGeneralMobile shared ??_G. Closes Weapon
    # Bloodhound.cpp and Weapon Shockwave.cpp. See the NOT-COVERED note: two sibling classes
    # match on every measured strand but were NOT excluded, deliberately.
    'cWeaponBloodhound::~cWeaponBloodhound()':
        ('0x00473b10',
         't1012 no PC body of its own - it FOLDS onto 0x00473b10, already rowed DONE as '
         'cGeneralMobile::~cGeneralMobile() [scalar deleting destructor]. Same shape as t1011, '
         'with cGeneralMobile as the base instead of cGeneralStatic. '
         '(1) ZERO jal callers on PS2 - virtual, reached through a vtable slot. '
         '(2) CALLEE SETS IDENTICAL, TWO FOR TWO, IN ORDER. PS2 0x00324650+0x88 calls exactly '
         'cGeneralMobile::~cGeneralMobile() then operator delete, and nothing else. PC 0x00473b10 '
         '(0x1e) calls exactly 0x004bcea0 = cGeneralMobile::~cGeneralMobile() then 0x004a41b0 = '
         'operator delete. The destructor does no derived-class work on either side, which is the '
         'condition that lets MSVC fold every such class onto one body. '
         '(3) THE SHARED ??_G IS IN THIS CLASS PC VTABLE - measured at t999, which located the '
         'cWeaponBloodhound PC table at 0x00533590 and found 0x00473b10 in it. NOTE that no SLOT '
         'INDEX is claimed: cWeaponBloodhound is multiple-inheritance (@88@ thunks exist) and t999 '
         'measured that PS2 unified vtables do not index-map onto MSVC per-base tables. Presence '
         'in the table is the claim; position is not. '
         '(4) POSITIVE ACCOUNT FOR THE ABSENCE: the Weapon Bloodhound PC range '
         '0x004819d0..0x00483528 is fully tiled by rowed rows except two gaps, and tiling those '
         'yields only ONE-BYTE bodies - six bare c3 stubs at 16-byte spacing. There is no '
         '0x88-scale unrowed body for this destructor to be.'),
    'cWeaponShockwave::~cWeaponShockwave()':
        ('0x00473b10',
         't1012 no PC body of its own - FOLDS onto the same 0x00473b10. Zero jal callers; PS2 '
         '0x002E7860+0x88 has the identical two-callee set cGeneralMobile::~cGeneralMobile then '
         'operator delete; and the Weapon Shockwave PC range 0x00489ae0..0x0048b490 is fully tiled '
         'apart from two gaps holding only NINE one-byte c3 stubs. '
         'WEAKER THAN THE BLOODHOUND ENTRY IN ONE RESPECT, STATED PLAINLY: the vtable-presence '
         'check (3) was NOT repeated for this class - only the callee set and the empty range were '
         'measured here.'),
    'cWheel::~cWheel()':
        ('0x00473b10',
         't1013 no PC body of its own - FOLDS onto the same 0x00473b10, closing the item t1012 '
         'deliberately left open when its range query came back malformed. '
         '(1) ZERO jal callers on PS2 - virtual. (2) PS2 0x00222CF0+0xb0 calls exactly '
         'cGeneralMobile::~cGeneralMobile() then operator delete, the identical two-callee '
         'signature the shared ??_G 0x00473b10 (DONE, 0x1e) has. '
         '(3) THE RANGE ARGUMENT IS DECISIVE HERE RATHER THAN MERELY SUGGESTIVE, because it is an '
         'argument from CAPACITY. Wheel.cpp has 10 rows by exact src basename, spanning '
         '0x004cc810..0x004cd798 with 17 rows in range, and exactly TWO non-padding gaps: 0x1a and '
         '0x11 bytes. The destructor is 0xb0 on PS2 and its PC form would be a body, not a '
         'forwarder. NEITHER GAP CAN HOLD IT AT ANY RATIO - there is nowhere in this compiland for '
         'an out-of-line derived destructor to be. '
         'AS WITH THE SHOCKWAVE ENTRY, the vtable-presence check was not repeated for this class; '
         'the callee set and the capacity argument are what carry it.'),
    'cWeaponOilslick::~cWeaponOilslick()':
        ('0x00473b10',
         't1014 no PC body of its own - FOLDS onto the same 0x00473b10. This is the FOURTH and last '
         'member of the cGeneralMobile destructor-fold group, and it was deliberately held open for '
         'two ticks while its three siblings were excluded, because its PC range still had room. '
         '(1) ZERO jal callers on PS2 - virtual. (2) PS2 0x00361AF0+0x88 calls exactly '
         'cGeneralMobile::~cGeneralMobile() then operator delete - the identical two-callee '
         'signature of the shared ??_G 0x00473b10 (DONE, 0x1e). '
         '(3) THE RANGE IS NOW CLEAN, AND ALL SIX GAPS ARE ACCOUNTED FOR BY CAPACITY. Weapon '
         'Oilslick.cpp spans 0x00485f90..0x00488d8e. Three gaps are too small outright (0x10, '
         '0x2e, 0x1f). One (0x004875cf..0x00487690, 0xc1) tiles completely into TWELVE one-byte c3 '
         'stubs. The two large ones, which t1013 left open, were read in Ghidra and are RUNS OF '
         'DYNAMIC INITIALIZERS: at 0x00486ac0 and 0x004888d0 a 0x10 body doing push <str> / mov '
         'ecx,<obj> / call 0x004a2130 = String24::String24(const char*) / ret, then repeated CRT '
         'thunk pairs - e9 0b 00 00 00 plus 11 nops, body at thunk+0x10 - each a 0x13-byte '
         'load-time float init of the documented FLD / FDIV / FSTP shape. After those, the largest '
         'CONTIGUOUS unaccounted span in either gap is 0x30. The destructor is 0x88. 0x30 cannot '
         'hold it, so no gap in this compiland can. '
         'THE HOLD WAS WORTH IT AS A MATTER OF METHOD: three of four siblings were already '
         'excluded, which is exactly the pressure that makes the fourth feel settled, and the '
         'evidence that actually closes it - the initializer runs - was not visible until the two '
         'AMBIGUOUS extents were read.'),
    # t1011 -- ICF FOLD onto an already-DONE body. This CLOSES CheckPoint.cpp.
    'cCheckPoint::~cCheckPoint()':
        ('0x004391c0',
         't1011 no PC body of its own - it FOLDS onto 0x004391c0, which is already rowed DONE as '
         'cBonusVortex::~cBonusVortex() [scalar deleting destructor ??_G]. Recorded as a FOLD '
         'rather than renamed, per the standing rule that one PC body carrying several oracle '
         'names is a fold to be recorded, not a name to be picked. '
         '(1) ZERO jal callers on PS2, which is expected rather than blocking: it is virtual and '
         'reached through a vtable slot. '
         '(2) THE CALLEE SETS ARE IDENTICAL, TWO FOR TWO, IN ORDER. PS2 cCheckPoint::~cCheckPoint '
         '0x00265B50+0x6c calls exactly cGeneralStatic::~cGeneralStatic() then operator delete, '
         'and NOTHING else. The PC body 0x004391c0 (0x1e) calls exactly 0x004a3db0 = '
         'cGeneralStatic::~cGeneralStatic() then 0x004a41b0 = operator delete. Two calls, the same '
         'two functions, the same order. The destructor does no derived-class work on either side '
         '- it destroys through the base and frees - which is precisely why MSVC can fold every '
         'such derived class onto one body. '
         '(3) IT IS IN cCheckPoint OWN VTABLE SLOT 0. The PC table starts at .rdata 0x0053617c, '
         'and slots 0x0053618c / 0x00536198 / 0x005361cc in that run hold cCheckPoint::'
         'InitialiseObject, ::ShutDownObject and ::GetObjectSize - all rowed - so the table is '
         'cCheckPoint\'s. The next table along starts at 0x005361d0 with cCheckPointSupervisor\'s '
         'own ??_G, exactly 21 slots later, and cCheckPointSupervisor::__vt is 0x5c = 2 header + '
         '21 slots on PS2. The table boundary is measured, not assumed. '
         '(4) POSITIVE PC ACCOUNT FOR THE ABSENCE: the CheckPoint.cpp PC range '
         '0x004bb9f0..0x004bcd88 is fully tiled by rowed rows apart from two gaps, and tiling '
         'those yields only two 5-byte bodies - both e9 0b 00 00 00 CRT dynamic-initializer thunks '
         'referenced from the initializer table in .data, jumping to the cRegisterCheckPoint and '
         'cRegisterCheckPointSupervisor constructors. There is no 0x6c-scale unrowed body for this '
         'destructor to be. '
         'WHAT THIS DOES NOT PROVE: cCheckPoint IS a multiple-inheritance class - '
         '@88@__dt__11cCheckPointFv exists at PS2 0x00265D80 - so per t999 the PS2 unified vtable '
         'does NOT index-map onto the PC per-base tables, and NO claim is made here about any slot '
         'other than the one identified by its rowed neighbours. The @88@ thunk itself is NOT '
         'addressed by this entry; that vein is separately closed at 43/43.'),
    # t1010 -- THE __defctor FAMILY, CLOSED EXHAUSTIVELY AT 3/3. EGCS emits a per-class
    # compiler-generated array default constructor; MSVC6 expresses the same thing through its
    # SHARED vector constructor iterator, so no per-class body can exist on PC. Do not reopen on
    # a raw name search: LR2.MAP has exactly THREE __defctor symbols in .text and all three are
    # here.
    'sSplineControlPoint::__defctor()':
        ('COMPILER-OUTPUT-DIFFERENCE',
         't1010 no PC body, and this CLOSES Splines.cpp. (1) THE FAMILY WAS CENSUSED, NOT SAMPLED: '
         'LR2.MAP holds exactly THREE __defctor symbols in .text - this one, scVertex::__defctor '
         '(scMesh.cpp, 0x20) and cCheckPointObjectInfo::__defctor (CheckPoint.cpp, 0xc) - none '
         'rowed, and ALL THREE have ZERO jal callers on PS2. (2) ZERO LOADED-DATA REFERENCES, and '
         'this needed reading rather than counting: a raw byte scan of the ELF finds the address 3 '
         'times, which would have blocked the exclusion. Every hit is METADATA - .symtab (the '
         'symbol table records st_value), .relmain (relocations) and .mwcats (toolchain section). '
         'NONE is in `main`, the only loaded PROGBITS section. So the genuine loaded reference '
         'count is ZERO. (3) POSITIVE PC ACCOUNT: MSVC6 constructs arrays through the SHARED '
         'vector constructor iterator, already rowed at 0x00401020 and recorded there as '
         '"toolchain-emitted; no game-source original" - a hub that takes the element constructor '
         'as a parameter, so a per-class __defctor body cannot exist on the PC side. This is the '
         'mirror of the compiler-emitted-helper rule: there, the ORACLE having no name for PC '
         'compiler output was correct; here, the ORACLE has a name for PS2 compiler output that '
         'the PC toolchain never emits. (4) FOR THIS SYMBOL SPECIFICALLY the PC side was also '
         'checked directly: the Splines.cpp PC range 0x004d0b90..0x004d2c84 is fully tiled by '
         'rowed rows apart from one 0xb8 gap at 0x004d0bc8, and tiling that gap yields only small '
         'thunks and stubs (0x5, 0x12, 0x5, 0x46, 0x5) - no 0x90-scale body for it to be. '
         'WHAT THIS DOES NOT COVER: the per-compiland PC range check in (4) was done for '
         'Splines.cpp ONLY. The other two rest on (1)-(3), which are measured for all three.'),
    'scVertex::__defctor()':
        ('COMPILER-OUTPUT-DIFFERENCE',
         't1010 no PC body - same family, same measurement, see '
         'sSplineControlPoint::__defctor() for the full argument. Zero jal callers; its two raw '
         'byte hits are .symtab and .mwcats metadata with none in `main`; MSVC uses the shared '
         'vector constructor iterator 0x00401020 instead. scMesh.cpp already carried no residue '
         'entries, so this exclusion does not move the counter - it is banked so a later tick does '
         'not re-derive the family from scratch.'),
    'cCheckPointObjectInfo::__defctor()':
        ('COMPILER-OUTPUT-DIFFERENCE',
         't1010 no PC body - same family, same measurement, see '
         'sSplineControlPoint::__defctor() for the full argument. Zero jal callers; its two raw '
         'byte hits are .symtab and .mwcats metadata with none in `main`; MSVC uses the shared '
         'vector constructor iterator 0x00401020 instead. CheckPoint.cpp keeps its other residue '
         'entry, cCheckPoint::~cCheckPoint(), which is NOT covered here.'),
    # t1001 -- INLINED into the PC's factored per-camera helper.
    'sInitCamera::sInitCamera(const sInitCObject&,cRect,Quaternion,Vector,unsigned int,int,int,'
    'unsigned char,int,float)':
        ('INLINED',
         't1001 no standalone PC body, and the account is a CALLER-SIDE RECONCILIATION with exact '
         'counts rather than an argument from absence. (1) ORACLE KIND TAG: LR2.MAP marks this '
         '(func,multidef) - declared inline, emitted out of line by the PS2 compiler only. '
         '(2) ALL SEVEN of its PS2 jal sites lie inside ONE function, '
         'cGameManager::CreateCameras() 0x002B9530+0xab8, which also calls '
         'cObjectControl::cObjectControl, operator new and cCamera::cCamera SEVEN TIMES EACH, plus '
         'String24::String24 fourteen times. (3) On PC, cGameManager::CreateCameras (rowed '
         '0x004092d0) calls exactly ONE function, seven times: the helper newly rowed at '
         '0x00408a10. (4) That helper BUILDS AN sInitCamera ON THE STACK - a 13-dword local '
         'assembled field by field - and then calls cCamera::cCamera(sInitCamera*) with it. There '
         'is no call to any constructor for the struct, because the construction IS the inline '
         'field assembly. Everything PS2 does seven times, the PC helper does once and is called '
         'seven times, so the counts reconcile exactly on both sides. '
         'WHAT THIS DOES NOT COVER: cObjectControl::cObjectControl is absent from that helper too '
         'and so is inlined AT THIS SITE, but it belongs to a different compiland and may be out '
         'of line elsewhere; it is deliberately NOT excluded here.'),
    # t997 -- INLINED into their arrays' load-time construction loops. This CLOSES
    # Material Animators.cpp.
    'cTankTrackLink::cTankTrackLink()':
        ('INLINED',
         't997 no standalone PC body, and the account is GATE-VERIFIED rather than argued. '
         '(1) ZERO jal callers on PS2 - the symbol is emitted but nothing calls it, because the '
         'array construction is inlined at its only use site. (2) On PC the construction of the '
         '16-entry array IS a rowed, byte-DONE function: 0x0045ec20, the g_TankTrackLinks[16] '
         'load-time construction loop, 0x1f bytes. Our reconstruction of it in '
         'src/materialanimators/MaterialAnimators.cpp writes the constructor with the INLINE '
         'keyword and the result BYTE-MATCHES the original. So the claim that this ctor is inlined '
         'is not an inference from absence - it is a compiled, gate-checked fact: with the ctor '
         'inline, the bytes are the OG\'s. (3) The element size cross-checks: LR2.MAP gives .bss '
         'TankTrackLinks size 0x100 = 256 = 16 x 16, and the PC loop uses a 16-byte stride. '
         'NAMING DEFECT RECORDED, NOT YET FIXED - AND NARROWED AT t998. t997 wrote that this file '
         'carries SIX invented names "all of which the oracle attests". THAT OVERSTATED IT BY TWO, '
         'and tools/audit_data_names.py is what caught it. g_TankTrackLinks and g_ShieldLinks '
         'differ from the oracle\'s TankTrackLinks and ShieldLinks ONLY by this project\'s g_ '
         'prefix convention for globals - that is a convention, not an invented name, and the '
         'audit correctly declines to flag it. What remains genuine is FOUR: the TYPE name '
         'sTankTrackLink where the oracle attests cTankTrackLink; the type sShieldLink where it '
         'attests cShieldObjectLink; and the counters g_TankTrackLinkCount / g_ShieldLinkCount '
         'where it attests NumTankTrackLinks / NumShieldLinks - different words, not a prefix. '
         'The rename is still deliberately left to its own tick: the file carries byte-DONE rows '
         'and owes a gate run.'),
    'cShieldObjectLink::cShieldObjectLink()':
        ('INLINED',
         't997 no standalone PC body, same shape as cTankTrackLink::cTankTrackLink and found by '
         'looking for its counterpart. (1) ZERO jal callers on PS2. (2) The PC construction loop '
         'EXISTS and was newly rowed this tick at 0x0045e500 (CRT thunk 0x0045e4f0): '
         'mov eax,0x570490 / mov ecx,0xbe / xor edx,edx / then a loop storing two zero dwords per '
         'element with an ADD EAX,8 stride / ret. It performs the field initialisation ITSELF, with '
         'NO CALL - that is the constructor inlined, read off the disassembly rather than inferred '
         'from silence. (3) THREE NUMBERS AGREE ACROSS THE TWO IMAGES: the loop runs 0xbe = 190 '
         'iterations at stride 8, and LR2.MAP\'s address table gives .bss ShieldLinks size 0x5f0 = '
         '1520 = 190 x 8. Count and element size both derived independently on each side. '
         'NAMING DEFECT RECORDED, NOT YET FIXED, and NARROWED at t998: the genuine items are the '
         'TYPE name sShieldLink where the oracle attests cShieldObjectLink, and the counter '
         'g_ShieldLinkCount where it attests NumShieldLinks. g_ShieldLinks itself is NOT a '
         'defect - it differs from the oracle ShieldLinks only by the project g_ prefix. See the '
         'cTankTrackLink entry for the full correction of t997 overstatement.'),
    # t994 -- INLINED, established by CLOSED-SET ELIMINATION over the PC initializer table.
    # ONLY these two of the seven .init-reached candidates are excluded; see the note at the end
    # of each entry for why the other five are deliberately LEFT OPEN.
    'sInitCObject::sInitCObject(const cObjectControl&,const String24*,const String24*)':
        ('INLINED',
         't994 no standalone PC body. (1) ORACLE KIND TAG: LR2.MAP marks this symbol '
         '(func,multidef), the direct per-symbol header-inline signal - it is declared inline and '
         'PS2 merely emitted it out of line. (2) ITS PS2 CALLERS ARE EXCLUSIVELY .init: exactly 2 '
         'jal sites, both inside static initializers, zero .text callers. That matters because it '
         'makes the caller set FINITE and checkable. (3) CLOSED-SET ELIMINATION ON THE PC SIDE. '
         'The 12 compilands that reach any of these ctors from .init were enumerated from the '
         'oracle, their PC dynamic initializers located from the CRT table 0x0053d004..0x0053dee4 '
         'by TU sandwich - 114 of them - and every one scanned. 74 of the 114 contain NO CALL AT '
         'ALL and are pure inline stores. The UNION of everything the 114 call is TEN addresses, '
         'and ALL TEN ARE ALREADY ROWED: String24::String24(const char*), String24::String24(), '
         'the sDirectoryName/sFileName fold at 0x004a2320, cClassRegistration::cClassRegistration, '
         'cWalkerSkeleton::cWalkerSkeleton, cSkeleton::cSkeleton, cLegoRacer::cLegoRacer, '
         'sInitLegoMiniFig::sInitLegoMiniFig, the unnamed ctor 0x004515d0, and operator new. ZERO '
         'unrowed callees. So no out-of-line body for this ctor is reachable from anywhere it '
         'could be called - the PC writes its fields inline. The out-of-line ctors that DO survive '
         'on PC are the string/filename ones, which build this ctor ARGUMENTS. '
         'WHAT THIS DOES NOT COVER: five other .init-reached candidates - both sInitAtomPhysics '
         'ctors, MatDiag::MatDiag(float,float,float), sInitMobilePhysics(const '
         'sInitMobilePhysics&) and sInitCObject(const sInitCObject&) - ALSO have .text callers '
         'whose PC twins are simply unrowed. Their route is UNEXPLORED, not closed, and they are '
         'deliberately NOT excluded here.'),
    'sInitMobilePhysics::sInitMobilePhysics(const sInitAtomPhysics&,float,const MatDiag&)':
        ('INLINED',
         't994 no standalone PC body - same argument, same tick, same measurement as '
         'sInitCObject::sInitCObject(const cObjectControl&,const String24*,const String24*). '
         '(func,multidef) in LR2.MAP; exactly 2 PS2 jal sites, BOTH in .init and zero in .text; '
         'and the 114 PC dynamic initializers of the 12 compilands that can reach it call only ten '
         'addresses, every one already rowed, with 74 of the 114 making no call whatsoever. There '
         'is no unrowed PC body for it to be. Recorded as a pair with that entry because the '
         'elimination is one measurement covering both, not two independent arguments.'),
    # t989 -- INLINED into the PC dynamic initializer. This CLOSES Control Interface.cpp.
    'cControlInterface::cControlInterface()':
        ('0x004b93e0',
         't989 INLINED, with a positive PC-side account rather than an absence. t971 abandoned '
         'this symbol as "route blocked" because its only PS2 caller sits in .init; that verdict '
         'was an artifact of screen_findable using a .text-ONLY address resolver, which returned '
         'None instead of naming the caller. Named, the caller is __sinit_Control Interface.cpp - '
         'the static initializer of this symbol OWN compiland - and it makes EXACTLY ONE jal, to '
         'this ctor. So the object is a single file-scope singleton. On PC the counterpart is the '
         'dynamic initializer at 0x004b93e0 (CRT thunk 0x004b93d0, the documented e9 0b 00 00 00 '
         '+ 11 nops shape, body 0xde ending c3 at 0x004b94bd). That body contains NO call at all '
         'and writes ABSOLUTE addresses rather than ecx-relative offsets, so it is not a reusable '
         'constructor - it is this constructor inlined into the singleton initialisation. '
         'IDENTITY IS PROVED BY THE CONSTANTS AND OFFSETS, QUOTED FROM BOTH IMAGES, NOT BY BYTES: '
         'PS2 writes [0]=0xffffffff, [1..5]=0, SKIPS [6], [7]=[8]=0x3dcccccd, [9]=2, a loop '
         'zeroing [10]..[0x15] (12 words), [0x18..0x31]=0 (26 words), __vt at [0x32]. PC writes '
         '+4=0xffffffff, +8..+0x18=0, SKIPS +0x1c, +0x20=+0x24=0x3dcccccd, +0x28=2, rep stosd '
         'ecx=0xc at +0x2c (12 words), +0x64..+0xc8=0 (26 words), vptr 0x00535f84 at +0. The '
         'SKIPPED word and both run LENGTHS correspond exactly, and the object is 0xcc bytes on '
         'both sides; the vptr moves from trailing (EGCS) to leading (MSVC), which is the expected '
         'ABI difference and not a discrepancy. The singleton is 0x00679d48. '
         'ATTRIBUTION USED THE __sinit_-PRESENCE SIGNAL, AND I SAY SO PLAINLY: the SANDWICH is '
         'unavailable because Control Interface.cpp has ZERO rowed rows, and the CONSUMER signal '
         'is unavailable because both .text mentions of 0x00679d48 fall outside every rowed '
         'extent. What discriminates is that NEITHER bracketing compiland - Control Generic.cpp '
         'nor Collision Interface.cpp - has a __sinit_ symbol at all, so neither can own a dynamic '
         'initializer, while Control Interface.cpp does. That is the t148 substitute signal. '
         'WHAT THIS DOES NOT PROVE: it does not identify the four cControlInterface virtual '
         'methods at 0x004b94c0 / 0x004b94e0 / 0x004b9500 / 0x004b9560 that the vtable 0x00535f84 '
         'points at - they are unrowed and are a recorded LEAD, not a claim.'),
    # t975 -- settled verdicts surfaced only after the survey keyword list was widened.
    'cPolygonVertex::cPolygonVertex()':
        ('0x00485c90',
         't900 FOLDED into the compiler-emitted trivial-constructor hub 0x00409190. Recorded on '
         'the Weapon Icespikes.cpp constructor row as one of the three reasons that compiland is '
         'fully accounted for. A compiler-emitted hub having no oracle name of its own is the '
         'CORRECT state for compiler output, not a gap.'),
    'cWeaponOilslick::GetTotalWeaponEffectTime()':
        ('0x00485d30',
         't895-family ICF FOLD onto the same hub, same word-for-word identity proof. The hub row '
         'names it explicitly as settled. The NEGATIVE is recorded there too and is not covered by '
         'this entry: cLegoWeapon::GetTotalWeaponEffectTime ps2 0x002E7CD0 is a DIFFERENT body '
         'returning 0.0f, is NOT in this fold, and remains an open question.'),
    'cWeaponSlizer::GetTotalWeaponEffectTime()':
        ('0x00485d30',
         't895-family ICF FOLD, settled on the hub row: the PS2 bodies of the Icespikes, Slizer '
         'and Oilslick overrides are IDENTICAL word for word - 3c023f80 44820000 03e00008 '
         '00000000, loading 1.0f - and ICF folds only identical bodies, so the premise is verified '
         'rather than assumed. The hub row states in terms that this name and the Oilslick one '
         '"stop reading as open residue: they are settled here, not unworked". NOTE THIS '
         'SUPERSEDES AN EARLIER NOTE on row 0x0048d5c0 that listed this symbol as STILL OPEN; the '
         'later verdict wins.'),
    # t974 -- both were settled long ago and both were missed by the t965 sweep because its
    # reading WINDOW cut the hub note off before the sentence that named them.
    'cGreenHudArrowThing::~cGreenHudArrowThing()':
        ('0x0042f3a0',
         't953 NO PC BODY - covered by the ten-way skeleton/family destructor fold hub, and closes '
         'hud.cpp. Recorded on the hub row by exact address and size. The verdict was MEASURED at '
         't953 rather than carried over: the PS2 destructor makes EXACTLY TWO jals, to '
         'cGeneralMobile::~cGeneralMobile ps2 0x00303680 and operator delete ps2 0x002006A0, so it '
         'has no per-class work of its own, and slot 0 of every table reachable from the class is '
         'this hub. t953 says in terms that the oracle symbol itself was never written down as '
         'covered, which is exactly why it kept reading as open work. ps2 00339290 size 0x88, '
         'hud.cpp.'),
    'cWorld::~cWorld()':
        ('0x0042a330',
         't925 NO PC BODY, and closes World.cpp. This one carries a RETRACTION and the retraction '
         'is the point: an earlier note claimed the oracle name denoted a real destructor inlined '
         'into the light-family shared thunk 0x0042a330, and t925 refuted that outright - that '
         'body is the LIGHT family thunk, in three light tables and no other. What t925 '
         'established positively is that cWorld own table is 0x00534b18 and its slot 0 is the '
         '55-way GENERIC cObject hub 0x004534e0. By the standing sharing-count discriminator - 55 '
         'slots means the generic hub, 10 means a family fold, exactly 1 means a real per-class '
         'destructor - a class whose slot 0 is the 55-way hub has no destructor body of its own. '
         't925 states it as "cWorld has no destructor body here or anywhere", and the companion '
         'row 0x004e63b0, which anchors cWorld PC vtable, records that this settles World.cpp '
         'second symbol. ps2 00219CB0 size 0x60, World.cpp.'),
    # t973 -- missed by the t965 sweep because that survey matched only the FULL oracle
    # spelling; the ledger records this verdict under the BARE name.
    'sInitSoundEffect::sInitSoundEffect(const String24&,const sFileName&,const String24&,int,int,int,int,int,int,float,float,float,f':
        ('0x0046d5d0',
         't934 INLINED, NO PC BODY, and Rain.cpp closes with it. Recorded on hub row 0x0046d5d0 by '
         "exact PS2 address and size - 'sInitSoundEffect::sInitSoundEffect ps2 0x002F2210 size "
         "0x1e8 ... INLINED, WITH NO PC BODY'. Its companion in the same verdict, "
         'cRandomWrapper::GetNonCriticalRandFloat(), was suppressed at t965; this one was MISSED '
         'there because the t965 survey matched only the FULL oracle spelling while the ledger '
         'records the verdict under the BARE name. The t934 proof is the empty candidate union: '
         'both bodies its callers offered are refuted on their own properties - 0x0040b840 is a '
         'nine-byte store-zero-and-return stub with eighteen PC call sites across unrelated '
         'subsystems, and 0x0046b310 ends ret 4 where this constructor declares ten parameters. '
         'ps2 002F2210 size 0x1e8, Rain.cpp.'),
    # t969 -- resolves the one entry t966 left open; see the note on row 0x004bed30.
    'cRenderGroup::GetNumIndices(ePrimitiveType)':
        ('PS2-ONLY',
         't969 NO PC BODY, and this closes the one entry t966 deliberately left open. It is NON- '
         'VIRTUAL on PS2 - zero data-word references image-wide - so on PC it could only be '
         "reached by a direct e8 call, which makes a caller's direct-call list a COMPLETE test. "
         'Its PS2 callers are three sites inside PS2 Rendering.cpp (platform, no PC twin) plus two '
         'ordinary ones, and BOTH ordinary twins are now accounted for. cAIQuad::MakeModel PC '
         '0x004b5a60 (0x4ac) makes 15 direct calls and EVERY one is already rowed - zero unrowed '
         'callees. cSpline::MakeModel had no PC row, so it was chased: its only PS2 caller is '
         'cSpline::cSpline, whose PC twin 0x004d0c80 has exactly ONE unrowed callee, 0x004d2670 - '
         'a two-edge bijection identifying that as the PC MakeModel. Rather than guess its extent, '
         'a SUPERSET was taken over the whole enclosing unrowed gap 0x004d2670..0x004d62b0 (15424 '
         'bytes): 54 distinct call targets, 8 unrowed, and only THREE outside the Splines.cpp PC '
         'run. All three are refuted individually - 0x519f5e is the CRT static-init registrar '
         '(above 0x510000, not 16-aligned), 0x4dad62 is not 16-aligned and its bytes decode mid- '
         'instruction so it is not a function entry at all, and 0x43d230 is a three-component '
         'float subtract-assign ending ret 4 (mov eax,ecx / fld/fsub/fstp x3), a '
         'Vector::operator-= shape in the cReverbArea.cpp neighbourhood, not an index-count '
         'switch. CORROBORATION FROM THE PS2 BODY: 26 words, ZERO jals, a bounds test sltiu '
         'at1,a1,6 then an indexed jr through a jump table at 0x00387800 - a six-case switch on '
         'ePrimitiveType returning a count derived from a halfword read off the render group. A '
         'leaf that small is exactly what MSVC6 inlines at its call sites. ps2 00204A80 size 0x68, '
         'PS2 Rendering.cpp.'),
    # t966 -- PS2-renderer-internal helpers. THE FILE-LEVEL RULE IS REFUSED AGAIN:
    # PS2 Lighting.cpp carries SEVEN rowed PC bodies (cLight::CreateLight/DeleteLight/
    # SwitchLight and the four *Light::SetLightInfo) beside these helpers, so the
    # discriminator is the TYPE and the CALL GRAPH, never the filename.
    # (t966 left cRenderGroup::GetNumIndices(ePrimitiveType) deliberately unlisted as a real
    # PC candidate. t969 chased both ordinary callers to the end and excluded it below.)
    'ConvertClut(cBGRA*,int,void*,int,int,int)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 00224610 '
         'size 0x25c, PS2 Renderer Setup.cpp.'),
    'CreateTerrainGridNoClip(sMapGrid*,int,P*,P,R,int)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 0025D890 '
         'size 0x330, PS2 Render Terrain.cpp.'),
    'CreateTerrainGridWithClip(sMapGrid*,int,P*,P,R,int,signed char*,int,int&)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 0025DBC0 '
         'size 0x554, PS2 Render Terrain.cpp.'),
    'CreateVertexNoTransform(sMapGrid*,cVertex*,int,int,int)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 0025E120 '
         'size 0xd8, PS2 Render Terrain.cpp.'),
    'GetDirectionFromSunInModelSpace(float (*)[4])':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 00223BC0 '
         'size 0x10, PS2 Lighting.cpp.'),
    'HackConvertToSCE(float (&)[4],const Vector&)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 00226DF0 '
         'size 0x24, PS2 Renderer Setup.cpp.'),
    'HackConvertToSCE(float (&)[4][4],const Matrix&)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 00226D70 '
         'size 0x74, PS2 Renderer Setup.cpp.'),
    'RenderClippedGridPolys(sMapGrid*,int,int,signed char*,int)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 0025E200 '
         'size 0x2dc, PS2 Render Terrain.cpp.'),
    'SetGridEdges(cTerrain2*)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 0025D500 '
         'size 0x18c, PS2 Render Terrain.cpp.'),
    'SetMip4Accelerator(cTerrain2*)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 0025D690 '
         'size 0x1fc, PS2 Render Terrain.cpp.'),
    'UploadPointLights()':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 00223860 '
         'size 0xe8, PS2 Lighting.cpp.'),
    'cRenderCache::cRenderCache()':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL, and this RESOLVES THE UNKNOWN t939 LEFT OPEN. t939 could not '
         'attribute its three callers because they are not .text rows: all three - 0x0038D10C, '
         '0x0038D128, 0x0038D144 - lie inside __sinit_PS2 Rendering.cpp in the .init section, the '
         'static initializer of a PS2-prefixed compiland. So it is internal after all and is no '
         'longer UNKNOWN. ps2 00207480 size 0x28, PS2 Rendering.cpp.'),
    'sPS2Light::sPS2Light()':
        ('PS2-ONLY',
         't966 NO PC BODY. Stronger than the call-graph test: ZERO jal callers AND ZERO data-word '
         'references anywhere in the loaded image - it is not reachable at all. A constructor for '
         'a PS2-only light record. ps2 00223BD0 size 0x14, PS2 Lighting.cpp.'),
    'sPS2LightCalcCache::CacheLightRenderData(cRenderGroup&,float (&)[4][4],float (&)[4])':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 00223950 '
         'size 0x270, PS2 Lighting.cpp.'),
    'sPS2LightRange::Set(const sLightRange&)':
        ('PS2-ONLY',
         't966 NO PC BODY, and this one needed MORE than the call-graph test because three of its '
         'callers ARE rowed on PC - cPointLight, cDirectionalLight and cSpotLight SetLightInfo. '
         'The empty-union test settles it: the PC twins 0x004bee30, 0x004bef60 and 0x004befe0 make '
         'three calls each and EVERY callee is already rowed, so there is no out-of-line body for '
         'any of them to call. ps2 00223540 size 0x1c, PS2 Lighting.cpp.'),
    'sPS2OverlayData::InitialiseData()':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 00260D20 '
         'size 0x1b8, PS2 Overlay Renderer.cpp.'),
    'sRotTransCache::UploadToVURegs()':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 00206860 '
         'size 0x94, PS2 Rendering.cpp.'),
    'sTerrClipPolySrc::CompleteVertex()':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 0025F070 '
         'size 0x54, PS2 Render Terrain.cpp.'),
    'sTerrClipPolySrc::LinearInterpolate(sTerrClipPolySrc&,sTerrClipPolySrc&,float)':
        ('PS2-ONLY',
         't966 PS2 RENDERER INTERNAL. Every jal caller image-wide lives in a PS2-prefixed '
         'compiland, and not one of those callers is rowed on PC, so nothing in the PC image '
         'corresponds to code that could reach it. The PC renderer is DirectX 8 and imports no '
         'Sony runtime (t815: 162 imports across 9 DLLs, no C-runtime DLL). Scan controlled the '
         'same tick: cLight::CreateLight 4 outside callers, cRenderGroup::GetNumIndices 3, '
         'cModel::Read 9, so the scan does find ordinary callers when they exist. ps2 0025EFA0 '
         'size 0xc4, PS2 Render Terrain.cpp.'),
    # t965 round 2 -- four more, from BUCKET B and from the recovered is_work screen.
    'cBergAIObject::~cBergAIObject()':
        ('0x00459950',
         't941-era exclusion recorded on the vtable row: slot 0 of BOTH cBergAIObject tables is '
         '0x004534e0, the byte-DONE cObject scalar deleting destructor, so the derived destructor '
         'was never emitted and has no separate PC body. Hub row 0x00459950.'),
    'cLoadingScreensManager::GetCurrentTimeInSeconds()':
        ('0x00434150',
         't941 THREE-WAY ICF fold. The oracle has three GetCurrentTimeInSeconds methods in three '
         'compilands and all three are 0x7c bytes and byte-identical across all 31 PS2 words; this '
         'row is the surviving PC body. The cPauseMode leg is recorded alongside it. Hub row '
         '0x00434150.'),
    # ======================================================================================
    # t965 -- BACKFILL. 49 symbols that earlier ticks EXCLUDED or recorded as an ICF FOLD,
    # whose verdict lived only in ledger prose and so kept being re-offered as open work.
    # Every one was read out of its hub row by hand and then re-checked mechanically:
    # the name must resolve to exactly ONE oracle .text symbol, and the hub row must spell
    # that name and (where it records one) cite that PS2 address. Keyed on the FULL name,
    # which the lookup tries before the bare name, so an overload cannot be caught by
    # accident. Nothing here is a NEW judgement -- the tick that made each one is named.
    # ======================================================================================
    'FindPowerOfTwo(int)':
        ('0x004f9490',
         't912 five-body exclusion; empty union of unrowed callees across every rowed twin. Hub '
         'row 0x004f9490. ps2 00261760, scShape.cpp.'),
    'GetNextCell(float,float,float,float,float&,float&)':
        ('0x004f8da0',
         't957 excluded; nothing on PC calls it and the compiland PC run is fully tiled. Hub row '
         '0x004f8da0. ps2 002FFD40, Raytracing.cpp.'),
    'Quaternion::Quaternion(const Vector&,float)':
        ('0x00473250',
         't906 no PC body; single call site is this row twin, and all three unrowed callees '
         'refuted individually. Hub row 0x00473250. ps2 002EFE30, Explosion Manager.cpp.'),
    'SquareRoot(float)':
        ('0x004484b0',
         't916 five-body exclusion; inlined - the single union body is refuted on its own bytes. '
         'Hub row 0x004484b0. ps2 0028ABC0, Lego Racer.cpp.'),
    'Vector::GetLengthSquared() const':
        ('0x004484b0',
         't916 five-body exclusion; inlined - same refuted union body. Hub row 0x004484b0. ps2 '
         '0028ABE0, Lego Racer.cpp.'),
    'Vector::operator +=(const Vector&)':
        ('0x004f9490',
         't912 five-body exclusion; empty union of unrowed callees. Hub row 0x004f9490. ps2 '
         '00262240, scShape.cpp.'),
    'Vector::operator =(const Vector&)':
        ('0x004f9490',
         't912 five-body exclusion; the single union body is called by only one of two callers and '
         'is refuted on its own bytes. Hub row 0x004f9490. ps2 00261F30, scShape.cpp.'),
    'cActorFactory::~cActorFactory()':
        ('0x0047b590',
         'no separate PC body; 0x0047b5d0 is the compiler-emitted atexit helper with an empty dtor '
         'folded in, not a thunk to it. Hub row 0x0047b590. ps2 00344EB0, Actor Factory.cpp.'),
    'cBergAIObject::Recovering()':
        ('0x0045a4e0',
         't873 ICF fold: one PC body serves both cMechAIObject::Recovering and '
         'cBergAIObject::Recovering; identical PS2 sizes 0x2c8, two callers image-wide, one per '
         'dispatcher. Hub row 0x0045a4e0. ps2 0035EE10, Berg AI.cpp.'),
    'cBestTimes::operator =(const cBestTimes&)':
        ('0x004ff9c0',
         't922 inlined; two PS2 call sites whose rowed twins have an EMPTY union of unrowed '
         'callees. Hub row 0x004ff9c0. ps2 002A3D80, Secondaries.cpp.'),
    'cBitmap::GetRequiredMemory(int)':
        ('0x004f54a0',
         't907 no PC body, inlined; both PS2 call sites are inside this row twin and it has no '
         'unrowed callee. Hub row 0x004f54a0. ps2 00210210, Textures.cpp.'),
    'cBitmap::cBitmap()':
        ('0x004bfb50',
         't911 no PC body, inlined at every call site; the union of six bodies over five rowed '
         'twins is refuted member by member. Hub row 0x004bfb50. ps2 0020DED0, Textures.cpp.'),
    'cCarBrickManager::~cCarBrickManager()':
        ('0x0043eb40',
         't913 never emitted on PC; vtable 0x00531460 has exactly ONE .text reference (this ctor) '
         'and slot 0 is not a cCarBrickManager body. Hub row 0x0043eb40. ps2 00283FE0, Lego '
         'Car.cpp.'),
    'cCheckPointObjectInfo::~cCheckPointObjectInfo()':
        ('0x00479030',
         't949 folds onto the bare-ret empty-destructor stub; the array teardown in '
         'cCheckPointSupervisor calls this stub per element. Hub row 0x00479030. ps2 002658F0, '
         'CheckPoint.cpp.'),
    'cCinematicOperator::~cCinematicOperator()':
        ('0x0045c6b0',
         't929 no PC body: everything from 0x0045c6f8 to the class run is padding and dynamic- '
         'initializer thunks. Hub row 0x0045c6b0. ps2 0027A1A0, CinematicOperator.cpp.'),
    'cDirectionalLight::~cDirectionalLight()':
        ('0x004ff9c0',
         't922 no PC body; zero PS2 callers, slot is the shared light-family thunk delegating to '
         'the base destructor. Hub row 0x004ff9c0. ps2 002A1A80, Secondaries.cpp.'),
    'cExplosionList::GetElement()':
        ('0x00473f00',
         't906 excluded; the PS2 build inlines GetElement into the per-Initiate record. Hub row '
         '0x00473f00. ps2 002F04E0, Explosion Manager.cpp.'),
    'cLegoNormalRacer::~cLegoNormalRacer()':
        ('0x004472c0',
         't960 excluded; vtable 0x0053180c has exactly one .text reference and slot 0 holds '
         'cObject::~cObject. Hub row 0x004472c0. ps2 0032CD70, Lego Normal Racer.cpp.'),
    'cLegoRacer::GetForceFeedbackDevice()':
        ('0x004484b0',
         't916 five-body exclusion; inlined - union of unrowed callees over its rowed twins is CRT '
         'only. Hub row 0x004484b0. ps2 00289480, Lego Racer.cpp.'),
    'cLegoRacer::IsControllerStillConnected()':
        ('0x004484b0',
         't916 five-body exclusion; inlined - empty union of unrowed callees. Hub row 0x004484b0. '
         'ps2 0028C300, Lego Racer.cpp.'),
    'cLegoRacer::~cLegoRacer()':
        ('0x004484b0',
         't916 never emitted; vtable 0x005318b0 has one .text reference and slot 0 is cObject '
         'scalar deleting dtor. Hub row 0x004484b0. ps2 0028C3C0, Lego Racer.cpp.'),
    'cLegoRacerFeedback::SetRagePower(float)':
        ('0x004518d0',
         't930 inlined, no PC body; single jal site whose rowed twin has an empty union of unrowed '
         'callees. Hub row 0x004518d0. ps2 00291F20, Minifigs.cpp.'),
    'cLegoSkeleton::~cLegoSkeleton()':
        ('0x0042f3a0',
         't930 excluded; same ten-way family fold hub in slot 0. Hub row 0x0042f3a0. ps2 0028E690, '
         'Minifigs.cpp.'),
    'cLoadingScreensManager::~cLoadingScreensManager()':
        ('0x00479030',
         't941 folds onto the bare-ret empty-destructor stub; one of a family of five manager '
         'dtors of 0x44 with a single jal to operator delete. Hub row 0x00479030. ps2 0036DBD0, '
         'Loading Screens.cpp.'),
    'cPauseMode::GetCurrentTimeInSeconds()':
        ('0x00434150',
         't941 one leg of a three-way ICF fold, named there by exact oracle spelling and address. '
         'Hub row 0x00434150. ps2 002DA580, Pause.cpp.'),
    'cPauseMode::~cPauseMode()':
        ('0x004bb9b0',
         't958 excluded; pure vptr-restorer with zero jal callers and one data-word ref, and the '
         'PC has no vtable for the family. Hub row 0x004bb9b0. ps2 002DA7F0, Pause.cpp.'),
    'cPauseModeController::EndPauseMode()':
        ('0x004bb9b0',
         't958 no PC body in the run; covered by the same missing-vtable mechanism as '
         'cPauseMode::~cPauseMode. Hub row 0x004bb9b0. ps2 002DA7D0, Pause.cpp.'),
    'cPointLight::~cPointLight()':
        ('0x004ffaf0',
         't921 no PC body; teardown is the shared light-family scalar deleting thunk 0x0042a330 '
         'plus the base destructor. Hub row 0x004ffaf0. ps2 002B4210, Race Start.cpp.'),
    'cRandomWrapper::GetNonCriticalRandFloat()':
        ('0x0046d5d0',
         't934 inlined, no PC body; both candidate bodies refuted on their own properties. Hub row '
         '0x0046d5d0. ps2 002F3130, Rain.cpp.'),
    'cScriptActor::~cScriptActor()':
        ('0x0047c060',
         't955 excluded; trivial empty scalar-deleting shape, zero jal callers AND zero data-word '
         'refs, class is non-virtual on PC. Hub row 0x0047c060. ps2 002D6CC0, Scripted Event '
         'List.cpp.'),
    'cStartLights::cStartLights(cStartLightsManager*)':
        ('0x004103c0',
         't919 no PC body, inlined; single PS2 call site whose rowed twin has no unrowed callee. '
         'Hub row 0x004103c0. ps2 002B5220, Race Start.cpp.'),
    'cWalkerSkeleton::~cWalkerSkeleton()':
        ('0x0042f3a0',
         't930 excluded; every table reachable from the class has slot 0 = the ten-way family fold '
         'hub. Hub row 0x0042f3a0. ps2 0028DDC0, Minifigs.cpp.'),
    'cWaterCourse::~cWaterCourse()':
        ('0x00500580',
         't945 no distinct PC body; table 0x00537438 slot 0 is cObject::~cObject and the t899 '
         'reference count decides. Hub row 0x00500580. ps2 00347550, Water Courses.cpp.'),
    'cWeaponIcespikes::ShutDownObject()':
        ('0x00485c90',
         'folds onto the cWeaponOilslick body 0x00485f90, recorded on that row with an icf_fold '
         'key. Hub row 0x00485c90. ps2 00363280, Weapon Icespikes.cpp.'),
    'cWeaponIcespikes::~cWeaponIcespikes()':
        ('0x00485c90',
         't899 six-body exclusion; the class vtable is referenced from .text exactly once, inside '
         'this constructor. Hub row 0x00485c90. ps2 003642C0, Weapon Icespikes.cpp.'),
    'cWeaponOilslick::ActivateWeapon(cLegoRacer*)':
        ('0x00488b00',
         't895 fold; PS2 bodies of the Oilslick and Icespikes overrides are byte-for-byte '
         'identical including the jal target. Hub row 0x00488b00. ps2 00361370, Weapon '
         'Oilslick.cpp.'),
    'cWeaponShockwave::ActivateWeapon(cLegoRacer*)':
        ('0x0048e020',
         't895 fold; Nemesis/Shockwave/Stealth PS2 bodies are 8 bytes and byte-for-byte identical. '
         'Hub row 0x0048e020. ps2 002E5F20, Weapon Shockwave.cpp.'),
    'cWeaponSlizer::~cWeaponSlizer()':
        ('0x0048d5c0',
         't899 six-body weapon-destructor exclusion; zero PS2 callers, consistent with that '
         'verdict. Hub row 0x0048d5c0. ps2 002FDA70, Weapon Slizer.cpp.'),
    'cWorldRainManager::Render()':
        ('0x0046ead0',
         't933 ICF fold: the two PS2 twins are both 0x68 and identical across all 26 words, and '
         'the PC body occupies slot 12 of BOTH class tables. Hub row 0x0046ead0. ps2 002F3EA0, '
         'Rain.cpp.'),
    'cWorldRainManager::~cWorldRainManager()':
        ('0x0046d5d0',
         't933 never emitted; slot 0 of table 0x00532a6c is the 55-way generic cObject hub. Hub '
         'row 0x0046d5d0. ps2 002F3FA0, Rain.cpp.'),
    'fmemset(void*,int,int)':
        ('0x004e8d60',
         't878 inlined; the PC body carries rep stos dword then rep stos byte where PS2 calls the '
         'helper. Hub row 0x004e8d60. ps2 00211830, Visualization Objects.cpp.'),
    'sInitWaterCourse::operator =(const sInitWaterCourse&)':
        ('0x00501af0',
         't946 no PC body; its expansion is visible as mov ecx,0x10e + rep movsd after the vptr '
         'store. Hub row 0x00501af0. ps2 003476F0, Water Courses.cpp.'),
    'sInitWaterCourse::sInitWaterCourse()':
        ('0x00501af0',
         't946 no PC body; the PC outlined construction into cWaterCourse ctor 0x005004e0 instead. '
         'Hub row 0x00501af0. ps2 003457E0, Water Courses.cpp.'),
    'sLegoControllerMappings::operator =(const sLegoControllerMappings&)':
        ('0x004ff9c0',
         't922 inlined; four PS2 call sites, same two rowed twins, empty union. Hub row '
         '0x004ff9c0. ps2 002A3E80, Secondaries.cpp.'),
    'scShape::Reset()':
        ('0x004f9490',
         't912 five-body exclusion; empty union across two rowed twins. Hub row 0x004f9490. ps2 '
         '00261840, scShape.cpp.'),
    'vzTrianglePack::Reset(int,unsigned short*,int)':
        ('0x005028d0',
         't884 fold with vzVertexPack::Reset; discriminated by caller multiplicity, bytes occur '
         'exactly once image-wide. Hub row 0x005028d0. ps2 002D49F0, Visualization Objects '
         'Internal.cpp.'),
    'vzTrianglePack::SetBuffer(cPrimitiveBuffer*)':
        ('0x00502a10',
         't880 fold onto the same setter hub; same positional proof. Hub row 0x00502a10. ps2 '
         '002D49E0, Visualization Objects Internal.cpp.'),
    'vzTrianglePack::vzTrianglePack()':
        ('0x005029f0',
         't889 ICF fold of the two pack constructors; PS2 bodies differ in one byte, the jal '
         'target, and both Resets already folded. Hub row 0x005029f0. ps2 002D49A0, Visualization '
         'Objects Internal.cpp.'),
    'vzVertexPack::SetBuffer(cVertexBuffer*)':
        ('0x00502a10',
         't880 fold onto the 40-site setter hub; proven positionally from vizAddMesh call order. '
         'Hub row 0x00502a10. ps2 002D47F0, Visualization Objects Internal.cpp.'),
    # t964. A PS2 VIRTUAL WITH NO PC VTABLE TO REACH IT. Not a platform class -- three of
    # cPrimitiveBuffer's four methods ARE rowed on PC (0x004bdf80, 0x004be020, 0x00502a90) --
    # which is why the argument is made from the missing vtable and not from a filename.
    'cPrimitiveBuffer::Delete':
        ('0x004bdf80',
         't964 NO PC BODY. PS2 side: zero jal callers image-wide and exactly ONE data-word '
         'reference, 0x0039B1D8 -- its own slot in cPrimitiveBuffer::__vt 0x0039B1D0, whose '
         'only non-null entry it is. PC side: none of the three ROWED cPrimitiveBuffer bodies '
         'appears in ANY .rdata/.data slot, so the class has no PC vtable and there is no slot '
         'to dispatch through. Both scans were control-validated in both directions the same '
         'tick. Every gap adjacent to the three PC bodies is pure 0x90 padding. Full argument '
         'on ledger row 0x004bdf80.'),
    # t835. PS2 HARDWARE-LAYER CLASSES, added as three named groups rather than one regex,
    # because a blanket cPS2 sweep is WRONG: the t834 control found cPS2IDXInterface::Decompress
    # ROWED, and that class decompresses a FILE FORMAT rather than driving hardware. It is
    # excluded here. For every class below the control was recomputed at edit time and asserted:
    # ZERO of its oracle symbols are rowed. The mechanism is named per class, per the rule that
    # t750 set when it refused to suppress on absence alone.
    #   GS/VRAM  cPS2Renderer, cPS2VertexBuffer, cPS2PrimitiveBuffer, cPS2Texture, sPS2SrcCol,
    #            PS2MESH  -- Graphics Synthesizer and video RAM; the PC renderer is DirectX 8.
    #   SPU/SIF  cPS2SoundInterface, cPS2SoundEffect, cSif -- Sound Processing Unit and the
    #            EE-to-IOP Sub-system Interface; the PC uses DirectSound.
    #   libpad   cPS2InputPad, cPS2Input -- PS2 controller library; the PC imports DINPUT8.dll.
    'PS2MESH::GetRGroup':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'PS2MESH::~PS2MESH':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Input::GetNextDevice':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Input::Initialise':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Input::Shutdown':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Input::SwitchAllForceFeedback':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Input::Update':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Input::~cPS2Input':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::ApplyConstantForce':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::ApplyJolt':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::GetAxesNum':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::GetAxisPosition':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::GetButton':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::IsAForceFeedbackDevice':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::IsButtonDown':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::IsDeviceConnected':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::RemoveAllForces':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::RemoveConstantForce':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::RemoveJolt':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::SwitchForceFeedBack':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2InputPad::UpdateFromHardware':
        ('PS2-ONLY', 'PS2-ONLY. Drives the PS2 controller library; the PC uses DirectInput and imports DINPUT8.dll. Control at t835: zero symbols of this class are rowed.'),
    'cPS2PrimitiveBuffer::Close':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2PrimitiveBuffer::Delete':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2PrimitiveBuffer::GetHardwareBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2PrimitiveBuffer::Open':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2PrimitiveBuffer::Optimise':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2PrimitiveBuffer::SetDirectAccess':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2PrimitiveBuffer::SetModifiable':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2PrimitiveBuffer::~cPS2PrimitiveBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::AreCubeTexturesAvailable':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::BeginParticleRendering':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::BeginRendering':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CalculateMatrices':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ClipOverlay':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateAVIVideoFile':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateBumpMapCoords':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateBumpMapDirections':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateEnvMapCoords':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateLODMapCoords':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateMipMaps':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateNormalMap':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreatePrimitiveBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateRenderSetup':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateTexture':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateVertexBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::CreateViewport':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::DeletePlatformSpecificGeometry':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::DeletePrimitiveBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::DeleteVertexBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::DeleteViewport':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::DisplayBackSurface':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::DoesMapTypeHaveCoordSet':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::DoesMapTypeHaveHigherPriority':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::DoesMapTypeModifyVertices':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::DoesMapTypeUseAlphaChannel':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::EraseBackSurface':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::FilterScreen':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::FinaliseRenderGroup':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::FinishParticleRendering':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::FinishRendering':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GenerateReflectionUVs':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetAdditionalVertexFlags':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetBackBufferAddr':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetCurrentViewPort':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetCustomAlpha':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetFrontBufferAddr':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetGlobalLightDirection':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetMaxTextureSize':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetNumScreenResolutions':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetPerformanceStats':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetPlatformSpecificGeometry':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetProjectedSize':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetScreenResolution':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetShadowBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetTerrainGeometry':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::GetTexture':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::InitTerrainRendering':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::Initialise':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::InitialisePlatformSpecificGeometry':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::IsEffectAvailable':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::OptimiseGeometryBuffers':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessAndRenderGeomNoClip_VtoI':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessAndRenderGeomNoClip_VtoI_PerVertLight':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessAndRenderGeom_VtoI':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessAndRenderGeom_VtoI_PerVertLight':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessAndRenderGeometry':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessAndRenderGeometryNoSetup':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessGeometry':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessGeometryNoClipping':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessGeometryNoClippingPerVertexLight':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessGeometryPerVertexLight':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ProcessPoint':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RemoveMaterialColourOverride':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RemoveTexture':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RemoveTransparencyOverride':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderGeometry':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderGeometryTriStrip':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderLineList':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderOverlay':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderParticle':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderParticleSetup':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderPolygon':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderShadow':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderShadowVolume':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderSpecular':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderTerrain':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderTerrainNewMethod':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderTriangleList':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RenderTriangleWithClipUsingKnowns':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::ResetGraph':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::RestoreFromReflectionUVs':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetBackgroundColour':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetBilinearFilter':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetBlackTransparent':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetCurrentViewport':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetCustomAlpha':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetDitherMatrix':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetFog':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetFogColour':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetFogRange':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetLoadingState':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetMapTypeTransform':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetMaterialColourOverride':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetMirrored':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetNoWorldMatrix':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetOutlining':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetProjectionMatrix':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetRenderPipeline':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetRenderTarget':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetResourcePreAlloc':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetResourceRelease':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetScreenResolution':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetSkyBoxClearsZBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetStencilBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetStencilTestOp':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetStencilWriteOp':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetStencilWrites':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetTextureCoordModifier':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetTextureFactor':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetTransparency':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetTransparencyOverride':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetViewMatrix':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetViewport':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetWorldMatrix':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetZBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetZBufferBias':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetZBufferTestOnly':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetZBufferWriteOnly':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetupLights':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetupParticleRendering':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetupRotTransCache':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SetupTextureRedirection':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::Shutdown':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SkyBoxClearsZBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SunIsVisibleAt':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::SyncDraw':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::TerrRenderTriangleWithClip':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::TransformAndProject':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::TransformAndScale':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::TransformProjectAndScale':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::TransformVector':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::UploadCubeTexture':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::UploadTexture':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Renderer::UploadWhiteTexture':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::AllowReverb':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::GetSoundIndex':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetDirection':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetFadeTimes':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetFlags':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetObjectDistances':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetOffTimes':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetOnTimes':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetPitch':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetPosition':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetPriority':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetVelocity':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::SetVol':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::StartSound':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::StopSound':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::cPS2SoundEffect':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundEffect::~cPS2SoundEffect':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::CdGetVol':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::CdPauseTrack':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::CdPlayTrack':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::CdSetStreamingMusic':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::CdSetVol':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::CdStopTrack':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::CreateSoundSample':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::FlushCache':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::GetQuality':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::GetSoundStatus':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::ListenerAdd':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::ListenerPause':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::ListenerRemove':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::ListenerReverb':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::ListenerVol':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::MasterGetVolume':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::MasterPauseSounds':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::MasterSetReverb':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::MasterSetVolume':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::MasterStopSounds':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::MediaStreamInit':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::MediaStreamSample':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::MediaStreamShutdown':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::SetCacheSizes':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::SetFileRootPath':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::SetQuality':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::SfxAddSound':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::SfxGetSound':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::SfxRemoveAllFromObj':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::SfxRemoveSound':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::StreamingSFXInit':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::StreamingSFXPlay':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::StreamingSFXShutDown':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::StreamingSFXStop':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::StreamingSFXVol':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::UpLoadAllSounds':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::UpdateSoundSystem':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::cPS2SoundInterface':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2SoundInterface::~cPS2SoundInterface':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Texture::UploadBitmap':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2Texture::cPS2Texture':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::AddVertices':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::Close':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::Copy':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::Delete':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetColour':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetColourOffset':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetFlags':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetHardwareBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetNormal':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetNormalOffset':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetNumTextureCoords':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetNumVertices':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetTextureCoord':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetTextureCoordsOffset':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetVector':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetVectorOffset':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetVertexOffset':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::GetVertexSize':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::Open':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::Optimise':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::SetColour':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::SetDirectAccess':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::SetModifiable':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::SetNextVertex':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::SetNormal':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::SetTextureCoord':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::SetVector':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::SetVertex':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::Setup':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cPS2VertexBuffer::~cPS2VertexBuffer':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    'cSif::Float2Int16p16':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cSif::SIFSendChannelControlPacket':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cSif::SIFSendListnerControlPacket':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'cSif::VectorFloat2SpuVectorInt16p16':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Sound Processing Unit and the EE-to-IOP Sub-system Interface; the PC uses DirectSound. Control at t835: zero symbols of this class are rowed.'),
    'sPS2SrcCol::Set':
        ('PS2-ONLY', 'PS2-ONLY. Drives the Graphics Synthesizer and its video RAM; the PC renderer is DirectX 8 and carries no cPS2-prefixed class. Control at t835: zero symbols of this class are rowed.'),
    # t751 -- Builder Common.cpp: TWO DESTRUCTORS THAT WERE NEVER EMITTED ON PC, because the PC
    # destructor is TRIVIAL and the teardown is done by an explicitly called method instead.
    # The mechanism is named and shown, not inferred from absence (t750 refused to suppress on
    # absence alone). FIVE MEASURED FACTS:
    #  (1) Both classes are NON-POLYMORPHIC -- their constructors (0x00460680, 0x00463870, both
    #      byte-DONE) store NO vptr, so no vtable slot can force a destructor to be emitted.
    #  (2) THE TEARDOWN IDIOM IS VISIBLE IN cScrollingMenu::Destroy 0x004612a0 (byte-DONE, banked
    #      t746). At 0x004613d0 it calls cScrollingTextString::ShutDown, then
    #      mov edi,[esi] / test edi,edi / jz / mov ecx,edi / call cMenuItem::ShutDown / push edi,
    #      then calls operator delete at 0x004613e3. THE POINTER IS PUSHED STRAIGHT TO
    #      operator delete WITH NO DESTRUCTOR CALL IN BETWEEN -- which is exactly what `delete p`
    #      compiles to when the destructor is trivial. The same shape appears at 0x004612c8 for
    #      cStaticOverlayManager::Destroy followed by operator delete at 0x004612ed.
    #  (3) NO CALL SITE ANYWHERE IN THE IMAGE targets a destructor for either class, and the ledger
    #      holds no ??_G, no @88@ thunk and no ~ row for either (14 rows across the two classes).
    #  (4) ORDER PRESERVATION LEAVES NO ROOM. PC layout follows PS2 declaration order across all 56
    #      rowed rows of this TU; each destructor's PS2 predecessor AND successor are both rowed and
    #      adjacent on PC, leaving 13 bytes of pure padding (cStaticOverlayManager, between ctor
    #      0x00460680 and Build 0x00460690) and ZERO bytes (cScrollingTextString, between ctor
    #      0x00463870 and Initialise 0x00463880). A 0x44 PS2 function fits in neither.
    #  (5) A FULL-SPAN sweep of 0x00460680..0x00463b19 -- not just rowed-to-rowed gaps -- finds only
    #      two unrowed bodies and NEITHER is a function: 0x004620f5 is a JUMP TABLE (its words are
    #      the addresses 0x00461e55/0x461e5e/0x461e67/0x461e70/0x461e79, zero callers) and
    #      0x00462190 is a 0x15-byte pair of float-constant stores reached only through a thunk.
    # The PS2 destructors are 0x44 each because that toolchain emitted them out of line; the PC
    # build had nothing to emit. NOT a fold: no other class's oracle symbol resolves to these
    # addresses, and there are no such addresses to resolve to.
    'cStaticOverlayManager::~cStaticOverlayManager':
        ('NOT EMITTED', 'PS2 00272990 size 0x44, Builder Common.cpp. Trivial PC destructor, never '
                        'emitted: class is non-polymorphic (ctor 0x00460680 stores no vptr), the '
                        'teardown is the explicitly called cStaticOverlayManager::Destroy 0x00460900 '
                        'followed by operator delete at 0x004612ed inside the byte-DONE '
                        'cScrollingMenu::Destroy, with NO destructor call between, and the '
                        'order-preserved slot between the rowed ctor 0x00460680 and the rowed Build '
                        '0x00460690 is 13 bytes of pure padding. A full-span sweep of the compiland '
                        'finds no candidate body.'),
    'cScrollingTextString::~cScrollingTextString':
        ('NOT EMITTED', 'PS2 00277000 size 0x44, Builder Common.cpp. Same mechanism, and the idiom is '
                        'explicit in the bytes: cScrollingMenu::Destroy calls '
                        'cScrollingTextString::ShutDown at 0x004613d0, then mov edi,[esi] / test / jz '
                        '/ call cMenuItem::ShutDown / push edi, then operator delete at 0x004613e3 -- '
                        'the pointer goes straight to operator delete with NO destructor call, which '
                        'is what delete p emits for a trivial destructor. The order-preserved slot '
                        'between the rowed ctor 0x00463870 and the rowed Initialise 0x00463880 is '
                        'ZERO bytes wide.'),
    # t318 -- one vtable using one body in FIVE DIFFERENT slots (the empty-stub hub).
    'cBonusGameManager::Render':
        ('0x004038d0', 'vtable slot 12 holds the shared bare-ret stub; slots 2/3/10/11 too'),
    # t321 -- SEVERAL vtables using one body at the SAME slot index.
    'cCarCrazeBonusGame::ProcessPickup':
        ('0x004984f0', 'slot 26 in 3 vtables: CarCraze, Adventurers, Mars'),
    'cAdventurersBonusGame::ProcessPickup':
        ('0x004984f0', 'slot 26 in 3 vtables: CarCraze, Adventurers, Mars'),
    'cMarsBonusGame::LoadTextures':
        ('0x004983b0', 'slot 24 in 2 vtables: CarCraze, Mars'),
    # t322 -- two classes whose oracle methods share a NAME and a SIZE (both 0xD0).
    'cGoldenBrick::SwitchVisOnOff':
        ('0x00439b50', 'folded with cBonusVortex::SwitchVisOnOff; row on the cBonusVortex side'),
    # t347 -- scAABBtree.cpp. Class (f): INLINED INTO ITS OWN ATEXIT THUNK (the t333 shape).
    # scAABBtree.cpp owns a .bss static `scAABBtree::TriList` (0x18), and its complete PC static-object
    # lifecycle was reconstructed from the TU's own .data literal:
    #   @1057 (PS2 0x00378BA0, 0x15) = "New list of UINT16s." -- FOUND on PC at 0x0054c108, and its only
    #   reference is 0x00508db5, inside FUN_00508da0.
    #   0x00508da0 (0x56)  INIT      : capacity 500, allocates the buffer into the global 0x006fdfdc with
    #                                  that literal as the allocation tag, seeds the cursor globals.
    #   0x00508e00 (0xc)   REGISTRAR : atexit(0x00508e10).
    #   0x00508e10 (0x31)  TEARDOWN  : run-once guard byte at 0x006fdff4, then frees EXACTLY the global
    #                                  0x006fdfdc that the init allocated, via the memory manager
    #                                  (0x004a3ed0 then 0x004a4150). Ends `c3` at 0x00508e40.
    # THE TEARDOWN TAKES NO `this` AND CALLS NO DESTRUCTOR -- it frees the member buffer directly, which
    # is what "the destructor was inlined into the thunk" looks like. So scList16::~scList16 has no
    # distinct PC body.
    # LIMIT, stated honestly: this shows the ONE place a scList16 is destroyed on PC inlines it; it is
    # not an exhaustive proof that no other scList16 dtor body exists anywhere.
    'scList16::~scList16':
        ('0x00508e10', 'inlined into its own atexit teardown thunk, which frees the static '
                       'scAABBtree::TriList buffer directly with no this and no dtor call; the init '
                       'side is 0x00508da0 and the atexit registrar 0x00508e00'),
    # t345 -- main.cpp. NOT EMITTED: a PS2 stack-bootstrap helper with no Win32 analogue.
    # PS2 0x002079D0 is 0xc = THREE MIPS instructions, with an 8-byte .sbss companion `OldSP` -- the
    # shape of a save-old-SP-and-switch routine. A Win32 process cannot relocate its own stack pointer
    # that way: the OS and the CRT own the stack. POSITIVE CHECK rather than mere absence: the PC entry
    # point WinMain 0x004c3040 was fully decompiled in t345 and contains NO stack-pointer manipulation
    # and no call to any such helper. (LIMIT: PS2-side callers could not be enumerated to prove main()
    # is its only caller -- Ghidra answers references_to on that PS2 address with `Entry Point
    # EXTERNAL`, the MIPS xref limitation also hit in t339.)
    # NOTE main.cpp's OTHER name, `main`, IS rowed -- at 0x004c3040, whose PC form is
    # WinMain(HINSTANCE,HINSTANCE,LPSTR,int). Platform counterparts, not a fold; see that row.
    # t383 -- the direct analogue of SetStackPointer below: PS2 hardware-map arithmetic with no PC
    # meaning. The PS2 body compares the stack pointer against 0x60000000 / 0x71000001 and returns
    # either the constant 10000 or sp - 0x70000000 -- 0x70000000 is the EE SCRATCHPAD base, which has
    # no PC counterpart. A jal-encoding sweep (0x00202960 >> 2 = 0x0080A58 => bytes 58 0a 08 0c) found
    # exactly TWO callers, 0x002028a4 and 0x00202918, and BOTH are inside cFile::OpenFileForAppending.
    # That function is rowed and BYTE-DONE on PC at 0x004a47b0, where it is a 0x2a-byte thin wrapper
    # (call OpenFileForAll; if it fails return 0; else seek to end; return 1) versus PS2's 0xC8 -- it
    # contains no such call and no stack/scratchpad juggling. The whole code path is absent from PC.
    'GetFreeStackSpace':
        ('PS2-ONLY', 'EE scratchpad arithmetic (sp vs 0x70000000); its only two callers are both '
                     'inside cFile::OpenFileForAppending, whose byte-DONE PC form 0x004a47b0 is a '
                     '0x2a-byte wrapper with no such call and no scratchpad path'),
    'SetStackPointer':
        ('NOT-EMITTED', 'PS2 stack bootstrap (0xc, three MIPS instructions, with the OldSP .sbss '
                        'static); Win32 CRT owns the stack and the PC entry WinMain 0x004c3040 does no '
                        'stack-pointer manipulation at all'),
    # t344 -- Debug font.cpp. NOT EMITTED: the whole TU is PS2 GS hardware code with no PC counterpart.
    # These are FREE functions (ScrnMessage__FPCc, RenderCharacter__Fcii), so there is no vtable/vptr
    # route; existence had to be settled directly, and it was settled on the DATA, not on a code hole:
    #   (1) FontData (PS2 .data 0x00386EF0, 0x252) is the glyph bitmap table -- 16-bit rows, the first
    #       glyph being the letter A: c0 03 20 04 10 08 10 08 f0 0f 10 08 10 08 00 00. A hex search of
    #       the ENTIRE PC binary for that needle, and for a shorter 8-byte prefix, returns NOTHING.
    #       The search instrument was validated with a NEGATIVE CONTROL first (searching the known
    #       cWorld vtable bytes 30 a3 42 00 10 30 4a 00 d0 38 40 00 correctly returned 0x00530534),
    #       so "no matches" is a measured absence rather than a broken query.
    #   (2) NECESSITY, not just absence: RenderCharacter's entire job is blitting FontData glyphs. No
    #       glyph data in the image means no debug font in the image.
    #   (3) The TU's statics are PS2-only Graphics Synthesizer state -- gifPkt$1736 (a GIF packet),
    #       basePtr$1737 (0x200) and Texture$1722 (0x100). GIF is PS2 hardware; the PC build is DX8.
    #   (4) Zero references anywhere in src/, include/ or the ledger.
    # Position was checked and is uninformative either way: the bracketing compilands land far apart on
    # PC (Collision SFX Holder.cpp at 0x0043ca00, Sea.cpp at 0x004fde10), so PC link order differs.
    # NOTE the compiland's third source function, OffsetForPosition__Fii, has NO .text entry even on
    # PS2 (address-less symbol list = inlined there), so it never appears in this audit.
    'ScrnMessage':
        ('NOT-EMITTED', 'Debug font.cpp is PS2 GS-only; its FontData glyph blob is absent from the PC '
                        'binary (validated hex search), and the TU statics are GIF-packet state'),
    'RenderCharacter':
        ('NOT-EMITTED', 'draws FontData glyphs, and FontData is not present anywhere in the PC binary; '
                        'PS2 GIF/GS code with no DX8 counterpart'),
    # t339 -- Race Control.cpp. Same class (c) shape: cRaceManager:: and cBattleManager:: both declare
    # CheckHumanRacersForButtonPress(int) and BOTH are PS2 size 0xB8 (0x002B2ED0 / 0x002DB240).
    # On PC they ICF-folded into ONE body at 0x00406810, already rowed on the cBattleManager side.
    # PROVEN AT THE CALL SITE, not by caller count: references_to 0x00406810 gives exactly two callers,
    # 0x00406678 (battle cluster) and 0x0040c2ac (Race Control cluster). At 0x0040c2ac the `this` is EBP,
    # and the SAME unmodified EBP is `this` for two ledger-rowed cRaceManager methods 5 and 21
    # instructions away -- 0x0040e640 AdjustDynamicCatchup and 0x0040e490 AdjustDynamicDifficulty --
    # so EBP is a cRaceManager*. The call passes one int (`push -1`) and its result is consumed as a
    # bool (`test eax,eax`), matching the 0x6f body that ends `ret 4`.
    # t340 -- Battle Control.cpp. Fold class (b): ONE body, FOUR vtables, all at SLOT 4.
    # The PS2 oracle gives the source shape directly: 0x002DA930 is the word 0x08085888 = `j 0x00216220`
    # followed by `nop`, and 0x00216220 is cObject::InitialiseObject. A TAIL CALL, not an empty stub --
    # so the source is the one-line base-forwarding override `{ cObject::InitialiseObject(); }`, which on
    # PC compiles to a single 5-byte `jmp 0x004a2f10`. That body already exists, byte-DONE WITH A GOLDEN,
    # rowed as cFoyerManager::InitialiseObject at 0x0043a3c0 (pc_size 0x5) -- identical source shape means
    # identical bytes, so ICF merged them. cBattleManager's vtable 0x0052f444 (anchored by THREE rowed
    # slots: 0 = ??_G 0x00406080, 6 = UpdateObject 0x004060b0, 20 = GetObjectSize 0x00406070) holds
    # 0x0043a3c0 at slot 4. references_to(0x0043a3c0) returns FOUR vtable slots -- 0x0052f454
    # (cBattleManager), 0x00530e64 (cFoyerManager), 0x0052f4d0 and 0x005342cc -- all base+0x10.
    # NOTE the OTHER unrowed name in this compiland was NOT suppressed: the ctor 0x00406040 is a real PC
    # body and got a real row (IDENTIFIED, eObjType-byval floor). Suppress only what has no body.
    'cBattleManager::InitialiseObject':
        ('0x0043a3c0', 'one-line `{ cObject::InitialiseObject(); }` override; PS2 0x002DA930 is a tail '
                       'call to cObject::InitialiseObject, and the 5-byte jmp ICF-folded onto the body '
                       'rowed byte-DONE as cFoyerManager::InitialiseObject. Four vtables share it at '
                       'slot 4; no distinct PC body'),
    'cRaceManager::CheckHumanRacersForButtonPress':
        ('0x00406810', 'ICF-folded with cBattleManager::CheckHumanRacersForButtonPress (both PS2 0xB8); '
                       'rowed on the cBattleManager side in src/battle/BattleControl.cpp. Call site '
                       '0x0040c2ac passes a cRaceManager* this, proven by the shared EBP'),
    # t319 -- the secondary vtable slot holds the BODY directly, so no thunk exists on PC.
    'cBonusPickup::@88@PreventCollisionImpulse':
        ('PS2-ONLY', 'secondary vtable 0x00534490 slot 13 holds 0x00496160 directly, no adjustor'),
    # t506 -- Lego Wheel.cpp. THREE MORE OF THE SAME t319 SHAPE, and PreventCollisionImpulse lands on
    # SLOT 13 for the third time (cBonusPickup t319, cGoldenBrick t504, cLegoWheel here).
    # THE CTOR SHOWS cLegoWheel IS A THREE-BASE MI CLASS: the rowed
    # cLegoWheel::cLegoWheel(sInitWheel*) 0x0044b2f0 pc_size 0x53 stores 0x531a88 at this+0,
    # 0x531a38 at this+0x58, and 0x531a34 at this+0x18c.
    # ⭐ THE @N@ PREFIX IS A DECIMAL BYTE OFFSET, NOT HEX: 0x58 = 88 = @88@, and 0x18c = 396 = @396@.
    # The two thunk prefixes the oracle uses for this class are exactly its two non-primary base
    # offsets. The third base's vtable is a SINGLE SLOT: 0x00531a34 holds 0x0044ca40, the rowed
    # @396@ dtor thunk, and 0x00531a38 is already the secondary vtable's slot 0.
    # EACH OF THE THREE ENTRIES BELOW WAS MEASURED THE SAME WAY: references_to on the method returns
    # EXACTLY ONE hit, a DATA reference from a slot of the secondary vtable 0x00531a38, so nothing
    # but that slot reaches the body and no adjustor thunk exists anywhere in the image.
    # THREE DIFFERENT REASONS A BODY CAN SIT IN A SECONDARY SLOT WITHOUT A THUNK, all read here:
    #   (a) the body never touches ECX at all, so it is adjustment-invariant  -- PreventCollisionImpulse
    #   (b) the body is compiled against the SECONDARY base, every displacement pre-shifted by -0x58,
    #       whose fingerprint is a NEGATIVE this-displacement -- StoreSpecialContact does
    #       MOV EDI,ECX then MOV EBP,[EDI-0x18], i.e. object offset 0x58-0x18 = 0x40
    #   (c) the body un-adjusts explicitly with LEA reg,[ecx-0x58] -- the t503 cGoldenBrick case,
    #       NOT used by any of the three here
    'cLegoWheel::@88@PreventCollisionImpulse':
        ('PS2-ONLY', 'Lego Wheel.cpp, oracle PS2 00354700 size 0x8. Secondary vtable 0x00531a38 '
                     'SLOT 13 (@0x00531a6c) holds 0x0044c040 directly, no adjustor; that body is '
                     'rowed byte-DONE as cLegoWheel::PreventCollisionImpulse(cCollisionInfo*) '
                     'pc_size 0xf. Mechanism (a): the whole body is MOV EAX,[ESP+4] / MOV word ptr '
                     '[EAX+0x48],0x20 / XOR EAX,EAX / RET 4 -- it reads only its stack argument and '
                     'NEVER TOUCHES ECX, so it needs no this-adjustment'),
    'cLegoWheel::@88@StoreSpecialContact':
        ('PS2-ONLY', 'Lego Wheel.cpp, oracle PS2 003546F0 size 0x8. Secondary vtable 0x00531a38 '
                     'SLOT 14 (@0x00531a70) holds 0x0044bf50 directly, no adjustor; that body is '
                     'rowed as cLegoWheel::StoreSpecialContact(cCollisionInfo*) pc_size 0xea. '
                     'Mechanism (b): MOV EDI,ECX then MOV EBP,[EDI-0x18], a NEGATIVE '
                     'this-displacement, which only makes sense if this already points at the '
                     'secondary base -- 0x58 - 0x18 = object offset 0x40'),
    'cLegoWheel::@88@CollisionEffectCallBack':
        ('PS2-ONLY', 'Lego Wheel.cpp, oracle PS2 00354730 size 0x8. Secondary vtable 0x00531a38 '
                     'SLOT 4 (@0x00531a48) holds 0x0044c630 directly, no adjustor; that body is '
                     'rowed byte-DONE as cLegoWheel::CollisionEffectCallBack(cCollisionInfo*) '
                     'pc_size 0x11f. Mechanism (b) as above: MOV EDI,ECX then MOV EAX,[EDI+0x1e0], '
                     'i.e. object offset 0x58+0x1e0 = 0x238 reached through the secondary base'),
    # t327 -- two PARALLEL five-way folds, primary ??_G and secondary @88@ thunk.
    'cAwardDisplay::~cAwardDisplay':
        ('0x004391c0', 'five-way ??_G hub; real dtor folds to cGeneralStatic::~cGeneralStatic 0x004a3db0'),
    '@88@__dt__13cAwardDisplayFv':
        ('0x004bcd80', 'five-way @88@ dtor-thunk hub, parallel to the 0x004391c0 set'),
    # t504 -- cGoldenBrick IS ONE OF THOSE SAME FIVE, so the three entries below add NAMES to an
    # already-measured set and do NOT make it a six-way. MEASURED, not assumed: references_to
    # 0x004391c0 returns five vtable slot-0 DATA refs (0x00530b30, 0x00530c00, 0x00530f3c,
    # 0x005352ec, 0x0053617c) plus the JMP from 0x004bcd83; references_to 0x004bcd80 returns five
    # DATA refs (0x00530b28, 0x00530bf8, 0x00530f34, 0x005352e4, 0x00536174). Each secondary
    # address is EXACTLY 8 BYTES BELOW its primary twin in all five cases, which is what makes the
    # two sets provably parallel and the same five classes. cGoldenBrick supplies the middle pair:
    # its ctor 0x0043b4e0 stores 0x530f3c at this+0 and 0x530eec at this+0x58, so 0x00530f3c is its
    # primary vtable (slot 0 = 0x004391c0) and 0x00530f34 is slot 18 of its secondary vtable
    # 0x00530eec, since (0x00530f34 - 0x00530eec)/4 = 18.
    # SELF-VERIFYING per the standing test -- a thunk in vtable V is V's dtor thunk IFF the ??_G it
    # jumps to restores V at +0x58: 0x004bcd80 is 83 e9 58 = SUB ECX,0x58 then JMP 0x004391c0,
    # which is exactly slot 0 of cGoldenBrick's primary vtable.
    'cGoldenBrick::~cGoldenBrick':
        ('0x004391c0', 'Golden Brick.cpp entry 13, oracle __dt__12cGoldenBrickFv PS2 00352690 size '
                       '0x6c. NO PC BODY. Same five-way ??_G hub as cAwardDisplay above, reached '
                       'from cGoldenBrick vtable 0x00530f3c SLOT 0. Reading that 0x1e body (rowed '
                       'byte-DONE as cBonusVortex::~cBonusVortex [??_G], another member of the same '
                       'five) shows it CALLs 0x004a3db0, rowed byte-DONE as '
                       'cGeneralStatic::~cGeneralStatic pc_size 0x30 -- the BASE destructor, not a '
                       'cGoldenBrick one. The base is confirmed independently by the constructor '
                       '0x0043b4e0, which chains to 0x004a3cd0 = cGeneralStatic::cGeneralStatic. '
                       'This is INHERITANCE and not an ICF fold of a derived dtor: a '
                       'class-specific ??_G must CALL a class-specific real destructor, a different '
                       'reloc target, so the bodies could not be byte-identical (the t494 '
                       'argument). WARNING -- kept beside its cAwardDisplay precedent rather than '
                       'in CODEGEN_FOLDED_THUNK so the two parallel five-way sets stay together in '
                       'one place; both tables are consumed identically at the bare-name lookup'),
    '@88@__dt__12cGoldenBrickFv':
        ('0x004bcd80', 'Golden Brick.cpp entry 16, PS2 00352750 size 0x8. Same five-way @88@ '
                       'dtor-thunk hub as cAwardDisplay above, held at cGoldenBrick secondary '
                       'vtable 0x00530eec SLOT 18 (@0x00530f34). No distinct PC body'),
    # t504 -- entry 17 is the EXACT t319 cBonusPickup shape, down to the slot number.
    'cGoldenBrick::@88@PreventCollisionImpulse':
        ('PS2-ONLY', 'Golden Brick.cpp entry 17, PS2 00352760 size 0x8. Secondary vtable 0x00530eec '
                     'SLOT 13 (@0x00530f20, since (0x00530f20-0x00530eec)/4 = 13) holds 0x0043c100 '
                     'DIRECTLY, with no adjustor in between -- the same arrangement t319 recorded '
                     'for cBonusPickup at the same slot 13. MSVC put the this-adjustment INSIDE the '
                     'method instead of emitting a separate thunk, which is why the body at '
                     '0x0043c100 (rowed t504-1 as cGoldenBrick::PreventCollisionImpulse, pc_size '
                     '0x37) opens with LEA ESI,[ECX-0x58] and ADD ECX,-0x58. Confirmed by fan-out: '
                     'references_to(0x0043c100) returns exactly ONE hit, the vtable slot, so '
                     'nothing else reaches it and no thunk exists. The @88@ name therefore has NO '
                     'PC ADDRESS OF ITS OWN'),
    # t327 -- PS2 size 0x8 says STUB on both platforms; cSandyBonusGame overrides neither.
    # This pair had been listed as "still unrowed in the Sandy set" for many ticks and was the reason
    # the t305 "cSandyBonusGame 22/22 CLOSED" claim did not actually verify.
    # t380 -- the SAME one-arg ret-4 hub, reached from a different class. cApplication __vt 0x00534a2c
    # slot 34 (= base + 0x88) reads 0x00403930; the adjacent slot 35 reads the two-arg ret-8 hub
    # 0x004038e0, giving a second agreeing anchor. Independently corroborated by the byte-DONE MyPrintf
    # row 0x004ab3b0, whose call goes through vtable+0x88, and 0x88/4 = 34. PS2 twin 0x002024E0 is
    # size 0x8 = jr ra + nop, an EMPTY body -- empty on both platforms.
    'cApplication::DisplayStringToWindow':
        ('0x00403930', 'cApplication vtable 0x00534a2c slot 34 holds the shared one-arg ret-4 stub'),
    # t393 -- Demo Mode.cpp. TWO trivial cObject overrides that fold onto FORWARDING THUNKS shared with
    # other classes. cDemoManager __vt is 0x0052f4c0, pinned by two rowed anchors at their expected
    # cObject slots (slot 0 = 0x00406b00 the rowed ??_G, slot 6 = 0x00406b30 the rowed UpdateObject),
    # and the oracle .vtables size 0x58 = 2 header words + 20 slots matches the PC table's 20 entries.
    # Slot 4 holds 0x0043a3c0 and slot 7 holds 0x004ba270. NEITHER is a hub and neither is a body: both
    # are FIVE-BYTE JMP THUNKS to the cObject base implementations -- 0x0043a3c0 is jmp 0x004A2F10 and
    # 0x004ba270 is jmp 0x004A2FE0 -- ICF-folded with the identically-shaped thunks of other classes,
    # which is why the ledger names them cFoyerManager::InitialiseObject and cSpinner::ShutDownObject.
    # The PS2 side agrees that both are trivial: 0x00350F30 decodes as j 0x00216220 + nop and 0x00350F40
    # as j 0x00216380 + nop, i.e. folds there too.
    # The recorded fold target is the VTABLE SLOT VALUE, not the base implementation, because that is
    # what cDemoManager's virtual actually resolves to at runtime.
    'cDemoManager::InitialiseObject':
        ('0x0043a3c0', 'cDemoManager vtable 0x0052f4c0 slot 4 holds a 5-byte jmp thunk to '
                       'cObject::InitialiseObject 0x004A2F10, ICF-folded with cFoyerManager'),
    'cDemoManager::ShutDownObject':
        ('0x004ba270', 'cDemoManager vtable 0x0052f4c0 slot 7 holds a 5-byte jmp thunk to '
                       'cObject::ShutDownObject 0x004A2FE0, ICF-folded with cSpinner'),
    'cSandyBonusGame::ProcessPickup':
        ('0x00403930', 'Sandy vtable 0x00534780 slot 26 holds the shared one-arg ret-4 stub'),
    'cSandyBonusGame::StaticCollision':
        ('0x00403930', 'Sandy vtable slot 28 holds the same shared one-arg ret-4 stub'),
    # t328 -- a FIFTH non-work class: NOT EMITTED. Not a fold; the PC build has no such function.
    # The three PS2-size-0x8 ones are empty stubs the PC inlines (StoryControl.h already recorded that
    # for cCarUpgradeAwards::Reset). cStoryManager is a non-polymorphic singleton whose dtor is never
    # called, so it was never emitted.
    # t354 -- Font.cpp. NOT EMITTED, proven POSITIVELY at the destruction site (the t334 shape, but with
    # the field HANDLED rather than skipped -- see the correction note below).
    #   (1) NON-POLYMORPHIC: the ctor 0x0042ce60 is byte-DONE and writes no vptr, and LR2.MAP lists no
    #       cLegoFontManager::__vt, so there is no ??_G and a dtor is emitted only if explicitly called.
    #   (2) EXACTLY ONE CONSTRUCTION SITE: references_to(0x0042ce60) returns the single call 0x00407342
    #       inside cGameManager::InitialiseObject -- `push 0x20; call operator new; mov ecx,eax;
    #       call <ctor>; mov [EBX+0xcc],EAX`. The object is 0x20 bytes at cGameManager+0xcc.
    #   (3) EXACTLY ONE DESTRUCTION SITE, AND IT CALLS NO DESTRUCTOR: references_to(ShutDown 0x0042ce80)
    #       returns the single call 0x00408240, inside cGameManager::ShutDownObject, and the sequence
    #       there is: `mov ecx,[esi+0xcc]` / null-check / `call 0x0042ce80` (cLegoFontManager::ShutDown,
    #       which frees every loaded font) / `mov edi,[esi+0xcc]` / null-check / `mov ecx,edi;
    #       call 0x00479030` / `push edi; call 0x004a41b0` (operator delete).
    #       0x00479030 IS A ONE-BYTE FUNCTION -- pc_size 0x1, a bare `ret`, rowed as cMenuItem::ShutDown
    #       and reused engine-wide as an empty stub -- so it destroys nothing. The teardown is therefore
    #       ShutDown() then a no-op then operator delete, WITH NO DESTRUCTOR CALL: exactly the t334 tell
    #       `bare push/call operator delete = no destructor call at all`.
    # ⚠ CORRECTION TO THE t353 NOTE ON ROW 0x0042ce60: that tick hypothesised cGameManager::ShutDownObject
    # SKIPS +0xcc, based on reading only the function's opening (+0xd8, +0x9bdc, +0xd4, +0x110). THE FIELD
    # IS NOT SKIPPED -- it is handled at 0x00408236, near the END of the 0x35e body. The t353 conclusion
    # would have been RIGHT for a WRONG REASON, which is why banking on a partial read was refused.
    'cLegoFontManager::~cLegoFontManager':
        ('NOT-EMITTED', 'non-polymorphic, one construction site (cGameManager+0xcc) and one destruction '
                        'site which calls ShutDown() then a one-byte empty stub then operator delete, '
                        'with NO destructor call'),
    # t353 -- Font.cpp. PS2 0x0035DBD0 is 0x8 and the two words are 0x03e00008 = `jr ra` followed by
    # 0x00000000 = `nop`. That is a GENUINELY EMPTY body -- not a tail call (`j`) and not a constant
    # return (`li v0,K`) -- so it satisfies the corrected rule: PS2 0x8 means EMPTY only when the
    # function returns void AND has no callee. An empty non-virtual method is inlined at every PC call
    # site and never emitted, exactly like cStoryManager::Initialise and cCarUpgradeAwards::Reset below.
    # Corroborated positionally: the PC cluster is ctor 0x0042ce60 (ends 0x0042ce72) then ShutDown
    # 0x0042ce80, a 14-byte gap that is alignment padding with no room for a body.
    'cLegoFontManager::Initialise':
        ('NOT-EMITTED', 'PS2 0x8 decodes to `jr ra` + `nop`, a genuinely empty stub; inlined on PC, and '
                        'the 14-byte PC gap between the rowed ctor and ShutDown is padding only'),
    'cCarUpgradeAwards::Reset':
        ('NOT-EMITTED', 'PS2 0x8 empty stub, inlined on PC; StoryControl.h already annotated it so'),
    'cStoryManager::Initialise':
        ('NOT-EMITTED', 'PS2 0x8 empty stub, inlined on PC'),
    'cStoryManager::ShutDown':
        ('NOT-EMITTED', 'PS2 0x8 empty stub, inlined on PC'),
    # t586 -- Rigid Physics.cpp. The destructor of an ABSTRACT ROOT class that no derived table inherits.
    'cAtomPhysics::~cAtomPhysics':
        ('INLINED', 'PS2 00214500 size 0x4c, Rigid Physics.cpp. THREE MEASURED FACTS CLOSE THIS, and none '
                    'of them is a vtable slot, because the vtable route is genuinely unavailable here. '
                    'FIRST, cAtomPhysics is ABSTRACT and has NO PC table at all: t579 scanned every '
                    'candidate table holding its rowed GetSurfacePropsAtPos and found dozens, every one '
                    'installed by a DERIVED class ctor and none by cAtomPhysics own. '
                    'SECOND, an aligned-dword scan of the whole PS2 image finds this function in EXACTLY '
                    'ONE vtable -- 0x0039ad60, slot 20 of cAtomPhysics::__vt itself. NO derived table '
                    'inherits it; every concrete class supplies its own @88@ dtor thunk in that slot '
                    '(cLegoBrickObject 0x00403fa0 and cLegoWheel are both confirmed). So there is no PC '
                    'slot anywhere that could hold it, and it also has ZERO direct jal callers. '
                    'THIRD, the body is trivial: lui/addiu build cAtomPhysics::__vt 0x0039ad10, sw v1, '
                    '88(s0) stores it at this+0x58 -- the very offset the @88@ thunks subtract with '
                    '83 e9 58 -- then the conditional operator delete 0x002006a0. NO base dtor call (it '
                    'is the root of the physics hierarchy) and NO member cleanup. '
                    'A trivial destructor of an abstract root, reachable only through a slot the PC does '
                    'not have, is emitted nowhere; MSVC folds whatever remains into each derived dtor. '
                    'No distinct PC body'),
    # t594 -- Camera.cpp. THE SECOND INSTANCE OF THE t586 ABSTRACT-ROOT-DTOR SHAPE, and it closes the TU.
    'cMobilePhysics::~cMobilePhysics':
        ('INLINED', 'PS2 00207f60 size 0x60, Camera.cpp. Same three measured facts that closed '
                    'cAtomPhysics::~cAtomPhysics at t586. FIRST, cMobilePhysics is ABSTRACT and has NO PC '
                    'table: t579 scanned every candidate table holding its rowed GetPosition 0x0042f2b0 '
                    'and found dozens, every one installed by a DERIVED class ctor and none by '
                    'cMobilePhysics own. SECOND, an aligned-dword scan of the whole PS2 image finds this '
                    'function in EXACTLY ONE vtable -- 0x0039ab30, which is slot 20 of '
                    'cMobilePhysics::__vt 0x0039AAE0 itself. No derived table inherits it; every concrete '
                    'class supplies its own @88@ dtor thunk in that slot. It also has ZERO direct jal '
                    'callers. THIRD, the body is pure ABI bookkeeping: it stores cMobilePhysics::__vt '
                    '0x0039aae0 at this+0x58, then stores the BASE cAtomPhysics::__vt 0x0039ad10 over it '
                    'at the same offset, then the conditional operator delete. No member destruction. '
                    'The second store also confirms cAtomPhysics as the DIRECT base of cMobilePhysics, '
                    'and this+0x58 is the physics sub-object offset the @88@ thunks subtract with '
                    '83 e9 58. A trivial destructor of an abstract class, reachable only through a slot '
                    'the PC does not have, is emitted nowhere. No distinct PC body'),
    # t1051 -- THIS ENTRY CAME BACK AS RESIDUE WITHOUT ANYONE TOUCHING IT, AND THE ENTRY WAS NOT THE
    # PROBLEM. t1049 rowed the SIBLING overload Vector::Vector(float,float,float) at 0x00404100. That
    # made the BARE name `Vector::Vector` rowed, so the disposition cascade stopped taking the
    # `not hits` path and fell into the t426 overload-collision branch -- WHICH CONSULTED NEITHER
    # EXCLUSION TABLE. The verdict below was intact and unreadable, and Camera.cpp re-opened as a live
    # TU with 1 residue entry. Fixed in the branch itself (FULL signature only; the bare key is
    # ambiguous by construction there), in this file and in pick_residue.py.
    # ⭐ ROWING ONE OVERLOAD CAN RESURRECT ANOTHER OVERLOAD'S CLOSED VERDICT. If a TU re-opens with a
    # single entry right after a sibling was banked, suspect the cascade before re-deriving anything.
    # CORROBORATION MEASURED AT t1051, independent of t600's caller test: tools/audit_tiny_bodies.py
    # --ret 4 --anywhere tests EVERY 16-aligned offset in .text (not merely known entries, because the
    # PS2's own copy of this ctor has ZERO callers and an uncalled PC body would be invisible to any
    # caller-derived entry set). Twelve shape hits, all accounted for: nine INTERIOR to a rowed extent,
    # one rowed (cSpotLight::SetDirection), two in a gap (0x004ab710, 0x004ab760) which were READ and
    # are stride writers into [this+0x2c]+[this+0x8], not ctors returning this. NO 12-byte copy-ctor
    # body exists anywhere in .text. Control: the same sieve at --ret 12 finds 0x00404100.
    # t600 -- Camera.cpp. The SECOND Vector overload the t571 bare-name key was silently covering.
    # ⚠ KEYED ON THE FULL SIGNATURE (t599 convention).
    'Vector::Vector(const Vector&)':
        ('INLINED', 'PS2 00209a30 size 0x20, Camera.cpp. The body is lwc1/swc1 pairs copying THREE floats '
                    'from the source pointer to this at +0, +4 and +8 -- a plain copy constructor, and it '
                    'has 101 jal callers, which is the canonical inline-everywhere case. '
                    'THE CALLER TEST IS DECISIVE. cSkeleton::HeadOverride is rowed BYTE-DONE on PC at '
                    '0x004c26e0 and its PS2 twin calls this constructor at +0x40. The PC body contains NO '
                    'call there at all: it materialises a zero Vector in three stack slots, does '
                    'lea edi,[ecx+0x1bc], and then stores the three dwords inline (mov [edi],eax / '
                    'mov [edi+4],edx / ...). The call is GONE, so the verdict is INLINED. '
                    'CORROBORATING ABSENCE, WITH ITS LIMIT STATED: a register-agnostic scan of .text for a '
                    'padded entry ending ret 0x4 within 0x28 bytes, body no larger than 0x24, containing '
                    'at least three mov-store opcodes and both a +4 and a +8 displacement, returns only '
                    'SIX candidates image-wide and none is a plain copy constructor -- four are already '
                    'rowed as other things (cMobilePhysics::SetPosition, cRenderer::AddTerrainToShadowList, '
                    'cMaterialPoint::GetWorldPos, and two field accessors at 0x004ab710/0x004ab760). '
                    'That scan is a shape search and would miss a rep movsd expansion, so it is offered '
                    'as corroboration and not as the proof; the rowed-caller test is the proof. '
                    'No distinct PC body'),
    # t614 -- Terrain Generic.cpp. Same array-construction shape as the t613 pair. FULL SIGNATURE keys.
    'sTerrMip4Accel::~sTerrMip4Accel()':
        ('INLINED', 'PS2 00306ac0 size 0x58, Terrain Generic.cpp. ZERO direct callers, but ADDRESS-TAKEN '
                    'TWICE -- at 0x003067c4 inside cTerrain2::cTerrain2(sInitTerrain2*), eight bytes after '
                    'the matching constructor, and at 0x00307b1c inside cTerrain2::~cTerrain2(). That is '
                    'the gcc array construct/destroy pattern, not dead code. '
                    'THE INLINED EXPRESSION WAS FOUND AND ITS CALLEE IS BYTE-DONE, WHICH IS WHAT MAKES '
                    'THIS CONCLUSIVE. The PS2 body does two things: call the sub-object destructor on '
                    'this+8 via jal 0x0020a750 with a1 = -1, then take a conditional branch to jal '
                    '0x002006a0. Those two targets are both already rowed -- 0x0020a750 is '
                    'cRenderGroup::~cRenderGroup(), rowed BYTE-DONE on PC at 0x004a7cc0, and 0x002006a0 is '
                    'operator delete(void*), rowed BYTE-DONE at 0x004a41b0. '
                    'The rowed PC caller cTerrain2::~cTerrain2() 0x004c9210 is only 0x48 bytes, and its '
                    'whole body is: store two vtable pointers, then a 256-ITERATION LOOP whose only '
                    'statement is a call to FUN_004a7cc0 -- that is cRenderGroup::~cRenderGroup(), the '
                    'exact function the PS2 destructor calls. So the destructor collapsed to just its '
                    'inner call, expanded inline into the array teardown. '
                    'THE COUNT CROSS-CHECKS AGAINST THE CONSTRUCTOR SIDE: 256 iterations here matches the '
                    '256-iteration stride-0x48 construction loop found at t613 in cTerrain2::cTerrain2. '
                    'The operator delete arm is absent on PC because the array is a member sub-object '
                    'rather than heap-allocated per element -- that arm is the __vec_delete deleting-flag '
                    'path, which MSVC does not need here. No distinct PC body'),
    'cTGABitmap::cTGABitmap()':
        ('INLINED', 'PS2 00307fa0 size 0x78, Terrain Generic.cpp. LR2.MAP marks it func,multidef -- a '
                    'COMDAT the linker happened to place in this compiland; the class itself is owned by '
                    'TGA Reader.cpp, where cTGABitmap::LoadFile and cTGABitmap::ReleaseBitmap are already '
                    'rowed. ZERO direct callers, ADDRESS-TAKEN once at 0x00307cf0 inside '
                    'cTerrain2::CreateLayerAlphaTempInf(unsigned char**) -- array construction again. '
                    'EVERY STORE OF THE INLINED EXPRESSION MATCHES IN OFFSET, WIDTH AND VALUE. The PS2 '
                    'body writes: dword 0 at +0, dword 0 at +4, halfword 0 at +8, halfword 0 at +0xa, '
                    'byte 0 at +0xc, byte ONE at +0xd, then three read-modify-write passes over the '
                    'halfword bitfield at +0xe, then dword -1 at +0x10, and returns this. '
                    'The rowed PC caller CreateLayerAlphaTempInf 0x004c9370 opens with a SIXTEEN-iteration '
                    'loop of stride 0x14 whose body writes, relative to the same element base: dword 0 at '
                    '+0, dword 0 at +4, halfword 0 at +8, halfword 0 at +0xa, byte 0 at +0xc, byte ONE at '
                    '+0xd, a read-modify-write on the halfword at +0xe, and dword 0xffffffff at +0x10. '
                    'The byte-1 at +0xd and the -1 at +0x10 are what make this unmistakable rather than a '
                    'generic zero-fill. '
                    'THE SURROUNDING BODY CONFIRMS THE ARRAY IS cTGABitmap: between the two loops it calls '
                    'FUN_004f54a0, rowed as cTGABitmap::LoadFile(const char*,int), and it ends with a '
                    'SIXTEEN-iteration loop calling 0x004f59c0, rowed as cTGABitmap::ReleaseBitmap() -- '
                    'construct sixteen, load into them, release sixteen. '
                    'THE NEGATIVE AGREES: the PC caller pushes NO .text address at all, so no element '
                    'constructor pointer is handed to any vector constructor iterator. No distinct PC '
                    'body'),
    # t613 -- Terrain Generic.cpp. gcc took its ADDRESS for array construction; MSVC expanded the loop
    # inline instead. FULL SIGNATURE key (t599 convention).
    'sTerrMip4Accel::sTerrMip4Accel()':
        ('INLINED', 'PS2 00306b20 size 0x48, Terrain Generic.cpp. ZERO direct callers on PS2, but the '
                    'address IS taken -- lui/addiu materialises it at 0x003067b8, inside '
                    'cTerrain2::cTerrain2(sInitTerrain2*), which is the gcc array-construction pattern '
                    '(pass the element constructor to a __vec_new-style helper). The sibling destructor '
                    'is taken eight bytes later at +0x194. So a zero caller count here means '
                    'ADDRESS-TAKEN, not dead. '
                    'THE INLINED EXPRESSION WAS FOUND, WHICH IS THE PROOF. The PS2 body stores zero to '
                    'FOUR halfwords at +8, +0xa, +0xc, +0xe, then zero to THREE dwords at +0x10, +0x14, '
                    '+0x18, then calls a sub-object constructor on this+0x1c, and returns this. The rowed '
                    'PC caller cTerrain2::cTerrain2 0x004c81e0 contains a 256-iteration loop of stride '
                    '0x48 whose body does exactly that: four halfword zero stores at consecutive +2 '
                    'offsets, then three dword zero stores at the matching +0x10/+0x14/+0x18 positions '
                    'relative to the same element base, then FUN_00401020(base+0x24, 8, 4, FUN_0043b860). '
                    '0x00401020 is already recorded in the ledger as the MSVC6 vector constructor '
                    'iterator, and 0x0043b860 as a shared eight-byte struct constructor, so that call is '
                    'the sub-object array the PS2 body constructs at +0x1c. '
                    'THE NEGATIVE AGREES: the PC caller pushes NO element-constructor pointer for '
                    'sTerrMip4Accel itself -- the only .text address it pushes is the shared 0x0043b860 '
                    'for the inner array. gcc needed a function pointer for the outer array and MSVC did '
                    'not, because MSVC expanded the outer loop inline. '
                    'ONE DIFFERENCE STATED RATHER THAN HIDDEN: the sub-object sits at +0x1c on PS2 and '
                    '+0x24 on PC, an eight-byte struct layout difference between the builds of the kind '
                    'already seen in this compiland at t612. No distinct PC body'),
    # t613 -- Terrain Generic.cpp. An EMPTY constructor. FULL SIGNATURE key (t599 convention).
    'sTerrGridInf::sTerrGridInf()':
        ('INLINED', 'PS2 00308970 size 0x8, Terrain Generic.cpp. THE BODY IS PROVABLY EMPTY: two words, '
                    'jr ra followed by the R5900 delay-slot word 0x70801628, which returns this. It '
                    'performs no initialisation at all. '
                    'ZERO direct callers, but ADDRESS-TAKEN twice -- lui/addiu at 0x00308074 inside '
                    'cTerrain2::CreateGridInfo(unsigned char**) and at 0x0030be44 inside '
                    'cTerrain2::ReadTerrainData(), the gcc array-construction pattern again. '
                    'BOTH OF THOSE CALLERS ARE ROWED ON PC -- CreateGridInfo 0x004c95b0 and '
                    'ReadTerrainData 0x004cc300, both banked t608 -- AND NEITHER PUSHES ANY .text ADDRESS '
                    'AT ALL. A scan of both bodies for push imm32 landing in .text returns nothing. So no '
                    'element-constructor pointer is handed to any vector constructor iterator on PC. '
                    'THE ABSENCE OF AN EXPRESSION IS THE CORRECT EVIDENCE HERE, AND ONLY BECAUSE THE BODY '
                    'IS EMPTY. The t606 rule is to find the inlined expression rather than argue from an '
                    'absent call; an empty constructor has no expression to find, so what is checked '
                    'instead is that the PS2 build needed a pointer to it and the PC build needs none. '
                    'That is a positive measurement on both rowed callers, not a counting argument. '
                    'No distinct PC body'),
    # t606 -- Terrain Oclusion.cpp. A pure address computation, inlined into its only caller.
    # KEYED ON THE FULL SIGNATURE (t599 convention). Do NOT confuse with cTerrain2::GetGridInfo(int,int),
    # which is a DIFFERENT function, rowed byte-DONE on PC at 0x004ca850.
    'cOcclusionDeterminer::GetGridInfo(int,int,int)':
        ('INLINED', 'PS2 0030d360 size 0x28, Terrain Oclusion.cpp. TEN instructions, no calls, one single '
                    'caller -- SetupGridInformation(cTerrain2&) at 0x0030d0f4. It computes an address and '
                    'nothing else: levels[level], read from the member array at this+0x68, plus '
                    '((x + (y << (this->shift at +0xa8 minus level))) * 0x20). '
                    'THE CALLER TEST IS THE PROOF, AND THE INLINED EXPRESSION WAS READ, NOT INFERRED FROM '
                    'AN ABSENT CALL. SetupGridInformation is rowed on PC at 0x004d3590 and makes NO '
                    'in-cluster call whatsoever, where its PS2 twin calls this once. Decompiling it shows '
                    'the whole computation written out in the middle loop: the index expression shifts by '
                    '(*(this+0xa8) - level), adds the x term, multiplies by 0x20 and adds the levels-array '
                    'element reached through a walking pointer initialised to this+0x6c and read at [-1], '
                    'which is this+0x68. Both member offsets, the variable shift, the times-0x20 and the '
                    'base all match the PS2 body term for term. '
                    'The same expression also appears inline in the rowed SetViewpoint(cCamera&) at '
                    '0x004d3a60, as ((y << *(this+0xa8)) + x) * 0x20 + *(this+0x68) -- so MSVC inlined it '
                    'at more than one site. No distinct PC body'),
    # t572 -- Models.cpp. The PS2 fast-memcpy has no PC body because MSVC expanded the copy INLINE.
    'fmemcpy':
        ('INLINED', 'PS2 0020ca10 size 0x100, Models.cpp. NOT PS2-only: a whole-image jal scan gives 17 '
                    'call sites spanning Models.cpp, Textures.cpp, Splines.cpp, scFile Write.cpp and '
                    'AI System.cpp, so it is a general fast-copy helper rather than platform machinery. '
                    'THE CALLER TEST SETTLES IT. cRenderGroup::CopyWithOffset calls it on PS2 at '
                    '0x0020c98c and is ROWED on PC at 0x004a9300. Reading that PC body end to end: it '
                    'contains NO call to any memcpy-like routine, and instead TWO separate inline block '
                    'copies in the classic MSVC expansion -- at 0x004a9320 and again at 0x004a952f, each '
                    'being mov ecx,<len> / shr ecx,2 / jecxz / rep movsd / and ecx,3 / jz / rep movsb. '
                    'The call is GONE, which is the INLINED verdict rather than a fold (contrast t558, '
                    'where the call SURVIVED). The first expansion copies a fixed 0x3c bytes and the '
                    'second a computed length, so both the constant-size and variable-size uses were '
                    'expanded. LIMIT: I read ONE of the 17 callers. The others were not checked, and the '
                    'claim rests on that single rowed caller plus the absence of any candidate PC body'),
    # t559 -- Object Control.cpp, and the CONTRAST WITH t558 IS THE POINT. t558 ran the same free test on
    # cObject::DontUnlinkMe and found the call had SURVIVED into the PC caller (a fold). Here the call is
    # GONE: the comparison is expanded inline in its caller, so this is INLINED, not a fold and not an
    # omission. Same test, opposite answers, which is exactly why it must be run rather than assumed.
    'String24::operator ==':
        ('INLINED', 'PS2 00216eb0 size 0x4c, Object Control.cpp, NOT virtual (zero aligned dword slots '
                    'image-wide). Its caller cObject::GetcObject is rowed on PC at 0x004a3780 and '
                    'CONTAINS THE COMPARISON WITH NO CALL: at 0x004a37a2 it does LEA EAX,[EDI+0x10] to '
                    'reach the String24 member, SUB ECX,EAX for the two-pointer walk, then a byte loop '
                    'MOV DL,[EAX] / CMP [ECX+EAX],DL / INC ESI / INC EAX bounded by CMP ESI,0x18 -- and '
                    '0x18 is 24, the size of a String24. The PC gap between GetcObject and the next rowed '
                    'body is 3 pad bytes, with no room for a body. Inlined at the call site'),
    # t554 banked cApplication::eMemUsedWillChange HERE as NOT-EMITTED. t556 CORRECTED IT and moved it
    # to CODEGEN_FOLDED_THUNK: it is VIRTUAL (cApplication vtable slot 22) and its PC slot holds the
    # shared bare-`ret` hub 0x004038d0, so it is an ICF fold, NOT an inlined-away function. The t554
    # "ZERO jal/j callers" argument was worthless for it -- A VIRTUAL IS CALLED THROUGH THE VTABLE AND
    # NEVER BY A DIRECT jal, so zero direct callers was the expected reading, not evidence of anything.
    # t337 -- ReInitialisable() folds onto an engine-wide shared `return K` stub. Both classes' vtables
    # were resolved from slot 4 (their rowed InitialiseObject) and the entry sits at SLOT 5. The two
    # hub bodies are ALREADY ROWED byte-DONE under unrelated names, which is fold class (c):
    #   0x00403910 `xor eax,eax; ret` = return 0  -> rowed as cTexture::IsAnimated (59+ vtable slots,
    #                                                incl. FIVE slots inside cSkyBox's own vtable)
    #   0x00403920 `mov eax,1; ret`   = return 1  -> rowed as cMultiFrameTexture::IsAnimated (40+ slots)
    # The two classes hold DIFFERENT constants at the same slot, so they do not fold with each other.
    # ⚠ LR2.MAP carries 171 ReInitialisable entries and NONE are rowed -- expect this name in most future
    # compiland audits. Only the two PROVEN here are suppressed; the rest are a lead, not a claim.
    # t338 -- a THIRD class at slot 5, which upgrades the t337 slot identification from elimination to
    # corroboration: cRaceManager vtable 0x0052f740 (base from slot 4 = InitialiseObject 0x0040ba40).
    'cRaceManager::ReInitialisable':
        ('0x00403910', 'vtable 0x0052f740 slot 5 holds the shared return-0 stub, rowed as '
                       'cTexture::IsAnimated; no distinct PC body'),
    'cSkyBox::ReInitialisable':
        ('0x00403910', 'vtable 0x00536dd8 slot 5 holds the shared return-0 stub, rowed as '
                       'cTexture::IsAnimated; no distinct PC body'),
    'cEffectsManager::ReInitialisable':
        ('0x00403920', 'vtable 0x00532c88 slot 5 holds the shared return-1 stub, rowed as '
                       'cMultiFrameTexture::IsAnimated; no distinct PC body'),
    # t334 -- Overlay Textures.cpp. NOT-EMITTED, proven by the OWNER'S TEARDOWN SKIPPING THE FIELD.
    # (1) the ctor 0x00434240 opens `mov [ebp],0x0` -- zero at +0, no vptr, so non-polymorphic: no ??_G,
    # and the dtor is emitted only if explicitly called. (2) references_to the ctor returns ONE call,
    # at 0x004076b8 inside cGameManager::InitialiseObject, `new` + store to [gameManager+0x90]
    # (gTheGameManager 0x005543f8 + 0x90 = 0x00554488 = g_overlayTexMgr). (3) cGameManager::ShutDownObject
    # 0x00407f40 walks its fields DESCENDING -- 0x98, 0x94, then straight to 0x84 -- SKIPPING +0x90 while
    # handling both neighbours. An owner teardown enumerates its fields, so a SKIPPED field is never
    # destroyed: positive evidence, stronger than the exhaustive-hole argument.
    # t396 -- Network Helper.cpp, the same shape as cOverlayTextureManager below: an embedded member
    # whose destructor is empty and whose owner has no destructor at all, so nothing destroys it.
    # PS2 0x00305E00 is the bare delete-flag shape -- if (this && flag > 0) operator delete(this) --
    # with NO member cleanup, so there is nothing for MSVC to emit.
    # LEVEL 2, no out-of-line body: the cKeyboardBuffer PC cluster 0x00494f20..0x0049501e is contiguous
    # (ctor, WriteChar, ReadChar, ClearBuffer) with only 0xc, 0xf and 0x2 bytes of alignment between
    # them, and the 0x80-byte gap below it at 0x00494ea0 is ENTIRELY dynamic-initializer glue -- three
    # JMP +0xb thunks each followed by a small float initializer. There is nowhere for a body to be.
    # LEVEL 1, no destruction site: references_to on the rowed ctor 0x00494f20 returns exactly ONE
    # caller, 0x0049503d, inside cChatHandler::cChatHandler -- so the buffer is an embedded member with
    # a single construction site. Network Helper.cpp has NO ~cChatHandler in the oracle listing and none
    # in the PC cluster, so no destruction site exists to inline into.
    # LIMIT: I did not search the whole image for a stray fold target; the claim is that no body exists
    # in this compiland's range and no destruction site exists in this compiland.
    'cKeyboardBuffer::~cKeyboardBuffer':
        ('NOT-EMITTED', 'empty dtor (delete-flag branch only) on an embedded member; sole construction '
                        'site is cChatHandler::cChatHandler 0x0049503d and the TU has no ~cChatHandler, '
                        'so nothing ever destroys it'),
    'cOverlayTextureManager::~cOverlayTextureManager':
        ('NOT-EMITTED', 'non-polymorphic singleton; cGameManager::ShutDownObject skips its +0x90 field '
                        'while tearing down +0x94 and +0x84, so nothing ever destroys it'),
    # t384 -- Localisation Strings.cpp, a THIRD cGameManager-owned non-polymorphic manager, and the one
    # case of the three where the destructor IS still called: it folded onto the one-byte bare-ret hub.
    # PS2 0x002E7FD0 (0x44) does nothing but the delete-flag branch -- if (this && flag > 0) operator
    # delete(this) -- with no member cleanup at all (that lives in the separate rowed Destroy()).
    # MSVC splits that into an EMPTY non-deleting dtor plus an inline operator delete at the site.
    # LEVEL 2, no out-of-line body: the TU's PC cluster 0x004b7550..0x004b7b52 is accounted for byte by
    # byte -- all eight rowed functions are contiguous with only 1..15 bytes of alignment padding, and
    # the single real gap 0x004b7b52..0x004b7b80 (0x2e) reads as 14 pad bytes, a JMP +0xb dynamic-init
    # thunk at 0x004b7b60, and its float initializer (fld [0x535f78]; fadd st0,st0; fstp [0x679d38]).
    # LEVEL 1, the call is at the destruction site: the class has exactly ONE construction site
    # (0x004072e6 in cGameManager::InitialiseObject, field +0x74) and ONE teardown, at 0x00408274 inside
    # cGameManager::ShutDownObject, which runs UnregisterLocalisationManager(0x004b3890), then
    # Destroy()(0x004b7740), then `mov ecx,edi; call 0x00479030`, then `push edi; call 0x004a41b0`
    # (operator delete), then nulls the field. That thiscall-with-no-stack-args on the object, sitting
    # exactly where MSVC emits dtor-then-delete, is the empty destructor folded onto the catalogued
    # one-byte bare-ret hub 0x00479030.
    # NOTE the sibling cLegoFontManager entry below words the SAME byte pattern as "a one-byte empty
    # stub ... with NO destructor call". Either reading gives the identical operational verdict -- no
    # distinct PC body -- but they disagree on what 0x00479030 IS at that position; flagged, not merged.
    'cLocalisationStringsManager::~cLocalisationStringsManager':
        ('0x00479030', 'empty non-polymorphic dtor folded onto the one-byte bare-ret hub; sole teardown '
                       'is cGameManager::ShutDownObject 0x00408274 (Destroy, then this call, then '
                       'operator delete on field +0x74)'),
    # t333 -- File Support Generic.cpp. A SIXTH shape: INLINED INTO ITS OWN ATEXIT THUNK.
    # cFileCat::GetFileCat 0x004a2500 constructs the function-local static at 0x00578b10 and registers
    # the thunk 0x004a2550 with atexit (push at 0x004a2529, the thunk's ONLY reference). That thunk is
    # `mov ecx,0x578b3c; jmp 0x004a22d0` -- 0x578b10 + 0x2c, the EMBEDDED cFile member, jumping to
    # cFile::~cFile. SELF-VERIFYING: a thunk adjusting `this` by a MEMBER OFFSET and jumping to that
    # MEMBER's dtor proves the ENCLOSING dtor was inlined into it; a real one would be jumped to
    # unadjusted. See the corrected note on row 0x004a2550.
    'cFileCat::~cFileCat':
        ('0x004a2550', 'inlined into its own atexit thunk, which destroys only the embedded cFile at '
                       '+0x2c; no distinct PC body'),
    # t331 -- foyer.cpp. GetObjectSize is fold class (b): SEVEN vtables, one body, SAME slot 20.
    # references_to 0x004954a0 returns 0x00530ea4 (cFoyerManager), 0x00534384, 0x0053442c, 0x005345c4,
    # 0x00534660, 0x005346fc, 0x005347d0 -- seven classes of size 0x15c sharing `mov eax,0x15c; ret`,
    # a body ALREADY ROWED byte-DONE as cBonusGameManager::GetObjectSize.
    'cFoyerManager::GetObjectSize':
        ('0x004954a0', 'seven vtables at slot 20 share this mov eax,0x15c body; rowed as '
                       'cBonusGameManager::GetObjectSize in src/bonusgame/BonusGamesCommon.cpp'),
    # t331 -- three trivial dtors folding into the BASE dtor (class d). Each class vtable holds
    # cObject's OWN scalar-deleting dtor 0x004534e0 at SLOT 0, so no derived dtor body exists on PC.
    # Vtable bases derived from each class's slot-20 GetObjectSize entry; the three size constants
    # (0x78 / 0x74 / 0x64) are DISTINCT, so GetObjectSize is not folded for these three.
    # t361 -- Clouds.cpp. ReInitialisable folds onto the shared return-0 stub (the t337/t338/t358
    # pattern). cClouds' PC vtable is 0x005329ac, confirmed by FIVE anchors, all already rowed:
    # slot 0 = 0x0046aa80 (its OWN ??_G -- this class does have its own destructor, and both dtor rows
    # exist), slot 1 = 0x004a3010 cObject::StoreSubFrameState, slot 4 = 0x0046aab0 InitialiseObject,
    # slot 6 = 0x0046af00 UpdateObject, slot 7 = 0x0046aea0 ShutDownObject.
    # SLOT 5 IS 0x00403910, the engine-wide `xor eax,eax; ret` return-0 stub already rowed byte-DONE as
    # cTexture::IsAnimated.
    # ⚠ THIS AGAIN REFUTED A POSITIONAL GUESS (the t359 trap, avoided for the second consecutive tick):
    # a BLANK-ps2_name row sits at 0x0046b290 (0x5, IDENTIFIED) exactly where PS2 order puts
    # ReInitialisable -- between Render (ends 0x0046b28d) and the Register ctor at 0x0046b2a0 -- at a
    # plausible size. It is NOT ReInitialisable; slot 5 points at the shared hub. Left unidentified.
    'cClouds::ReInitialisable':
        ('0x00403910', 'vtable 0x005329ac slot 5 holds the shared return-0 stub, rowed byte-DONE as '
                       'cTexture::IsAnimated; five rowed anchors confirm the vtable'),
    # t360 -- cFlare.cpp. BOTH remaining names are destructors of TWO DIFFERENT CLASSES IN ONE COMPILAND,
    # and both are class (d): trivial dtor folded into cObject's own scalar-deleting destructor.
    # The two vtables sit 0x60 apart so a SINGLE 128-byte read covered both:
    #   cFlare       base 0x00531054 -- slot 0 = 0x004534e0, slot 1 = 0x004a3010, slot 4 = 0x0043c650
    #                (its rowed InitialiseObject), slot 7 = 0x0043c6e0 (its rowed ShutDownObject),
    #                slot 12 = 0x004aa790 cObject::Render, slot 18 = 0x004a30e0 cObject::LinkToOcclusion.
    #   cFlareCircle base 0x005310b4 -- slot 0 = 0x004534e0, slot 1 = 0x004a3010, slot 4 = 0x0043c7a0
    #                (its rowed InitialiseObject), slot 7 = 0x0043c8d0 (its rowed ShutDownObject).
    # Position agrees: on PS2 each dtor sits immediately BEFORE its class's InitialiseObject, but on PC
    # those slots are 14- and 2-byte alignment gaps -- there is no room for either body.
    # ⚠ A blank-ps2_name row at 0x0043c5c0 (0xf) sits in this neighbourhood and is NOT either destructor;
    # all eight oracle names are accounted without it. Left unidentified (the t359 lesson).
    'cFlare::~cFlare':
        ('0x004534e0', 'vtable 0x00531054 slot 0 is cObject own ??_G; trivial dtor folded into the base'),
    'cFlareCircle::~cFlareCircle':
        ('0x004534e0', 'vtable 0x005310b4 slot 0 is cObject own ??_G; trivial dtor folded into the base'),
    # t359 -- Script Trigger.cpp. Class (d): trivial dtor folded into the BASE destructor.
    # cScriptTrigger's PC vtable is 0x00533260, confirmed by FOUR anchors, all already rowed: slot 1 =
    # 0x004a3010 cObject::StoreSubFrameState, slot 4 = 0x0047e9d0 InitialiseObject, slot 6 = 0x0047eab0
    # UpdateObject, slot 7 = 0x0047ea80 ShutDownObject. SLOT 0 IS 0x004534e0, cObject's OWN ??_G -- the
    # documented class-(d) tell -- so cScriptTrigger has no destructor body of its own.
    # ⚠ THIS REFUTED A POSITIONAL GUESS, WHICH IS WHY THE VTABLE WAS READ FIRST: two BLANK-ps2_name rows
    # sit at 0x0047edd0 (0x5) and 0x0047ede0 (0x1a), exactly where PS2 order puts ~cScriptTrigger
    # (between Render and cRegisterScriptTrigger::MakeGameObj), and their sizes echo the cEventList dtor
    # pair just below (??_G 0x1e + real dtor 0x0b). They are NOT the destructor -- slot 0 says so.
    # They remain UNIDENTIFIED and are recorded as a lead, not attributed here (the t333 failure mode:
    # a blank row can be a PC-only compiler artifact).
    'cScriptTrigger::~cScriptTrigger':
        ('0x004534e0', 'vtable 0x00533260 slot 0 is cObject own ??_G; trivial dtor folded into the base '
                       '(four rowed anchors confirm the vtable)'),
    # t358 -- Sunshine.cpp. BOTH remaining names resolved from ONE vtable read.
    # cSunFlare's PC vtable is 0x00532b60, confirmed by FOUR anchors: slot 1 = 0x004a3010
    # cObject::StoreSubFrameState, slot 4 = 0x0046ec10 its own rowed InitialiseObject, slot 6 =
    # 0x0046f0a0 its own rowed UpdateObject, slot 7 = 0x0046f670 its own rowed ShutDownObject.
    #   SLOT 0 = 0x004534e0, cObject's OWN ??_G  -> the class-(d) tell: trivial dtor folded into the base
    #                                              destructor, so ~cSunFlare has no PC body.
    #   SLOT 5 = 0x00403910, the engine-wide `xor eax,eax; ret` RETURN-0 stub already rowed byte-DONE as
    #            cTexture::IsAnimated -> ReInitialisable folds onto it (the t337/t338 pattern; LR2.MAP
    #            carries 171 ReInitialisable entries and this is one more of them).
    # CORROBORATION FROM THE ORACLE BYTES: PS2 0x002F4F00 is 0x8 and its first word is 0x03e00008 =
    # `jr ra`, while the DELAY SLOT is 0x70001628 -- NOT a nop, and its rd field is 2 = $v0, i.e. it SETS
    # THE RETURN VALUE. That is the constant-return shape, not an empty stub, which is exactly what a
    # fold onto a `return K` hub requires.
    # ⚠ LIMIT: the delay-slot word is an R5900 MMI-class encoding and its full MNEMONIC was NOT decoded;
    # only the opcode/rd fields were read. The verdict does not depend on it -- the PC vtable slot
    # already supplies the constant (0) -- but do not quote a mnemonic for that word.
    'cSunFlare::~cSunFlare':
        ('0x004534e0', 'vtable 0x00532b60 slot 0 is cObject own ??_G; trivial dtor folded into the base'),
    'cSunFlare::ReInitialisable':
        ('0x00403910', 'vtable 0x00532b60 slot 5 holds the shared return-0 stub, rowed byte-DONE as '
                       'cTexture::IsAnimated; PS2 side is jr ra + a delay slot that sets $v0'),
    # t357 -- Stomper Mech.cpp. The derived destructor is TRIVIAL and its ??_G folded onto a shared hub;
    # the actual teardown is done by the BASE class destructor. Proven positively, with a COMPLETE read:
    #   (1) cLegoStomperMech's PC vtable is 0x0053423c, anchored by THREE slots -- slot 1 = 0x004a3010
    #       cObject::StoreSubFrameState, slot 4 = 0x00491ab0 its own rowed InitialiseObject, slot 20 =
    #       0x00491aa0 its own rowed GetObjectSize.
    #   (2) ITS SLOT 0 IS 0x0042f3a0 -- the documented ICF ??_G FOLD HUB that is slot 0 of TEN tables
    #       across SIX classes, cLegoStomperMech explicitly among them. That hub's body restores
    #       cGeneralMobile's own vptrs (0x005308d0 at +0, 0x00530880 at +0x58) and calls
    #       cGeneralMobile::~cGeneralMobile 0x004bcea0. So no cLegoStomperMech-specific ??_G exists and
    #       no cLegoStomperMech destructor is invoked -- the base's does the work.
    #   (3) The compiland's ONLY gap of consequence, 0x00493160..0x00493240 (0xdf), was READ END TO END
    #       and is FOURTEEN consecutive 16-aligned ONE-BYTE bare-`ret` stubs (`c3` + 15x `90`), which is
    #       what a 44-slot vtable's trivial overrides compile to. No body of any size is hiding there.
    # (Note the t354 lesson: this is a complete read of the gap, not a sample.)
    'cLegoStomperMech::~cLegoStomperMech':
        ('0x0042f3a0', 'trivial derived dtor; vtable 0x0053423c slot 0 is the ICF ??_G fold hub that '
                       'calls cGeneralMobile::~cGeneralMobile, and the compilands only gap is 14 '
                       'one-byte bare-ret stubs read end to end'),
    # t355 -- HUD Map.cpp. Class (d): a trivial dtor folding into the BASE dtor. The tell is the class
    # vtable holding cObject's OWN ??_G 0x004534e0 at SLOT 0.
    # cMapMarker::GetObjectSize is rowed at 0x0042d260 and sits at slot 20 (base+0x50) of its own vtable;
    # references_to on it returns exactly TWO vtables, bases 0x005306c4 and 0x00530fc4 (they share the
    # `mov eax,<size>; ret` body, an unrelated GetObjectSize fold). cMapMarker's vtable is therefore one
    # of those two -- and **BOTH hold 0x004534e0 at slot 0**, so whichever it is, slot 0 is cObject's own
    # scalar-deleting destructor and cMapMarker has no destructor body of its own.
    # (Slot 1 = 0x004a3010 cObject::StoreSubFrameState confirms both bases; they differ at slot 4:
    # 0x005306c4 holds the base cObject::InitialiseObject 0x004a2f10, 0x00530fc4 an override 0x0043c2f0.)
    # ⚠ LIMIT STATED: I did not disambiguate WHICH of the two vtables is cMapMarker's. The verdict does
    # not depend on it, because both satisfy the class-(d) tell -- but do not quote either base as
    # "cMapMarker's vtable" without settling that first.
    'cMapMarker::~cMapMarker':
        ('0x004534e0', 'vtable slot 0 is cObject own ??_G; trivial dtor folded into the base. Both '
                       'vtables that can be cMapMarker (0x005306c4, 0x00530fc4) show the same tell'),
    'cFoyerStartPos::~cFoyerStartPos':
        ('0x004534e0', 'vtable 0x00530dac slot 0 is cObject own ??_G; trivial dtor folded into the base'),
    'cDirectionalObj::~cDirectionalObj':
        ('0x004534e0', 'vtable 0x00530e00 slot 0 is cObject own ??_G; trivial dtor folded into the base'),
    'cPositionalObj::~cPositionalObj':
        ('0x004534e0', 'vtable 0x0052f848 slot 0 is cObject own ??_G; trivial dtor folded into the base'),
    'cStoryManager::~cStoryManager':
        ('NOT-EMITTED', 'PS2 0x44; EVERY hole in the 54-row PC cluster 0x00410a00-0x00412100 was read '
                        'and is a jump table, the __sinit cluster, or alignment padding -- no room. '
                        'Non-polymorphic singleton, dtor never called. WEAKER EVIDENCE THAN THE FOLDS: '
                        'this is an exhaustive-hole argument, so it depends on the rowed pc_size values '
                        'being right (gap_map reported 0 rows without a usable size).'),
    # t362 -- Secondary Controls.cpp. BOTH remaining names are class (e), NOT EMITTED on PC, and the
    # compiland's PC range is provably FULL: 0x0042af70..0x0042b393 holds exactly nine rowed bodies,
    # each followed by 0x90 alignment padding, plus ONE non-padding hole -- 0x0042b1d0..0x0042b1e0,
    # which is Initialise's four-entry SWITCH JUMP TABLE (0042b031, 0042b031, 0042b0ba, 0042b166, all
    # targets inside Initialise's own body). That hole was the only place a tiny ShutDown could have
    # hidden, and it is data. The next code after GetPauseButton (ends 0x0042b393) is a run of
    # dynamic-initializer `JMP +0xb` thunks at 0x0042b3a0+, a different vein entirely.
    #
    # (1) ShutDown(): PS2 0x0032B4B0 size 0x8 decodes to `03e00008 jr ra` + `00000000 nop` -- the
    #     EMPTY / not-emitted outcome of the four size-0x8 shapes, not a fold and not a forwarder.
    'cSecondaryControls::ShutDown':
        ('NOT-EMITTED', 'PS2 0x8 = jr ra + nop, an EMPTY body; the compilands PC range is fully '
                        'packed (nine bodies + Initialises jump table + alignment) with no room'),
    # (2) AreControllersPresent(int): PS2 0xb0, a real body -- it loops i=0..1 over a controller mask
    #     and for each selected controller calls cControlInterface::GetController -> cController::
    #     GetRealDevice -> virtual [device+0x88]+0x24, returning 0 if any is absent. BOTH distinctive
    #     callees are OUT-OF-LINE on PC (GetController 0x004b7f60 DONE, GetRealDevice 0x004b7dd0 DONE),
    #     so ANY inlined copy would still have to CALL them. Their COMPLETE PC call-site sets were
    #     enumerated: GetRealDevice has 7 sites (cLegoRacer::InitialiseObject x2, cLegoRacer::
    #     ShutDownObject, 0x00451843, 0x0046fe55, cWeaponCorkScrew::UpdateObject, cWeaponThunderBall::
    #     UpdateObject) and GetController has 14, of which exactly ONE (0x0042b013) lies in this
    #     compiland -- inside Initialise, not a mask loop. No site anywhere is the 2-iteration mask
    #     loop. So no PC body exists, inlined or otherwise.
    # ⚠ LIMIT STATED: I did not decompile all 7 GetRealDevice sites; I read one (0x0046fb50, an
    # unrowed rumble/force-feedback update) and it uses the same GetController->GetRealDevice->+0x24
    # idiom per-controller. That idiom is COMMON, so it is the 2-iteration MASK LOOP that is the
    # discriminator, and the call-site owners are all unrelated rowed functions in other compilands.
    # t363 -- SplineSkeleton.cpp. Class (d): a trivial derived dtor folding into the BASE dtor. The
    # vtable base 0x00536a54 was resolved from TWO agreeing rowed anchors (InitialiseObject 0x004d6350
    # at slot 4 = base+0x10, UpdateObject 0x004d65d0 at slot 6 = base+0x18) and corroborated by three
    # more slots from a 96-byte read (1 = cObject::StoreSubFrameState, 7 = cObject::ShutDownObject,
    # 12 = cObject::Render). SLOT 0 IS 0x004534e0, cObject's OWN ??_G.
    # INDEPENDENTLY CORROBORATED: references_to on the base returns exactly ONE vptr writer
    # (0x004d632c, inside the ctor 0x004d62b0) -- the t359 one-writer signature of a folded dtor,
    # versus t361's two-writer ctor/dtor pair. A third, weaker signal agrees: the compiland's PC tail
    # is fully packed to 0x004d6aff with SplineLinker.cpp starting at 0x004d6b00, every gap 0x2-0xb
    # bytes of alignment, so there is no room for a 0x60-equivalent body.
    # t364 -- Mech AI.cpp. Class (d) again. The vtable base 0x0053226c is pinned by SEVEN agreeing
    # rowed anchors (slot 1 = 0x004a3010 StoreSubFrameState, 4 = 0x00459950 InitialiseObject,
    # 6 = 0x00459ad0 UpdateObject, 7 = 0x004a2fe0 ShutDownObject, 12 = 0x004aa790 Render,
    # 18 = 0x004a30e0 LinkToOcclusion) and its 28 slots match the oracle cMechAIObject::__vt size 0x78
    # = 2 EGCS header words + 28 exactly. SLOT 0 IS 0x004534e0, cObject's OWN ??_G.
    # INDEPENDENTLY CORROBORATED: references_to on the base returns exactly ONE vptr writer,
    # 0x00459933, inside the constructor at 0x00459910 -- the t359/t363 one-writer fold signature.
    # ⚠ The blank-ps2_name row at 0x00459910 sits exactly where PS2 order puts the destructor,
    # between MakeGameObj and GetObjectSize, at a plausible 0x2f. IT IS THE CONSTRUCTOR, not the dtor
    # (it writes the vptr and returns this). Fourth appearance of the t359 blank-row trap.
    # t378 -- GenStatic.cpp, TWO names. The compiland does NOT close: @88@__dt__14cGeneralStaticFv is
    # blocked on pending user decision 1 (the THIRD compiland to hit it, after Stomper Mech and
    # Thruster Mobile). Nothing recorded for that name.
    #
    # (1) cRegisterMergedGenStatic::MakeGameObj -- ICF FOLD, proven from BOTH register vtables.
    #     The two static registrations are built by the dynamic initializers at 0x004a3e10 and
    #     0x004a3e40, which write vtables 0x0053533c (cRegisterGenStatic, into 0x00578c18) and
    #     0x0053534c (cRegisterMergedGenStatic, into 0x00578c38). Reading both tables -- each exactly
    #     FOUR slots, matching the oracle __vt size 0x18 = 2 EGCS header words + 4 -- their MakeGameObj
    #     slot holds the SAME address in both: 0x004a3e60, already rowed as
    #     cRegisterGenStatic::MakeGameObj(int,void*). Corroboration from the oracle itself: the two PS2
    #     bodies are 0x003031A0 and 0x003033B0, BOTH size 0x134 -- identical code, so the linker merged
    #     them. ⚠ RECORD THE FOLD, DO NOT RENAME 0x004a3e60.
    'cRegisterMergedGenStatic::MakeGameObj':
        ('0x004a3e60', 'ICF fold: both register vtables (0x0053533c and 0x0053534c) hold 0x004a3e60 in '
                       'their MakeGameObj slot, and the two PS2 bodies are both size 0x134'),
    # (2) cAtomPhysics::cAtomPhysics(cObject*, const sInitAtomPhysics*) -- INLINED AT EVERY CONSTRUCTION
    #     SITE, with the t374 two-level proof.
    #     LEVEL 1, THE BODY IS HERE, WRITE FOR WRITE. PS2 __ct__12cAtomPhysicsFP7cObjectPC16s
    #     InitAtomPhysics 0x003032E0 writes: vptr at sub[0x16]; sub[0] = the cObject*; sub[1] = 0;
    #     sub[2] &= ~1; sub[3..6] = init[3..6]; sub[7..9] = init[0..2]; sub[0x13..0x15] = init[7..9];
    #     a byte clear at sub[2]; Quaternion::Normalise(sub+3); Matrix::operator=(sub+0xa, sub+3).
    #     The rowed cGeneralStatic::cGeneralStatic 0x004a3cd0 contains that sequence inline on the
    #     subobject at [this+0x58] (param_1+0x16), with EVERY destination shifted by exactly ONE dword
    #     because MSVC puts the vptr FIRST while EGCS puts it LAST -- the ordinary ABI divergence t374
    #     already classified as not-a-mismatch -- and the source offsets shifted by 0x34 because
    #     sInitAtomPhysics is a subobject at +0x34 of sInitGeneralStatic (PC init+0x40 = PS2 init[3],
    #     +0x34 = init[0], +0x50 = init[7], and so on for all ten). The two trailing calls 0x004a5310
    #     and 0x004a4d30(sub+4) are the Normalise and the Matrix assignment.
    #     ⭐ THE CONSTRUCTOR FINGERPRINT IS PRESENT: sub[0] receives 0x00531c3c and is then OVERWRITTEN
    #     with 0x0053529c at the SAME offset -- the write-then-overwrite two-vptr sequence.
    #     LEVEL 2, THERE IS NO OUT-OF-LINE COPY. references_to on the cAtomPhysics vtable 0x00531c3c
    #     returns ELEVEN writers (0x004515d2, 0x00451609, 0x00451630, 0x00480761, 0x004a3d61,
    #     0x004a3dd2, 0x004a60dc, 0x004ba1ab, 0x004bcec2, 0x004c8277, 0x004c9248), every one of them an
    #     instruction inside some OTHER function -- two of them inside this compiland's own ctor and
    #     dtor. A widely embedded base whose ctor is inlined at each site, never emitted standalone.
    # ⚠ LIMIT STATED: I verified the inlined body write-for-write at ONE site (cGeneralStatic's ctor).
    # The other ten writers were enumerated but not individually decompiled.
    'cAtomPhysics::cAtomPhysics':
        ('INLINED', 'no standalone PC body; the PS2 ctor body appears write-for-write inline in '
                    'cGeneralStatic::cGeneralStatic 0x004a3cd0 on the subobject at [this+0x58] (vptr '
                    'shifted one dword, MSVC-first vs EGCS-last), and all eleven writers of the '
                    'cAtomPhysics vtable 0x00531c3c are instructions inside other functions'),
    # t377 -- Thruster Mobile.cpp. An ICF fold onto a function this project has ALREADY BYTE-MATCHED,
    # and the clearest demonstration yet that ARITY decides which hub a stub can reach.
    # PS2 UpdateObject__15cThrusterMobileFf 0x00355970 (size 0x8) decompiles to `return 0`. The PC
    # vtable base 0x00531db0 -- pinned by TWO agreeing rowed anchors, InitialiseObject 0x00451d80 at
    # slot 4 and ShutDownObject 0x004520d0 at slot 7 -- holds 0x004047a0 at SLOT 6.
    # 0x004047a0 is ALREADY ROWED, byte-DONE and blessed (t365) as cLegoUniqueBlocks::UpdateObject
    # (float), pc_size 0x5 = `33 c0 c2 04 00` (xor eax,eax; ret 4).
    # ⭐ WHY IT LANDS THERE AND NOWHERE ELSE: an UpdateObject(float) is __thiscall with ONE dword of
    # stack argument, so it owes `ret 4` and CANNOT share any bare-ret hub -- not 0x004038d0, not
    # 0x00479030, and not even the return-0 hub 0x00403910, all of which end in a BARE ret. Two classes
    # with the same signature and the same `return 0` compile to identical five-byte codegen, so the
    # linker merged them. t365 predicted this stub had to exist for exactly this reason; t377 finds a
    # second class using it.
    # ⚠ RECORD THE FOLD, DO NOT RENAME THE ROW -- 0x004047a0 keeps its cLegoUniqueBlocks name and its
    # golden.
    'cThrusterMobile::UpdateObject':
        ('0x004047a0', 'PS2 0x8 decompiles to return 0; ICF-folds onto the ALREADY BYTE-MATCHED 5-byte '
                       'xor eax,eax; ret 4 stub rowed as cLegoUniqueBlocks::UpdateObject(float). The '
                       'float argument forces ret 4, so no bare-ret hub could serve it'),
    # ⛔⛔⛔ Thruster Mobile.cpp does NOT close: @88@__dt__15cThrusterMobileFv (PS2 0x00355D00, 0x8) is
    # BLOCKED on pending user decision 1. The thunk row exists at 0x00452350 but is spelled
    # cThrusterMobile::~cThrusterMobile() [@88@ MI adjustor thunk], which strips to the PLAIN dtor bare
    # name -- already satisfied by three rows. An ALIASES entry mapping the @88@ name onto
    # cThrusterMobile::~cThrusterMobile is precisely what t357 forbids: that target IS itself an oracle
    # name in this compiland (PS2 0x003554A0), so the alias would let a thunk satisfy the real
    # destructor's slot. NOT ADDED.
    # t376 -- Secondary Effects Manager.cpp. Two folds from the SAME vtable read that found the ctor.
    # Base 0x00533024, pinned by TWO agreeing rowed anchors (InitialiseObject 0x00478f90 at slot 4,
    # ShutDownObject 0x00478fe0 at slot 7), corroborated by UpdateObject at slot 6, StoreSubFrameState
    # at slot 1, and a table of EXACTLY 20 slots matching the oracle __vt size 0x58 = 2 hdr words + 20.
    # ⚠ NOTE slot 0 is 0x00478f60, this class's OWN ??_G -- the destructor is NOT folded here, and
    # references_to on the base returns TWO writers (the rowed dtor 0x00478f80 and the ctor's vptr
    # store at 0x00478f4b), the t361 real-dtor signature. Only these two stubs fold.
    #
    # ⭐ BOTH FOLDS NAME **WHICH** HUB AND THE PS2 BODY AGREES (the t375 standard), and this compiland
    # is the counter-example that shows why the check is not ceremony:
    #   ReInitialisable(): PS2 0x0035DB40 decompiles to `return 0` -> slot 5 holds 0x00403910, the
    #     RETURN-0 stub. t375's cBoulderSpitter::ReInitialisable returned 1 and used 0x00403920 at the
    #     SAME slot. Same slot, different hub, and only the PS2 body distinguishes them.
    #   Render(): PS2 0x0035DB30 decompiles to an empty void body -> slot 12 holds 0x00479030, a
    #     ONE-BYTE bare-ret hub (rowed as cMenuItem::ShutDown). ⚠ THERE ARE TWO DISTINCT BARE-RET HUBS
    #     IN PLAY -- 0x004038d0 and 0x00479030 -- and t375's Render folded onto the OTHER one. A Render
    #     fold must therefore name which hub it uses.
    # Both take no arguments and return void/int, so both are arity-compatible with a bare-ret hub.
    'cSecondaryEffectsManager::ReInitialisable':
        ('0x00403910', 'PS2 0x8 decompiles to return 0; folds onto the shared return-0 stub at vtable '
                       '0x00533024 slot 5'),
    'cSecondaryEffectsManager::Render':
        ('0x00479030', 'PS2 0x8 decompiles to an empty void body; folds onto the ONE-BYTE bare-ret hub '
                       '0x00479030 (rowed as cMenuItem::ShutDown) at vtable 0x00533024 slot 12 -- note '
                       'this is the OTHER bare-ret hub, not 0x004038d0'),
    # t375 -- Boulder Spitter.cpp. ALL THREE remaining names settled by ONE vtable read, each slot
    # cross-checked against the PS2 body rather than read off the slot map alone.
    # Base 0x00532bcc, pinned by TWO agreeing rowed anchors: InitialiseObject 0x0046f7d0 at
    # 0x00532bdc = base+0x10 = slot 4, and ShutDownObject 0x0046fa20 at 0x00532be8 = base+0x1c =
    # slot 7. UpdateObject 0x0046f840 at slot 6 and cObject::StoreSubFrameState 0x004a3010 at slot 1
    # corroborate. The PC table runs EXACTLY 20 slots (slot 20 is float data 0x447a0000), matching the
    # oracle cBoulderSpitter::__vt size 0x58 = 2 EGCS header words + 20.
    #   slot 0  = 0x004534e0  cObject's OWN ??_G          -> the dtor folded into the base (class (d))
    #   slot 5  = 0x00403920  the shared return-1 stub    -> ReInitialisable folds
    #   slot 12 = 0x004038d0  the shared bare-ret stub    -> Render folds
    # EACH FOLD IS CONFIRMED FROM THE PS2 SIDE, so no slot index is being trusted on its own:
    # ReInitialisable__15cBoulderSpitterFv 0x0036C9F0 (size 0x8) decompiles to literally `return 1`,
    # matching the return-1 hub; Render__15cBoulderSpitterFv 0x0036CA00 (size 0x8) decompiles to an
    # empty void body, matching the bare-ret hub. Both take no arguments, so both are arity-compatible
    # with a hub that ends in a bare ret (the t365 rule).
    # ⚠ references_to on the base returned `(no references)` -- the t366 untyped-table trap, NOT
    # absence, so the vptr-writer count was unavailable here. The dtor fold rests on slot 0 plus the
    # address-space corroboration below, not on a writer count.
    # ADDRESS SPACE AGREES (the t360 "PS2-order slot is padding" signal, covering all three at once):
    # PS2 order is InitialiseObject, UpdateObject, ShutDownObject, ~cBoulderSpitter, ReInitialisable,
    # Render, MakeGameObj. On PC, ShutDownObject ends 0x0046fa45 and the very next thing is the rowed
    # cRegisterBoulderSpitter::cRegisterBoulderSpitter at 0x0046fa60. The 0x1b between them was READ:
    # eleven 0x90 bytes then a JMP +0xb dynamic-init thunk at 0x0046fa50 targeting that register ctor.
    # No body for any of the three.
    'cBoulderSpitter::~cBoulderSpitter':
        ('0x004534e0', 'vtable 0x00532bcc slot 0 is cObject own ??_G; trivial dtor folded into the '
                       'base. PS2-order slot on PC is alignment padding plus a dynamic-init thunk'),
    'cBoulderSpitter::ReInitialisable':
        ('0x00403920', 'PS2 0x8 decompiles to return 1; folds onto the shared return-1 stub at vtable '
                       '0x00532bcc slot 5'),
    'cBoulderSpitter::Render':
        ('0x004038d0', 'PS2 0x8 decompiles to an empty void body; folds onto the shared bare-ret stub '
                       'at vtable 0x00532bcc slot 12'),
    # t374 -- Object Motion.cpp. INLINED INTO THE STATIC-ARRAY CONSTRUCTION LOOP, and this one has
    # POSITIVE evidence at BOTH levels rather than an absence argument (the t371 standard).
    #
    # (1) THE CONSTRUCTOR'S BODY APPEARS VERBATIM AT THE SITE. PS2 __ct__13cForceContactFv 0x002186C0
    #     decompiles to: cPassiveForceObject::cPassiveForceObject(); [this+0x64] = __vt__
    #     cReactiveForceObject; [this+0xbc] = 0; [this+0x64] = __vt__cForceContact; return this.
    #     The PC loop body at 0x004e66e4 is the same thing write for write:
    #         mov ecx,esi / call 0x004cd7c0            <- the base constructor
    #         mov [esi+0xbc],0                          <- the same [+0xbc] = 0
    #         mov [esi],0x5368e0                        <- intermediate base vptr
    #         mov [esi],0x536ca4                        <- overwritten with the final cForceContact vptr
    #     Same base call, same zeroed field, same write-then-overwrite two-vptr sequence a C++ ctor
    #     emits. Only the vptr OFFSET differs (PS2 +0x64, PC +0x00), which is ordinary ABI divergence.
    #
    # (2) IT IS CONSTRUCTED IN EXACTLY ONE PLACE IN THE WHOLE BINARY. references_to on cForceContact's
    #     vtable 0x536ca4 returns a SINGLE writer, 0x004e66fb -- the loop above. With one construction
    #     site and that site inlining the body, nothing could have required an out-of-line copy.
    #
    # THE LAYOUT ARITHMETIC NOW CLOSES EXACTLY, and the element size is MEASURED rather than inferred:
    # the loop counts 0x80 = 128 (mov edi,0x80) and strides 0xcc (add esi,0xcc), matching the backward
    # destructor at 0x004e6790. The array starts at 0x67dd98 and ContactController at 0x67dd40, so the
    # elements sit at +0x58; 0x58 + 128 * 0xcc = 0x6658, plus the trailing dword zeroed at 0x00684398
    # (= base + 0x6658) gives 0x665c -- EXACTLY the .bss ContactController size LR2.MAP records.
    # (t373 had this as arithmetic agreement only; the stride and count are now read from the loop.)
    'cForceContact::cForceContact':
        ('INLINED', 'no standalone PC body; the ctor body appears verbatim inside the static-array '
                    'construction loop at 0x004e66c0 (base ctor 0x004cd7c0, [+0xbc]=0, then the '
                    'two-vptr sequence 0x5368e0 -> 0x536ca4), and references_to on the cForceContact '
                    'vtable 0x536ca4 returns exactly ONE writer, so that loop is the only place the '
                    'class is ever constructed'),
    # t371 -- Timer bars.cpp. INLINED INTO ITS CALLERS -- no standalone PC body.
    # The compiland's PC range is bounded by the rowed ForceEngineObjectLinking (ends 0x004e719d) and
    # the rowed cObjectList::DoNetworkStoreRecall (0x004e7ae0), and it is FULLY ACCOUNTED by three
    # bodies -- TimeBar_Start 0x004e71c0 (0x2f4), the rowed ctor 0x004e74c0 (0x327), TimeBar_Stop
    # 0x004e77f0 (0x2cf) -- plus TWO `JMP +0xb` dynamic-initializer thunks with their initializers
    # (0x004e71a0 -> 0x004e71b0, 0x004e7ac0 -> 0x004e7ad0) and alignment padding. Every extent was
    # measured from the bytes and every frame balances. There is no room for a fourth body, so if
    # SetScale were emitted out of line it would have to be here, and it is not.
    # POSITIVE EVIDENCE, not just absence: TimeBar_Start and TimeBar_Stop each contain the SAME
    # self-contained scale block -- set _DAT_007027a8 from the fetched scale, then three loops
    # recomputing bar positions from the _DAT_00536cc4..ce4 constant block via 0x004b2e40/0x004b2f30.
    # It appears in both bodies in the same form. That duplicated block IS the inlined SetScale, and it
    # explains why both siblings are far above their PS2 twins (ratios 1.69 and 2.11).
    # ⚠ LIMIT STATED: I did not diff the inlined block against the PS2 SetScale instruction by
    # instruction. The verdict rests on (a) the range being full, (b) the block being duplicated at
    # both call sites, and (c) the size excess bracketing SetScale's PS2 0x294 -- not on a line-for-line
    # correspondence.
    'cTimeBar::SetScale':
        ('INLINED', 'no standalone PC body; the scale-recompute block appears inline in BOTH '
                    'TimeBar_Start 0x004e71c0 and TimeBar_Stop 0x004e77f0, and the compilands PC range '
                    'is fully accounted with no room for a fourth body'),
    # t369 -- bone.cpp. An ICF FOLD, which is a distinct shape from the (a)-(f) classes: the PC body
    # EXISTS and is already rowed, but under a DIFFERENT class's oracle name, because two unrelated
    # empty constructors compiled to the same three bytes and the linker merged them.
    # PS2 cBone::cBone() 0x0021F3E0 size 0x8 decompiles to `return param_1` -- an EMPTY constructor
    # that just hands back `this`. On PC that is `mov eax,ecx; ret`, and 0x00460680 is EXACTLY
    # `8b c1 c3`, read from the bytes. That address is already rowed as
    # cStaticOverlayManager::cStaticOverlayManager() (pc_size 0x3), and it is what
    # cSkeleton::InitialiseObject 0x004c1f50 calls in its per-bone construction loop after
    # `operator new(numBones * 0x48)`.
    # ⚠ RECORD THE FOLD, DO NOT PICK A NAME: per the standing rule, one PC body carrying several oracle
    # symbols is an ICF fold and the existing row is NOT renamed. cBone::cBone is suppressed here so the
    # compiland can close without putting a second oracle name on 0x00460680.
    'cBone::cBone':
        ('0x00460680', 'empty ctor returning this; PC body is 8b c1 c3 = mov eax,ecx; ret, ICF-folded '
                       'onto the row already held by cStaticOverlayManager::cStaticOverlayManager. '
                       'Fold recorded, row NOT renamed'),
    # t366/t367 -- Memory.cpp. BOTH remaining names are non-work, so the compiland closes with ZERO
    # new rows. cMemorySystem is NON-POLYMORPHIC (Memory.cpp has no .vtables entry at all), so the
    # vtable levers do not apply to it; cApplication IS polymorphic and its table settles IsEditor.
    #
    # (1) IsEditor() const: PS2 0x002003B0 size 0x8 -> Ghidra decompiles it as literally `return 0`,
    #     the CONSTANT-RETURN outcome. It takes NO arguments, so per the t365 arity rule it CAN share
    #     the bare-`ret` hub -- and it does. PROVEN BY SLOT INDEX ON BOTH SIDES:
    #       PS2 cApplication::__vt 0x0039BA00 size 0xA0 = 2 EGCS header words + 38 slots. Reading it,
    #       slot 5 = 0x002003B0 (this function) and slot 19 = 0x002002B0 (memGetHeapSize).
    #       PC cApplication vtable 0x00534a2c: index 19 = 0x0049a6f0, the ALREADY-ROWED
    #       cApplication::memGetHeapSize -- so the PC table's index 0 is slot 0 and the two layouts
    #       align 1:1. At that alignment PC index 5 = 0x00403910, the shared return-0 stub.
    #     Two independent anchors (slot 19 on both sides, plus the PS2 size table naming slot 5), so
    #     the index is not being read off a convention.
    # ⚠ LR2.MAP marks it `(func,multidef) found in Memory.cpp` and carries `.mwcats_IsEditor__12c
    # ApplicationCFv` under a dozen OTHER compilands -- it is an inline replicated everywhere. Memory.cpp
    # is simply where the size table happens to home it.
    'cApplication::IsEditor':
        ('0x00403910', 'PS2 0x8 = return 0; no arguments, so it folds onto the shared return-0 stub. '
                       'PC cApplication vtable 0x00534a2c index 5, with index 19 = the rowed '
                       'memGetHeapSize 0x0049a6f0 proving the 1:1 slot alignment with PS2 __vt '
                       '0x0039BA00'),
    # (2) ~cMemorySystem(): PS2 0x00200150 size 0x44, but NO PC body -- class (f), INLINED INTO ITS OWN
    #     ATEXIT THUNK. This is the t354 rule applied: find the DESTRUCTION SITE, do not scan for
    #     absence. cMemorySystem is a singleton held in a function-local static inside GetMemorySys
    #     0x004a3ed0, which pushes 0x004a3f20 to atexit 0x519f5e. That thunk is ROWED, byte-DONE and
    #     BLESSED at pc_size 0x1 -- a bare `c3`. An MSVC atexit thunk for a static object normally
    #     CALLS the destructor; a one-byte thunk means the destructor was inlined into it and does
    #     nothing. So the only place a cMemorySystem is ever destroyed contains no destructor body.
    #     Corroboration: the compiland's PC range 0x004a3ed0..0x004a4565 is packed with alignment gaps
    #     of 0x1-0xf only, and the ONE larger hole (0x30 at 0x004a3ea0..0x004a3ed0) was READ END TO END
    #     -- it is the previous function's `ret 8` tail, then a `JMP +0xb` dynamic-initializer thunk at
    #     0x004a3eb0, then the initializer itself at 0x004a3ec0 (`fld [0x0053535c]; fadd st0,st0;
    #     fstp [0x00578c94]; ret`). No room for a 0x44-equivalent body.
    'cMemorySystem::~cMemorySystem':
        ('NOT-EMITTED', 'class (f) inlined into its own atexit thunk: the singletons only destruction '
                        'site is the atexit thunk 0x004a3f20 pushed by GetMemorySys, and that thunk is '
                        'a byte-DONE ONE-BYTE bare ret, so no destructor body exists'),
    # t365 -- Unique Blocks.cpp. PS2 0x002C2800 size 0x8 = 0800e003 28160070 = `jr ra` + a delay slot
    # writing $v0: the CONSTANT-RETURN outcome, and Ghidra decompiles the byte-identical twin at
    # 0x002C2480 as literally `return 0`. On PC it folds onto the shared return-0 stub 0x00403910
    # (`xor eax,eax` + BARE `ret`, rowed as cTexture::IsAnimated) at SLOT 5 of cLegoUniqueBlocks'
    # vtable 0x0052f68c -- a base pinned by FIVE rowed anchors (slots 1, 4, 7, 12, 18, 20) whose 21
    # slots match the oracle __vt size 0x5c = 2 EGCS header words + 21 exactly.
    # ⚠ CONTRAST, and the reason this one folds while its identical twin does not: UpdateObject(float)
    # owes a `ret 4` for its argument and so CANNOT share a bare-ret hub -- it got its own five-byte
    # stub at 0x004047a0 (now rowed, byte-matched). ARITY PARTITIONS THE ICF FOLD CLASSES.
    'cLegoUniqueBlocks::ReInitialisable':
        ('0x00403910', 'PS2 0x8 = jr ra + delay slot setting $v0 (return 0); folds onto the shared '
                       'return-0 stub at vtable 0x0052f68c slot 5'),
    'cMechAIObject::~cMechAIObject':
        ('0x004534e0', 'vtable 0x0053226c slot 0 is cObject own ??_G; trivial dtor folded into the '
                       'base, and the vptr has exactly ONE writer (the ctor 0x00459910)'),
    'cSplineSkeleton::~cSplineSkeleton':
        ('0x004534e0', 'vtable 0x00536a54 slot 0 is cObject own ??_G; trivial dtor folded into the '
                       'base, and the vptr has exactly ONE writer (the ctor)'),
    'cSecondaryControls::AreControllersPresent':
        ('NOT-EMITTED', 'PS2 0xb0; no PC body. Both distinctive callees are out-of-line on PC and '
                        'their complete call-site sets contain no candidate: only 1 of 14 '
                        'GetController sites is in this compiland (inside Initialise) and none of '
                        'the 7 GetRealDevice sites is'),
    # t398 -- Particles.cpp. All THREE leftovers of this compiland are non-work, and the PC vtable
    # 0x0053632c settles two of them outright. That base is pinned by FIVE rowed Particles.cpp anchors
    # sitting at the SAME slot index as the oracle __vt__16cParticleManager (0x0039D0A0): slot 4
    # InitialiseObject 0x004bd2e0 / 0x002C5BC0, slot 6 UpdateObject 0x004bd3c0 / 0x002C5D00, slot 7
    # ShutDownObject 0x004bd380 / 0x002C5CA0, slot 12 Render 0x004bd3f0 / 0x002C5D70, slot 20
    # GetObjectSize 0x004bd3b0 / 0x002C5CF0. Both tables are 21 SLOTS LONG (oracle 0x5c = 2 EGCS
    # header words + 21; the PC table is bracketed by float constants at 0x00536328 and 0x00536380),
    # so the subtraction scope is provably closed. It is also the vtable WRITTEN INTO gParticleManager
    # @0x0067a318 -- references_to(0x0053632c) returns EXACTLY ONE site, 0x004bd2ac.
    'cParticleLink::cParticleLink':
        ('INLINED', 'no standalone PC body; the PS2 ctor body appears write-for-write inline in the '
                    'pool loop of cParticleManager::InitialiseObject 0x004bd2e0 (rowed). PS2 0x2C5C60 '
                    'is (a) sw zero,0x20(this) (b) an empty 2-iteration loop from this+0x24 to '
                    'this+0x34 stride 8 -- an array of 2 elements with a trivial element ctor -- '
                    '(c) sw zero,0x60 and sw zero,0x64, then return this. The PC loop at 0x004bd311 '
                    'does mov [esi],ebp with esi=elem+0x20; then calls the MSVC6 vector constructor '
                    'iterator 0x00401020 with base elem+0x24, SIZE 8, COUNT 2 and the trivial element '
                    'ctor 0x00409190; then mov [esi+0x40],ebp and mov [esi+0x44],ebp (= +0x60/+0x64); '
                    'then add esi,0x68. Element stride 0x68 and count 0xfa0 agree with the single '
                    'allocation of 0x65900 = 4000 * 0x68 bytes. No jal to 0x002C5C60 exists anywhere '
                    'in the PS2 image either, so the oracle body is itself an unreferenced '
                    'out-of-line copy of an inline function (LR2.MAP tags it func,multidef)'),
    'cParticleManager::~cParticleManager':
        ('0x004534e0', 'vtable 0x0053632c slot 0 is cObject own ??_G, the ~50-vtable ICF fold. BOTH '
                       'LEVELS PROVEN: no out-of-line body (slot 0 is the shared fold) AND no '
                       'destruction site of its own -- gParticleManager is a static, its ONLY '
                       'teardown is the atexit thunk 0x004bd2d0, which is mov ecx,0x0067a318 + a '
                       'tail JMP straight to cObject::~cObject 0x004a2ed0, with no derived dtor and '
                       'no vptr restore. The PS2 twin 0x2C6030 agrees on semantics: restore the '
                       'vptr at +0x54, jal cObject::~cObject 0x00216170 (LR2.MAP-attested) with '
                       'arg 0, then the delete-flag branch to operator delete -- NO member cleanup. '
                       'The vptr store is EGCS boilerplate every dtor carries, which is why the PS2 '
                       'body exists at all and the PC one does not'),
    'cParticleManager::ReInitialisable':
        ('0x00403910', 'PS2 0x2C6090 is 0x8 = jr ra + a delay slot paddub v0,zero,zero (return 0); '
                       'folds onto the shared return-0 stub at vtable 0x0053632c SLOT 5, exactly as '
                       'cLegoUniqueBlocks::ReInitialisable does at slot 5 of its own vtable. Nullary, '
                       'so a BARE-ret hub is arity-legal'),
    # t400 -- scInterface.cpp. The PC outlines ONE builder for the three file-scope globals
    # (pCollisionSystem, pPartitioner, pCollisionManager); PS2 emits InitCollisionSystem() standalone
    # AND inlines the lazy-ensure into seven facades. The manager's constructor never survives as a
    # separate PC body because that builder already contains it, field for field.
    'scCollisionManager::scCollisionManager':
        ('INLINED', 'no standalone PC body; the PS2 ctor body appears field-for-field inside '
                    'InitCollisionSystem 0x004b95e0 (rowed, byte-DONE, renamed from the invented '
                    'CollisionSystem_EnsureInstance at t400). PS2 0x00228CB0 is (a) an EMPTY loop from '
                    'this+0 to this+0x4c00 at stride 0x4c -- 256 elements with a trivial element ctor, '
                    'the t398 shape -- (b) jal 0x002292E0 with this+0x4c0c, (c) the same jal with '
                    'this+0x4c3c, (d) sw zero at +0x4c00, +0x4c04 and +0x4c08, then return this. The '
                    'byte-DONE PC builder ALREADY DOCUMENTS EXACTLY THAT as one of its three blocks: a '
                    '0x4c70 record with 2 scPhysics at +0x4c0c/+0x4c3c and 3 status ints at '
                    '+0x4c00/04/08, built with the scPhysics ctor 0x004f50e0 (the PC twin of PS2 '
                    '0x002292E0). Total size agrees: 0x4c00 + 0x70 = 0x4c70. '
                    'THE SEVEN INLINE SITES MATCH AS A SET: the jal to 0x00228CB0 has exactly seven '
                    'in-range hits, inside FixUpPointers, Add, DisableCollisions, Delete, FreeMemory, '
                    'AddTerrain and GenerateBoundingBox -- and NOT EnableCollisions or ChangeShell; '
                    'references_to on the PC builder returns those same seven facades plus '
                    'cGameManager::InitialiseObject, with the same two absent. '
                    'LIMIT: this shows the ctor is inline in the one PC function that builds the '
                    'singleton; it is not an image-wide proof that no other copy exists'),
    # t402 -- CinematicGameInterfaceLR2.cpp. Both PS2 0x8 stubs are the EMPTY outcome of the
    # size-0x8 taxonomy (jr ra + nop, no $v0 write), and on the PC both vtable slots hold the shared
    # bare-ret 1-BYTE hub 0x00479030. The vtable is 0x00532488: SIX slots exactly like the oracle
    # __vt__26cCinematicGameInterfaceLR2 (0x0039BCA0, 0x20 = 2 EGCS header words + 6), its length
    # proven by a float constant below (0.25f at 0x00532484) and a second vtable above (0x005324a0),
    # and THREE of its slots already rowed at oracle-identical indices -- slot 0 the scalar deleting
    # dtor 0x0045c340, slot 3 GetNumViewports 0x0045c360, slot 4 GetViewportCamera 0x0045c370.
    # Slot 5 is BuildShotList 0x0045c380, rowed this tick. So slots 1 and 2 are these two by
    # subtraction over a PROVABLY CLOSED scope, and the fold target is what the bytes at those slots
    # actually say.
    'cCinematicGameInterfaceLR2::InitGameInterface':
        ('0x00479030', 'PS2 0x00279DA0 is 0x8 = jr ra + nop with NO $v0 write, the EMPTY outcome; PC '
                       'vtable 0x00532488 SLOT 1 holds the shared bare-ret 1-byte stub 0x00479030. '
                       'Nullary, so a bare-ret hub is arity-legal'),
    'cCinematicGameInterfaceLR2::ShutdownGameInterface':
        ('0x00479030', 'PS2 0x00279DB0 is 0x8 = jr ra + nop with NO $v0 write, the EMPTY outcome; PC '
                       'vtable 0x00532488 SLOT 2 holds the same shared bare-ret stub 0x00479030. '
                       'Slots 1 and 2 fold to the SAME hub because both are empty and nullary'),
    # t404 -- Collision SFX Holder.cpp. THE CLEANEST DEMONSTRATION YET THAT ARITY PARTITIONS THE ICF
    # FOLD CLASSES: these two are the SAME SEMANTIC (both PS2 0x8 = jr ra + a delay slot
    # paddub $v0,$zero,$zero, i.e. `return 0`) in the SAME CLASS, and they fold to DIFFERENT hubs
    # purely because one takes a float and the other takes nothing.
    # The vtable is 0x00531120: 21 slots, length proven by float constants below (5.0f at 0x00531118,
    # 40.0f at 0x0053111c) and above (0.05f at 0x00531174), matching the oracle __vt (PS2 0x003A0EA0,
    # 0x5c = 2 EGCS header words + 21). THREE slots already rowed at oracle-identical indices: slot 4
    # InitialiseObject 0x0043ca10, slot 7 ShutDownObject 0x0043cc80, slot 20 GetObjectSize 0x0043ca00.
    'cCollisionSFXManager::ReInitialisable':
        ('0x00403910', 'PS2 0x00369BA0 is 0x8 = jr ra + paddub v0,zero,zero (return 0); NULLARY, so it '
                       'folds onto the shared return-0 stub with a BARE ret at vtable 0x00531120 '
                       'SLOT 5. Third instance of this exact fold (t365 cLegoUniqueBlocks, t398 '
                       'cParticleManager, now this) and all three sit at slot 5'),
    # t406 -- Game Data.cpp. A CROSS-CLASS ICF FOLD PROVED BY A BYTE-DONE CALLER, and the oracle body
    # settles a disagreement between two banked notes (see the correction appended to 0x00410e70).
    # PS2 cTrackLockData::IsWorldUnlocked 0x00325360 is SIX MIPS words: lw v0,0(a0); addiu v1,zero,1;
    # SLLV v1,v1,a1; and v0,v0,v1; jr ra; sltu v0,zero,v0 -- i.e. (bits & (1 << world)) != 0, a plain
    # one-bit-per-world test with NO x5, NO +4 and NO sign extension. 0x0042b200 is exactly that shape
    # on x86 and is rowed as cSecondaryControls::IsControllerActive(int) -- a legitimate cross-class
    # ICF fold, so the fold is RECORDED here and that row is NOT renamed or disturbed.
    # t410 -- Physical Surface Properties.cpp. Two non-work names of DIFFERENT kinds: an intra-TU ICF
    # fold of a derived destructor onto its base, and a copy constructor inlined into the factory.
    # The two class vtables are adjacent and NON-STANDARD (oracle __vt__15cSurfaceManager 0x0039F7F0
    # is 0x64 = 23 slots, __vt__19cSurfaceManagerBase 0x0039F860 is 0x60 = 22), so GetObjectSize sits
    # at SLOT 22, not the usual 20. PC: 0x00536d08 and 0x00536d64, bounding each other, with two rowed
    # anchors at oracle-identical indices (slot 20 GetpSurface 0x004e7de0, slot 22 GetObjectSize
    # 0x004e7e80).
    'cSurfaceManager::~cSurfaceManager':
        ('0x004e7e90', 'INTRA-TU ICF FOLD onto the BASE class destructor, which is rowed at that '
                       'address this tick as cSurfaceManagerBase::~cSurfaceManagerBase [scalar '
                       'deleting destructor]. SLOT 0 OF BOTH VTABLES HOLDS THE SAME BODY: 0x00536d08 '
                       '(cSurfaceManager) and 0x00536d64 (cSurfaceManagerBase) both contain '
                       '0x004e7e90. THE BODY IS THE BASES, NOT THE DERIVEDS, AND IT SAYS SO -- it '
                       'writes mov [esi],0x536d64, the BASE vtable, where a derived scalar deleting '
                       'destructor would write the derived table 0x536d08. So the derived class adds '
                       'nothing to destroy and MSVC folded the two together; the occupied row is NOT '
                       'renamed'),
    'sSurfaceManagerData::sSurfaceManagerData':
        ('INLINED', 'no standalone PC body; the copy is emitted inline inside the ROWED '
                    'cRegisterSurfaceManager::MakeGameObj 0x004e7e20 as a SINGLE rep movsd. LR2.MAPs '
                    'tree lists __ct__19sSurfaceManagerDataFRC19sSurfaceManagerData as a child of '
                    'MakeGameObj__23cRegisterSurfaceManagerFiPv, so a call had to exist there; on the '
                    'PC there is none, and instead MakeGameObj does add esi,0x34 / lea edi,[ebx+0x58] '
                    '/ mov ecx,0x2c0 / rep movsd -- copying 0x2c0 dwords = 0xb00 bytes from the '
                    'descriptor at param+0x34 into this+0x58. A copy constructor whose body is a flat '
                    'block copy is exactly what MSVC turns into one rep movsd. The destination +0x58 '
                    'is corroborated twice over: CheatMode_RallySurfaces 0x004e7ec0 walks 0x40 records '
                    'at stride 0x14 from that same this+0x58'),
    # t411 -- Platform Specific Accelerator.cpp. ONLY THE DERIVED CLASS IS PS2-ONLY. The PS2 prefix in
    # the class name tempted a whole-compiland PS2-ONLY verdict; that would have been WRONG. The PC
    # keeps the free function (0x004f5d60, rowed this tick), BOTH two-slot vtables, and the base
    # destructor (0x004f5da0, rowed this tick). What the PC does NOT have is this PS2 subclass: its
    # derived vtable 0x0053709c holds slot 1 = 0x004f5dd0, a real function that is NOT a port of the
    # 0x360-byte PS2 SkeletalPreRender, i.e. a DIFFERENT platform subclass that LR2.MAP -- which
    # describes the PS2 build -- has no name for.
    'cPS2PlatformSpecificAccelerator::SkeletalPreRender':
        ('PS2-ONLY', 'the PS2 subclasses own hardware-skinning implementation, 0x0031AB60 size 0x360. '
                     'THE POSITIVE CHECK IS THE SHARED PARENT, NOT THE ABSENCE OF A BODY. LR2.MAPs '
                     'tree puts GetPlatformSpecificAccelerator__Fv under cSkeleton::PreRenderFunc in '
                     'skeleton.cpp, with cRenderSkin::ProcessBlendVertices and '
                     'cRenderSkin::UpdateModel as SIBLINGS at the same depth -- and both siblings are '
                     'already rowed on the PC (0x004e8090, 0x004e82b0). references_to on '
                     '0x004e8090 gives EXACTLY ONE site, 0x004c1ebc, inside the unrowed PC '
                     'PreRenderFunc at 0x004c1e80. That body loads the cRenderSkin from [esi+0x284], '
                     'calls GetPlatformSpecificAccelerator 0x004f5d60, then mov edx,[eax] / push skin '
                     '/ mov ecx,eax / CALL [edx+0x4] -- SLOT 1, i.e. SkeletalPreRender -- and only if '
                     'that returns ZERO does it fall back to ProcessBlendVertices and UpdateModel. So '
                     'the PC DOES dispatch through this slot; it just dispatches into its own '
                     'subclasses 0x004f5dd0, not into the PS2 body'),
    'cPS2PlatformSpecificAccelerator::~cPS2PlatformSpecificAccelerator':
        ('PS2-ONLY', 'the PS2 subclasses destructor, 0x0031AAB0 size 0x60. On the PC the derived class '
                     'is a different, unnamed platform subclass and it has NO distinct destructor '
                     'body at all: slot 0 of BOTH PC tables -- derived 0x0053709c and base 0x005370a4 '
                     '-- holds the SAME address 0x004f5da0, and by the t410 rule the body settles '
                     'ownership by the vptr it writes: it writes mov [esi],0x5370a4, the BASE table, '
                     'so it is cPlatformSpecificAccelerator::~cPlatformSpecificAccelerator, rowed at '
                     'that address this tick. The same constant appears independently in the atexit '
                     'teardown thunk 0x004f5dc0, which also writes 0x005370a4 into the static object. '
                     'The occupied row is NOT renamed'),
    # t414 -- GenStatic.cpp. The FIRST @88@ entry proven genuinely ABSENT on the PC rather than merely
    # rowed under another spelling. t413 measured that no [@88@ MI adjustor thunk] row exists for
    # cGeneralStatic, and t414 confirmed it: the class has exactly FOUR rows, none carrying @88@.
    '@88@__dt__14cGeneralStaticFv':
        ('NOT-EMITTED', 'MSVC emits no MI adjustor thunk for this classes destructor, established by a '
                        'POSITIVE CHECK over a CLOSED SET rather than by absence. '
                        'THE CLASSES OWN TABLES COME FROM ITS ROWED CONSTRUCTOR 0x004a3cd0, WHOSE LAST '
                        'VPTR WRITES ARE AUTHORITATIVE: mov [esi],0x005352ec and '
                        'mov [esi+0x58],0x0053529c at 0x004a3d8f/0x004a3d95. An EARLIER write in the '
                        'same body, mov [esi+0x58],0x00531c3c at 0x004a3d61, is an intermediate '
                        'base-construction vptr and is overwritten before the ctor returns -- reading '
                        'that one as final would have pointed at the wrong table. THAT INTERMEDIATE '
                        'VALUE IS INDEPENDENTLY EXPLAINED BY THIS TUS OWN cAtomPhysics SUPPRESSION, '
                        'WHICH NAMES 0x00531c3c AS THE cAtomPhysics VTABLE: the subobject at +0x58 is '
                        'cAtomPhysics, whose ctor is inlined here, and the ctor also does '
                        'lea eax,[esi+0x58] and passes it to cObject::cObject 0x004a2e20 because '
                        'cAtomPhysics derives from cObject at that same offset. So +0x58 is '
                        'cAtomPhysics-containing-cObject, not cObject directly, and the two vptr '
                        'writes are the two stages of building it. '
                        'SLOTS 0, 1 AND 2 OF THE REAL SECONDARY TABLE 0x0053529c ARE 0x00403900, '
                        '0x00403910 AND 0x00403920 -- all three documented return-constant fold hubs, '
                        'so there is no virtual destructor slot in the secondary table for an adjustor '
                        'thunk to adjust to. '
                        'THE POSITIVE CHECK: references_to on the ROWED cGeneralStatic::~cGeneralStatic '
                        '0x004a3db0 returns exactly FOUR sites and every one was read. 0x004391c0 is an '
                        'ordinary function making a plain call (push esi / mov esi,ecx / call). The '
                        'other three -- 0x004039a0, and the bodies containing 0x00451b9d and 0x0048928d '
                        '-- are all the same shape: mov [ecx+<vptr>] restores, then a five-byte JMP into '
                        '~cGeneralStatic. Each restores a DIFFERENT secondary table at +0x58 '
                        '(0x0052f318, 0x00531ca0, 0x005339e8), so they belong to three DERIVED classes '
                        'that each carry their own vptr-restore wrapper. NOT ONE of the four begins '
                        '83 e9 58 (sub ecx,0x58), the documented @88@ thunk shape. Every reference to '
                        'the destructor is therefore accounted for and none is an adjustor thunk. '
                        'SUSPECTED, NOT MEASURED: the derived classes carrying their own restore '
                        'wrappers is what removes the need for a thunk here. This also explains why the '
                        'closed 43/43 @88@ campaign never found this one -- it does not exist on the PC'),
    # t415 -- Stomper Mech.cpp. The SECOND @88@ entry proven genuinely absent, but for a DIFFERENT
    # reason than t414's GenStatic.cpp: there the secondary table was all fold hubs, here the secondary
    # table is a real interface that simply has no destructor slot. Re-verified first: cLegoStomperMech
    # has SEVEN rows and none carries @88@, so this was never a decision-1 spelling artifact.
    '@88@__dt__16cLegoStomperMechFv':
        ('NOT-EMITTED', 'MSVC emits no MI adjustor thunk for this classes destructor. Established by '
                        'the documented SELF-VERIFYING TEST -- a thunk in vtable V is Vs dtor thunk IFF '
                        'the ??_G it jumps to restores V at +0x58 -- and NOTHING in the image restores '
                        'this classes secondary table. '
                        'THE CLASSES TWO TABLES COME FROM ITS ROWED DONE CONSTRUCTOR 0x00491a60, which '
                        'writes each offset exactly ONCE (checked, per the t414 trap): '
                        'mov [esi],0x0053423c and mov [esi+0x58],0x005341ec. It first calls '
                        '0x004c1ee0 = the rowed cSkeleton::cSkeleton(sInitSkeleton&), so the primary '
                        'base is cSkeleton. '
                        'THE +0x58 SECONDARY BASE IS cMobilePhysics, AND TWO ROWED METHODS PROVE IT: '
                        'the secondary table 0x005341ec holds 0x0042f210 in slot 0 and 0x0042f230 in '
                        'slot 1, which are the rowed DONE cMobilePhysics::IsMobile(int) const and '
                        'cMobilePhysics::GetPhysicsGroup(). Slot 0 is therefore a PREDICATE, not a '
                        'destructor -- the secondary table is that bases own interface and contains NO '
                        'destructor slot for an adjustor thunk to occupy. Reading the slots rather than '
                        'assuming a dtor sits at slot 0 is what settled this; GenStatic.cpp at t414 had '
                        'fold hubs in the same position and this one does not. '
                        'THE DESTRUCTOR PATH GOES ENTIRELY THROUGH THE PRIMARY TABLE AND IS ALREADY '
                        'ACCOUNTED FOR. Primary slot 0 is 0x0042f3a0, the rowed ICF fold hub recorded as '
                        'slot0 of 10 vtables across 6 classes; its body restores mov [esi],0x005308d0 '
                        'and mov [esi+0x58],0x00530880 -- cGeneralMobiles tables, NOT this classes '
                        '0x0053423c/0x005341ec -- and then calls the rowed DONE '
                        'cGeneralMobile::~cGeneralMobile 0x004bcea0. By the self-verifying test any '
                        'thunk jumping there belongs to cGeneralMobile, and that thunk is ALREADY ROWED '
                        'DONE at 0x0048da40 as cGeneralMobile::~cGeneralMobile [@88@ MI adjustor thunk]. '
                        'cLegoStomperMech has no distinct ??_G of its own for a thunk to point at. '
                        'INDEPENDENT SECOND SIGNAL: this compilands only gap is 14 one-byte bare-ret '
                        'stubs, read end to end when ~cLegoStomperMech was suppressed onto 0x0042f3a0 -- '
                        'there are not 8 contiguous free bytes in the compiland for a thunk to occupy. '
                        'FREE CROSS-CHECK: the rowed GetObjectSize 0x00491aa0 returns 0x31c and the ctor '
                        'zeroes fields up to +0x318, consistent with that object size'),
    # t416 -- Weapon Stealth.cpp. The slot-5 ReInitialisable fold, now SEVEN FOR SEVEN.
    'cWeaponStealth::ReInitialisable':
        ('0x00403910', 'the documented slot-5 ReInitialisable fold onto the return-0 hub, PREDICTED and '
                       'then READ rather than assumed. This classes PC vtable base is 0x00533df0, '
                       'established two ways that agree: the .rdata search for the rowed DONE scalar '
                       'deleting destructor 0x0048dbb0 returns exactly that one address (so it is slot '
                       '0), and the rowed constructor banked this tick at 0x0048db50 writes '
                       'mov [esi],0x00533df0. SLOT 5 IS AT 0x00533e04 AND HOLDS 0x00403910. '
                       'NINE ROWED ANCHORS CONFIRM THE LAYOUT before slot 5 was read: slot 0 the '
                       'destructor, 4 InitialiseObject 0x0048dbf0, 6 UpdateObject 0x0048e120, 7 '
                       'ShutDownObject 0x0048dfe0, 15 ProcessMessage 0x0048e3a0, 20 GetObjectSize '
                       '0x0048db80 (index measured, not assumed), 21 GetTotalWeaponEffectTime '
                       '0x0048db90, 22 ActivateWeapon 0x0048e020, 23 UseWeapon 0x0048e030. '
                       'ARITY AGREES WITH THE HUB CHOSEN, which is the t404 rule that arity partitions '
                       'the hub: 0x00403910 is the BARE-ret return-0 form and ReInitialisable() is '
                       'nullary. The PS2 twin 0x00355450 is size 0x8, the documented no-op size. '
                       'This makes the slot-5 fold 7-for-7 (t365, t398, t404, t407, t408 twice, t416)'),
    # t417 -- Shooting Stars.cpp. Three non-work entries close the compiland. Vtable base 0x00533080,
    # pinned by SIX rowed anchors at standard indices (slot 0 cObject ??_G, 1 cObject::StoreSubFrameState,
    # 4 InitialiseObject, 6 UpdateObject, 7 ShutDownObject, 12 Render). Oracle __vt is 0x58 = 20 SLOTS.
    'cShootingStars::ReInitialisable':
        ('0x00403910', 'the documented slot-5 ReInitialisable fold onto the return-0 hub, PREDICTED and '
                       'then READ. Slot 5 of this classes table is at 0x00533094 and holds exactly '
                       '0x00403910, making the fold EIGHT FOR EIGHT (t365, t398, t404, t407, t408 twice, '
                       't416, t417). ARITY AGREES WITH WHICH HUB WAS CHOSEN, the t404 rule: 0x00403910 '
                       'is the BARE-ret return-0 form and ReInitialisable() is nullary. The PS2 twin '
                       '0x0036D990 is size 0x8, the documented no-op size'),
    'cShootingStars::~cShootingStars':
        ('0x004534e0', 'folds onto cObject::~cObject [scalar deleting destructor], which is ROWED DONE at '
                       'that address and is slot 0 of this classes table. PER THE t408 RULE A SLOT-0 '
                       '0x004534e0 IS SUGGESTIVE AND NOT PROOF, SO THE PS2 BODY WAS READ -- and it needed '
                       'reading, because at 0x60 bytes it is NOT obviously trivial. PS2 0x0036D930 '
                       'decodes to: addiu sp,sp,-0x30 with sq saves of ra, s1 and s0; a null check on '
                       'this; lui v0,0x3a followed by addiu v0,v0,0x1000, giving 0x003A1000, which '
                       'LR2.MAP names __vt__14cShootingStars; sw v0,0x54(s1), restoring that vptr; a '
                       'SINGLE jal to 0x00216170, which LR2.MAP identifies as cObject::~cObject in Object '
                       'Control.cpp; then the delete-flag handling, three lq restores, addiu sp,sp,0x30 '
                       'and jr ra. EVERY ONE OF THE 0x60 BYTES IS FRAME OVERHEAD OR THE STANDARD SHAPE '
                       'AND THERE IS NO MEMBER CLEANUP, so this is the pure empty destructor and the PC '
                       'fold onto cObjects own ??_G is justified. The occupied row is NOT renamed'),
    # t446 -- INLINED INTO ITS OWNER'S CONSTRUCTOR, UNROLLED AS A FOUR-ITERATION LOOP. This is the
    # t439 lever run with its precondition checked EXACTLY: the vector constructor iterator IS called
    # here, four times, but every one of those calls has ELEMENT SIZE 0xC -- so none of them is this
    # class, and the specific named negative is "no call with element size 0x7F8".
    #  (1) cLightning IS 0x20C0 BYTES AND EMBEDS ITS THREADS. The ROWED cRegisterLightning::MakeGameObj
    #      0x004fdce0 reads PUSH 0x20C0 / CALL operator new 0x004A4190 / MOV ECX,EAX / CALL 0x004FD630,
    #      extent 0x25 which matches that row's pc_size exactly. Nothing heap-allocates a thread:
    #      cLightning::InitialiseObject 0x004fd730 opens SUB ESP,0x84 and spends its first 192 bytes
    #      building an sInitLightning on the stack, with no operator new at all.
    #  (2) THE STRIDE AND COUNT ARE MEASURED, NOT INFERRED. cLightning::cLightning 0x004FD630 does
    #      LEA EDI,[EBP+0x58] / MOV EBX,4 / LEA ESI,[EDI+0x480], then a loop body, then at 0x004fd6b1
    #      ADD EDI,0x7F8 / ADD ESI,0x7F8 / DEC EBX / JNZ back into that body. So a cLightningThread is
    #      0x7F8 bytes and there are FOUR at [this+0x58]. CHECK: 0x58 + 4*0x7F8 = 0x2038, against the
    #      object size 0x20C0, leaving 0x88 of trailing members. Consistent.
    #  (3) THE LOOP BODY *IS* THE INLINED CONSTRUCTOR. Inside it are four vector-constructor-iterator
    #      calls, each handed element ctor 0x00409190, ELEMENT SIZE 0xC, and counts 0x40, 0x20, 0x20,
    #      0x20 over sub-arrays at EDI, [ESI-0x180], ESI and [ESI+0x190], plus MOV [ESI+0x348],0. Those
    #      are twelve-byte members constructed INSIDE each thread. There is NO call whose element size
    #      is 0x7F8 and no call to any per-thread constructor -- the thread's own field setup is emitted
    #      inline and unrolled four times.
    #  (4) SIZES AGREE: the loop body spans roughly 0x004fd65f..0x004fd6bd, about 0x5e bytes of work per
    #      thread, against the PS2 constructor's 0x9c -- ratio about 0.6, the same band as the rest of
    #      this compiland.
    #  (5) FREE POSITIVE CONTROL: the same body ends MOV dword ptr [EBP],0x00537244 then RET 4, and
    #      0x00537244 is exactly the cLightning::__vt that t443 derived two independent ways from the
    #      rowed InitialiseObject and Render slots. The RET 4 also confirms the owner ctor takes one
    #      parameter, sInitLightning&.
    'cLightningThread::cLightningThread':
        ('INLINED', 'no standalone PC body; the constructor is emitted inline inside '
                    'cLightning::cLightning 0x004FD630 and unrolled as a four-iteration loop. cLightning '
                    'is 0x20C0 bytes and EMBEDS four cLightningThread objects at [this+0x58] with a '
                    'MEASURED stride of 0x7F8 (ADD EDI,0x7F8 / ADD ESI,0x7F8 / DEC EBX / JNZ, with '
                    'MOV EBX,4 above); 0x58 + 4*0x7F8 = 0x2038 leaves 0x88 of trailing members. Nothing '
                    'allocates a thread -- MakeGameObj news the owner only, and InitialiseObject builds '
                    'an sInitLightning on the stack. The vector constructor iterator IS called four '
                    'times inside the loop, but every call has ELEMENT SIZE 0xC (element ctor '
                    '0x00409190, counts 0x40/0x20/0x20/0x20) -- twelve-byte members constructed within '
                    'each thread. NO call has element size 0x7F8, so this name has NO PC ADDRESS'),

    # t738 -- the two symbols deferred since t728, now settled by the LR2.MAP symbol-KIND column.
    # BOTH are tagged (func,multidef): header-defined inlines emitted into whichever TU uses them,
    # which is why the oracle attributes them to scPartitionerMobile.cpp although neither class is
    # that compiland's own. t728 had argued this from call-graph absence alone; the tag confirms it
    # from the oracle side, sharing no assumption with that argument.
    # PAIRED BINARY-SIDE SIGNAL: the 37 rowed scPartitionerMobile bodies have exactly ONE unrowed
    # callee between them, 0x004d9f64, and it terminates ret 0x1c -- seven stack dwords, matching
    # NEITHER of these (InsertItem declares two, CanCollide one). So no PC body for either is
    # reachable from the TU that declares them.
    'scList32::InsertItem':
        ('INLINED', 'scPartitionerMobile.cpp, PS2 0x002CB270 size 0x154. NO standalone PC body. The '
                    'oracle tags it (func,multidef), a header-defined inline emitted per using TU, '
                    'and scList32 has exactly ONE addressed symbol in the whole map and ZERO ledger '
                    'rows anywhere. The 37 rowed bodies of this compiland have a single unrowed '
                    'callee and its ret 0x1c is seven dwords against this two-dword signature'),
    # ⚠ KEYED ON THE FULL SIGNATURE, INCLUDING `const`, ON PURPOSE. The bare-name reducer used by the
    # census strips a trailing argument list with a regex anchored at end-of-string, so a CONST method
    # -- which ends in " const", not ")" -- never reduces and must be keyed in full. A bare
    # 'scPartitionerInfo::CanCollide' key silently fails to suppress. Precedent: the existing
    # 'Vector::Vector(const Vector&)' entry is keyed the same way.
    'scPartitionerInfo::CanCollide(scPartitionerInfo*) const':
        ('INLINED', 'scPartitionerMobile.cpp, PS2 0x002CBB90 size 0x94. NO standalone PC body. The '
                    'oracle tags it (func,multidef); its class TU scPartitionerInfo.cpp is CLOSED '
                    'with only alignment holes, so the body is not there either. A different '
                    'CanCollide, scTestList::CanCollide(int,int) 0x00507a00, was already excluded '
                    'from being this symbol at t689 on arity. The single unrowed callee of this '
                    'compiland is ret 0x1c, seven dwords against this one-dword signature'),

    # t737 -- the ORACLE ITSELF marks this one inline. In the LR2.MAP symbol block for Controller
    # Config.cpp every function is tagged (func,global) except this ctor, which is tagged
    # (func,multidef) -- multiply defined, i.e. a header-defined inline emitted into each TU that uses
    # it. The companion local static UnicodeString$localstatic3$GetString__13sButtonStringF... is
    # likewise (object,multidef). Independently: after t734-t736 the sixteen rowed Controller Config
    # bodies have ZERO unrowed callees between them, so no PC body for this ctor is reachable from the
    # TU that declares it. A two-field constructor storing a char* and an int is exactly what MSVC
    # inlines at the point of use.
    'sButtonString::sButtonString':
        ('INLINED', 'Controller Config.cpp, PS2 0x0032B090 size 0x3C. NO standalone PC body. The '
                    'oracle marks it (func,multidef) where every other function of this compiland is '
                    '(func,global), which is the header-inline shape, and after t734-t736 the sixteen '
                    'rowed Controller Config bodies have ZERO unrowed callees, so nothing in the TU '
                    'calls a separate constructor. Storing a char pointer and an int is inlined at '
                    'the point of use'),

    # t439 -- the SAME SHAPE as cShootingStar::cShootingStar below: an ELEMENT type's trivial ctor,
    # elided at a bulk construction site. Established by DECOMPILING the sole construction site.
    'cSeaGrid::cSeaGrid':
        ('INLINED', 'no standalone PC body; the array is bulk-allocated and every field is written '
                    'inline, with no constructor call of any kind. PS2 0x0036C230 is 0x8 bytes and '
                    'decodes to jr ra + paddub v0,a0,zero -- the MMI register-move idiom, i.e. an '
                    'EMPTY constructor that only returns this. On PC the rowed cSea::CreateRequiredGrids '
                    '0x004fed90 does operator new(count * 0x20), stores the block at [this+0x1b4] with '
                    'the element count at [this+0x1c8], and then fills each 32-byte record FIELD BY '
                    'FIELD in open code: four floats at +0x00..+0x0f, a u/v pair at +0x10/+0x14, byte '
                    'fields at +0x18..+0x1b carrying a type 0/1/2 and edge flags (3, 0xc, 5, 0xa, 0x13, '
                    '0x1c, 0x15, 0x1a, 0x10), and a four-byte colour at +0x1c..+0x1f. '
                    'THE DECISIVE NEGATIVE IS THE ABSENCE OF THE VECTOR CONSTRUCTOR ITERATOR: MSVC6 '
                    'emits a call to 0x00401020 to run a NON-TRIVIAL ctor across a newly allocated '
                    'array, and that address appears NOWHERE in this function -- neither in its call '
                    'graph (eight callees: 0x004a37f0, 0x004d5c30, 0x004a4190 operator new, 0x004a4150, '
                    '0x00519f5e, 0x004a40d0, 0x004ca850, 0x004a3ed0) nor in the decompiled instruction '
                    'stream. Two independent views of the same body agree, and no return-this or '
                    'bare-ret hub is called either. An empty ctor over a bulk array is precisely what '
                    'the compiler elides to nothing, so this name has NO PC ADDRESS and is NOT a fold. '
                    'CORROBORATION: the allocation helpers are handed the named string constant '
                    '"Sea level testing" at 0x0054b9b0, and the records are the sea grid cells that '
                    'CreateRequiredGrids exists to create'),
    'cShootingStar::cShootingStar':
        ('INLINED', 'no standalone PC body. NOTE THE SINGULAR CLASS NAME -- cShootingStar is the ELEMENT '
                    'type, not the cShootingStars manager that owns the rest of this compiland. The PS2 '
                    'body 0x0036CFE0 is 0x10 bytes and decodes to lui v0,0xbf80 then sw v0,0x1c(a0), i.e. '
                    'a constructor whose entire job is setting ONE float field to -1.0f, which is exactly '
                    'what MSVC inlines into its caller. LR2.MAPs tree lists __ct__13cShootingStarFv as a '
                    'child of InitialiseObject__14cShootingStarsFv, so the call existed on PS2 and the '
                    'caller is the rowed InitialiseObject 0x00479100. '
                    'THERE IS ALSO NO ROOM FOR IT ON THE PC: the only gap between the rowed '
                    'InitialiseObject and the rowed ShutDownObject 0x004794d0 is occupied by '
                    'cTextureBlends::cTextureBlends 0x00479490, which is ALREADY ROWED and which LR2.MAP '
                    'assigns to Water.cpp as a multidef COMDAT emitted into many compilands -- a benign '
                    'stray from another TU, checked rather than assumed, and NOT a candidate for this '
                    'name'),
    # t418 -- cSpinner.cpp. The SECOND instance of the fixed 0x60-byte EGCS trivial-destructor template.
    'cSpinner::~cSpinner':
        ('0x004534e0', 'folds onto cObject::~cObject [scalar deleting destructor], which is ROWED DONE at '
                       'that address and is slot 0 of this classes table 0x00536b2c. THE TABLE BASE WAS '
                       'DERIVED TWO WAYS THAT AGREE (t416): the rowed cRegisterSpinner::MakeGameObj '
                       '0x004d7860 pushes 0x90 into operator new 0x004a4190 then calls 0x004d73f0, and '
                       'that constructor ends with mov [esi],0x00536b2c. Three rowed anchors confirm the '
                       'table -- slot 0 cObject::~cObject, slot 1 the rowed cObject::StoreSubFrameState '
                       '0x004a3010, and SLOT 7 the rowed cSpinner::ShutDownObject 0x004ba270 at its '
                       'standard index. '
                       'PER THE t408 RULE A SLOT-0 0x004534e0 IS SUGGESTIVE AND NOT PROOF, SO THE PS2 BODY '
                       'WAS READ AND ITS CALLS COUNTED (the t417 method). PS2 0x002FED00 is 0x60 bytes and '
                       'is BYTE-IDENTICAL TO t417s cShootingStars DESTRUCTOR EXCEPT FOR ONE WORD: '
                       'addiu sp,sp,-0x30; sq ra/s1/s0; a null check on this; lui v0,0x3a then an addiu; '
                       'sw v0,0x54(s1); a SINGLE jal to 0x00216170, which LR2.MAP names cObject::~cObject '
                       'in Object Control.cpp; the delete-flag handling; lq ra/s1/s0; addiu sp,sp,0x30; '
                       'jr ra. The differing word is the addiu immediate, here -0x17a0, giving 0x0039E860 '
                       '-- EXACTLY the address LR2.MAP lists for __vt__8cSpinner in .vtables, so the '
                       'constant identifies the class. ONE call, to the base destructor, and NO member '
                       'cleanup: the pure empty shape, and the 0x60 is entirely MIPS frame overhead. '
                       'REUSABLE FINGERPRINT: EGCS emits a FIXED 0x60-byte template for the trivial '
                       'destructor of a cObject-derived class and only the addiu immediate varies -- two '
                       'instances now agree word for word. The occupied row is NOT renamed'),
    # t419 -- Screen Fades.cpp. A cross-class ICF fold onto an occupied row, three confirmations.
    'cEffectScreenFades::Initialise':
        ('0x0040b340', 'CROSS-CLASS ICF FOLD onto a body that is ALREADY ROWED DONE as '
                       'cCarLockData::LockAll(). Three confirmations, per the rule for folding onto an '
                       'occupied row. '
                       '(a) THE SEMANTICS ARE IDENTICAL. The PS2 Initialise at 0x00344A00 is 0x8 bytes '
                       'and decodes to jr ra with sw zero,0x0(a0) in the DELAY SLOT -- store 0 to '
                       'this+0, return, nullary. The PC body at 0x0040b340 is mov dword ptr [ecx],0 '
                       'followed by a bare ret, seven bytes, also nullary. Same single operation on the '
                       'same offset with the same arity, which is precisely what MSVC folds. '
                       '(b) THE ROWED CALLER REACHES IT IN THE RIGHT POSITION. LR2.MAPs tree records '
                       'InitialiseObject__24cSecondaryEffectsManagerFv -> '
                       'Initialise__18cEffectScreenFadesFv as its only Screen Fades.cpp child, and the '
                       'PC cSecondaryEffectsManager::InitialiseObject 0x00478f90 (ROWED) allocates 0x18 '
                       'bytes via operator new 0x004a4190, stores the pointer to [esi+0x58], loads it '
                       'into ecx and calls 0x0040b340 -- on BOTH arms of its null check. '
                       '(c) SIZES AGREE AT THE MINIMUM: PS2 0x8 against PC 0x7. '
                       'THE OCCUPIED ROW IS NOT RENAMED -- cCarLockData::LockAll keeps its name, state '
                       'and golden; only the fold is recorded here. Note this compiland has NO __vt in '
                       'LR2.MAP at all, so there was no slot evidence available and the identification '
                       'rests on the caller route plus the PS2 body shape'),
    # t408 -- LapTimer.cpp. TWO classes in one TU, and BOTH ReInitialisable methods fold to the SAME
    # hub at the SAME slot index. Two vtables, ADJACENT in .rdata, each 21 slots, each matching its
    # oracle __vt (cLapTimerManager PS2 0x0039B670 and cLapTimer PS2 0x0039B6D0, both 0x5c = 2 EGCS
    # header words + 21). cLapTimer 0x005363d8..0x00536428 has FOUR rowed anchors (slots 0, 4, 6, 20);
    # cLapTimerManager 0x0053642c..0x0053647c has THREE (slots 4, 7, 20). Both ends of the pair are
    # bounded by float constants, and each table bounds the other.
    'cLapTimerManager::~cLapTimerManager':
        ('0x004534e0', 'vtable 0x0053642c SLOT 0 is cObject own scalar deleting destructor, the '
                       '~50-vtable ICF fold. BOTH LEVELS, and the PS2 body proves the fold is '
                       'credible rather than merely convenient: 0x00264130 is the PURE EMPTY SHAPE -- '
                       'null check, restore the vptr at +0x54, jal cObject::~cObject 0x00216170 with '
                       'arg 0, delete-flag branch to operator delete, return this, and NO MEMBER '
                       'CLEANUP AT ALL -- exactly the t398 ~cParticleManager pattern. Level 2 also '
                       'holds by layout: the PC TU ends at the rowed RequestLapTimesMemStore '
                       '0x004c1c50+0x5f, followed by one pad byte and then the JMP +0xb thunk at '
                       '0x004c1cb0 into a float initializer, so no destructor body follows. '
                       'NOTE THE CONTRAST INSIDE THIS SAME TU: cLapTimer DOES keep real PC dtor '
                       'bodies (rowed 0x004c18c0 and 0x004c1920); only the manager folds'),
    'cLapTimerManager::ReInitialisable':
        ('0x00403910', 'PS2 0x002641A0 is 0x8 = jr ra + paddub v0,zero,zero (return 0); NULLARY, so '
                       'it folds onto the shared return-0 stub with a BARE ret at vtable 0x0053642c '
                       'SLOT 5. FIFTH class with this exact fold at this exact slot'),
    'cLapTimer::ReInitialisable':
        ('0x00403910', 'PS2 0x002641B0 is 0x8 = jr ra + paddub v0,zero,zero -- byte-identical to '
                       'cLapTimerManager::ReInitialisable above -- and it folds onto the SAME hub at '
                       'SLOT 5 of its OWN vtable 0x005363d8. SIXTH class, and the first time two '
                       'classes in ONE compiland were both tested: same semantic, same arity, same '
                       'slot, same hub'),
    # t407 -- Hotspots.cpp. Three non-work names, ALL settled by ONE vtable read. cFoyerHotSpot::__vt
    # is PS2 0x0039C650 size 0x5c = 2 EGCS header words + 21 slots; the PC table is 0x00530fc4, also
    # 21 slots, its length proven by a float constant above (0x00531018) and the register class's
    # 4-slot vtable immediately below (0x00530fb4). TWO slots are already rowed at oracle-identical
    # indices -- slot 4 InitialiseObject 0x0043c2f0 / PS2 0x00296300 and slot 7 ShutDownObject
    # 0x0043c310 / PS2 0x00296340 -- so the remaining slots are read by subtraction over a closed scope.
    'cFoyerHotSpot::~cFoyerHotSpot':
        ('0x004534e0', 'vtable 0x00530fc4 SLOT 0 is cObject own scalar deleting destructor, the '
                       '~50-vtable ICF fold. BOTH LEVELS: no out-of-line body (slot 0 IS the shared '
                       'fold, and the PC cluster ends at CheckObjectActivation 0x0043c330+0x69 = '
                       '0x0043c399, followed by seven pad bytes and then the JMP +0xb thunk at '
                       '0x0043c3a0 into a float initializer -- compiland-boundary glue, no dtor '
                       'body); and no destruction site of its own, since instances are heap-built by '
                       'MakeGameObj 0x0043c280 and released through that same slot 0'),
    'cFoyerHotSpot::ReInitialisable':
        ('0x00403910', 'PS2 0x00296490 is 0x8 = jr ra + paddub v0,zero,zero (return 0); NULLARY, so it '
                       'folds onto the shared return-0 stub with a BARE ret at vtable 0x00530fc4 '
                       'SLOT 5. FOURTH class with this exact fold at this exact slot (t365 '
                       'cLegoUniqueBlocks, t398 cParticleManager, t404 cCollisionSFXManager, now this)'),
    'cFoyerHotSpot::GetObjectSize':
        ('0x0042d260', 'CROSS-CLASS ICF FOLD onto an address rowed as cMapMarker::GetObjectSize -- and '
                       'THAT ROWS OWN match TEXT ALREADY DECLARED IT: it reads return 0x6c. ICF/COMDAT '
                       'fold: cFoyerHotSpot (Hotspots.cpp) folds onto this PC addr. VERIFIED RATHER '
                       'THAN INHERITED, three ways: (1) the oracle body PS2 0x002964A0 is 0x8 = jr ra + '
                       'addiu v0,zero,0x6c, i.e. it returns EXACTLY 0x6c, matching that rows stated '
                       'constant; (2) the PC vtable 0x00530fc4 SLOT 20 literally holds 0x0042d260, and '
                       'slot 20 is where GetObjectSize sits in the oracle __vt too; (3) '
                       'cRegisterFoyerHotSpot::MakeGameObj 0x0043c280, banked this tick, allocates '
                       'push 0x6c bytes for the object -- the factory allocates precisely what '
                       'GetObjectSize reports. The occupied row is NOT renamed or disturbed'),
    'cTrackLockData::IsWorldUnlocked':
        ('0x0042b200', 'ICF-folded with cSecondaryControls::IsControllerActive(int), which is what '
                       '0x0042b200 is rowed as. THREE INDEPENDENT CONFIRMATIONS. (1) NO ROOM: PS2 order '
                       'puts IsWorldUnlocked between UnlockWorld and UnlockTrack, and on the PC the '
                       'rowed UnlockWorld 0x0040b0a0 ends at 0x0040b0cf with ONE pad byte before the '
                       'rowed UnlockTrack 0x0040b0d0. (2) SEMANTIC: the PS2 body is (bits & (1<<world)) '
                       '!= 0 and 0x0042b200 is mov edx,ecx / mov eax,1 / mov ecx,[esp+4] / shl eax,cl / '
                       'and eax,[edx] / neg,sbb,neg / ret 4 -- the same computation, and ret 4 is the '
                       'right arity for one int argument on a const method. (3) A BYTE-DONE CALLER '
                       'NAMES IT: cTrackLockData::UnlockAllTracksForUnlockedWorlds 0x0040b2c0 is DONE '
                       'at 100 percent skeleton and calls 0x0042b200 at 0x0040b2cf for its '
                       'if(IsWorldUnlocked) test, immediately after pushing the world index'),
    'cCollisionSFXManager::UpdateObject':
        ('0x004047a0', 'PS2 0x00369A50 is 0x8 = jr ra + paddub v0,zero,zero -- THE SAME return-0 body '
                       'as ReInitialisable above -- but it takes a float, so it OWES A ret 4 and '
                       'CANNOT share the bare-ret hub. It folds instead onto 0x004047a0, the return-0 '
                       'stub that ends ret 4, at vtable 0x00531120 SLOT 6. Same class, same semantic, '
                       'different hub, decided entirely by arity. A pre-existing note on the rowed '
                       'sibling StartCollSFX 0x0043ccc0 already predicted this one folds'),

    # t466 -- Select Racer.cpp. A ONE-LINE SETTER, INLINED AT EVERY CALL SITE. This is a NEW variant of
    # the size-0x8 taxonomy: the established entries are nop (EMPTY), addiu v0,zero,N (CONST RETURN),
    # paddub v0,zero,zero (return 0), paddub v0,a0,zero (return this) and sw zero,0(a0) (ZERO ONE
    # FIELD). This one is sw a1,0x14(a0) -- STORE THE PARAMETER INTO ONE FIELD -- which is why it takes
    # an argument where most size-0x8 entries do not.
    # t479 -- INLINED AT EVERY CALL SITE ON BOTH PLATFORMS. THREE LEGS, and the image-wide search was
    # given a positive control and every hit resolved.
    #  (1) NO ROOM. Oracle entry 4 of 10 in Object Rendering.cpp must sit between entry 3
    #      cObject::IsVisible (banked t478 at 0x004aa540 + 0x1eb, ending 0x004AA72B) and entry 5
    #      cObject::Render (rowed 0x004aa790). What actually occupies that space is the byte-DONE
    #      cCullingPlanes::IsSphereInside(const Vector*,float) at 0x004aa730 -- a Models.cpp entry --
    #      beginning FIVE bytes after IsVisible ends. There is no room for another body.
    #  (2) THE COMPILAND IS OTHERWISE ACCOUNTED after t478: entries 1, 3, 6 and 7 were banked from a
    #      whole-region segmentation in which every chunk was tagged ROWED or UNROWED against
    #      status.json, and the only unrowed remainder was a foreign FPU helper at 0x004aa3c0.
    #  (3) IMAGE-WIDE SEARCH, TWO ENCODINGS, NINE HITS, ALL RESOLVED. The distinctive marker is the
    #      culling-planes end-pointer load that the sibling IsSphereInside uses, MOV reg,[ECX+0x90],
    #      with the plane array walked at stride 0xC. Searched `8b b1 90 00 00 00` (ESI) -> four hits
    #      and `8b 81 90 00 00 00` (EAX) -> five hits. Of the nine: 0x004aa735 is inside
    #      IsSphereInside itself (the POSITIVE CONTROL, proving the pattern finds this shape);
    #      0x004a74b1 is inside the body this tick banked as cCullingPlanes::IsSphereClipped
    #      0x004a74b0; and the remaining seven are inside rowed, unrelated functions
    #      (cRenderer::GetTextureBind x2, cLegoStomperMech::UpdateObject,
    #      cLocalisationStringsManager::GetString, ::SetUpOrderLookup x2, cAnimMaster::SetManualBlend)
    #      where +0x90 is a different member. NO standalone IsPointInside body exists.
    #  (4) AND THE PS2 SIDE AGREES INDEPENDENTLY: the encoded jal to 0x00218B20
    #      (0x00218B20 >> 2 = 0x08622C, bytes 2c 62 08 0c) returns ZERO hits, so every PS2 use was
    #      inlined too (t450).
    # WARNING -- the negative covers the two register encodings searched. A body using a third base
    # register for the end-pointer load would not have been seen; the zero-jal result and the
    # no-room result are what make INLINED the conclusion rather than the search alone.
    'cCullingPlanes::IsPointInside':
        ('INLINED', 'no standalone PC body; a short culling-planes loop emitted inline at its call '
                    'sites. It is oracle entry 4 of Object Rendering.cpp but only FIVE bytes '
                    'separate the end of cObject::IsVisible 0x004aa540 from the byte-DONE Models.cpp '
                    'body cCullingPlanes::IsSphereInside 0x004aa730, so there is no room. Note that '
                    'IsVisible calls IsSphereInside twice and does NOT call IsPointInside. An '
                    'image-wide search for the [ECX+0x90] planes end-pointer load in two register '
                    'encodings gave nine hits, all resolved and none a candidate, with the sibling '
                    'IsSphereInside serving as the positive control; and the encoded PS2 jal to '
                    '0x00218B20 returns zero call sites'),

    # t475 -- A COMPILER-GENERATED DEFAULT CONSTRUCTOR, INLINED INTO THE ONLY THING THAT BUILDS THE
    # ARRAY. Unlike the folds recorded in CODEGEN_FOLDED_THUNK, this one has NO PC ADDRESS at all,
    # so it belongs here (t439 discriminator).
    'scVertex::__defctor':
        ('INLINED', 'no standalone PC body; the whole constructor is emitted inline in the one loop '
                    'that builds the vertex array. PS2 0x00261220 is 0x20 bytes and decodes to six '
                    'sw zero stores at +0x00, +0x04, +0x08, +0x0c, +0x10 and +0x14, then 03e00008 '
                    'jr ra + 70801628 paddub v0,a0,zero -- i.e. zero an 0x18-byte object and return '
                    'this. THREE INDEPENDENT CONFIRMATIONS. (1) NO ROOM: it is oracle entry 4 of 10, '
                    'and the ledger-bounded gap 0x004FB178..0x004FB4F0 that holds entries 5 to 10 '
                    'opens with 8 pad bytes straight into entry 5 at 0x004fb180; every byte of that '
                    'gap is accounted (six bodies, a 5-byte e9 link stub at 0x004fb4d0, a 15-byte '
                    'file-scope initializer at 0x004fb4e0). (2) THE INLINING IS VISIBLE IN A ROWED '
                    'CALLER: scMesh::Allocate(int,int) 0x004fb080 allocates the array with operator '
                    'new of ESI*0x18 and then runs a construction loop writing SIX dwords per '
                    'element -- MOV [EAX],EBP / MOV [EAX+4],EBX / MOV [EAX+8],EBP / LEA EAX,[ECX+0xC] '
                    '/ MOV [EAX],ESI / MOV [EAX+4],EDX / MOV [EAX+8],EDI / ADD ECX,0x18 -- with NO '
                    'call to the vector constructor iterator 0x00401020. Six dwords at stride 0x18 '
                    'is exactly the PS2 body. (3) IMAGE-WIDE SEARCH: the two plausible standalone '
                    'encodings both return ZERO hits -- 89 41 04 89 41 08 89 41 0c 89 41 10 89 41 14 '
                    '(register stores through ECX) and c7 41 04 00 00 00 00 c7 41 08 00 00 00 00 '
                    '(immediate stores). WARNING -- a negative only rules out the encodings '
                    'searched, and those are the two searched.'),

    'cMiniFigSelect::Initialise':
        ('INLINED', 'no standalone PC body; a one-line setter emitted inline at every call site. PS2 '
                    '0x0031EB30 is 0x8 bytes and decodes to 03e00008 jr ra + ac850014 sw a1,0x14(a0) '
                    '-- i.e. m_pFont = pFont, a single field store at this+0x14. On PC that is one '
                    'MOV instruction, cheaper inline than a call, and MSVC emits it inline. '
                    'THREE INDEPENDENT CONFIRMATIONS. (1) NO ROOM: it is oracle entry 2 of 15, and the '
                    'rowed entry 1 cMiniFigSelect::cMiniFigSelect 0x0042c410 pc_size 0xa0 ends at '
                    '0x0042c4b0, which is EXACTLY where the rowed entry 3 ShutDown 0x0042c4b0 BEGINS '
                    '-- not one byte between them, not even a pad byte. (2) THE COMPILAND IS OTHERWISE '
                    'FULLY ACCOUNTED: t465 banked the other five unrowed entries (Begin 0x0042c510, '
                    'SetClipWindow 0x0042c880, FindMenuItemBounds 0x0042c910, SetUpLights 0x0042ca50, '
                    'SetUpViewPort 0x0042cca0) and every gap between rowed anchors is filled, with the '
                    'compiland ledger-bounded below by its own entry 1 and above by the Font.cpp row '
                    'at 0x0042ce60. (3) NO STANDALONE BODY EXISTS ANYWHERE: three byte searches over '
                    'the image for a setter of this exact shape returned nothing usable -- '
                    '8b 44 24 04 89 41 14 c2 04 00 gave ZERO hits, 89 41 14 c2 04 00 gave ZERO hits, '
                    'and 89 51 14 c2 04 00 gave exactly ONE hit at 0x0048004d, which is INTERIOR to '
                    'the byte-DONE cEventList::SetSpeed(float) 0x0047ff90..0x00480053 in Scripted '
                    'Event List.cpp and therefore an unrelated tail, not a standalone setter. NOTE the '
                    'negative covers only the encodings searched (t432/t440/t450); it does not rule '
                    'out an unlisted register form. NO PC ADDRESS, so this is KNOWN_NON_WORK and not '
                    'CODEGEN_FOLDED_THUNK (t439)'),
    # t498 -- BOTH Weapon Nemesis.cpp destructors, closed together by ONE references_to query.
    # cWeaponNemesis vtable 0x00533898 SLOT 0 holds 0x00473b10, which is rowed byte-DONE as
    # cGeneralMobile::~cGeneralMobile() [scalar deleting destructor] -- a BASE class ??_G two levels
    # up (cWeaponNemesis : cLegoWeapon : cGeneralMobile). Reading that 0x1e body shows it stores NO
    # vptr and only delegates: push esi / mov esi,ecx / call 0x004bcea0 / test byte [esp+8],1 /
    # conditionally call 0x004a41b0 operator delete / ret 4, and 0x004bcea0 is rowed byte-DONE as
    # cGeneralMobile::~cGeneralMobile(). So the destruction chain goes straight to cGeneralMobile,
    # skipping BOTH intermediate destructors. THE POSITIVE CONFIRMATION: references_to(0x00473b10)
    # returns NINE vtables sharing it at slot 0 -- 0x00532e48, 0x005334ec, 0x005335e0, 0x005337b4,
    # 0x00533898, 0x0053396c, 0x00533b08, 0x00533c34, 0x005362b4 -- i.e. the whole cGeneralMobile
    # family destroys through the base, and NO weapon class has a ??_G of its own. This is
    # INHERITANCE and not an ICF fold: a class-specific ??_G must CALL a class-specific real
    # destructor, a different reloc target, so the bodies could not be byte-identical and could not
    # fold (the t494 argument). Both oracle names are marked (func,multidef), which has now preceded
    # a no-PC-body verdict four times (t485, t494, and these two).
    'cWeaponNemesis::~cWeaponNemesis':
        ('NO PC BODY', 'Weapon Nemesis.cpp entry 11, oracle __dt__14cWeaponNemesisFv PS2 002E0680 '
                       'size 0x88, (func,multidef). Destroyed as cGeneralMobile via vtable '
                       '0x00533898 slot 0 -- see the t498 block comment above for the nine-vtable '
                       'evidence. NO PC ADDRESS, so KNOWN_NON_WORK not CODEGEN_FOLDED_THUNK (t439)'),
    'cLegoWeapon::~cLegoWeapon':
        ('NO PC BODY', 'Oracle __dt__11cLegoWeaponFv PS2 002DE010 size 0x6c, (func,multidef), and '
                       'the LR2.MAP .text table attributes its single surviving instance to Weapon '
                       'Nemesis.cpp (entry 2) even though .mwcats___dt__11cLegoWeaponFv is emitted '
                       'by at least SIX compilands -- Weapons Manager, Weapon Shockwave, Lego '
                       'Weapons, Weapon Slizer, Weapon ThunderBall and Weapon CorkScrew -- which is '
                       'the ordinary COMDAT shape. TWO INDEPENDENT LEGS. (1) NO ROOM IN ITS OWN '
                       'CLASS BRACKET: cLegoWeapon has ten rowed methods running 0x00481400 to '
                       '0x0048159D and every gap between them is 1 to 0xf bytes of padding, with no '
                       'space for a body of the expected size. (2) THE VTABLE CHAIN SKIPS IT: all '
                       'nine cGeneralMobile-family vtables hold cGeneralMobile ??_G at slot 0, so '
                       'no cLegoWeapon-derived class routes destruction through a cLegoWeapon '
                       'destructor. NO PC ADDRESS, so KNOWN_NON_WORK (t439). WARNING -- this name '
                       'is suppressed for the compiland the ORACLE attributes it to, Weapon '
                       'Nemesis.cpp, not for Lego Weapons.cpp'),
    # t494 -- the last hole in Minifig Bodyparts.cpp. NO PC DESTRUCTOR EXISTS FOR THIS CLASS.
    'cBodypartManager::~cBodypartManager':
        ('NO PC BODY', 'Minifig Bodyparts.cpp entry 19, oracle __dt__16cBodypartManagerFv PS2 '
                       '0028DBD0 size 0x60, marked (func,multidef) -- the same marker carried by '
                       'scPartitionerInfo::Map, which t485 also resolved to no PC body. THREE '
                       'LEGS, and the third is POSITIVE rather than a byte-search negative. '
                       '(1) NO ROOM: the compiland bracket is now fully segmented -- t490 proved '
                       'zero space after InitialiseObject (0xafc code + 0x70 of its own jump '
                       'tables + 4 pad reaches the next row), t491 assigned all five bodies of gap '
                       'B, t492 showed gap C is two oracle bodies then the file-scope initialiser '
                       'block then foreign code, and t493 segmented gap A into two helpers that '
                       'are neither destructors nor oracle-named. (2) THE COMPILAND IS OTHERWISE '
                       'FULLY ACCOUNTED: 20 of 21 oracle .text entries are resolved. (3) POSITIVE '
                       'EVIDENCE FROM THE VTABLE: cBodypartManager vtable 0x0052f584 SLOT 0 holds '
                       '0x004534e0, which is rowed byte-DONE as cObject::~cObject() [scalar '
                       'deleting destructor] -- i.e. the BASE class ??_G, not a cBodypartManager '
                       'one. Reading that body (0x1e bytes) shows it stores NO vptr at all: it is '
                       'push esi / mov esi,ecx / call 0x004a2ed0 / test byte [esp+8],1 / '
                       'conditionally call 0x004a41b0 operator delete / ret 4, and 0x004a2ed0 is '
                       'rowed byte-DONE as cObject::~cObject(). So cBodypartManager is destroyed '
                       'AS A cObject. This is INHERITANCE and NOT an ICF fold: a class-specific '
                       '??_G would have to CALL a class-specific real destructor, a different '
                       'reloc target, so the two could not be byte-identical and could not fold. '
                       'The PS2 0x60 body is the MetroWerks compiler emitting a vptr-restore '
                       'destructor for every class with a vtable, where MSVC omits a trivial one. '
                       'NO PC ADDRESS OF ITS OWN, so KNOWN_NON_WORK and not CODEGEN_FOLDED_THUNK '
                       '(t439). WARNING -- do not re-test by searching the image for a 0x50-ish '
                       'nullary body; the vtable slot is the evidence'),
    # t485 -- the last hole in scPartitionerStatic.cpp, closed by POSITIVE evidence of inlining
    # rather than by an image-wide negative.
    'scPartitionerInfo::Map':
        ('INLINED', 'no standalone PC body; the float-to-voxel-index computation appears inline at '
                    'the HEAD OF TWO CALLERS. THREE LEGS. (1) NO ROOM: the compiland bracket '
                    '005084b0..00508d64 is now fully segmented -- gap A 00508518..00508740 holds '
                    'exactly two bodies and gap B 005088e7..00508e50 holds exactly four plus the '
                    'compiler-emitted file-scope init/term block, and every remaining hole is a pad '
                    'run of 0x1 to 0xe bytes. (2) THE COMPILAND IS OTHERWISE FULLY ACCOUNTED: 11 of '
                    'the 12 oracle .text entries are rowed after t485. (3) POSITIVE EVIDENCE, which '
                    'is stronger than any byte-search negative: scPartitionerStatic::Add 0x00508740 '
                    'and scPartitionerStatic::Intersect(scPartitionerInfo*) 0x00508520 OPEN WITH THE '
                    'SAME ~0xa0-byte instruction sequence, differing only in register allocation and '
                    'stack-slot choice -- fld [this+0x1c], fsub dword [ebx], fsub/fadd dword '
                    '[0x005200f4], fstp/fld/fistp to convert, and stores of the four resulting voxel '
                    'indices into the SAME scPartitionerInfo fields +0x0c, +0x10, +0x14 and +0x18. '
                    'Remove 0x00508840 and Update 0x00508890 do NOT recompute them; they read those '
                    'four already-populated fields, which is why they are so small. WARNING -- this '
                    'entry is NOT justified by a size ratio: PS2 Map is 0x210 at 002CCED0 and the '
                    'callers would look bloated, not shrunken, if the ratio were the argument. NO PC '
                    'ADDRESS, so KNOWN_NON_WORK and not CODEGEN_FOLDED_THUNK (t439)'),
    # t524 -- scAABBtree AABBox Intersection.cpp. THE TWO BUILDS INLINED IN OPPOSITE DIRECTIONS INSIDE
    # THIS ONE FILE. The PS2 inlined Intersect1D/2D/3D -- they survive there only as the mangled SCOPE
    # of their .bss locals StackSpace$localstatic3$IntersectND, each 0x1014 -- while keeping the
    # SubdivideND helpers addressed. The PC did the reverse for 2D and 3D. Subdivide1D IS emitted on
    # the PC, rowed at 0x0050abf0, and called three times from inside 0x00509d00. The compiland PC gap
    # 0x00509A75..0x0050AD20 is FULLY segmented and every body in it is rowed or classified, which is
    # what makes these two a NO-ROOM conclusion rather than a failed search.
    'scAABBtree::Subdivide2D':
        ('INLINED', 'no standalone PC body; the child loop is emitted inline inside the ROWED '
                    'scAABBtree::Intersect2D(float,float,float,float,float,float) const at '
                    '0x0050a470, which walks its four quadrant children itself. THE GAP IS FULLY '
                    'ACCOUNTED: both c2 18 00 = RET 0x18 bodies in it are taken by Intersect2D '
                    '0x0050a470 and Intersect3D 0x0050a8b0, and between them those two call only '
                    '0x0050a110, 0x0050a710, 0x0050a810, 0x0050a890 and 0x0050ab60, every one a '
                    'scList16 / stack-advance / outcode helper and none a Subdivide. WARNING -- this '
                    'entry is NOT justified by a size ratio: the 1.91 and 1.96 ratios once computed '
                    'against this PS2 0x158 were measuring the wrong comparand entirely (t522/t523). '
                    'NO PC ADDRESS, so KNOWN_NON_WORK and not CODEGEN_FOLDED_THUNK'),
    'scAABBtree::Subdivide3D':
        ('INLINED', 'no standalone PC body; the child loop is emitted inline inside the ROWED '
                    'scAABBtree::Intersect3D(float,float,float,float,float,float) const at '
                    '0x0050a8b0, which walks its eight octant children itself and calls the nine-bit '
                    'outcode helper 0x0050ab60 directly. POSITIVE EVIDENCE FROM AN ABSENT TERMINATOR: '
                    'this is the only EIGHT-parameter entry in the compiland and would have to end '
                    'c2 20 00 = RET 0x20, and NO c2 20 00 occurs ANYWHERE in the fully-read gap '
                    '0x00509A75..0x0050AD20. NO PC ADDRESS, so KNOWN_NON_WORK and not '
                    'CODEGEN_FOLDED_THUNK'),

    # ============================================================================================
    # t549 -- THE SHAPE-A ADJUSTOR-THUNK VEIN, RESOLVED BY ONE WHOLE-IMAGE CENSUS.
    # All 18 entries below rest on the SAME single measurement (spelled out on the cCar entry) and
    # stand or fall together. NO PC ADDRESS for any of them, so KNOWN_NON_WORK and NOT
    # CODEGEN_FOLDED_THUNK -- there is no hub to fold onto; the thunk simply does not exist.
    # ============================================================================================
    '@88@__dt__4cCarFv':
        ('NOT-EMITTED', 'Car.cpp, PS2 0x00221BA0 size 0x8. NO PC BODY -- AND NEITHER HAS ANY OTHER '
                        'MEMBER OF THIS GROUP, BY A WHOLE-IMAGE CENSUS. An MI adjustor thunk has '
                        'exactly two possible encodings: 83 e9 <i8> then e9 <rel32> (8 bytes), or '
                        '81 e9 <i32> then e9 <rel32> (11 bytes). Scanning the ENTIRE .text for both '
                        'shapes with ANY adjustment value finds 44 thunks in total -- 43 with '
                        'adjustment 0x58 and ONE with 0x18c -- and EVERY ONE OF THE 44 IS ALREADY '
                        'ROWED. ZERO unrowed adjustor thunks exist anywhere in the image, so there '
                        'is nothing for these 18 oracle entries to be rowed AS. That count also '
                        'confirms the standing 43-of-43 record for the @88@ vein by direct '
                        'measurement rather than by inheritance from an older note. '
                        'CONTROLS: the six known-good thunks (cLegoWheel @88@ UpdatePhysics '
                        '0x0044ca10, PreparePhysics 0x0044ca20, dtor 0x0044ca30, and its @396@ dtor '
                        '0x0044ca40 at SUB ECX,0x18c and 11 bytes; plus cWheel @88@ UpdatePhysics '
                        '0x004cd780 and PreparePhysics 0x004cd790) all decode correctly and all '
                        'fall inside the counted set. '
                        'WHY MSVC EMITS FEWER THUNKS THAN EGCS -- STATED AS THE LIKELY MECHANISM, '
                        'NOT MEASURED: cWheel proves the asymmetry is per-METHOD, not per-class, '
                        'since MSVC emitted its @88@ UpdatePhysics and PreparePhysics thunks but no '
                        'dtor thunk at all. A thunk is only needed where a SECONDARY vtable slot '
                        'holds a class-specific override requiring a this-adjustment; where that '
                        'slot instead holds an inherited base body, none is generated. Same '
                        'compiler asymmetry recorded at t547 for cReverbInit. '
                        'WARNING -- THE BYTE SCAN IS THE EVIDENCE AND ITS SCOPE IS EXACTLY THOSE '
                        'TWO ENCODINGS in .text. A thunk written any other way would not be '
                        'counted; none was looked for and none is claimed'),
    '@88@__dt__11cCheckPointFv':
        ('NOT-EMITTED', 'CheckPoint.cpp, PS2 0x00265D80 size 0x8. NO PC BODY -- same whole-image '
                        'adjustor-thunk census as the cCar entry above (44 thunks, all rowed)'),
    '@88@__dt__14cBoulderObjectFv':
        ('NOT-EMITTED', 'Explosion Effects.cpp, PS2 0x002EEDC0 size 0x8. NO PC BODY -- same '
                        'whole-image adjustor-thunk census as the cCar entry above'),
    '@88@__dt__13cBergSkeletonFv':
        ('NOT-EMITTED', 'Lego Berg Racer.cpp, PS2 0x00361040 size 0x8. NO PC BODY -- same '
                        'whole-image adjustor-thunk census as the cCar entry above'),
    '@88@__dt__13cLegoCarBrickFv':
        ('NOT-EMITTED', 'Lego Car Bricks.cpp, PS2 0x00294620 size 0x8. NO PC BODY -- same '
                        'whole-image adjustor-thunk census as the cCar entry above'),
    '@88@__dt__13cMechSkeletonFv':
        ('NOT-EMITTED', 'Lego Mech Racer.cpp, PS2 0x003317F0 size 0x8. NO PC BODY -- same '
                        'whole-image adjustor-thunk census as the cCar entry above'),
    '@88@__dt__12cLegoTerrainFv':
        ('NOT-EMITTED', 'Lego Terrain.cpp, PS2 0x002F6100 size 0x8. NO PC BODY -- same whole-image '
                        'adjustor-thunk census as the cCar entry above'),
    '@88@__dt__11cLegoWeaponFv':
        ('NOT-EMITTED', 'Lego Weapons.cpp, PS2 0x002E7CE0 size 0x8. NO PC BODY -- same whole-image '
                        'adjustor-thunk census as the cCar entry above'),
    '@88@__dt__13cLegoSkeletonFv':
        ('NOT-EMITTED', 'Minifigs.cpp, PS2 0x002922F0 size 0x8. NO PC BODY -- same whole-image '
                        'adjustor-thunk census as the cCar entry above'),
    '@88@__dt__17cWeaponBloodhoundFv':
        ('NOT-EMITTED', 'Weapon Bloodhound.cpp, PS2 0x00324740 size 0x8. NO PC BODY -- same '
                        'whole-image adjustor-thunk census as the cCar entry above'),
    '@88@__dt__16cWeaponIcespikesFv':
        ('NOT-EMITTED', 'Weapon Icespikes.cpp, PS2 0x003643C0 size 0x8. NO PC BODY -- same '
                        'whole-image adjustor-thunk census as the cCar entry above'),
    '@88@__dt__15cWeaponOilslickFv':
        ('NOT-EMITTED', 'Weapon Oilslick.cpp, PS2 0x00361BB0 size 0x8. NO PC BODY -- same '
                        'whole-image adjustor-thunk census as the cCar entry above'),
    '@88@__dt__16cWeaponShockwaveFv':
        ('NOT-EMITTED', 'Weapon Shockwave.cpp, PS2 0x002E7930 size 0x8. NO PC BODY -- same '
                        'whole-image adjustor-thunk census as the cCar entry above'),
    '@88@__dt__13cWeaponSlizerFv':
        ('NOT-EMITTED', 'Weapon Slizer.cpp, PS2 0x002FDC50 size 0x8. NO PC BODY -- same '
                        'whole-image adjustor-thunk census as the cCar entry above'),
    '@88@__dt__6cWheelFv':
        ('NOT-EMITTED', 'Wheel.cpp, PS2 0x00222E60 size 0x8. NO PC BODY. THE SHARPEST CASE IN THE '
                        'GROUP: MSVC DID emit cWheel adjustor thunks for two OTHER methods '
                        '(0x004cd780 @88@ UpdatePhysics and 0x004cd790 @88@ PreparePhysics, both '
                        'rowed byte-DONE), so the omission is per-METHOD, not per-class or '
                        'per-file. Same whole-image census as the cCar entry above'),
    '@396@__dt__6cWheelFv':
        ('NOT-EMITTED', 'Wheel.cpp, PS2 0x00222E70 size 0x8. NO PC BODY. THE ONLY @396@-SHAPED '
                        'THUNK IN THE ENTIRE PC IMAGE is 0x0044ca40, already rowed as the '
                        'cLegoWheel @396@ destructor thunk (81 e9 8c 01 00 00 then e9, 11 bytes), '
                        'so a second one for cWheel demonstrably does not exist. Same census'),
    '@88@__dt__19cGreenHudArrowThingFv':
        ('NOT-EMITTED', 'hud.cpp, PS2 0x0033E760 size 0x8. NO PC BODY -- same whole-image '
                        'adjustor-thunk census as the cCar entry above'),
    '@88@__dt__9cSkeletonFv':
        ('NOT-EMITTED', 'skeleton.cpp, PS2 0x00220C00 size 0x8. NO PC BODY -- same whole-image '
                        'adjustor-thunk census as the cCar entry above'),

    # ============================================================================================
    # t551 -- THE SHAPE-B ADJUSTOR-THUNK VEIN (Class::@N@Method), the half t538 left unhandled and
    # t550 normalised. All 25 entries below rest on the SAME single measurement, spelled out on the
    # cCar::@88@CanBePutToSleep entry, and stand or fall together. NO PC ADDRESS for any of them, so
    # KNOWN_NON_WORK and NOT CODEGEN_FOLDED_THUNK -- there is no hub to fold onto.
    # ============================================================================================
    'cCar::@88@CanBePutToSleep':
        ('NOT-EMITTED', 'Car.cpp, PS2 0x00221B80 size 0x8. NO PC BODY -- AND NEITHER HAS ANY OTHER '
                        'MEMBER OF THIS GROUP, BY THE SAME WHOLE-IMAGE CENSUS THAT SETTLED SHAPE A. '
                        'TWO INDEPENDENT COUNTS AGREE AT 44. t549 scanned the ENTIRE .text for both '
                        'possible adjustor-thunk encodings with ANY adjustment value -- '
                        '83 e9 <i8> then e9 <rel32>, and 81 e9 <i32> then e9 <rel32> -- and found 44 '
                        'bodies, 43 at adjustment 0x58 and one at 0x18c. t550 then counted the LEDGER '
                        'ROWS naming a thunk at pc_size 0x8 or 0xb: also exactly 44. Every thunk body '
                        'in the image is therefore spoken for by exactly one row, and these 25 oracle '
                        'entries have nothing left to be rowed as. '
                        'THE OMISSION IS PER-METHOD, NOT PER-CLASS, AND cWheel PROVES IT: four of the '
                        'blocking 25 belong to cWheel, yet MSVC DID emit cWheel adjustor thunks for '
                        'two OTHER methods -- 0x004cd780 for UpdatePhysics and 0x004cd790 for '
                        'PreparePhysics, both rowed byte-DONE. So this is not a whole-class or '
                        'whole-file effect; a thunk exists only where a SECONDARY vtable slot holds a '
                        'class-specific override needing a this-adjustment, and where the slot holds '
                        'an inherited base body instead, none is generated. Same compiler asymmetry '
                        'recorded at t547 for cReverbInit. '
                        'WARNING -- THE BYTE SCAN IS THE EVIDENCE AND ITS SCOPE IS EXACTLY THOSE TWO '
                        'ENCODINGS in .text. A thunk written any other way would not be counted; none '
                        'was looked for and none is claimed. Every one of the 25 is PS2 size 0x8'),
    'cCar::@88@ZeroKineticEnergy':
        ('NOT-EMITTED', 'Car.cpp, PS2 0x00221B90 size 0x8. NO PC BODY -- same 44-versus-44 census as '
                        'the cCar::@88@CanBePutToSleep entry above'),
    'cBoulderObject::@88@CollisionCallBack':
        ('NOT-EMITTED', 'Explosion Effects.cpp, PS2 0x002EEDB0 size 0x8. NO PC BODY -- same census'),
    'cLegoCarBrick::@88@CollisionEffectCallBack':
        ('NOT-EMITTED', 'Lego Car Bricks.cpp, PS2 0x00294610 size 0x8. NO PC BODY -- same census'),
    'cLegoCar::@88@CollisionCallBack':
        ('NOT-EMITTED', 'Lego Car.cpp, PS2 0x00288770 size 0x8. NO PC BODY -- same census'),
    'cLegoCar::@88@PreventCollisionImpulse':
        ('NOT-EMITTED', 'Lego Car.cpp, PS2 0x00288780 size 0x8. NO PC BODY -- same census'),
    'cLegoCar::@88@CollisionEffectCallBack':
        ('NOT-EMITTED', 'Lego Car.cpp, PS2 0x002887B0 size 0x8. NO PC BODY -- same census'),
    'cLegoCar::@88@ZeroKineticEnergy':
        ('NOT-EMITTED', 'Lego Car.cpp, PS2 0x002887C0 size 0x8. NO PC BODY -- same census'),
    'cTerrain2::@88@GetSurfacePropsAtPos':
        ('NOT-EMITTED', 'Lego Terrain.cpp, PS2 0x002F6110 size 0x8. NO PC BODY -- same census'),
    'cWalkerSkeleton::@88@PreventCollisionImpulse':
        ('NOT-EMITTED', 'Minifigs.cpp, PS2 0x002922B0 size 0x8. NO PC BODY -- same census. NOTE the '
                        'sibling cWalkerSkeleton @88@ UpdatePhysics and PreparePhysics thunks DO '
                        'exist and are rowed, which is the per-METHOD point again'),
    'cLegoSkeleton::@88@CollisionEffectCallBack':
        ('NOT-EMITTED', 'Minifigs.cpp, PS2 0x002922E0 size 0x8. NO PC BODY -- same census'),
    'cWeaponBloodhound::@88@CollisionCallBack':
        ('NOT-EMITTED', 'Weapon Bloodhound.cpp, PS2 0x00324710 size 0x8. NO PC BODY -- same census'),
    'cWeaponCorkScrew::@88@CollisionCallBack':
        ('NOT-EMITTED', 'Weapon CorkScrew.cpp, PS2 0x0031DCC0 size 0x8. NO PC BODY -- same census'),
    'cWeaponCorkScrew::@88@PreventCollisionImpulse':
        ('NOT-EMITTED', 'Weapon CorkScrew.cpp, PS2 0x0031DCD0 size 0x8. NO PC BODY -- same census'),
    'cWeaponIcespikes::@88@PreventCollisionImpulse':
        ('NOT-EMITTED', 'Weapon Icespikes.cpp, PS2 0x00364390 size 0x8. NO PC BODY -- same census'),
    'cWeaponIcespikes::@88@PreparePhysics':
        ('NOT-EMITTED', 'Weapon Icespikes.cpp, PS2 0x003643A0 size 0x8. NO PC BODY -- same census. '
                        'Its sibling cWeaponIcespikes @88@ UpdatePhysics IS rowed at 0x00486a80, so '
                        'again the omission is per-METHOD'),
    'cWeaponPickup::@88@PreventCollisionImpulse':
        ('NOT-EMITTED', 'Weapon Pickups.cpp, PS2 0x002E12C0 size 0x8. NO PC BODY -- same census'),
    'cWeaponSlizer::@88@CollisionCallBack':
        ('NOT-EMITTED', 'Weapon Slizer.cpp, PS2 0x002FDC10 size 0x8. NO PC BODY -- same census'),
    'cWeaponSlizer::@88@PreventCollisionImpulse':
        ('NOT-EMITTED', 'Weapon Slizer.cpp, PS2 0x002FDC20 size 0x8. NO PC BODY -- same census'),
    'cWeaponSensor::@88@PreventCollisionImpulse':
        ('NOT-EMITTED', 'Weapon Slizer.cpp, PS2 0x002FDC60 size 0x8. NO PC BODY -- same census. Its '
                        'siblings cWeaponSensor @88@ UpdatePhysics 0x0048d9f0 and PreparePhysics '
                        '0x0048da00 ARE rowed'),
    'cWheel::@88@StoreSpecialContact':
        ('NOT-EMITTED', 'Wheel.cpp, PS2 0x00222E00 size 0x8. NO PC BODY -- same census. cWheel is the '
                        'sharpest case: FOUR of its shape-B entries have no thunk while its '
                        '@88@ UpdatePhysics 0x004cd780 and @88@ PreparePhysics 0x004cd790 both do'),
    'cWheel::@88@PreventCollisionImpulse':
        ('NOT-EMITTED', 'Wheel.cpp, PS2 0x00222E10 size 0x8. NO PC BODY -- same census'),
    'cWheel::@88@CanBePutToSleep':
        ('NOT-EMITTED', 'Wheel.cpp, PS2 0x00222E40 size 0x8. NO PC BODY -- same census'),
    'cWheel::@88@ZeroKineticEnergy':
        ('NOT-EMITTED', 'Wheel.cpp, PS2 0x00222E50 size 0x8. NO PC BODY -- same census'),
    'cSkeleton::@88@CanBePutToSleep':
        ('NOT-EMITTED', 'skeleton.cpp, PS2 0x00220BF0 size 0x8. NO PC BODY -- same census. Its '
                        'siblings cSkeleton @88@ UpdatePhysics 0x00493420 and PreparePhysics '
                        '0x00493430 ARE rowed'),
    # ------------------------------------------------------------------------------------------
    # t622 -- Car AI.cpp. THE TWO INTERMEDIATE BASE LAYERS ARE FULLY COLLAPSED ON PC.
    #
    # cLegoAIObject and cAIObject sit between the four concrete AI objects and cObject. On PS2 both
    # have their own vtable (.vtables 0x0039BEA0 size 0x78, 0x0039BF20 size 0x64) and therefore real
    # bodies for a destructor and a set of trivial virtuals. On PC NEITHER TABLE EXISTS, so none of
    # these twelve symbols has a slot to be reached through and none is emitted.
    #
    # This is a POSITIVE ENUMERATION over the closed set of vptr-store sites, not a failure to find
    # a table -- that distinction is the bar set at t617/t618 and it is what makes these suppressions
    # legitimate. Four independent measurements, all agreeing:
    #
    #  (1) EVERY vptr store in the AI cluster was enumerated. Scanning 0x00453400..0x0045b400 for
    #      every mov [reg],imm32 whose immediate lands in .rdata yields EXACTLY FIVE distinct vtable
    #      constants: 0x00531f30 cBergAIObject, 0x00531fd4 cBonusAIObject, 0x00532180 cCarAIObject,
    #      0x0053226c cMechAIObject, and 0x00532310 cCinematicCamera (an unrelated neighbouring
    #      class). FOUR concrete AI classes and nothing else -- no fifth table in this hierarchy is
    #      ever installed anywhere.
    #  (2) ALL THREE reachable derived constructors are the SAME SHAPE BYTE FOR BYTE and each calls
    #      cObject::cObject 0x004a2e20 DIRECTLY, with NO intermediate base-constructor call, then
    #      makes EXACTLY ONE vtable store -- its own: cCarAIObject 0x00455ca0 stores 0x00532180,
    #      cMechAIObject 0x00459910 stores 0x0053226c, cBergAIObject 0x00453480 stores 0x00531f30.
    #  (3) THE DESTRUCTOR SIDE COLLAPSES IDENTICALLY. cCarAIObject scalar-deleting dtor 0x00455d20
    #      stores only 0x00532180 and then calls cObject::~cObject 0x004a2ed0 DIRECTLY, with no base
    #      destructor call in between.
    #  (4) The oracle has registration classes for exactly the four CONCRETE AI objects
    #      (cRegisterBergAIObject, cRegisterBonusAIObject, cRegisterCarAIObject,
    #      cRegisterMechAIObject) and NONE for either base, and every one of the trivials below is
    #      overridden in each derived class (measured t617), so nothing else could reference them.
    #
    # cBonusAIObject appeared here only as an ADDRESS in an enumeration; its vtable contents were
    # not consulted, so the Bonusgame AI.cpp hold is respected.
    'cLegoAIObject::~cLegoAIObject()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x0027C5A0 size 0x70. INLINED into the derived destructors: '
                        'no cLegoAIObject vtable exists on PC to be restored, and the one reachable '
                        'derived dtor 0x00455d20 goes straight to cObject::~cObject. See the t622 '
                        'enumeration above'),
    'cAIObject::~cAIObject()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x0027C610 size 0x60. INLINED, same evidence -- structurally '
                        'identical to the cLegoAIObject dtor after its vptr store'),
    'cLegoAIObject::InitialiseObject()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x00281420 size 0x8. Virtual with NO PC VTABLE SLOT because '
                        'cLegoAIObject::__vt is never installed anywhere (t622 enumeration)'),
    'cLegoAIObject::ResetObject()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x00281430 size 0x8. NO PC VTABLE SLOT -- same t622 evidence'),
    'cLegoAIObject::UpdateObject(float)':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x00281440 size 0x8. NO PC VTABLE SLOT -- same t622 evidence'),
    'cLegoAIObject::GetObjectSize()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x00281450 size 0x8. NO PC VTABLE SLOT -- same t622 evidence'),
    'cLegoAIObject::StartSequenceInitiated()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x00281460 size 0x8. NO PC VTABLE SLOT -- same t622 evidence'),
    'cLegoAIObject::PinkMe()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x00281470 size 0x8. NO PC VTABLE SLOT -- same t622 evidence'),
    'cAIObject::InitialiseObject()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x002814C0 size 0x8. Virtual with NO PC VTABLE SLOT because '
                        'cAIObject::__vt is never installed anywhere (t622 enumeration)'),
    'cAIObject::ResetObject()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x002814D0 size 0x8. NO PC VTABLE SLOT -- same t622 evidence'),
    'cAIObject::UpdateObject(float)':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x002814E0 size 0x8. NO PC VTABLE SLOT -- same t622 evidence'),
    'cAIObject::GetObjectSize()':
        ('NOT-EMITTED', 'Car AI.cpp, PS2 0x002814F0 size 0x8. NO PC VTABLE SLOT -- same t622 evidence'),
    # ------------------------------------------------------------------------------------------
    # t624 -- AI System.cpp. FOUR REAL DESTRUCTORS ELIDED; VTABLE SLOT 0 GOES STRAIGHT TO cObject.
    #
    # TWO INDEPENDENT MEASUREMENTS, WITH A WORKED POSITIVE CONTROL IN THE SAME COMPILAND.
    #
    #  (1) SLOT. Each class PC vtable was reached from the constructor that installs it (the class of
    #      each constructor was itself proved at t623 from its rowed oracle-named register factory).
    #      Slot 0 of cAISupervisor 0x00535e14, cAISection 0x00535d6c, cKillBox 0x00535f0c and
    #      cKillSphere 0x00535ea8 is, in ALL FOUR CASES, the SAME address 0x004534e0 -- the shared
    #      cObject scalar-deleting destructor. None of them points at a class-specific destructor.
    #  (2) SEMANTICS. 0x004534e0 (0x1e bytes) is push esi / mov esi,ecx / call 0x004a2ed0
    #      cObject::~cObject() / test byte [esp+8],1 / conditional call 0x004a41b0 operator delete /
    #      ret 4. It makes NO VTABLE STORE, so no class-specific destruction step runs at all.
    #  (3) THE VPTR-RESTORE COUNT, an enumeration over the closed set of vtable-pointer writes. A real
    #      destructor restores its own vptr, so a class that HAS one shows TWO install sites of its own
    #      vtable constant in .text. Measured across the family: cAISupervisor 1 (0x004b6039, its
    #      ctor), cAISection 1 (0x004b56c3), cKillBox 1 (0x004b6eec), cKillSphere 1 (0x004b6e2f) --
    #      construction only. The CONTROL cAIQuad, which DOES have a real destructor, shows TWO:
    #      0x004b583f (ctor) and 0x004b5a52 (its real destructor 0x004b5a50, an 11-byte
    #      mov [ecx],0x00535dc0 then tail-jump to cObject::~cObject). The control is what makes this a
    #      measurement rather than a failure to find: the test demonstrably FIRES when a dtor exists.
    #
    # So on PC these four destructors have no body: the trivial derived destructor (restore vptr, then
    # chain to the base) was elided because the vptr store is dead during destruction, leaving the
    # class-specific path identical to cObject and reachable only through the shared 0x004534e0.
    'cAISupervisor::~cAISupervisor()':
        ('NOT-EMITTED', 'AI System.cpp, PS2 0x002C5420 size 0x60. Its PC vtable 0x00535e14 has slot 0 = '
                        '0x004534e0 (cObject shared scalar-deleting dtor) and its vtable constant has '
                        'exactly ONE install site 0x004b6039, the constructor. See the t624 evidence '
                        'above; cAIQuad is the positive control'),
    'cAISection::~cAISection()':
        ('NOT-EMITTED', 'AI System.cpp, PS2 0x002C54B0 size 0x60. PC vtable 0x00535d6c slot 0 = '
                        '0x004534e0; ONE install site 0x004b56c3, the constructor -- same t624 evidence'),
    'cKillBox::~cKillBox()':
        ('NOT-EMITTED', 'AI System.cpp, PS2 0x002C5550 size 0x60. PC vtable 0x00535f0c slot 0 = '
                        '0x004534e0; ONE install site 0x004b6eec, inside cRegisterKillBox::MakeGameObj '
                        'where this class constructor was inlined -- same t624 evidence'),
    'cKillSphere::~cKillSphere()':
        ('NOT-EMITTED', 'AI System.cpp, PS2 0x002C55C0 size 0x60. PC vtable 0x00535ea8 slot 0 = '
                        '0x004534e0; ONE install site 0x004b6e2f, inside cRegisterKillSphere::MakeGameObj '
                        'where this class constructor was inlined -- same t624 evidence'),
    # ------------------------------------------------------------------------------------------
    # t629 -- AI System.cpp. FOUR TRIVIAL VIRTUALS THAT FOLDED ONTO AN EXISTING PC BODY.
    #
    # Read from the PC vtables, with the slot index established from ROWED ORACLE-NAMED ANCHORS in the
    # same family before any unanchored slot was trusted:
    #   slot 4  = InitialiseObject()   -- anchored in all six tables
    #   slot 6  = UpdateObject(float)  -- anchored by cKillSphere 0x004b50f0 and cKillBox 0x004b5330
    #   slot 7  = ShutDownObject()     -- anchored in five tables
    #   slot 20 = GetObjectSize()      -- anchored by cKillBox 0x004b6f30, cAISection 0x004b56d0,
    #                                     cAIQuad 0x004b5850, cAISupervisor 0x004b6050
    # Each fold below also carries the SEMANTIC leg (t611: a fold needs SLOT + SEMANTICS), and the two
    # GetObjectSize entries carry a third, independent check described on the entry itself.
    #
    # t629 DEFERRED cKillSphere::GetObjectSize() on an apparent contradiction: slot 20 returns 0x70 while
    # cRegisterKillSphere::MakeGameObj appeared to allocate 0x84. t630 RESOLVED IT -- the contradiction was
    # entirely instrumentation error, TWO compounding bugs, both mine:
    #   (a) I measured the factory using its PS2 size 0xf4 as the PC extent. The true pc_size is 0x7b, so
    #       the 0x84 I read lay PAST the end of the function -- the same PS2-size-as-PC-extent mistake
    #       already recorded at t623 and t626.
    #   (b) My allocation scan only recognised push imm32 (0x68). 0x70 is below 0x80, so MSVC encodes it
    #       as 6a 70, push imm8 -- an encoding the scanner did not model, the same class of blind spot as
    #       counting jal but not j at t620.
    # Re-measured inside the true extents and recognising both push forms, ALL THREE factories agree with
    # their getters exactly: cKillSphere pushes 0x70 at +0x16 and its getter returns 0x70; cKillBox pushes
    # 0x84 and returns 0x84; cKillSphereSupervisor pushes 0x258 and returns 0x258. The vtable base
    # 0x00535ea8 was also re-derived from the vptr store at +0x3d, inside the true 0x7b extent, and stands.
    'cAISupervisor::UpdateObject(float)':
        ('0x004047a0', 'AI System.cpp, PS2 0x002C3C50 size 0x8. FOLD. cAISupervisor PC vtable 0x00535e14 '
                       'slot 6 (= UpdateObject, anchored by the rowed cKillSphere and cKillBox entries in '
                       'the same slot) holds 0x004047a0, which is rowed as cLegoUniqueBlocks::'
                       'UpdateObject(float). SEMANTICS: that body is 33 c0 c2 04 00 -- xor eax,eax then '
                       'ret 4, i.e. a do-nothing one-argument override, which is what an 8-byte PS2 '
                       'UpdateObject(float) trivial compiles to. Same signature on both names, so the '
                       'fold is between two identical do-nothing UpdateObject(float) overrides'),
    'cKillSphereSupervisor::UpdateObject(float)':
        ('0x00403900', 'AI System.cpp, PS2 0x002C5530 size 0x8. FOLD onto the shared ICF hub. '
                       'cKillSphereSupervisor PC vtable 0x00535d18 slot 6 holds 0x00403900, whose body is '
                       '33 c0 c2 04 00 -- the one-argument return-zero hub. Same slot anchoring and same '
                       'semantics as the cAISupervisor entry above; the two hubs are byte-identical bodies '
                       'that the linker happened to keep at two addresses'),
    'cKillSphereSupervisor::GetObjectSize()':
        ('0x0048e510', 'AI System.cpp, PS2 0x002C5540 size 0x8. FOLD. cKillSphereSupervisor PC vtable '
                       '0x00535d18 slot 20 (= GetObjectSize, anchored by FOUR rowed entries in the same '
                       'slot) holds 0x0048e510, rowed as cWeaponThunderBall::GetObjectSize(), whose body '
                       'is b8 58 02 00 00 c3 -- return 0x258. THIRD, INDEPENDENT CHECK: GetObjectSize '
                       'returns the class allocation size, proven on the rowed anchor cKillBox where '
                       'GetObjectSize returns 0x84 and cRegisterKillBox::MakeGameObj allocates 0x84. Here '
                       'cRegisterKillSphereSupervisor::MakeGameObj allocates 0x258, matching the folded '
                       'body exactly'),
    # t630 -- SLOT 5 = ReInitialisable, ANCHORED FROM THE PS2 SIDE. No rowed ReInitialisable exists
    # anywhere in the ledger, and cTerrain2 could not anchor it (its table has a different layout --
    # its slot 4 is not InitialiseObject). The PS2 vtables settle it instead. cAISupervisor::__vt
    # 0x0039CDA0 and cKillSphereSupervisor::__vt 0x0039CEC0 are both 23 words with the usual gcc
    # two-word header, so PS2 INDEX MINUS 2 IS THE PC SLOT INDEX. That mapping is confirmed on EIGHT
    # independent slots, not assumed: PS2 [2]/[3]/[6]/[8]/[9]/[14]/[20]/[22] = destructor,
    # StoreSubFrameState, InitialiseObject, UpdateObject(float), ShutDownObject, Render,
    # LinkToOcclusion and GetObjectSize -- and every one lands on the PC slot already anchored for it
    # (0, 1, 4, 6, 7, 12, 18, 20). PS2 index [7] therefore maps to PC slot 5, and index [7] holds
    # ReInitialisable in both tables.
    # ------------------------------------------------------------------------------------------
    # t631 -- Explosion Effects.cpp. TWO TRIVIAL Shutdown OVERRIDES THAT FOLDED.
    #
    # The effect vtable is six slots. PS2 effect tables are 8 words with the gcc two-word header, so
    # PS2 index minus 2 is the slot index: [2] Initialise, [3] Update, [4] Render, [5] RenderDirectly,
    # [6] Shutdown, [7] Reinitialise. cExplosionFireball is a COMPLETE positive control -- all six of
    # its PS2 entries are already rowed on PC, and its PC table at .rdata 0x00532de0 matches the
    # mapping slot for slot with nothing left over.
    # ------------------------------------------------------------------------------------------
    # t632 -- Explosion Effects.cpp. cExplosionCampFire AND cExplosionSparks: EIGHT TRIVIALS, ALL FOLDED.
    #
    # These two classes are the only ones in the family whose Initialise/Update/Render/Shutdown are ALL
    # 8-byte PS2 trivials, and on PC they own the two BYTE-IDENTICAL six-word tables at .rdata
    # 0x00532d68 and 0x00532d98:
    #     [0] 0x00479030  [1] 0x00473140  [2] 0x00479030  [3] 0x00403930  [4] 0x00479030  [5] 0x004038d0
    #
    # SLOT MAPPING, established at t631 and unchanged: PS2 effect tables are 8 words with the gcc
    # two-word header, so index minus 2 gives slot 0 Initialise, 1 Update, 2 Render, 3 RenderDirectly,
    # 4 Shutdown, 5 Reinitialise. cExplosionFireball is a COMPLETE positive control -- all six of its
    # entries are rowed on PC and its table matches the mapping with nothing left over.
    #
    # SEMANTICS, each slot checked against what the signature requires:
    #   0x00479030 is a single c3, a bare return -- correct for the void nullary Initialise, Render and
    #     Shutdown.
    #   0x00473140 is 33 c0 c3, xor eax,eax then ret -- correct for Update, which unlike the others
    #     RETURNS a value. That it differs from the other three in exactly the way the signature
    #     predicts is itself a check on the mapping.
    #   0x00403930 is c2 04 00, one-arg void -- correct for RenderDirectly(void*).
    #   0x004038d0 is c3 -- correct for the nullary Reinitialise.
    #
    # WHICH TABLE IS WHICH, STATED HONESTLY: the two tables are BYTE-IDENTICAL, so their CONTENT cannot
    # separate them. The assignment below comes from vtable EMISSION ORDER with an anchor between the
    # twins -- PS2 Sparks 0x0039E160 < ScreenFlash 0x0039E180 < CampFire 0x0039E280 < HotFragments
    # 0x0039E2C0 < Fireball 0x0039E2E0, and PC 0x00532d68 < ScreenFlash 0x00532d80 < 0x00532d98 <
    # HotFragments 0x00532dc8 < Fireball 0x00532de0. Three of those five are independently rowed and
    # the order is preserved exactly, and crucially the ANCHORED ScreenFlash sits BETWEEN the two
    # twins on both platforms, so a transposition would have to cross an anchor.
    # ⚠ THIS IS STILL AN ORDER ARGUMENT AND IS LABELLED AS ONE. It is load-bearing for NOTHING here:
    # because the two tables are identical, CampFire and Sparks receive exactly the same fold targets
    # either way, so swapping the assignment would not change a single entry below. No claim is made
    # to have discriminated them by content.
    'cBoulderObject::~cBoulderObject()':
        ('0x004bcea0', 'Explosion Effects.cpp, PS2 0x002EECE0 size 0x6c. FOLD onto '
                       'cGeneralMobile::~cGeneralMobile(). SLOT: the cBoulderObject PC vtable is '
                       '0x00532e48, found from the vptr store at 0x00473ac6 inside its constructor at '
                       '0x00473ab0, and its slot-to-slot alignment with PS2 cBoulderObject::__vt '
                       '0x0039E1A0 is confirmed on SIX independent anchors (slots 1, 4, 8, 9, 18, 19). '
                       'Slot 0 holds 0x00473b10, which is the scalar-deleting destructor -- MSVC puts '
                       '??_G where gcc puts the real destructor -- and that body calls 0x004bcea0, i.e. '
                       'cGeneralMobile::~cGeneralMobile(), directly. '
                       'SEMANTICS, via the t624 vptr-restore test: a real destructor restores its own '
                       'vptr, so a class with one shows TWO install sites of its vtable constant. '
                       '0x00532e48 has exactly ONE, at 0x00473ac6 in the constructor. Construction only, '
                       'no destructor body -- the trivial derived destructor was elided and destruction '
                       'goes straight to the cGeneralMobile base'),
    'cBonusAIObject::UpdateObject(float)':
        ('0x00403900', 'Bonusgame AI.cpp, PS2 0x002D2570 size 0x248. STUBBED ON PC -- the method is a '
                       'real 0x248 body on PS2 and a do-nothing on PC. '
                       'SLOT: PS2 cBonusAIObject::__vt 0x0039D5F0 index [8] = slot 6 holds '
                       'UpdateObject(float) 0x002d2570, while PC cBonusAIObject::__vt 0x005302fc slot 6 '
                       'holds 0x00403900. The PC slot indexing is verified on FIVE class-specific slots '
                       'of the same table: 0 = 0x0041c400 (its scalar-deleting destructor), 4 = '
                       '0x0041c430 (its InitialiseObject), 5 = the return-zero hub against PS2 '
                       'cObject::ReInitialisable, 7 = 0x0041c4d0 (the inherited fold corrected at t642), '
                       '20 = 0x0041c3f0 (its GetObjectSize). '
                       'SEMANTICS: 0x00403900 is 33 c0 c2 04 00 -- xor eax,eax then ret 4, the '
                       'ONE-ARGUMENT return-zero hub, which is exactly the right shape for a stubbed '
                       'UpdateObject(float) and NOT the shape of any 0x248 body. '
                       'THIS IS WHAT INVALIDATED t643. A 6-for-6 gap alignment with a perfect arity '
                       'sequence had been built here; once this stub is subtracted only FOUR real bodies '
                       'should precede the ChaseStuff anchor while FIVE are present, which exposed '
                       '0x00454eb0 (ret 4, zero callers) as a FOREIGN body with no cBonusAIObject '
                       'counterpart. That body is deliberately left unrowed'),
    'cExplosionRenderer::Reinitialise()':
        ('0x004038d0', 'Explosion Effects.cpp, PS2 0x002EECD0 size 0x8. FOLD onto the shared bare-ret hub. '
                       'SLOT: this is the BASE effect Reinitialise, and the PS2 tables show exactly which '
                       'classes inherit it rather than overriding -- cExplosionBlastRing::__vt index [7], '
                       'cExplosionCampFire::__vt [7] and cExplosionSparks::__vt [7] all point at '
                       '0x002EECD0 itself, while Fireball, HotFragments, ScreenFlash and SmokingDebris '
                       'each point at their OWN Reinitialise. On PC, slot 5 of all three inheriting '
                       'tables -- BlastRing 0x00532e98, and the two twin tables 0x00532d68 and '
                       '0x00532d98 -- holds 0x004038d0. Three inheriting classes agreeing on one address '
                       'while four overriding classes point elsewhere is the whole discrimination. '
                       'SEMANTICS: 0x004038d0 is a single c3, a bare return, correct for a nullary void '
                       'base implementation that does nothing'),
    'cExplosionCampFire::Initialise()':
        ('0x00479030', 'Explosion Effects.cpp, PS2 0x002ED310 size 0x8. FOLD onto a bare-ret body '
                       '(rowed as cMenuItem::ShutDown). Slot 0 of the twin table -- see the t632 block'),
    'cExplosionCampFire::Update()':
        ('0x00473140', 'Explosion Effects.cpp, PS2 0x002ED320 size 0x8. FOLD onto a return-zero body. '
                       'Slot 1 of the twin table; the return-zero shape rather than a bare ret is what '
                       'the Update signature predicts -- see the t632 block'),
    'cExplosionCampFire::Render()':
        ('0x00479030', 'Explosion Effects.cpp, PS2 0x002ED330 size 0x8. FOLD onto a bare-ret body. '
                       'Slot 2 of the twin table -- see the t632 block'),
    'cExplosionCampFire::Shutdown()':
        ('0x00479030', 'Explosion Effects.cpp, PS2 0x002ED340 size 0x8. FOLD onto a bare-ret body. '
                       'Slot 4 of the twin table -- see the t632 block'),
    'cExplosionSparks::Initialise()':
        ('0x00479030', 'Explosion Effects.cpp, PS2 0x002EEC90 size 0x8. FOLD onto a bare-ret body. '
                       'Slot 0 of the other twin table -- see the t632 block'),
    'cExplosionSparks::Update()':
        ('0x00473140', 'Explosion Effects.cpp, PS2 0x002EECA0 size 0x8. FOLD onto a return-zero body. '
                       'Slot 1 of the other twin table -- see the t632 block'),
    'cExplosionSparks::Render()':
        ('0x00479030', 'Explosion Effects.cpp, PS2 0x002EECB0 size 0x8. FOLD onto a bare-ret body. '
                       'Slot 2 of the other twin table -- see the t632 block'),
    'cExplosionSparks::Shutdown()':
        ('0x00479030', 'Explosion Effects.cpp, PS2 0x002EECC0 size 0x8. FOLD onto a bare-ret body. '
                       'Slot 4 of the other twin table -- see the t632 block'),
    'cExplosionHotFragments::Shutdown()':
        ('0x004718c0', 'Explosion Effects.cpp, PS2 0x002EC590 size 0x10. FOLD onto '
                       'cExplosionFireball::Shutdown(). SLOT: the cExplosionHotFragments PC vtable at '
                       '.rdata 0x00532dc8 has FOUR slots already rowed to that exact class -- '
                       'Initialise 0x00471450, Update 0x004714d0, Render 0x004715d0, Reinitialise '
                       '0x00471480 -- so the table identity is not in question, and its slot 4 '
                       '(Shutdown) holds 0x004718c0, which is rowed as cExplosionFireball::Shutdown(). '
                       'SEMANTICS: that body is 8b 01 ff 60 14 -- mov eax,[ecx] then jmp [eax+0x14], a '
                       'five-byte virtual tail-dispatch carrying no class-specific work at all. Both '
                       'PS2 originals are 0x10 bytes, so the two Shutdown overrides compiled to the same '
                       'body and the linker folded them'),
    'cExplosionBlastRing::Shutdown()':
        ('0x00479030', 'Explosion Effects.cpp, PS2 0x002ED010 size 0x8. FOLD onto a bare-ret body. '
                       'SLOT: the cExplosionBlastRing PC vtable at .rdata 0x00532e98 has THREE slots '
                       'already rowed to that exact class -- Initialise 0x00471b80, Update 0x00471bc0, '
                       'Render 0x00471c30 -- and its slot 4 (Shutdown) holds 0x00479030, which is rowed '
                       'as cMenuItem::ShutDown(). SEMANTICS: that body is a single c3, a bare return, '
                       'which is what an 8-byte PS2 do-nothing Shutdown compiles to. The fold is between '
                       'two empty shutdown overrides that happen to share a name shape'),
    'cAISupervisor::ReInitialisable()':
        ('0x00403910', 'AI System.cpp, PS2 0x002C5480 size 0x8. FOLD onto the shared return-zero hub. '
                       'SLOT: PS2 cAISupervisor::__vt 0x0039CDA0 index [7] is ReInitialisable, and index '
                       'minus 2 = PC slot 5 under a mapping verified on eight other slots of the same '
                       'two tables. PC vtable 0x00535e14 slot 5 holds 0x00403910. SEMANTICS: that body is '
                       '33 c0 c3 -- return 0, i.e. a nullary predicate answering false, which is exactly '
                       'the shape of a ReInitialisable() override that declines re-initialisation. The '
                       'sibling classes in this family that answer true instead point slot 5 at '
                       '0x00403920 (return 1), so the slot discriminates the two answers as expected'),
    'cKillSphereSupervisor::ReInitialisable()':
        ('0x00403910', 'AI System.cpp, PS2 0x002C5520 size 0x8. FOLD onto the shared return-zero hub. '
                       'SLOT: PS2 cKillSphereSupervisor::__vt 0x0039CEC0 index [7] is ReInitialisable; '
                       'the same index-minus-2 mapping, independently confirmed on that table by its own '
                       'InitialiseObject 0x002C2E20 at [6], UpdateObject 0x002C5530 at [8], '
                       'ShutDownObject 0x002C2E70 at [9] and GetObjectSize 0x002C5540 at [22]. PC vtable '
                       '0x00535d18 slot 5 holds 0x00403910, body 33 c0 c3 -- return 0. Same evidence '
                       'shape as the cAISupervisor entry above'),
    'cKillSphere::GetObjectSize()':
        ('0x0045fa20', 'AI System.cpp, PS2 0x002C5620 size 0x8. FOLD. cKillSphere PC vtable 0x00535ea8 '
                       '-- re-derived at t630 from the vptr store at +0x3d inside the TRUE 0x7b extent of '
                       'cRegisterKillSphere::MakeGameObj -- has slot 20 (= GetObjectSize, anchored by FOUR '
                       'rowed entries in the same slot) holding 0x0045fa20, rowed as '
                       'cNPCTextManager::GetObjectSize(), whose body is b8 70 00 00 00 c3 -- return 0x70. '
                       'THIRD, INDEPENDENT CHECK, which initially APPEARED TO FAIL and did not: '
                       'GetObjectSize returns the class allocation size, and cRegisterKillSphere::'
                       'MakeGameObj pushes 6a 70 at +0x16, i.e. 0x70, matching exactly. At t629 this read '
                       'as 0x84 against 0x70 because the factory was measured with its PS2 size 0xf4 '
                       'instead of its true pc_size 0x7b, AND because the scanner only recognised push '
                       'imm32 while 0x70 is encoded as push imm8. Both bugs are fixed and all three '
                       'factories in this family now agree with their getters'),
    'cRegisterAISupervisor::GetVersionNum()':
        ('0x004ba110', 'AI System.cpp, PS2 0x002C5B60 size 0x8. FOLD. The registration-class vtable layout '
                       'was anchored by THREE independent classes that have a ROWED '
                       'ConvertInitDataToNewFormat -- cRegisterCamera at .rdata 0x00535ffc, cRegisterSea at '
                       '0x00537310 and cRegisterSplineLinker at 0x00536b1c -- all three showing the same '
                       'four-word shape: 0x0040ec90 stub, MakeGameObj, GetVersionNum, '
                       'ConvertInitDataToNewFormat. cRegisterAISupervisor matches that shape exactly at '
                       '0x00535e68..0x00535e78 with its rowed MakeGameObj 0x004b6c80 in the anchor '
                       'position, so its GetVersionNum slot is 0x00535e70 = 0x004ba110, rowed as '
                       'cCamera::GetCameraMode(). SEMANTICS: that body is b8 03 00 00 00 c3 -- return 3, a '
                       'nullary constant int getter, exactly the shape of a version-number accessor'),

    # t659 -- Secondaries.cpp. TWO TRIVIAL DERIVED DESTRUCTORS FOLDED ONTO cObject's OWN ??_G.
    # SLOT: both classes' PC vtables carry cObject::~cObject() [??_G] 0x004534e0 in SLOT 0, where a
    # class with its own emitted destructor would carry its own. cAmbientLight's table is 0x00530584
    # (identified t659 by its slot 4 = cAmbientLight::InitialiseObject 0x0042a360); cLegoUniqueBlocks'
    # is 0x0052f68c (slot 4 = the rowed cLegoUniqueBlocks::InitialiseObject 0x00404300). Both tables
    # are installed from inside cSecondaryManager::StartFrontEnd(int) 0x004297d0, which inlines the
    # construction of exactly three objects -- these two and a cWorld.
    # SEMANTICS: the PS2 bodies do NOTHING of their own. Each is 0x60 bytes with exactly TWO jals --
    # cObject::~cObject() 0x00216170 then operator delete(void*) 0x002006a0 -- which is the pure
    # base-then-delete shape. With no derived work, MSVC's scalar-deleting destructor for the derived
    # class is byte-identical to cObject's and ICF folds onto it.
    # NEGATIVE CONTROL IN THE SAME FAMILY, DELIBERATELY NOT SUPPRESSED: cDirectionalLight::~cDirectionalLight
    # PS2 0x002A1A80 is 0x74 with THREE jals -- it also calls cLight::DeleteLight() 0x00222f20 -- so it
    # has real derived work and must NOT be folded. It stays open.
    'cAmbientLight::~cAmbientLight':
        ('0x004534e0', 'Secondaries.cpp, PS2 0x002A1A20 size 0x60. FOLD onto cObject::~cObject [??_G]. '
                       'SLOT: slot 0 of its own vtable 0x00530584. SEMANTICS: the PS2 dtor calls only '
                       'cObject::~cObject then operator delete -- no class-specific work -- so the '
                       'derived scalar-deleting destructor is byte-identical to the base one. See the '
                       't659 block for the negative control that was NOT suppressed'),
    'cLegoUniqueBlocks::~cLegoUniqueBlocks':
        ('0x004534e0', 'Secondaries.cpp, PS2 0x002A1B00 size 0x60. FOLD onto cObject::~cObject [??_G]. '
                       'SLOT: slot 0 of its own vtable 0x0052f68c, whose slot 4 is the already-rowed '
                       'cLegoUniqueBlocks::InitialiseObject 0x00404300. SEMANTICS: identical two-jal '
                       'base-then-delete shape to cAmbientLight above'),

    # t705 -- Menu Items.cpp. THE TWELVE WIDGET Initialise/ShutDown STUBS, CLOSED IN ONE PASS BY READING
    # THE VTABLES. Every one of the six derived widget classes declares Initialise(cFont*) and ShutDown()
    # in LR2.MAP at PS2 size 8 -- two MIPS instructions, i.e. a tail-call forwarder to the base. On PC no
    # such forwarder exists: the vtable slot simply names the base body.
    #
    # MEASURED, all six tables, slots -2 and -1 (probe705.py / probe705b.py):
    #   cStringSelect 0x0052fb08 | cSlider 0x0053022c | cDial 0x0053024c
    #   cYesNo        0x00530268 | cNumberSelect 0x0053035c | cOnOff 0x00530374
    # every one holds -2 -> 0x00416b80 cMenuItem::Initialise(cFont*) and -1 -> 0x00479030
    # cMenuItem::ShutDown(), both ALREADY ROWED and byte-DONE.
    #
    # NEGATIVE CONTROL IN THE SAME BATCH: those same six tables DISAGREE on every other slot -- -3
    # (FindMenuItemBounds), +0 (End), +1 (Update) and +2 (SetClipWindow) are all six-way distinct. So
    # these are six independent tables that each override four slots and inherit two; the -2/-1 identity
    # is real per-slot inheritance, not two tables that happen to be copies of each other.
    #
    # AND NO BODY IS HIDING BEHIND A JUMP: a whole-.text e9 scan finds exactly two thunks reaching either
    # base address, 0x00460a56 and 0x004bce05. Neither is a bare forwarder -- one is `add ecx,0x1ef8`
    # (an MI adjustor) and the other `mov ecx,0x67a090` (a singleton forwarder) -- and no widget vtable
    # slot lands within 16 bytes of either. A derived empty override would need neither prefix, because
    # it already has this in ecx. (The first form of that check asserted ZERO thunks and FIRED; it was
    # retargeted to the claim actually needed, not deleted.)
    # t721: the cDial and cSlider vtable anchors below were SWAPPED -- written at t705, before
    # t709-t716 established that those two labels were reversed, and never revisited. The PS2
    # addresses were always right (they came from the map); only the PC anchors moved. Re-derived
    # from bytes: cDial vptr 0x00530220 so its Initialise slot is 0x00530224 and the anchor here
    # (vptr+0xc) is 0x0053022c; cSlider vptr 0x00530240 gives 0x0053024c. The four classes below
    # that were never mislabelled all already agreed with vptr+0xc, which is the control.
    'cDial::Initialise':
        ('0x00416b80', 'Menu Items.cpp, PS2 0x002A8160 size 8 (tail-call forwarder). NOT EMITTED on PC: '
                       'vtable 0x0053022c slot -2 names the base cMenuItem::Initialise directly'),
    'cSlider::Initialise':
        ('0x00416b80', 'Menu Items.cpp, PS2 0x002A8B10 size 8. Same shape; vtable 0x0053024c slot -2'),
    'cOnOff::Initialise':
        ('0x00416b80', 'Menu Items.cpp, PS2 0x002A93F0 size 8. Same shape; vtable 0x00530374 slot -2'),
    'cYesNo::Initialise':
        ('0x00416b80', 'Menu Items.cpp, PS2 0x002A9AC0 size 8. Same shape; vtable 0x00530268 slot -2'),
    'cNumberSelect::Initialise':
        ('0x00416b80', 'Menu Items.cpp, PS2 0x002AA5C0 size 8. Same shape; vtable 0x0053035c slot -2'),
    'cStringSelect::Initialise':
        ('0x00416b80', 'Menu Items.cpp, PS2 0x002AAC50 size 8. Same shape; vtable 0x0052fb08 slot -2'),
    'cDial::ShutDown':
        ('0x00479030', 'Menu Items.cpp, PS2 0x002A8170 size 8 (tail-call forwarder). NOT EMITTED on PC: '
                       'vtable 0x0053022c slot -1 names the base cMenuItem::ShutDown, a 1-byte bare ret'),
    'cSlider::ShutDown':
        ('0x00479030', 'Menu Items.cpp, PS2 0x002A8B20 size 8. Same shape; vtable 0x0053024c slot -1'),
    'cOnOff::ShutDown':
        ('0x00479030', 'Menu Items.cpp, PS2 0x002A9400 size 8. Same shape; vtable 0x00530374 slot -1'),
    'cYesNo::ShutDown':
        ('0x00479030', 'Menu Items.cpp, PS2 0x002A9AD0 size 8. Same shape; vtable 0x00530268 slot -1'),
    'cNumberSelect::ShutDown':
        ('0x00479030', 'Menu Items.cpp, PS2 0x002AA5D0 size 8. Same shape; vtable 0x0053035c slot -1'),
    'cStringSelect::ShutDown':
        ('0x00479030', 'Menu Items.cpp, PS2 0x002AAC60 size 8. Same shape; vtable 0x0052fb08 slot -1'),
    # t721: four more widget classes, whose tables were only identified at t717-t720. Same shape as
    # the six above and verified the same way, from bytes, in one run: PS2 Initialise and ShutDown are
    # both size 8 (a tail-call forwarder MSVC never emits) and the class vtable points its Initialise
    # and ShutDown slots straight at the base 0x00416b80 / 0x00479030. Anchor quoted as vptr+0xc, so
    # slot -2 is Initialise and slot -1 is ShutDown, matching the convention used above.
    # NOT suppressed: cNameEntry::CheckForKeyboardTyping is also PS2 size 8 but occupies no vtable
    # slot, so there is no evidence the PC body is absent -- size alone is not the test.
    'cNameEntry::Initialise':
        ('0x00416b80', 'Name Entry.cpp, PS2 0x0031F980 size 8. Same shape; vtable 0x0053040c slot -2'),
    'cNameEntry::ShutDown':
        ('0x00479030', 'Name Entry.cpp, PS2 0x0031F990 size 8. Same shape; vtable 0x0053040c slot -1'),
    'cLeagueTracks::Initialise':
        ('0x00416b80', 'League Tracks.cpp, PS2 0x00334F40 size 8. Same shape; vtable 0x0052fb50 slot -2'),
    'cLeagueTracks::ShutDown':
        ('0x00479030', 'League Tracks.cpp, PS2 0x00334F50 size 8. Same shape; vtable 0x0052fb50 slot -1'),
    'cLobbyDetailsDisplay::Initialise':
        ('0x00416b80', 'Network menu.cpp, PS2 0x0032CE50 size 8. Same shape; vtable 0x0053046c slot -2'),
    'cLobbyDetailsDisplay::ShutDown':
        ('0x00479030', 'Network menu.cpp, PS2 0x0032CE60 size 8. Same shape; vtable 0x0053046c slot -1'),
    'cPostRaceInfo::Initialise':
        ('0x00416b80', 'Post Race.cpp, PS2 0x00355D70 size 8. Same shape; vtable 0x005304a4 slot -2'),
    'cPostRaceInfo::ShutDown':
        ('0x00479030', 'Post Race.cpp, PS2 0x00355D80 size 8. Same shape; vtable 0x005304a4 slot -1'),

    # t769. NOT a size argument and NOT an absence argument -- the inlined expansion is VISIBLE in
    # the one caller the oracle predicts, which is what earns the suppression.
    'sColour::sColour':
        ('NOT EMITTED', 'Lighting.cpp, PS2 0x003347A0 size 0x28. LR2.MAP tags it '
                        '__ct__7sColourFRC7sColour (func,multidef) = a HEADER INLINE, and nests it '
                        'under MakeGameObj__26cRegisterModelAndSpotLight, its only caller. MSVC '
                        'inlined it exactly there: at 0x004fff1f, inside '
                        'cRegisterModelAndSpotLight::MakeGameObj (0x004ffde0), the three fields are '
                        'copied one by one -- mov [ecx],edx / mov [ecx+4],edx / mov [ecx+8],edx -- '
                        'which is the whole 3-dword copy constructor expanded in place. The t767 '
                        'walk tiles 0x004ff967..0x00500580 flush and the only two bodies in it '
                        'without an oracle name are ruled out as rivals: 0x00500290 is ret 0 (wrong '
                        'arity for a copy constructor) and 0x005004e0 is ret 4 but 0x9d bytes, 3.9x '
                        'the PS2 symbol, and it allocates and registers. Closes Lighting.cpp.'),
}

# ---------------------------------------------------------------------------------------------------
# NAME ALIASES: the PS2 size table spells some entries RAW MANGLED while the ledger spells them
# demangled-with-a-suffix, so a bare Class::Method join misses them and reports a FALSE "unrowed".
# These are ROWED and DO have PC bodies -- unlike KNOWN_NON_WORK above. Verified by address at t319.
# TODO: replace this table with a real `@88@`/`__dt__` demangler.
ALIASES = {
    '@88@__dt__12cBonusPickupFv': 'cBonusPickup::~cBonusPickup',        # rowed 0x004964c0
    'cBonusPickup::@88@UpdatePhysics': 'cBonusPickup::UpdatePhysics',   # rowed 0x004964b0
    '@88@__dt__12cBonusVortexFv': 'cBonusVortex::~cBonusVortex',        # rowed 0x004bcd80
}

# ---------------------------------------------------------------------------------------------------
# PS2-ONLY COMPILANDS -- NOT PC WORK, AND A DIFFERENT CATEGORY FROM KNOWN_NON_WORK.
#
# KNOWN_NON_WORK is about a NAME whose PC body was folded/omitted by the PC compiler. These entries are
# about a whole COMPILAND that was never part of the PC deliverable at all: its every .text symbol is a
# PS2 hardware/platform class. Do NOT move these into KNOWN_NON_WORK -- that would claim the PC compiler
# folded something it never compiled.
#
# The census already excludes any compiland whose FILENAME starts with 'PS2 ' (plus a hand list). t368
# scanned every compiland for "100% of .text symbols are cPS2*/sPS2*/cVram*/cGS* classes" and found
# exactly THREE such compilands whose filename does NOT start with 'PS2 ': GSStream.cpp (already on the
# hand list) and the two below.
#
# ⚠ DO NOT EXTEND THIS TO THE **MIXED** COMPILANDS. The same scan found 14 compilands with SOME
# PS2-platform symbols and some not (Sound Engine.cpp 56/64, IDX File System.cpp 15/20, NVR system.cpp
# 16/18, Control Interface.cpp 4/5, Render Polygon.cpp 3/4, Vram Allocator.cpp 8/13, Vram Handler.cpp
# 9/15, Platform Specific Accelerator.cpp 2/4, and several already-excluded 'PS2 ' ones). Those have
# real PC content and excluding them would silently delete live work.
#
# ⭐⭐ t1221: THE OPPOSITE MISTAKE IS ALSO LIVE -- COINING A PC-ONLY NAME OVER AN ORACLE COMPILAND
# THAT IS SIMPLY UNCLAIMED.  t1220 read the strings in the 0x004ee6d0..0x004f4c40 band and found
# PC-only platform code (DirectSound, DirectShow/CD audio, DirectPlay); the obvious next step was
# to coin names for it the way DirectInput.cpp and Windows Specific.cpp were coined (NEITHER is in
# LR2.MAP -- 0 occurrences each -- so those two really are ours).  Joining every oracle compiland
# that has .text symbols against the PC rows claiming it says otherwise:
#     Network.cpp      34 oracle .text symbols, ZERO PC rows.  ALL 34 are 0x8 or 0xc bytes --
#                      cNetworkManager::Initialise / ::EnumerateSessions / ::CreateSession /
#                      ::TransmitMessage ... a pure FORWARDER FACADE, which is exactly the shape a
#                      method-name sweep never finds.  FOUR of the 34 are already in
#                      KNOWN_NON_WORK, so THIRTY are live.  NOT excluded, and it must not be.
#     Networking.cpp    1 oracle .text symbol, ZERO PC rows.  NOT excluded.
#     Sound Engine.cpp 64 symbols, ONE PC row -- but 56/64 are cSif:: / cPS2SoundEffect:: PS2
#                      hardware classes (the MIXED case listed above).  Its emptiness is NOT a
#                      PC gap.
# ⛔ So "the oracle has nothing here" must be MEASURED against this file and the ledger, never
# inferred from the code looking platform-specific.  ✅ Before coining a PC-only compiland name,
# list the oracle compilands with .text symbols and ZERO PC rows and check none of them occupies
# the role.
PS2_ONLY_COMPILANDS = {
    # t975 -- a whole-compiland platform verdict with MEASURED control bands (t917).
    'Sound Engine External.cpp':
        't917 PS2 SPU AND SIF GLUE, whole-compiland verdict with its control bands MEASURED. All '
        'six oracle symbols are cSoundInterface object-query shims - ObjectGetFromName, '
        'ObjectHasPhysics, ObjectIsMobile, ObjectGetPositionVector, ObjectGetVelocityVector, '
        'ObjectGetDirectionVector, ps2 0x002e7d90..0x002e7f00 - and THREE OF THE SIX TAKE AN '
        'SPU_VECTOR POINTER, the PS2 Sound Processing Unit vector type. A NEUTRAL FILENAME AND A '
        'NEUTRAL CLASS NAME HIDING PLATFORM CODE. Rowed fraction is 0 of 6; measured against both '
        'bands, eight ordinary gameplay compilands run 50 to 94 percent rowed while eleven known- '
        'platform compilands top out at 33 percent, so zero sits inside the platform band and far '
        'below the ordinary floor. All FIFTEEN call sites across the six are owned by Sound '
        'Engine.cpp, itself 1 of 64 rowed, whose classes are cPS2SoundInterface, cPS2SoundEffect '
        'and cSif. The PS2 audio path is SPU hardware driven through the SIF, which the PC build '
        'does not have, so these shims have no PC body BY CONSTRUCTION rather than by inlining or '
        'folding. THE SHARPEST PART: hub row 0x004af2f0 is the ONLY rowed symbol in Sound '
        'Engine.cpp and is in the SAME CLASS, so cSoundInterface demonstrably DOES have a PC '
        'presence - just not these six shims. That is what makes this a per-file verdict and not '
        'a blanket on the class.',
    # t965 round 2 -- compiland-level platform verdicts that were only ever prose.
    'MSLGCC_PS2.LIB staticinitializ':
        't963 PS2 SDK archive member (__register_global_object, __initialize_cpp_rts). The PC '
        'uses the statically linked MSVC CRT registrar instead - cActorFactory::Instance calls '
        '0x00519f5e where the PS2 twin calls __register_global_object.',
    'ScratchPad.cpp':
        't938 CONFIRMED PLATFORM. cScratchMan::Initialise builds 0x700037f0/0x70004000 - a bump '
        'allocator over the EE core 16 KB SCRATCHPAD at 0x70000000, an address that does not '
        'exist on PC. Scan controlled on three certainly-non-platform bodies, none of which '
        'references 0x7000. The whole class is reachable only from a PS2-only static initializer, '
        'and zero of its symbols are rowed.',
    # t833. PS2 SDK ARCHIVE MEMBERS -- added as ONE class, with the control stated rather than
    # per-entry prose, because the argument is identical for every member and is structural.
    # THE ARGUMENT: these are Sony library objects (Libkernl / LIBMPEG / LIBVU0 / libpad / libmc /
    # libcdvd / LIBC and friends). The PC build is Win32 plus DirectX 8 with a STATICALLY LINKED
    # MSVC CRT and imports no Sony runtime at all -- measured at t815, where the entire import
    # table is 162 names across 9 DLLs and contains no C-runtime DLL. So no oracle-named PC body
    # can correspond to any of them.
    # THE CONTROL, recomputed at edit time and asserted before writing: of the .text symbols in
    # these compilands, ZERO are rowed. Contrast the PS2-prefixed TUs, where the same control
    # found SEVEN rowed rows (cRenderer::SunIsVisibleAt, four SetLightInfo, cLight::SwitchLight,
    # cVideoInterface::GetVideoPlayer) -- those are the PS2 VARIANT of a file that also exists on
    # PC and are deliberately NOT included here.
    'LIBC.A abs.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A atof.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A atoi.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A callocr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A closer.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A dtoa.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A errno.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A fflush.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A findfp.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A freer.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A fstatr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A fvwrite.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A fwalk.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A locale.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A lseekr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A makebuf.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A malloc.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A mallocr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A mbtowc_r.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A memchr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A memcmp.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A memcpy.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A memmove.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A memset.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A mlock.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A mprec.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A printf.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A rand.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A readr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A sbrkr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A sprintf.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A stdio.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strcasecmp.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strcat.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strcmp.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strcpy.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strlen.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strlwr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strncasecmp.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strncmp.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strncpy.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strrchr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strstr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strtod.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strtol.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A strupr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A vfprintf.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A vsprintf.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A writer.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBC.A wsetup.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBDEV.A devvif0.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBDEV.A devvif1.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBDEV.A devvu0.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBDEV.A devvu1.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBDMA.A libdma.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A _divdi3.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A _fixdfdi.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A _fixunsdfdi.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A _floatdidf.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A _moddi3.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A _muldi3.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A _udivdi3.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A _umoddi3.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A dp-bit.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGCC.A fp-bit.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph001.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph002.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph003.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph004.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph005.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph006.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph007.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph008.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph009.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph010.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph011.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph012.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph016.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph018.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph019.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph021.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph022.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph026.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph027.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBGRAPH.A graph028.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBIPU.A ipuinit.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBIPU.A libipu.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A e_acos.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A e_atan2.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A e_fmod.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A e_rem_pio2.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A e_sqrt.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A ef_pow.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A ef_rem_pio2.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A ef_sqrt.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A k_cos.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A k_rem_pio2.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A k_sin.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A kf_cos.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A kf_rem_pio2.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A kf_sin.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A kf_tan.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_atan.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_copysign.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_cos.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_fabs.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_floor.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_isinf.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_isnan.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_matherr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_rint.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_scalbn.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A s_sin.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_atan.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_copysign.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_cos.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_fabs.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_finite.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_floor.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_isnan.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_scalbn.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_sin.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A sf_tan.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A w_acos.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A w_atan2.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A w_fmod.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBM.A wf_pow.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBMPEG.A bit.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBMPEG.A csc.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBMPEG.A defhandler.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBMPEG.A init.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBMPEG.A mpc.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBMPEG.A mpeg.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBMPEG.A pack.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPC.A libpc.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk000.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk001.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk002.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk005.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk007.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk011.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk012.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk013.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk014.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk015.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBPKT.A gifpk017.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'LIBVU0.A libvu0.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a cache.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a deci2.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a diei.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a eeloadfile.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a filestub.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a glue.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a initsys.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a intr.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a iopheap.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a iopreset.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a klib.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a kprintf.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a sifcmd.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a sifrpc.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a thread.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'Libkernl.a tty.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'MSLGCC_PS2.LIB __ptmf.o':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'MSLGCC_PS2.LIB arraycondes.o':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'MSLGCC_PS2.LIB mwutils_ps2.o':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'libcdvd.a cdvd000.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'libcdvd.a cdvd047.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'libmc.a libmc.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'libpad.a libpad.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    'libsdr.a sdr_main.o/':
        'PS2 SDK archive member; the PC build imports no Sony runtime, and zero of this '
        'compiland .text symbols are rowed (t833 control).',
    # t368. All THREE .text symbols are cPS2Renderer members, and the class is the PS2's concrete
    # renderer: 136 cPS2Renderer methods exist in LR2.MAP, every other one owned by a 'PS2 *.cpp'
    # compiland (PS2 Rendering / PS2 Lighting / PS2 Renderer Setup). PROOF FROM THE BODY, not the name:
    # SetResourcePreAlloc 0x0035D8D0 calls GetVramHandler__Fv, then
    # BeginRegister__15cPS2VramHandlerFiPv(handler, 0x6ed800, ...) -- the PS2 VRAM allocator at a GS
    # VRAM offset -- then UploadWhiteTexture__12cPS2RendererFv. There is no PC analogue; the PC renderer
    # is DirectX 8. Corroboration: the three names appear NOWHERE else in LR2.MAP, and not one of the
    # 2957 ledger rows mentions cPS2Renderer.
    'Manage Resource.cpp':
        'cPS2Renderer resource/VRAM management; body calls cPS2VramHandler::BeginRegister at GS VRAM '
        '0x6ed800. 136 cPS2Renderer methods in LR2.MAP, all others owned by PS2 *.cpp compilands.',
    # t368. Single .text symbol cPS2AlphaBlending::cPS2AlphaBlending() 0x0031A850 (0x210) plus one
    # .rodata object @1683 -- the whole compiland is one PS2 class's constructor.
    'Alpha Blending.cpp':
        'sole .text symbol is cPS2AlphaBlending::cPS2AlphaBlending(); the entire compiland is that one '
        'PS2 class.',
    # t420. The PS2's SOFTWARE CLIP-AND-RASTERISE PATH. All FOUR .text symbols were enumerated rather
    # than the verdict being inferred from the cPS2 prefix -- per the t411 rule a platform-prefixed
    # class name scopes the verdict to that CLASS, so each entry had to be shown PS2-renderer-internal
    # on its own. Three are cPS2Renderer members (RenderPolygon(cPolygon&) 0x00349CF0,
    # RenderTriangleWithClipUsingKnowns(sDstVert**) 0x0034A360, FilterScreen() 0x0034AB40) and the
    # fourth, LinearInterpolateVert(sClipVert&,sClipVert&,sClipVert&,float,float) 0x0034A270, is a free
    # helper whose ONLY caller in the tree is RenderTriangleWithClipUsingKnowns.
    # THREE STRUCTURAL CONFIRMATIONS, none of them from the filename:
    # (1) SIBLINGS. In LR2.MAP's tree both top-level entries sit at DEPTH 5 inside one run of
    #     cPS2Renderer methods that the oracle ITSELF files under 'PS2 Renderer Setup.cpp' --
    #     SetCustomAlpha, GetCustomAlpha, RenderPolygon (here), RenderTriangleList, SetMirrored,
    #     DisplayBackSurface, EraseBackSurface, SetBackgroundColour, FilterScreen (here). This
    #     compiland's contents are indistinguishable from the ones that carry the PS2 prefix.
    # (2) A GS VRAM CALLEE. FilterScreen's tree children are GetBackBufferAddr__12cPS2Renderer and
    #     InvalidateLastTexture__15cPS2VramHandler -- the same GS VRAM class family that the
    #     'Manage Resource.cpp' entry above rests on.
    # (3) THE VERTEX TYPES ARE PRIVATE TO THE PS2 RASTERISER. sClipVert and sDstVert appear in exactly
    #     TWO compilands in the whole map: this one and 'PS2 Rendering.cpp'. sClipVert occurs nowhere
    #     except LinearInterpolateVert.
    # Corroboration: not one ledger row mentions cPS2Renderer, consistent across all 136 of its methods.
    # SUSPECTED, NOT MEASURED: the PC has no counterpart because its renderer is DirectX 8, which does
    # clipping and rasterisation in hardware, so a software clip/interpolate path has nothing to map to.
    'Render Polygon.cpp':
        'the PS2 software clip-and-rasterise path: three cPS2Renderer members plus LinearInterpolateVert, '
        'whose sClipVert/sDstVert types appear only here and in PS2 Rendering.cpp. Both top-level entries '
        'are depth-5 siblings of cPS2Renderer methods the oracle files under PS2 Renderer Setup.cpp, and '
        'FilterScreen calls cPS2VramHandler::InvalidateLastTexture.',
    # t512 -- THE TWO ARRAY OPERATORS. These are not a PS2 hardware class like the entries above; they
    # are C RUNTIME LIBRARY objects from MSLGCC_PS2.LIB, the Metrowerks PS2 CRT, and the PC deliverable
    # links the MSVC CRT instead, so there is no game source to reconstruct on either side.
    # MEASURED: each compiland has exactly ONE .text entry, 0025BE00 0000001C operator delete[](void*)
    # and 0025BE20 0000001C operator new[](unsigned int). The GAME's own scalar operators are a
    # DIFFERENT pair in a DIFFERENT compiland -- 00200540 operator new and 002006A0 operator delete, both
    # in Memory.cpp, both already rowed byte-DONE at 0x004a4190 and 0x004a41b0 with the correct
    # addresses. WARNING -- until t512 these two entries reported a FALSE OVERLOAD COLLISION against
    # those Memory.cpp rows, because the bare-name normaliser stripped the [] out of 'operator
    # delete[]'; that was a TOOL BUG and is fixed above, not a ledger defect.
    'MSLGCC_PS2.LIB delarrop.o':
        'Metrowerks PS2 CRT array operator delete. Sole .text entry is operator delete[](void*) '
        '0025BE00 0x1c. Not game source; the PC links the MSVC CRT. The game own scalar operator '
        'delete is a separate symbol in Memory.cpp, rowed byte-DONE at 0x004a41b0.',
    'MSLGCC_PS2.LIB newarrop.o':
        'Metrowerks PS2 CRT array operator new. Sole .text entry is operator new[](unsigned int) '
        '0025BE20 0x1c. Not game source; the PC links the MSVC CRT. The game own scalar operator new '
        'is a separate symbol in Memory.cpp, rowed byte-DONE at 0x004a4190.',
    # t525 -- THE PS2 GS VRAM/CLUT TEXTURE MANAGER, found by the t523 $localstatic sweep. Per the t411
    # rule a cPS2-prefixed class name scopes the verdict to that CLASS, so all FIFTEEN .text entries
    # were enumerated and the six NON-cPS2VramHandler ones justified individually:
    #   9 are cPS2VramHandler members (Initialise, FreeTemporaryTextures, BeginRegister,
    #     RegisterTexture, SetTextureClamp, UseTexture, InvalidateLastTexture, PreCacheTextures and
    #     the raw-mangled UsePreCachedTexture__15cPS2VramHandlerFP10cTexHandleP1).
    #   cVramCache::FlushVramCache and cClutController::GetVram -- the compiland OWNS their storage,
    #     .bss ClassData::VramCache 0x608 and .sbss ClassData::pClutControl; a CLUT is PS2 palette RAM.
    #   GetVramHandler(), GetNumGSPages(const cTexUploadInfo&,int&,int&),
    #     Get32BitEquivalentSize(const cTexUploadInfo&,int&,int&) and
    #     DownLoadToDRAM(const cTexUploadInfo&,cTexHandle*) -- free functions that all take the
    #     cTexUploadInfo/cTexHandle types, and GS pages plus GS DRAM are Graphics Synthesizer memory.
    # TYPE LOCALITY, the sClipVert/sDstVert-style test, MEASURED over all 10705 addressed oracle rows:
    # cPS2VramHandler (9), cVramCache (1), cClutController (1), cTexUploadInfo (4), GetVramHandler,
    # GetNumGSPages, Get32BitEquivalentSize and DownLoadToDRAM each occur in EXACTLY ONE compiland,
    # this one. The single shared type cTexHandle occurs in exactly TWO -- this one and the explicitly
    # PS2-prefixed PS2 Render Terrain.cpp.
    # NOT CIRCULAR, AND NOT NEW: the ALREADY-ACCEPTED Manage Resource.cpp entry above rests on
    # GetVramHandler__Fv and BeginRegister__15cPS2VramHandlerFiPv at GS VRAM 0x6ed800, and the
    # Render Polygon.cpp entry rests on cPS2VramHandler::InvalidateLastTexture -- all three of those
    # functions LIVE IN THIS COMPILAND, so this class was already being treated as settled PS2 hardware.
    # Corroboration: ZERO of the 3186 ledger rows mention any of these types, and ZERO rows are owned
    # by this compiland -- it is entirely unreconstructed, consistent with never having a PC body.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes; the argument is type
    # locality plus GS/CLUT hardware semantics plus the PC renderer being DirectX 8, which has no GS
    # VRAM to page, no CLUTs to control and uploads textures through the D3D8 API.
    'Vram Handler.cpp':
        'the PS2 GS VRAM/CLUT texture manager. Nine of the fifteen .text entries are cPS2VramHandler '
        'members; cVramCache::FlushVramCache and cClutController::GetVram own storage in this '
        'compiland (.bss ClassData::VramCache 0x608, .sbss ClassData::pClutControl); the four free '
        'functions all take cTexUploadInfo/cTexHandle and deal in GS pages and GS DRAM. Every one of '
        'those type and function names occurs in EXACTLY ONE compiland in the whole map, this one, '
        'the sole exception being cTexHandle which also appears in PS2 Render Terrain.cpp. The '
        'accepted Manage Resource.cpp and Render Polygon.cpp entries already rest on GetVramHandler, '
        'cPS2VramHandler::BeginRegister and cPS2VramHandler::InvalidateLastTexture, which live here. '
        'No ledger row mentions any of it.',
    # t527 -- THE PS2 MEMORY CARD DRIVER, found by the systematic sweep (scratchpad/ps2sweep526.py).
    # STEP 0, THE t526 REFUTATION CHECK, RUN FIRST AND CLEAN: no ledger row carries a ps2_addr equal to
    # any of this compiland's 18 oracle .text entry addresses, and no row is attributed to it under
    # EITHER owner spelling (bare or the decorated 'Class (File.cpp)' form). That is the check that
    # killed the Sound Engine.cpp candidate; this one survives it.
    # ENUMERATED: 16 of the 18 entries are cPS2NVRInterface members -- ascii2sjis, CreateResource,
    # DestroyResource, ResourceSync, CaptureMemoryCardError, InvalidateMemoryCardCommandBuffer,
    # InterrorgateNVRDevice, OnBootCheck, GetNVRStatusInfo, OpenNVRFile, SeekNVRFile, ReadNVRFile,
    # WriteNVRFile, FormatNVRDevice, CloseNVRFile and the destructor -- plus three more address-less
    # ones in the tree (ASCIINameToSJIS, the ctor, IssueMemoryCardCommand). Per the t411 rule the two
    # entries WITHOUT the cPS2 prefix are justified individually: cNVRInterface::~cNVRInterface() and
    # cNVRInterface::GetNVRSystem() are the ABSTRACT BASE's destructor and singleton factory, and they
    # are emitted here because this compiland owns BOTH vtables (cPS2NVRInterface::__vt AND
    # cNVRInterface::__vt) and the address-less cPS2NVRInterface ctor -- i.e. it is the hierarchy's
    # only instantiation site on the PS2.
    # TYPE LOCALITY, measured over all 10705 addressed oracle rows: cNVRInterface (15), the derived
    # cPS2NVRInterface (19) and the nested sResource (12) each occur in EXACTLY ONE compiland, this
    # one. Unlike Sound Engine.cpp, the base class is NOT shared with any PC-rowed compiland.
    # ITS OWN STORAGE IS SONY HARDWARE STATE: .data cPS2NVRInterface::ascii_table and ascii_k_table
    # (the ASCII-to-Shift-JIS conversion tables the PS2 memory-card filename spec requires),
    # SONY_ErrorStringTable, .sdata SONY_CardMessage, and .bss NVRInterface$2128 0x1120.
    # THE PC SIDE WAS MEASURED, NOT ASSUMED. cSecondaryManager::SaveGame 0x00429370,
    # LoadGame 0x004293b0, CheckMemCardSpace 0x004293d0 and SetMemoryCardSlot 0x004293f0 are all rowed
    # byte-DONE, and reading them shows they only SET A DEFERRED REQUEST CODE into this+0x58 with a
    # pending flag at this+0x5c (4 = save, 3 = load, 5 = check); CheckMemCardSpace merely stores 0 to
    # this+0x250 without consulting any device, and SetMemoryCardSlot just stores the slot index. NOT
    # ONE of the four calls an NVR interface. Those are exactly the functions that would drive it --
    # the PS2's Secondaries.cpp holds a .sbss pNVRResource pointer at 003A2A24 for that purpose.
    # SUSPECTED, NOT MEASURED: the PC's save backend was not located. It plainly HAS one (SaveGame
    # clears a 0x9df0-byte buffer at 0x561b60 and conditionally calls 0x00411740), but no PC body was
    # searched for by bytes. That does not affect this entry: PS2_ONLY_COMPILANDS classifies a
    # COMPILAND, not a class, and NVR system.cpp is the PS2 Sony-memory-card implementation FILE.
    # Whatever services the PC's request codes is a different file, so even if cNVRInterface has a PC
    # twin elsewhere, this compiland is still not PC work.
    'NVR system.cpp':
        'the PS2 Sony memory-card (NVR) driver. 16 of 18 .text entries are cPS2NVRInterface members '
        '(FormatNVRDevice, IssueMemoryCardCommand, InterrorgateNVRDevice, CaptureMemoryCardError, '
        'ascii2sjis and the NVR file ops); the other two are the abstract base cNVRInterface '
        'destructor and GetNVRSystem factory, emitted here because this compiland owns BOTH vtables '
        'and the ctor. cNVRInterface, cPS2NVRInterface and sResource each occur in EXACTLY ONE '
        'compiland in the whole map, this one. Its statics are Sony hardware state: ascii_table and '
        'ascii_k_table for ASCII-to-Shift-JIS, SONY_ErrorStringTable and SONY_CardMessage. On the PC '
        'the four rowed byte-DONE callers -- cSecondaryManager SaveGame, LoadGame, CheckMemCardSpace '
        'and SetMemoryCardSlot -- only set a deferred request code at this+0x58 and never call an NVR '
        'interface. No ledger row implements any entry of this compiland.',
    # t528 -- THE GS VRAM ALLOCATOR THAT SITS UNDER THE ALREADY-EXCLUDED Vram Handler.cpp.
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 13 oracle entry addresses,
    # and no row is attributed under either owner spelling.
    # NEITHER CLASS CARRIES A PLATFORM PREFIX, so per t411 the verdict cannot lean on the name -- and
    # this compiland owns NO .bss/.sdata storage at all, so there is no hardware-state tell either.
    # The case rests entirely on WHO USES IT, which is decisive: ALL THIRTEEN references to cVram and
    # cRamStack anywhere in the map's call tree come from Vram Handler.cpp, which is itself an accepted
    # PS2-ONLY compiland (t525). cPS2VramHandler::BeginRegister calls ReleaseCache, ReleaseVram,
    # ResetTop, ResetBase, SpecifyStack, AllocateLow and Allocate; RegisterTexture calls AllocateCache
    # and QueryNextAddress; DownLoadToDRAM calls AllocateHigh; Initialise calls ReleaseAll and
    # LockBaseAddress; and __sinit_Vram Handler.cpp constructs ClassData::VramMemObject through
    # cVram::cVram(). There is NO other caller in the whole tree.
    # TYPE LOCALITY: cVram (8 rows) and cRamStack (5) each occur in EXACTLY ONE compiland, this one,
    # and no ledger row mentions either. LINK ORDER corroborates: this compiland occupies
    # 002E8750..002E89D4 and Vram Handler.cpp begins at 002E89E0 -- immediately contiguous.
    # WARNING -- A PARSER GAP NEARLY PRODUCED FAKE COUNTER-EVIDENCE HERE. A first pass attributed the
    # cVram constructor to SplineSkeleton.cpp, a PC-rowed compiland, because the tree parser matched
    # symbols with (\S+) and therefore SILENTLY SKIPPED every symbol containing a SPACE -- including
    # the true parent, __sinit_Vram Handler.cpp. Reading the raw tree lines settled it; the fixed
    # parser recovers 200 more tree lines and reports 13 of 13 callers in Vram Handler.cpp.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes. The PC renderer is
    # DirectX 8, which allocates video memory through the D3D8 API rather than handing out raw GS VRAM
    # offsets with an alignment enum.
    'Vram Allocator.cpp':
        'the PS2 GS VRAM allocator beneath the excluded Vram Handler.cpp. 13 .text entries, 8 cVram '
        '(Allocate, AllocateCache, QueryNextAddress, LockBaseAddress, ReleaseCache, ReleaseVram, '
        'ReleaseAll, ctor) and 5 cRamStack (AllocateLow, AllocateHigh, SpecifyStack, ResetBase, '
        'ResetTop). Neither class is platform-prefixed and the compiland owns no storage, so the '
        'verdict rests on usage: ALL THIRTEEN references to either class in the whole call tree come '
        'from Vram Handler.cpp, an accepted PS2-ONLY compiland -- BeginRegister, RegisterTexture, '
        'DownLoadToDRAM, Initialise and its static initialiser constructing ClassData::VramMemObject. '
        'Both class names occur in exactly one compiland in the map, no ledger row mentions either, '
        'and the two compilands are contiguous in link order (002E8750..002E89D4, then 002E89E0).',
    # t529 -- THE GS REGISTER LAYER, the third and last member of the Vram family. Same shape as the
    # t528 entry: the verdict rests on CLOSED USAGE, not on a class prefix.
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 3 oracle entry addresses, and
    # no row is attributed under either owner spelling.
    # ALL THREE ENTRIES LIVE IN THE NAMESPACE nVramHandler AND ARE GS_-PREFIXED -- GS is the PS2
    # Graphics Synthesizer: GS_TransferToVRAM(int,int,int,void*) 0x204, GS_SetTexture(unsigned long,
    # unsigned long) 0x98 and GS_TextureFlush() 0x80. Transferring a buffer to GS VRAM and loading GS
    # texture registers has no DirectX 8 counterpart; the PC uploads textures through the D3D8 API.
    # USAGE IS CLOSED, which is what carries the unprefixed namespace past the t411 rule: both
    # externally-called entries, GS_TransferToVRAM and GS_SetTexture, are called by
    # cPS2VramHandler::UseTexture in Vram Handler.cpp, an accepted PS2-ONLY compiland (t525), and the
    # third, GS_TextureFlush, is called only from GS_TransferToVRAM inside this same file. There is NO
    # other caller anywhere in the tree.
    # TYPE LOCALITY: nVramHandler occurs in EXACTLY ONE compiland, this one. No ledger row mentions it,
    # and the compiland owns no .bss/.sdata storage at all.
    # WARNING -- unlike Vram Allocator.cpp this compiland is NOT contiguous with Vram Handler.cpp
    # (0031AEC0..0031B1F0 versus 002E89E0), so no link-order argument is made here; the case is the
    # closed caller set plus the GS semantics.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes.
    'Vram Interface.cpp':
        'the PS2 GS register layer, third member of the Vram family. All three .text entries are in '
        'namespace nVramHandler and GS_-prefixed -- GS_TransferToVRAM, GS_SetTexture, GS_TextureFlush '
        '-- i.e. Graphics Synthesizer VRAM transfer and texture-register loads, which the DirectX 8 PC '
        'renderer has no counterpart for. nVramHandler occurs in exactly one compiland in the map, no '
        'ledger row mentions it, and the compiland owns no storage. Usage is closed: both externally '
        'called entries are called by cPS2VramHandler::UseTexture in the accepted PS2-ONLY '
        'Vram Handler.cpp, and GS_TextureFlush is called only from GS_TransferToVRAM in this same '
        'file. No other caller exists anywhere in the call tree.',
    # t530 -- THE GS DMA CHAIN BUILDER. First of the t529 divergence queue: census338.py's local
    # PS2SRC tuple already listed it while this table did not, so the answer key was still counting
    # its 6 entries as open PC work. Promoted here ON ITS OWN EVIDENCE, not on that list.
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 6 oracle entry addresses;
    # no row attributed under either owner spelling; no ledger row mentions cGSStream at all.
    # ALL SIX ENTRIES ARE cGSStream, which occurs in EXACTLY ONE compiland, this one. The method names
    # are PS2 DMA vocabulary: AddCntTag, FinaliseCntTag and AddRefTag build DMAtag chain entries (cnt
    # = continue, ref = reference are PS2 DMAtag IDs) and EnsureSpaceForQWords counts 128-bit
    # quadwords, the PS2 DMA transfer unit. The class is not cPS2-prefixed, so per t411 the verdict is
    # carried by usage rather than by the name.
    # USAGE IS CLOSED AND ENTIRELY PS2: of the six entries, two are called only from inside this file
    # (FinaliseCntTag and AddCntTag, both from SwapBuffers), and all FOUR external callers sit in PS2
    # compilands -- EnsureSpaceForQWords and AddRefTag from nVramHandler::GS_TransferToVRAM in
    # Vram Interface.cpp (accepted t529), SwapBuffers from cPS2VideoInterface::PlayVideo in
    # PS2 Play Movie.c, and the constructor from cPS2Renderer::Initialise in PS2 Renderer Setup.cpp.
    # The last two are PS2-prefixed filenames excluded by convention. There is no other caller.
    # LINK ORDER: Vram Handler.cpp (accepted t525) ends at 002E9EF0 and this compiland begins EXACTLY
    # there, running 002E9EF0..002EA350 before Script Actor.cpp.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes. The PC renderer is
    # DirectX 8 and has no DMA chain to build.
    'GSStream.cpp':
        'the PS2 GS DMA chain builder. All 6 .text entries are cGSStream, which occurs in exactly one '
        'compiland in the map. AddCntTag, FinaliseCntTag and AddRefTag build PS2 DMAtag chain entries '
        '(cnt and ref are DMAtag IDs) and EnsureSpaceForQWords counts 128-bit quadwords, the PS2 DMA '
        'transfer unit. Usage is closed and entirely PS2: two entries are called only from inside this '
        'file, and all four external callers are nVramHandler::GS_TransferToVRAM in the accepted '
        'Vram Interface.cpp, cPS2VideoInterface::PlayVideo in PS2 Play Movie.c and '
        'cPS2Renderer::Initialise in PS2 Renderer Setup.cpp. No ledger row mentions cGSStream, and the '
        'compiland begins exactly where the accepted Vram Handler.cpp ends (002E9EF0).',
    # t531 -- THE FMV READ BUFFER. Second off the t529 divergence queue (census338.py's local PS2SRC
    # listed it; this table did not, so the answer key was still counting its 8 entries as open work).
    # Promoted on its OWN evidence, not on that list.
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 8 oracle entry addresses; no
    # row attributed under either owner spelling; no ledger row mentions cReadBuffer.
    # THE DECISIVE EVIDENCE IS A SONY SDK TYPE IN THE SIGNATURES, which is stronger than either naming
    # or usage: two of the eight entries are
    #   cReadBuffer::videoCallback(sceMpeg*,sceMpegCbDataStr*,void*)  and
    #   cReadBuffer::pcmCallback(sceMpeg*,sceMpegCbDataStr*,void*)
    # i.e. callbacks registered with Sony's PS2 MPEG decoder library. MEASURED over all 10705 addressed
    # oracle rows: sceMpegCbDataStr occurs in EXACTLY ONE compiland, this one, and sceMpeg occurs in
    # only four -- LIBMPEG.A mpeg.o/ (22), videodec.c (6), LIBMPEG.A pack.o/ (3) and here (2). Every
    # user of the type is either the Sony PS2 MPEG archive itself or already-ignored PS2 FMV source.
    # The PC binary does not link LIBMPEG at all, so a function taking sceMpeg* cannot exist there.
    # All 8 entries are cReadBuffer, which occurs in exactly one compiland; the file owns no storage.
    # LINK ORDER places it inside the FMV family: cPS2VideoInterface::StopVideo in PS2 Play Movie.c
    # (PS2-prefixed, excluded by convention) ends at 00365F68 and this compiland runs 00365F70..00366498,
    # immediately followed by strfile.c and then vibuf.c.
    # WARNING -- THE CALLER SET IS NOT AN ACCEPTED-COMPILAND ARGUMENT HERE, unlike the t528/t530
    # entries. All eight callers are fmvLib.cpp (initAll, readMpeg, PlayMovie), and fmvLib.cpp is NOT
    # yet classified -- it is still an open sweep candidate with 7 unrowed entries. That makes the
    # usage evidence CORROBORATIVE ONLY; this entry rests on the sceMpeg SDK types. fmvLib.cpp is a
    # strong candidate for the same treatment and should be run through the protocol on its own.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes.
    'readbuf.c':
        'the PS2 FMV read buffer. All 8 .text entries are cReadBuffer, which occurs in exactly one '
        'compiland. Two of them are callbacks registered with Sony PS2 MPEG library -- '
        'videoCallback(sceMpeg*,sceMpegCbDataStr*,void*) and pcmCallback(same) -- and sceMpegCbDataStr '
        'occurs in EXACTLY ONE compiland in the whole map while sceMpeg occurs only in LIBMPEG.A '
        'mpeg.o/, LIBMPEG.A pack.o/, the ignored videodec.c and here. The PC does not link LIBMPEG. '
        'Link order puts it inside the FMV family, directly after cPS2VideoInterface::StopVideo in '
        'PS2 Play Movie.c and before strfile.c and vibuf.c. No ledger row mentions cReadBuffer. '
        'WARNING -- its only callers are fmvLib.cpp, which is NOT yet classified, so usage is '
        'corroboration here rather than the argument.',
    # t532 -- THE PS2 MPEG VIDEO DECODER, and the strongest SDK-type case in the table. Reached by
    # measuring the whole FMV cluster rather than by the queue: 73 oracle entries across seven
    # compilands (videodec.c 26, vibuf.c 13, audiodec.c 13, vobuf.c 8, fmvLib.cpp 7, strfile.c 3,
    # gcc_wrapper.c 3) were ALL still counted as open PC work by the answer key. This is the root of
    # that cluster and the only member carrying vendor SDK types, so it is classified first.
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 26 oracle entry addresses; no
    # row attributed under either owner spelling; no ledger row mentions cVideoDecoder.
    # SEVEN OF THE 26 SIGNATURES CARRY SONY SDK TYPES -- five distinct ones, sceMpeg, sceMpegStrType,
    # sceMpegCbData, sceMpegCbDataError and sceMpegCbDataTimeStamp:
    #   videoDecSetStream(sceMpegStrType,int,int (*)(sceMpeg*, sceMpegCbData*, void*),void*)
    #   mpegError(sceMpeg*,sceMpegCbDataError*,void*)      mpegNodata(sceMpeg*,sceMpegCbData*,void*)
    #   mpegStopDMA(sceMpeg*,sceMpegCbData*,void*)         mpegRestartDMA(sceMpeg*,sceMpegCbData*,void*)
    #   mpegTS(sceMpeg*,sceMpegCbDataTimeStamp*,void*)
    # These are the callback set registered with Sony PS2 MPEG library (LIBMPEG.A), which the PC does
    # not link at all, so none of these functions can exist there.
    # THE REST IS PS2 DISPLAY HARDWARE: clearGsMem(int,int,int,int,int) clears Graphics Synthesizer
    # memory; mpegStopDMA/mpegRestartDMA drive the PS2 DMA; vblankHandler(int), handler_endimage(int),
    # startDisplay(int) and endDisplay() are vblank/display interrupt handlers; and the compiland owns
    # .sbss statics isCountVblank, vblankCount, isFrameEnd, oddeven (interlaced field parity),
    # handler_error and frd.
    # TYPE LOCALITY: cVideoDecoder occurs in EXACTLY ONE compiland, this one (32 addressed rows).
    # SUSPECTED, NOT MEASURED: no PC counterpart searched for by bytes. The PC plays video through a
    # different path entirely; no PC-side FMV decoder was located.
    'videodec.c':
        'the PS2 MPEG video decoder. All 26 .text entries are cVideoDecoder, which occurs in exactly '
        'one compiland. SEVEN signatures carry Sony SDK types -- videoDecSetStream takes sceMpegStrType '
        'and an int(*)(sceMpeg*,sceMpegCbData*,void*) callback, and mpegError, mpegNodata, mpegStopDMA, '
        'mpegRestartDMA and mpegTS are the callbacks registered with Sony PS2 MPEG library, using five '
        'distinct sce types in all. The PC does not link LIBMPEG. The remainder is PS2 display '
        'hardware: clearGsMem clears Graphics Synthesizer memory, mpegStopDMA/mpegRestartDMA drive the '
        'PS2 DMA, and vblankHandler, handler_endimage, startDisplay and endDisplay are vblank/display '
        'interrupt handlers, backed by .sbss statics vblankCount, isFrameEnd and oddeven (interlaced '
        'field parity). No ledger row mentions cVideoDecoder.',
    # t533 -- THE FMV DMA INPUT BUFFER. Second FMV-cluster member, and the cleanest CLOSED-USAGE case
    # in the table: it is driven ENTIRELY by the accepted videodec.c (t532).
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 13 oracle entry addresses; no
    # row attributed under either owner spelling; no ledger row mentions cVideoInput.
    # USAGE IS CLOSED WITH NOTHING UNCLASSIFIED: of the 13 entries, ELEVEN are called from videodec.c
    # and the remaining TWO only from inside this file (viBufReset from viBufCreate, viBufModifyPts
    # from viBufPutTs). There is no other caller anywhere in the tree.
    # THE CALL EDGES CARRY THE SONY SDK EVIDENCE ACROSS: videodec.c's Sony MPEG library callbacks call
    # straight into this compiland's DMA routines --
    #   mpegStopDMA(sceMpeg*,sceMpegCbData*,void*)      -> viBufStopDMA(ViBuf*)
    #   mpegRestartDMA(sceMpeg*,sceMpegCbData*,void*)   -> viBufRestartDMA(ViBuf*)
    #   mpegNodata(sceMpeg*,sceMpegCbData*,void*)       -> viBufAddDMA(ViBuf*)
    #   mpegTS(sceMpeg*,sceMpegCbDataTimeStamp*,void*)  -> viBufGetTs(ViBuf*,TimeStamp*)
    # so the three large DMA bodies here (viBufAddDMA 0x2f4, viBufStopDMA 0x160, viBufRestartDMA 0x388)
    # are the PS2 DMA chain work those callbacks exist to drive.
    # TYPE LOCALITY: cVideoInput (13 rows), and its parameter types ViBuf (13) and TimeStamp (3), each
    # occur in EXACTLY ONE compiland, this one. The file owns no storage.
    # LINK ORDER: the FMV cluster is contiguous -- this compiland runs 003666B0..003677C0 and
    # videodec.c begins exactly at 003677C0.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes.
    'vibuf.c':
        'the PS2 FMV DMA input buffer. All 13 .text entries are cVideoInput, and cVideoInput plus its '
        'parameter types ViBuf and TimeStamp each occur in exactly one compiland in the map. Usage is '
        'closed with nothing unclassified: eleven entries are called from the accepted videodec.c and '
        'the other two only from inside this file. The call edges carry the Sony SDK evidence across '
        '-- videodec.c mpegStopDMA, mpegRestartDMA, mpegNodata and mpegTS callbacks, which take '
        'sceMpeg types, call viBufStopDMA, viBufRestartDMA, viBufAddDMA and viBufGetTs respectively, '
        'so the three large DMA bodies here are the PS2 DMA chain work those Sony callbacks drive. No '
        'ledger row mentions cVideoInput, and the compiland ends exactly where videodec.c begins '
        '(003677C0).',
    # t534 -- THE FMV ORCHESTRATOR. Targeted ahead of the two larger cluster members BECAUSE IT IS THE
    # HUB: readbuf.c's callers were all fmvLib, and vobuf.c's remaining unclassified callers are all
    # fmvLib, so classifying it unblocks them (t532's root-first principle).
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 7 oracle entry addresses; no
    # row attributed under either owner spelling; no ledger row mentions fmvLib.
    # USAGE IS CLOSED WITH NOTHING UNCLASSIFIED: FOUR entries -- InitMovie, SetWorkBuffer, PlayMovie
    # and TermMovie -- are called only by cPS2VideoInterface::PlayVideo(const sFileName&) in
    # PS2 Play Movie.c, a PS2-prefixed compiland excluded by convention; the other three are internal
    # (initAll and readMpeg from PlayMovie, defMain from initAll). No other caller in the tree.
    # ITS OWN STORAGE SHOWS IT OWNS THE WHOLE FMV CLUSTER. The .sbss holds a pointer pair for every
    # member: pVideoDecoder/pVideoDecoderOrg (cVideoDecoder, the accepted videodec.c),
    # pVideoOutput/pVideoOutputOrg (cVideoOutput, vobuf.c), pStrFile/pStrFileOrg (cStrFile, strfile.c)
    # and pAudioMDec/pAudioMDecOrg (the audio decoder), plus pWorkArea, MovieFirstTime and
    # controller_val, with .sdata DISP_WIDTH, DISP_HEIGHT and isWithAudio. It also owns videoDecTh and
    # defaultTh -- PS2 kernel THREAD handles, the library being Libkernl.a which is already ignored.
    # A compiland holding a pointer to an accepted PS2-only class as its own module state is the
    # orchestrator of that subsystem, not a consumer of a portable interface.
    # TYPE LOCALITY: fmvLib occurs in EXACTLY ONE compiland, this one.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes.
    'fmvLib.cpp':
        'the PS2 FMV orchestrator. All 7 .text entries are fmvLib, which occurs in exactly one '
        'compiland. Usage is closed with nothing unclassified: InitMovie, SetWorkBuffer, PlayMovie and '
        'TermMovie are called only by cPS2VideoInterface::PlayVideo in PS2 Play Movie.c, and the other '
        'three entries are internal. Its .sbss owns a pointer pair for every member of the FMV '
        'cluster -- pVideoDecoder (the accepted videodec.c), pVideoOutput (vobuf.c), pStrFile '
        '(strfile.c) and pAudioMDec -- plus the PS2 kernel thread handles videoDecTh and defaultTh, '
        'and .sdata DISP_WIDTH, DISP_HEIGHT and isWithAudio. No ledger row mentions fmvLib.',
    # t535 -- THE FMV VIDEO OUTPUT RING BUFFER. MEASURED AND DEFERRED AT t532, banked now: at that
    # point its callers were videodec.c 5 (not yet accepted) + fmvLib.cpp 3 (not yet accepted), so
    # neither the SDK nor the closed-usage argument applied and it was NOT classified on the weaker
    # evidence available. t532 accepted videodec.c and t534 accepted fmvLib.cpp; the caller set was
    # RE-MEASURED this tick and now reads 8 of 8 ACCEPTED, exactly as t534 predicted.
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 8 oracle entry addresses; no
    # row attributed under either owner spelling; no ledger row mentions cVideoOutput. The class
    # occurs in EXACTLY ONE compiland and the file owns no storage.
    # THE NAMED EDGES, all from accepted compilands:
    #   voBufGetTag    <- cVideoDecoder::vblankHandler(int)      [videodec.c]  -- a DMA tag consumed
    #                                                            in the PS2 vblank interrupt handler
    #   voBufDecCount  <- cVideoDecoder::handler_endimage(int)   [videodec.c]
    #   voBufGetData   <- cVideoDecoder::decBs0()                [videodec.c]
    #   voBufIncCount  <- cVideoDecoder::decBs0()                [videodec.c]
    #   voBufReset     <- cVideoDecoder::videoDecMain()          [videodec.c]
    #   voBufCreate    <- fmvLib::initAll(signed char*)          [fmvLib.cpp]
    #   voBufIsFull    <- fmvLib::readMpeg(int)                  [fmvLib.cpp]
    #   voBufDelete    <- fmvLib::PlayMovie(char*,int)           [fmvLib.cpp]
    # SECOND INDEPENDENT TIE: fmvLib.cpp's .sbss holds pVideoOutput and pVideoOutputOrg -- a pointer
    # to THIS class as the orchestrator's own module state (the t534 lever).
    # LINK ORDER: 00368990..00368C6C, directly after videodec.c and directly before audiodec.c.
    # WARNING -- the entry names alone are generic ring-buffer operations (voBufCreate, voBufIsFull,
    # voBufGetTag) and there are NO sce types here, so neither naming nor the SDK argument carries
    # this compiland. It rests on the closed caller set plus the orchestrator pointer.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes.
    'vobuf.c':
        'the PS2 FMV video output ring buffer. All 8 .text entries are cVideoOutput, which occurs in '
        'exactly one compiland; the file owns no storage and no ledger row mentions it. Its names are '
        'generic and it has no sce types, so the case is the closed caller set: all EIGHT callers are '
        'accepted PS2-ONLY compilands, five in videodec.c (voBufGetTag from the vblank interrupt '
        'handler, voBufDecCount from handler_endimage, voBufGetData and voBufIncCount from decBs0, '
        'voBufReset from videoDecMain) and three in fmvLib.cpp (voBufCreate from initAll, voBufIsFull '
        'from readMpeg, voBufDelete from PlayMovie). Independently, fmvLib.cpp holds pVideoOutput and '
        'pVideoOutputOrg in its own .sbss as orchestrator state. Link order places it directly '
        'between videodec.c and audiodec.c.',
    # t536 -- THE PS2 IOP AUDIO DECODER, last big member of the FMV cluster.
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 13 oracle entry addresses; no
    # row attributed under either owner spelling; no ledger row mentions cAudioDecoder, which occurs
    # in EXACTLY ONE compiland.
    # THE IOP IS NAMED IN FOUR ENTRIES. IOP is the PS2's Input/Output Processor, the second CPU that
    # drives the SPU: AudioDecSendToIOP(), IopGetArea(int*,int*,int*,int*,AudioDec*,int),
    # SendToIOP2area(int,int,int,int,unsigned char*,int,unsigned char*,int) and
    # SendToIOP(int,unsigned char*,int). MEASURED vocabulary locality: `IOP` occurs in only TWO
    # compilands, this one (3) and libsdr.a sdr_main.o/ (1, the PS2 sound-driver archive); `Iop`
    # occurs in five, four of them Libkernl.a objects (iopheap, iopreset, eeloadfile, klib -- the PS2
    # kernel) plus this one. Every other user of IOP vocabulary in the whole map is a PS2 system
    # library. The parameter type AudioDec occurs in EXACTLY ONE compiland, this one.
    # USAGE IS CLOSED WITH NOTHING UNCLASSIFIED: of the 13 entries, EIGHT are called externally and
    # every caller is an accepted PS2-ONLY compiland -- six from fmvLib.cpp (AudioDecCreate from
    # initAll; AudioDecSendToIOP, AudioDecIsPreset, AudioDecStart and AudioDecReset from readMpeg;
    # AudioDecDelete from PlayMovie) and TWO from readbuf.c. The remaining five are internal.
    # THE readbuf.c EDGES CARRY THE SONY SDK EVIDENCE IN, the same shape as the t533 vibuf.c case:
    #   cReadBuffer::pcmCallback(sceMpeg*,sceMpegCbData*,void*) -> AudioDecBeginPut(...)
    #   cReadBuffer::pcmCallback(sceMpeg*,sceMpegCbData*,void*) -> AudioDecEndPut(int)
    # i.e. the PCM callback registered with Sony PS2 MPEG library feeds this decoder directly.
    # SECOND INDEPENDENT TIE: fmvLib.cpp's .sbss holds pAudioMDec and pAudioMDecOrg as orchestrator
    # state (the t534 lever).
    # LINK ORDER: 00368C70 onwards, directly after vobuf.c, closing the contiguous FMV run.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes.
    'audiodec.c':
        'the PS2 IOP audio decoder. All 13 .text entries are cAudioDecoder, which occurs in exactly '
        'one compiland, as does its parameter type AudioDec. FOUR entries name the IOP -- the PS2 '
        'Input/Output Processor that drives the SPU -- in AudioDecSendToIOP, IopGetArea, '
        'SendToIOP2area and SendToIOP, and every other user of IOP vocabulary in the map is a PS2 '
        'system library (libsdr.a sdr_main.o/ and four Libkernl.a objects). Usage is closed: all '
        'eight external callers are accepted PS2-ONLY compilands, six in fmvLib.cpp and two in '
        'readbuf.c, and the readbuf.c pair carries the Sony SDK evidence in directly -- '
        'cReadBuffer::pcmCallback(sceMpeg*,sceMpegCbData*,void*) calls AudioDecBeginPut and '
        'AudioDecEndPut. fmvLib.cpp also holds pAudioMDec and pAudioMDecOrg in its own .sbss. No '
        'ledger row mentions cAudioDecoder.',
    # t537 -- THE FMV STREAM FILE READER. Small and simple; TWO strands carry it, and neither is the
    # SDK argument -- the three signatures are plain file IO (signed char*, void*, int) with NO sce
    # types, and the names strFileOpen/strFileClose/strFileRead are generic. Stated plainly here so a
    # later reader does not credit this entry with evidence it does not have.
    # STEP 0 CLEAN: no ledger row carries a ps2_addr equal to any of the 3 oracle entry addresses; no
    # row attributed under either owner spelling; no ledger row mentions cStrFile, which occurs in
    # EXACTLY ONE compiland.
    # STRAND 1, CLOSED USAGE WITH NOTHING UNCLASSIFIED -- all three entries are called, and every
    # caller is fmvLib.cpp, accepted at t534. There are no internal calls and no other caller anywhere
    # in the tree:
    #   strFileOpen(signed char*) <- fmvLib::initAll(signed char*)
    #   strFileRead(void*,int)    <- fmvLib::readMpeg(int)
    #   strFileClose()            <- fmvLib::PlayMovie(char*,int)
    # STRAND 2, THE ORCHESTRATOR POINTER -- fmvLib.cpp's .sbss holds pStrFile and pStrFileOrg as its
    # own module state (the t534 lever), naming this compiland as part of the FMV subsystem.
    # LINK ORDER: 003664A0..003666AC, between the accepted readbuf.c and vibuf.c, inside the
    # contiguous FMV run.
    # SUSPECTED, NOT MEASURED: no PC counterpart was searched for by bytes. A stream-file reader is
    # the most plausible member of this cluster to have a PC analogue, but if one exists it is a
    # different file -- PS2_ONLY_COMPILANDS classifies the FILE (t527), and every caller of THIS file
    # is PS2-only FMV code.
    'strfile.c':
        'the PS2 FMV stream file reader. All 3 .text entries are cStrFile, which occurs in exactly one '
        'compiland, and no ledger row mentions it. The signatures are plain file IO with no sce types '
        'and the names are generic, so the case is not the SDK argument: it is closed usage plus the '
        'orchestrator pointer. All three entries are called only from the accepted fmvLib.cpp -- '
        'strFileOpen from initAll, strFileRead from readMpeg, strFileClose from PlayMovie -- with no '
        'internal calls and no other caller in the tree, and fmvLib.cpp holds pStrFile and pStrFileOrg '
        'in its own .sbss. Link order places it inside the contiguous FMV run, between readbuf.c and '
        'vibuf.c.',
}

# CODEGEN-STRATEGY FOLDS -- a PS2 name with NO distinct PC address, folded into the PC body of a
# DIFFERENT PS2 name in the SAME compiland. A FOURTH category, distinct from all three above:
#   KNOWN_NON_WORK        - the PC compiler folded/omitted the body; the name maps to a shared hub.
#   PS2_ONLY_COMPILANDS   - the whole translation unit is PS2 platform code with no PC counterpart.
#   ALIASES               - two spellings of ONE function. NOT usable here: t357 bars an alias whose
#                           TARGET is itself an oracle name in the same compiland, which is exactly
#                           the case for every entry below.
# MECHANISM (proven at t379 on TWO classes, cBonusVortex and cThePits): PreventCollisionImpulse is
# declared on the cAtomPhysics secondary base at +0x58, so an override appears ONLY in the SECONDARY
# vtable. MSVC compiles the override to receive the SECONDARY this and adjust inside the body
# (lea reg,[ecx-0x58]); the secondary slot points straight at that body and no adjustor thunk is
# emitted. EGCS emits the body at the primary-this convention PLUS a separate 8-byte @88@ thunk.
# So PC 1 function : PS2 2 symbols. The fold is recorded in the target row's notes; the row keeps its
# own name and its golden.
# EVIDENCE: both secondary vtables are TWENTY slots (0x00530bb0 / 0x00531ca0), agree on fifteen shared
# slots, and hold the class's own adjusting body at SLOT 13 (0x00439b10 / 0x00451bf0).
# !! DO NOT ADD @88@__dt__<class>Fv NAMES HERE. Those are a DIFFERENT problem (a bare-name collision
# !! with the "[@88@ MI adjustor thunk]" row spelling) and are BLOCKED ON A PENDING USER DECISION.
# CROSS-REFERENCE, recorded t383 for honesty: KNOWN_NON_WORK already carried ONE member of this exact
# family before this table existed -- cBonusPickup::@88@PreventCollisionImpulse, marked 'PS2-ONLY' with
# the same "secondary vtable slot holds the body directly, no adjustor thunk" reasoning. So the family
# has two homes. Both are correct and the tool consults both; this table is the more explicit form
# because it records the FOLD TARGET address. Nothing needs migrating -- but if you add another, prefer
# THIS table, and do not be surprised to find a sibling case under KNOWN_NON_WORK's 'PS2-ONLY' marker.
CODEGEN_FOLDED_THUNK = {
    # ---- t1159: Bonusgame AI.cpp CLOSED (its last entry).  cBonusAIObject::InitialiseObject
    # (PS2 0x002D2400, 0x34) and cCarAIObject::InitialiseObject (PS2 0x0027C670, 0x34) are
    # **BYTE-FOR-BYTE IDENTICAL ON PS2** -- all thirteen words, including the `jal` target
    # 0x0c085888, because both do nothing but call the base and dispatch through a slot:
    #     27bdffe0 7fbf0010 7fb00000 0c085888 70808628 8e190054 8f390058 0320f809
    #     72002628 7bbf0010 7bb00000 03e00008 27bd0020
    # The PC body carries no class-specific constant either -- `push esi / mov esi,ecx /
    # call cObject::InitialiseObject / mov eax,[esi] / mov ecx,esi / call [eax+0x50] / pop esi /
    # ret` -- so MSVC6 emitted one COMDAT and the linker folded them.
    # ⭐ AND THE FOLD IS VISIBLE FROM BOTH VTABLES AT THE SAME SLOT INDEX: 0x00455d60 is slot +4
    # of cBonusAIObject's table at 0x00531fd4 (anchored by its ??_G at slot 0 and its rowed
    # ResetObject at slot +20) AND slot +4 of cCarAIObject's table at 0x00532180 (anchored the
    # same way).  One body, two classes, identical slot.
    # ⭐⭐ THE CONTROL THAT MAKES THIS MORE THAN A COINCIDENCE IS THE METHOD THAT DID *NOT* FOLD:
    # cCarAIObject::GetObjectSize is its own body at 0x00455ce0 returning **0x32c** (which matches
    # the 0x32c that cRegisterCarAIObject::MakeGameObj allocates), while cBonusAIObject's and
    # cMenuManager's GetObjectSize DID fold into 0x0041c3f0 because both return **0x2b4**.
    # Whether two methods fold is decided by their CONTENT, and here the content difference is
    # legible as the class size -- so the fold/no-fold pattern is itself evidence.
    'cBonusAIObject::InitialiseObject':
        ('0x00455d60', 'PS2 0x002D2400, Bonusgame AI.cpp. ICF-folded onto the BYTE-IDENTICAL '
                       'cCarAIObject::InitialiseObject(), which is the rowed body at 0x00455d60. '
                       'The two PS2 bodies match in all 13 words including the jal target, and '
                       'the single PC body sits at slot +4 of BOTH classes vtables (0x00531fd4 '
                       'and 0x00532180). No distinct PC body exists to reconstruct (t1159)'),
    # t1049 -- TWO CLASSES, ONE BODY. Vector::Vector(float,float,float) (PS2 0x00209A50, Camera.cpp)
    # and MatDiag::MatDiag(float,float,float) (PS2 0x00283C80, Lego Car.cpp) both store three stack
    # args into [this], [this+4], [this+8] and return this. The two PS2 bodies are identical, and a
    # scan of PC .text finds EXACTLY ONE copy of those 25 bytes, at 0x00404100 -- so MSVC6 emitted a
    # single COMDAT for both header inlines and every PC MatDiag(f,f,f) construction resolves there.
    # The row at 0x00404100 holds the Vector name (proved by an 8-for-8 corner-order alignment against
    # the PS2 scBoundingVolume ctor); this entry states the MatDiag half where the census reads it,
    # so Lego Car.cpp stops counting it as unrowed work.
    'MatDiag::MatDiag':
        ('0x00404100', 'PS2 0x00283C80, Lego Car.cpp. ICF-folded onto the byte-identical '
                       'Vector::Vector(float,float,float), which is the rowed body at 0x00404100. '
                       'Exactly one copy of the 25-byte body exists in .text, so there is no '
                       'distinct PC body to reconstruct (t1049)'),

    # t738 -- A FOLD THAT WAS RECORDED IN ONE PLACE AND NOT THE OTHER. The ledger row 0x00507ca0 is
    # named `scXSpanList::Remove(scNodePtr*) [ICF-folded == scZSpanList::Remove(scNodePtr*)]`, so the
    # Z-axis symbol has been accounted for since t690 -- but only inside that row's NAME. The census
    # consults THIS table, found nothing, and counted scZSpanList::Remove as unrowed, which is what
    # blocked scPartitionerMobile.cpp from closing. Registering it here states the same fact where the
    # instrument reads it. The two bodies are axis-neutral and therefore byte-identical, which is why
    # the linker folded them; the X-axis name holds the row.
    'scZSpanList::Remove':
        ('0x00507ca0', 'PS2 0x002cb580, scPartitionerMobile.cpp. ICF-folded onto the byte-identical '
                       'scXSpanList::Remove(scNodePtr*), which is the rowed body at 0x00507ca0 and '
                       'already carries the fold in its name. No distinct PC body'),

    # ==================================================================================================
    # t555/t556 -- THE cApplication STUB VEIN, 22 ENTRIES, ALL RESOLVED THROUGH ONE VALIDATED VTABLE
    # ALIGNMENT. These are virtual config hooks: trivial on PS2 (mostly 8 bytes) and on PC folded by ICF
    # onto a handful of engine-wide shared stubs. They are NOT inlined away and they are NOT separately
    # emitted -- each one occupies a real vtable slot whose target is a shared hub.
    #
    # HOW THE SLOT NUMBERS WERE ESTABLISHED, because everything below depends on them:
    #   PS2 derived vtable (cLegoRacer2Application) 0x0039b8a8, 38 slots
    #   PS2 base    vtable (cApplication)           0x0039ba08, 38 slots
    #   PC  derived vtable                          0x00534994, 38 slots
    #   PC  base    vtable                          0x00534a2c, 38 slots
    # The two PC tables were found as ONE contiguous 76-dword run of .text pointers, 0x00534994 to
    # 0x00534ac0, which is exactly 2 x 38; the PS2 base table was located from a DOUBLE-SLOTTED control
    # (MessageIsNotASpecialCase is derived slot 8 and also appears at 0x0039ba28).
    #
    # THE MAPPING IS THE IDENTITY, PS2 slot i <-> PC slot i, AND IT WAS VALIDATED ON 16 CONTROLS WITH
    # ZERO DISAGREEMENTS before any entry below was written. A control is a slot whose PS2 oracle name
    # is already rowed on the PC side. NOTE the control compares the METHOD NAME, not the address: three
    # slots hold the same method supplied by a DIFFERENT class (a PC derived override where PS2
    # inherits, plus the destructor slot), which is exactly what a slot correspondence should show --
    # an earlier version of the check demanded address identity, reported those three as failures, and
    # was testing the wrong thing.
    #
    # THE HUBS, each already carried in the ledger:
    #   0x004038d0  c3                    bare ret, no-arg void
    #   0x004038e0  c2 08 00              two-arg void
    #   0x00403910  33 c0 c3              return 0
    #   0x00403920  b8 01 00 00 00 c3     return 1
    #   0x00403930  c2 04 00              one-arg void
    #   0x0040ec90  8d 41 04 c3           return a pointer into this
    #   0x004ba130  d9 05 <const> c3      return a float constant
    #
    # EVERY HUB CONFIRMS THE PS2 BODY INDEPENDENTLY, which is why this is banked as a group: `li v0,1`
    # lands on the return-1 hub (3 of 3), `jr ra`+`nop` lands on the bare-ret hub, the undecoded R5900
    # word 0x70001628 lands on the return-0 hub every time it occurs, and the single 0x70801628 -- the
    # one whose rs field is a0 rather than zero, i.e. it returns something derived from its first
    # register argument -- lands on `lea eax,[ecx+4]; ret`, a pointer into this. Arity agrees too:
    # DisplayStringToWindow(char*) is on the one-arg hub and RegenerateCollisionData(2 args) on the
    # two-arg hub. I never decoded those two MMI words and did not need to.
    #
    # SCOPE LIMIT: these 22 stand or fall together on the one alignment above.
    'cApplication::LoadConfigFile':
        ('0x004038d0', 'PS2 0026b290 size 0x8, Load World.cpp. cApplication vtable SLOT 0 (PS2 0x0039b8a8, PC base table 0x00534a2c); the PC slot holds the shared bare ret (no-arg void) hub. No distinct PC body'),
    'cApplication::SaveConfigFile':
        ('0x004038d0', 'PS2 0026b2a0 size 0x8, Load World.cpp. cApplication vtable SLOT 1 (PS2 0x0039b8ac, PC base table 0x00534a30); the PC slot holds the shared bare ret (no-arg void) hub. No distinct PC body'),
    'cApplication::GetVersionNumber':
        ('0x004ba130', 'PS2 0026b2b0 size 0xc, Load World.cpp. cApplication vtable SLOT 3 (PS2 0x0039b8b4, PC base table 0x00534a38); the PC slot holds the shared fld dword ptr [const]; ret (return a float constant) hub. No distinct PC body'),
    'cApplication::DisplayStatus':
        ('0x004038d0', 'PS2 00216bf0 size 0x24, Object Control.cpp. cApplication vtable SLOT 4 (PS2 0x0039b8b8, PC base table 0x00534a3c); the PC slot holds the shared bare ret (no-arg void) hub. No distinct PC body'),
    'cApplication::ForceMainLoop':
        ('0x00403910', 'PS2 0026b040 size 0x8, Load World.cpp. cApplication vtable SLOT 6 (PS2 0x0039b8c0, PC base table 0x00534a44); the PC slot holds the shared xor eax,eax; ret (return 0) hub. No distinct PC body'),
    'cApplication::DoNotProcessAppMainLoop':
        ('0x00403910', 'PS2 00217920 size 0x8, Object Control.cpp. cApplication vtable SLOT 7 (PS2 0x0039b8c4, PC base table 0x00534a48); the PC slot holds the shared xor eax,eax; ret (return 0) hub. No distinct PC body'),
    'cApplication::DoNotWaitForWindowsMessages':
        ('0x00403920', 'PS2 0026b060 size 0x8, Load World.cpp. cApplication vtable SLOT 9 (PS2 0x0039b8cc, PC base table 0x00534a50); the PC slot holds the shared mov eax,1; ret (return 1) hub. No distinct PC body'),
    'cApplication::EndAppMainLoop':
        ('0x004038d0', 'PS2 00217910 size 0x8, Object Control.cpp. cApplication vtable SLOT 10 (PS2 0x0039b8d0, PC base table 0x00534a54); the PC slot holds the shared bare ret (no-arg void) hub. No distinct PC body'),
    'cApplication::DrawLines':
        ('0x00403910', 'PS2 0026b070 size 0x8, Load World.cpp. cApplication vtable SLOT 12 (PS2 0x0039b8d8, PC base table 0x00534a5c); the PC slot holds the shared xor eax,eax; ret (return 0) hub. No distinct PC body'),
    'cApplication::GetMainIconHandle':
        ('0x00403910', 'PS2 0026b090 size 0x8, Load World.cpp. cApplication vtable SLOT 15 (PS2 0x0039b8e4, PC base table 0x00534a68); the PC slot holds the shared xor eax,eax; ret (return 0) hub. No distinct PC body'),
    'cApplication::GetMainKeyboardAccelerators':
        ('0x00403910', 'PS2 0026b0a0 size 0x8, Load World.cpp. cApplication vtable SLOT 16 (PS2 0x0039b8e8, PC base table 0x00534a6c); the PC slot holds the shared xor eax,eax; ret (return 0) hub. No distinct PC body'),
    'cApplication::PerformPreEngineInit':
        ('0x004038d0', 'PS2 0026b2d0 size 0x8, Load World.cpp. cApplication vtable SLOT 17 (PS2 0x0039b8ec, PC base table 0x00534a70); the PC slot holds the shared bare ret (no-arg void) hub. No distinct PC body'),
    'cApplication::PerformPostEngineInit':
        ('0x004038d0', 'PS2 0026b2e0 size 0x8, Load World.cpp. cApplication vtable SLOT 18 (PS2 0x0039b8f0, PC base table 0x00534a74); the PC slot holds the shared bare ret (no-arg void) hub. No distinct PC body'),
    'cApplication::memFatalOnFragment':
        ('0x00403920', 'PS2 0026b0b0 size 0x8, Load World.cpp. cApplication vtable SLOT 21 (PS2 0x0039b8fc, PC base table 0x00534a80); the PC slot holds the shared mov eax,1; ret (return 1) hub. No distinct PC body'),
    'cApplication::AllowListRealloc':
        ('0x00403910', 'PS2 002168e0 size 0x8, Object Control.cpp. cApplication vtable SLOT 26 (PS2 0x0039b910, PC base table 0x00534a94); the PC slot holds the shared xor eax,eax; ret (return 0) hub. No distinct PC body'),
    'cApplication::VisualiseCollisionShells':
        ('0x00403910', 'PS2 0026b0c0 size 0x8, Load World.cpp. cApplication vtable SLOT 27 (PS2 0x0039b914, PC base table 0x00534a98); the PC slot holds the shared xor eax,eax; ret (return 0) hub. No distinct PC body'),
    'cApplication::IsNTSCBuild':
        ('0x00403910', 'PS2 00207850 size 0x8, Timing.cpp. cApplication vtable SLOT 31 (PS2 0x0039b924, PC base table 0x00534aa8); the PC slot holds the shared xor eax,eax; ret (return 0) hub. No distinct PC body'),
    'cApplication::GetGraphicsSettings':
        ('0x0040ec90', 'PS2 0026b1b0 size 0x8, Load World.cpp. cApplication vtable SLOT 32 (PS2 0x0039b928, PC base table 0x00534aac); the PC slot holds the shared lea eax,[ecx+4]; ret (return a pointer into this) hub. No distinct PC body'),
    'cApplication::RegenerateCollisionData':
        ('0x004038e0', 'PS2 0020ad80 size 0x8, Models.cpp. cApplication vtable SLOT 35 (PS2 0x0039b934, PC base table 0x00534ab8); the PC slot holds the shared ret 8 (two-arg void) hub. No distinct PC body'),
    'cApplication::RenderingOptions':
        ('0x004038d0', 'PS2 0026b1e0 size 0x8, Load World.cpp. cApplication vtable SLOT 36 (PS2 0x0039b938, PC base table 0x00534abc); the PC slot holds the shared bare ret (no-arg void) hub. No distinct PC body'),
    'cApplication::RenderInBackground':
        ('0x00403920', 'PS2 0026b1f0 size 0x8, Load World.cpp. cApplication vtable SLOT 37 (PS2 0x0039b93c, PC base table 0x00534ac0); the PC slot holds the shared mov eax,1; ret (return 1) hub. No distinct PC body'),
    'cApplication::eMemUsedWillChange':
        ('0x004038d0', 'PS2 00229340 size 0x8, scShell.cpp. cApplication vtable SLOT 22 (PS2 0x0039b900, PC base table 0x00534a84); the PC slot holds the shared bare ret (no-arg void) hub. No distinct PC body. CORRECTED FROM t554, which banked this in KNOWN_NON_WORK as NOT-EMITTED on the grounds that the PS2 body is empty and a whole-image scan found ZERO jal/j callers. The empty body was right; the conclusion was not. It is VIRTUAL, so it is called through the vtable and a direct-call scan finding zero sites is the EXPECTED reading rather than evidence of anything'),
    # ==================================================================================================
    # t561 -- Lego Terrain.cpp. Read off a slot correspondence that was VALIDATED FIRST, on 6 controls
    # with ZERO disagreements: PS2 cLegoTerrain vtable 0x0039e4c8 maps to PC 0x005319b8 at a constant
    # offset of +2, bounded above by 0x00531a14, which the LegoTerrain source already documents as the
    # REGISTRY's own vtable. Two things had to be fixed before that number appeared, and both are the
    # lesson rather than the answer:
    #   (a) t560 measured this same mapping as INCONSISTENT (PS2 slot 7 -> PC slot 6). It was not. The
    #       ledger still held the SWAPPED Initialise/ShutDown naming that t560 was in the middle of
    #       fixing, so the control itself was wrong. A mapping validated against a ledger that contains
    #       a known-bad name reports a FALSE inconsistency.
    #   (b) A PC slot holding a SHARED ICF HUB carries that hub's alias name (`cTexture::IsAnimated` for
    #       `xor eax,eax; ret`), so it can never match the PS2 method name and is NOT a control. Scoring
    #       those as disagreements produced 29 phantom failures.
    # The aligned table then corroborates itself throughout: cObject::UpdateObject(float) lands on the
    # one-argument return-0 stub, RenderDirectly(void*) and RelinkToOcclusion on the `ret 4` hub,
    # ProcessMessage (two arguments) on the `ret 8` hub.
    # t571 -- Models.cpp. An empty default constructor, folded onto the toolchain's own hub.
    # t1052 -- RE-KEYED FROM THE BARE `Vector::Vector` TO THE FULL SIGNATURE, because the bare form
    # was CONTRADICTING A ROW. This entry is about the DEFAULT ctor (PS2 0x0020BE60, size 8), but a
    # bare key covers every overload of the name, so it was also asserting "no distinct PC body" for
    # Vector::Vector(float,float,float) -- which t1049 rowed at 0x00404100 as a real 0x19-byte body
    # with 74 call sites. Found by tools/audit_exclusion_keys.py, which classifies every exclusion key
    # as FULL / BARE-ONLY / DEAD: 800 keys, ZERO dead, and only 12 bare keys spanning more than one
    # overload. Eleven of those twelve are the deliberate CLASS-level cPS2*/sPS2* PS2-ONLY exclusions
    # (t835: zero symbols of those classes are rowed), where covering every overload IS the intent.
    # This was the only real one.
    # ⭐ A BARE KEY IS AN ASSERTION ABOUT EVERY OVERLOAD OF THE NAME. Key on the signature (t599)
    # unless the claim really is class-wide.
    'Vector::Vector()':
        ('0x00409190', 'PS2 0020be60 size 0x8, Models.cpp. Body is jr ra with 0x70801628 in the delay '
                       'slot -- the R5900 word t556 measured as returning the a0-derived value, i.e. '
                       'RETURN THIS. So this is an EMPTY default constructor. It is NOT virtual (zero '
                       'aligned dword slots image-wide) and has ZERO jal callers, which for a default '
                       'ctor of a maths type means it is inlined at every use and this is only the '
                       'out-of-line copy the toolchain emits. PREDICTED PC SHAPE: an empty ctor '
                       'returning this compiles to mov eax,ecx / ret = 8b c1 c3. Scanning .text for '
                       'those three bytes at a PADDED entry point returns TWO bodies, and the first, '
                       '0x00409190, is ALREADY ROWED byte-DONE with the explicit name MSVC6 trivial '
                       'default-ctor ICF fold hub [toolchain-emitted; no game-source original] -- a row '
                       'whose own prose records it as address-taken 56 times and deduplicated once for '
                       'the whole image. Folded onto it. No distinct PC body'),
    # t570 -- Lego Car Bricks.cpp, last entry. THE ANSWER WAS ALREADY WRITTEN ON THE PC SIDE, the same
    # way t568's platform answer was: the row for 0x0042f3a0 states in its own prose that exactly TEN
    # .rdata tables across SIX classes have it as slot 0, and it NAMES cLegoCarBrick as one of them.
    'cLegoCarBrick::~cLegoCarBrick':
        ('0x0042f3a0', 'PS2 00292f90 size 0x88, Lego Car Bricks.cpp. cLegoCarBrick PC vtable base is '
                       '0x0053150c (its slots 4 and 7 hold this class InitialiseObject and '
                       'ShutDownObject), so canonical slot 0 -- the destructor slot -- is 0x0053150c '
                       'itself, holding 0x0042f3a0. THE t562 DTOR TEST SETTLES IT: that body restores '
                       '0x005308d0 and 0x00530880 and then calls cGeneralMobile own destructor, i.e. it '
                       'restores the BASE class vtables and NOT cLegoCarBrick own 0x0053150c. A scalar '
                       'deleting destructor that restores the base vtables is the BASE class ??_G, so no '
                       'distinct derived body exists on PC. Its already-banked row records the same fact '
                       'from the other direction: ICF fold hub, slot 0 of TEN tables across SIX classes '
                       '(cGreenHudArrowThing, cGeneralMobile, cSkeleton, cLegoCarBrick, cLegoStomperMech, '
                       'cCar), with zero e8 callers because it is reached only through those slots. '
                       'PLATFORM DIVERGENCE IS EXPECTED AND IS NOT COUNTER-EVIDENCE: the PS2 dtor is a '
                       'real 0x88 body that restores vptrs at +0x54 and +0xb0 down two branches before '
                       'chaining to 0x00303680 and a delete. gcc emits that restoration; MSVC omits it '
                       'when the dtor calls no virtuals, which makes the derived destructor degenerate '
                       'and mergeable -- exactly the t562 cLegoTerrain finding. Recorded as a FOLD, not a '
                       'rename: 0x0042f3a0 keeps its own name and this entry records that a further '
                       'oracle symbol maps onto the same body'),
    # t569 -- Lego Car Bricks.cpp. Two folds, each confirmed TWICE and by independent means.
    # Both classes' PC vtables are canonical at offset 0 (slot 0 dtor, 1 StoreSubFrameState,
    # 4 InitialiseObject, 7 ShutDownObject all landing on same-named rowed bodies), which is what makes
    # the slot readings below admissible: cCarBrickManager 0x00531460, cLegoCarBrick 0x0053150c.
    'cCarBrickManager::GetObjectSize':
        ('0x0043a2a0', 'PS2 002945e0 size 0x8, Lego Car Bricks.cpp. Body is jr ra with li v0,120 in the '
                       'delay slot, i.e. RETURN 0x78. THE FAMILY PREDICTS THE EXACT PC SHAPE: every class '
                       'emits GetObjectSize as b8 imm32 c3, so this one must be b8 78 00 00 00 c3. A '
                       'whole-image scan for those six bytes returns EXACTLY ONE body, 0x0043a2a0, '
                       'already rowed byte-DONE as cFoyerStartPos::GetObjectSize -- the two classes have '
                       'the same 0x78 object size, so their bodies are identical and the linker merged '
                       'them. INDEPENDENTLY CONFIRMED BY THE VTABLE: 0x0043a2a0 has exactly TWO aligned '
                       'dword slots image-wide, 0x00530dfc and 0x005314b0, which are slot 20 of the '
                       'cFoyerStartPos and cCarBrickManager tables respectively -- and the second table '
                       'is identified by its own slots 4, 6 and 7 holding cCarBrickManager '
                       'InitialiseObject, UpdateObject and ShutDownObject. One PC body, two oracle '
                       'symbols. No distinct PC body'),
    'cLegoCarBrick::ReInitialisable':
        ('0x00403910', 'PS2 002945c0 size 0x8, Lego Car Bricks.cpp. Body is jr ra with 0x70001628 in the '
                       'delay slot, i.e. RETURN 0. VIRTUAL at PS2 0x0039c2cc. cLegoCarBrick PC vtable '
                       'base is 0x0053150c (slot 4 InitialiseObject, slot 7 ShutDownObject, both rowed '
                       'under this class), so ReInitialisable is canonical slot 5 at 0x00531520, holding '
                       '0x00403910 = 33 c0 c3, the shared return-0 hub. THE DISCRIMINATION IS THE POINT: '
                       'cObject::ReInitialisable returns 1 and lands on the return-1 hub 0x00403920 in '
                       'other classes tables, so a derived override returning 0 is visible as a DIFFERENT '
                       'hub in the same slot. The PS2 body returns 0 and the PC slot holds the return-0 '
                       'hub, so the semantics agree independently of the slot arithmetic. No distinct PC '
                       'body'),
    # t574 -- Load World.cpp. Four cLegoRacer2Application overrides read off the DERIVED table that t556
    # aligned. That correspondence is the identity, PS2 0x0039b8a8 -> PC 0x00534994, and was validated
    # then on SIXTEEN named controls with ZERO disagreements; every slot below was RE-MEASURED this tick
    # rather than quoted from that dump.
    'cLegoRacer2Application::PerformPreEngineInit':
        ('0x00479030', 'PS2 0026a2b0 size 0x8, Load World.cpp. Body is jr ra + nop, i.e. EMPTY. VIRTUAL '
                       'at PS2 0x0039b8ec = slot 17; PC slot 17 at 0x005349d8 holds 0x00479030, a ONE-byte '
                       'c3 already rowed byte-DONE as cMenuItem::ShutDown. An empty no-argument member '
                       'compiles to exactly that. No distinct PC body'),
    'cLegoRacer2Application::PerformPostEngineInit':
        ('0x00479030', 'PS2 0026a2c0 size 0x8, Load World.cpp. Body is jr ra + nop, i.e. EMPTY. VIRTUAL '
                       'at PS2 0x0039b8f0 = slot 18; PC slot 18 at 0x005349dc holds the same one-byte c3 '
                       'at 0x00479030. Sibling of PerformPreEngineInit above and identical in every '
                       'respect. No distinct PC body'),
    'cLegoRacer2Application::GetInputPhysicsTicks':
        ('0x00403920', 'PS2 0026b020 size 0x8, Load World.cpp. Body is jr ra with li v0,1, i.e. RETURN 1. '
                       'VIRTUAL at PS2 0x0039b91c = slot 29; PC slot 29 at 0x00534a08 holds 0x00403920 = '
                       'b8 01 00 00 00 c3, the shared return-1 hub. THE HUB IDENTITY DISCRIMINATES: the '
                       'BASE cApplication::GetInputPhysicsTicks returns 2 and is rowed separately at '
                       '0x0049a730 as b8 02 00 00 00 c3, so the derived override returning 1 shows up as a '
                       'DIFFERENT body in the same slot index of the other table. No distinct PC body'),
    # ⚠ THE FOURTH ONE DIVERGES IN VALUE, AND THAT IS RECORDED RATHER THAN SMOOTHED OVER.
    'cLegoRacer2Application::IsNTSCBuild':
        ('0x00486a70', 'PS2 0026a270 size 0x8, Load World.cpp. Body is jr ra with 0x70001628, the R5900 '
                       'word t556 measured as RETURN 0. VIRTUAL at PS2 0x0039b924 = slot 31; PC slot 31 at '
                       '0x00534a10 holds 0x00486a70 = b8 01 00 00 00 c3, a shared RETURN-1 stub. '
                       'SO THE TWO PLATFORMS RETURN DIFFERENT VALUES, AND THE SEMANTIC CHECK THIS PROJECT '
                       'NORMALLY DEMANDS OF A FOLD DOES NOT PASS HERE. That is recorded, not explained '
                       'away. Two things say the mapping is nevertheless right. First, the correspondence '
                       'was validated on sixteen named controls with zero disagreements and is not in '
                       'question for this slot alone. Second, the BASE cApplication::IsNTSCBuild returns 0 '
                       'on PS2 AND its PC base-table slot 31 holds the return-0 hub 0x00403910, so the '
                       'base agrees on both platforms and only the DERIVED override differs. A region '
                       'flag is exactly the value expected to differ between a PAL PS2 build (SLES) and '
                       'the PC release, so the divergence lands precisely where a build difference would. '
                       'NOT CLAIMED: I did not confirm the PC release is NTSC by any independent means; '
                       'that reading is offered as the likely explanation, not as evidence'),
    # t575 -- Load World.cpp, cLegoWorld's OWN table. NOT the cApplication table: LR2.MAP gives
    # `cLegoWorld::__vt` at PS2 0x0039B9A0 size 0x58 (22 slots). The PC table is at 0x00534AC8, and that
    # is not an inference -- an EXHAUSTIVE unaligned .text scan for the constant 0x00534ac8 returns
    # EXACTLY ONE installer, `mov [ebx],0x534ac8` at 0x0049ae73 inside the rowed byte-DONE
    # cLegoWorld::cLegoWorld(sFileName&) (0x0049ae10 +0x63). The offset is -2 because PS2 slots 0 and 1
    # are ZERO WORDS. [CORRECTED t582: these are the gcc 2.x VTABLE HEADER (delta/index), NOT pure
    # virtuals. Disproof is measured -- cCamera, cLegoWheel and cThrusterMobile are CONCRETE classes,
    # instantiated by their own constructors, and every one of them still has the leading zero pair, which
    # a pure virtual cannot explain. Every PS2 table dumped in this run begins with it, and a secondary
    # interface inside a table begins with its own copy. The -2 offset is therefore STRUCTURAL and applies
    # to every class; the mapping and all controls below are unaffected.] Validated on THREE named controls
    # -- PS2 slot 3 cObject::StoreSubFrameState -> PC slot 1, PS2 slot 6 cLegoWorld::InitialiseObject
    # (0x0049ae80) -> PC slot 4, PS2 slot 9 cLegoWorld::ShutDownObject (0x0049b120) -> PC slot 7 -- with
    # arity corroboration on three more (PS2 slots 4/5 YouveBeenLinked/Unlinked -> PC bare-ret hubs; PS2
    # slot 8 UpdateObject(float) -> PC 33 c0 c2 04 00, return 0 taking one stack arg). Independently
    # corroborated by the base: PC cLegoWorld slots 0..3 are BYTE-IDENTICAL to PC cObject slots 0..3
    # (cObject::__vt is at 0x00535240, itself proven by the same installer scan -- cObject::cObject and
    # cObject::~cObject and nothing else).
    'cLegoWorld::ReInitialisable':
        ('0x00403910', 'PS2 0026b280 size 0x8, Load World.cpp. Body returns 0. VIRTUAL at PS2 0x0039b9bc '
                       '= slot 7 of cLegoWorld::__vt; PC slot 5 at 0x00534adc holds 0x00403910 = '
                       '33 c0 c3, the shared return-0 hub, which agrees with the PS2 body. THE HUB '
                       'IDENTITY DISCRIMINATES: a base returning 1 would sit on 0x00403920 instead, a '
                       'different address, so this is a positive check and not merely a plausible one. '
                       'No distinct PC body'),
    # THE DTOR TEST, and it comes out FOLD -- but the interesting part is that the PS2 body's SIZE was
    # misleading and had to be read rather than counted.
    'cLegoWorld::~cLegoWorld':
        ('0x004534e0', 'PS2 0026b210 size 0x70, Load World.cpp. VIRTUAL at PS2 slot 2; PC slot 0 at '
                       '0x00534ac8 holds 0x004534e0, which is rowed byte-DONE as '
                       'cObject::~cObject() [scalar deleting destructor] AND IS ALSO cObject OWN PC slot '
                       '0 -- the derived table reuses the base entry verbatim. The dtor test confirms '
                       'it: 0x004534e0 calls the real dtor 0x004a2ed0, whose first act is '
                       'mov [esi],0x535240, restoring cOBJECT vptr, never cLegoWorld 0x00534ac8. '
                       'STRONGER, BY EXHAUSTION: the only .text installer of 0x00534ac8 anywhere in the '
                       'image is the CONSTRUCTOR, and MSVC6 opens every dtor of a polymorphic class with '
                       'that store, so no distinct cLegoWorld dtor body can exist. '
                       'AND THE SEMANTIC CHECK PASSES, which 0x70 bytes of PS2 code made look unlikely: '
                       'that body is ENTIRELY ABI bookkeeping -- store cLegoWorld::__vt 0x0039b9a0 at '
                       'this+0x54, store cWorld::__vt 0x0039adf0 over it, jal cObject::~cObject '
                       '0x00216170, then the conditional operator delete 0x002006a0. No member '
                       'destruction and no cleanup, i.e. a TRIVIAL derived destructor, exactly the case '
                       'MSVC elides. Incidental structural fact: the second vptr store names cWorld as '
                       'the DIRECT base of cLegoWorld. No distinct PC body'),
    # t576 -- Load World.cpp, THE LAST TWO. CLOSES THE COMPILAND.
    # cLayerManager's PC table is 0x00536BF0, pinned the t575 way: an exhaustive unaligned .text scan for
    # that constant returns EXACTLY ONE installer, mov [esi],0x536bf0 at 0x004e65aa inside the rowed
    # byte-DONE cLayerManager::cLayerManager(sInitLayerManager*). NOTE it sits FOUR SLOTS INTO the
    # contiguous .rdata run 0x00536be0..0x00536c40 that contains cLayerManager::GetObjectSize -- the
    # merged-run trap t575 warned about, so the run start was NOT the table base.
    'cLayerManager::~cLayerManager':
        ('0x004534e0', 'PS2 0026a990 size 0x60, Load World.cpp. VIRTUAL at PS2 0x0039b948 = slot 2 of '
                       'cLayerManager::__vt 0x0039B940; PC slot 0 at 0x00536bf0 holds 0x004534e0, rowed '
                       'byte-DONE as cObject::~cObject() [scalar deleting destructor], which is ALSO '
                       'cObject own PC slot 0 -- and PC cLayerManager slots 0..3 are byte-identical to '
                       'PC cObject slots 0..3, a free offset check needing no name join. Dtor test: '
                       '0x004534e0 calls the real dtor 0x004a2ed0, whose first act is mov [esi],0x535240, '
                       'restoring cOBJECT vptr, never cLayerManager 0x00536bf0. AND BY EXHAUSTION: the '
                       'only .text installer of 0x00536bf0 image-wide is the CONSTRUCTOR, and MSVC6 opens '
                       'every dtor of a polymorphic class with that store, so no distinct cLayerManager '
                       'dtor body can exist. The semantic check passes: the 0x60 PS2 body is ENTIRELY ABI '
                       'bookkeeping -- ONE vptr store of cLayerManager::__vt 0x0039b940 at this+0x54, '
                       'jal cObject::~cObject 0x00216170, then the conditional operator delete '
                       '0x002006a0. No member destruction, i.e. a TRIVIAL derived destructor, exactly '
                       'the case MSVC elides. Only ONE vptr store here (cLegoWorld had two), which names '
                       'cObject as the DIRECT base of cLayerManager. No distinct PC body'),
    # A SHARED ICF HUB FOR 3-INT POD CONSTRUCTORS, and the road to it was two wrong turns. See the entry.
    'sAppGraphicsSettings::sAppGraphicsSettings':
        ('0x00404100', 'PS2 0026a8d0 size 0x14, Load World.cpp. Body is sw a1,0(a0) / sw a2,4(a0) / '
                       'sw a3,8(a0) / jr ra with the return-this word -- a trivial POD field-init ctor. '
                       'PC 0x00404100 is 8b 54 24 08 / 8b c1 / 8b 4c 24 04 / 89 08 / 8b 4c 24 0c / '
                       '89 50 04 / 89 48 08 / c2 0c 00: __thiscall, three stack args stored at +0 +4 +8, '
                       'returns this in EAX, ret 0xc confirming three 4-byte args -- an exact semantic '
                       'and arity match for the PS2 body. IT IS A SHARED FOLD HUB, NOT THIS CLASS '
                       'PRIVATE BODY: it has dozens of callers, two inside the rowed '
                       'cLegoBrickUtils::CreateALegoBrick() at 0x00404008 and 0x00404028 plus a dense '
                       'unrowed cluster spanning 0x00466eab..0x0046727c, which is far more traffic than a '
                       'graphics-settings struct built once or twice. Any 3-int POD ctor in the image '
                       'compiles to these exact bytes and ICF merges them all. '
                       'STATED LIMIT: I CANNOT PROVE THIS CLASS OWN COPY WAS AMONG THE FOLDED INPUTS '
                       'RATHER THAN INLINED AWAY AT EVERY CALL SITE -- the two are indistinguishable from '
                       'the body alone. Both dispositions agree on the operative question, that NO '
                       'distinct PC body is owed; the fold is recorded rather than a name being picked. '
                       'Corroborating negative: the rowed PC caller cLegoWorld::InitialiseObject '
                       '0x0049ae80, decompiled end to end, constructs no graphics-settings struct and '
                       'makes no SetGraphicsSettings call at all -- the 3-arg construction on a stack '
                       'temporary at +0x71 that superficially matches the PS2 call at +0x74 is '
                       'cFile::cFile(const char*,FileAccessType,int*) 0x004a21b0, checked and excluded'),
    # t577 -- Camera.cpp, TIER-1 BATCH OF 8. cObject's OWN DEFAULT VIRTUALS, whose linker-kept copies the
    # oracle attributes to Camera.cpp. ONE correspondence covers all of them, and it is the best-validated
    # one in this run: PS2 cObject::__vt 0x0039AD90 size 0x58 (22 slots) vs PC 0x00535240, offset -2
    # because PS2 slots 0 and 1 are ZERO WORDS -- the gcc 2.x VTABLE HEADER, not pure virtuals; see the
    # t582 correction above for the measured disproof. The PC base is
    # proven, not inferred -- the t575 installer scan returns cObject::cObject and cObject::~cObject as
    # the only writers of 0x00535240. Validated on SIX named controls with ZERO disagreements:
    # PS2 2 ~cObject -> PC 0 0x004534e0 ; PS2 3 StoreSubFrameState -> PC 1 0x004a3010 ;
    # PS2 6 InitialiseObject -> PC 4 0x004a2f10 ; PS2 9 ShutDownObject -> PC 7 0x004a2fe0 ;
    # PS2 14 Render -> PC 12 0x004aa790 ; PS2 20 LinkToOcclusion -> PC 18 0x004a30e0.
    # ⭐ INDEPENDENT ARITY CORROBORATION, needing no name join: every hub's ret form matches the mapped
    # method's declared parameter count -- 0 args on c3 / 33 c0 c3, 1 arg on c2 04 00 / 33 c0 c2 04 00,
    # 2 args on c2 08 00 / 33 c0 c2 08 00. All eight below agree on BOTH return value and arity.
    'cObject::YouveBeenLinked':
        ('0x004038d0', 'PS2 00209670 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. PS2 slot 4 -> '
                       'PC slot 2 at 0x00535248 = 0x004038d0, the bare-ret hub: void, zero args. '
                       'No distinct PC body'),
    'cObject::YouveBeenUnlinked':
        ('0x004038d0', 'PS2 00209680 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. PS2 slot 5 -> '
                       'PC slot 3 at 0x0053524c = 0x004038d0, the bare-ret hub: void, zero args. Sibling '
                       'of YouveBeenLinked above and identical in every respect. No distinct PC body'),
    'cObject::ReInitialisable':
        ('0x00403920', 'PS2 00209690 size 0x8, Camera.cpp. Delay slot is 24020001 = li v0,1, i.e. '
                       'RETURN 1. PS2 slot 7 -> PC slot 5 at 0x00535254 = 0x00403920 = '
                       'b8 01 00 00 00 c3, the return-1 hub. THIS CONFIRMS A PREDICTION MADE TWO TICKS '
                       'EARLIER: t575 banked the DERIVED cLegoWorld::ReInitialisable on the return-0 hub '
                       '0x00403910 and argued the hub identity discriminated because a base returning 1 '
                       'would sit on 0x00403920. The base is measured here and does exactly that. '
                       'No distinct PC body'),
    'cObject::UpdateObject':
        ('0x00403900', 'PS2 002096a0 size 0x8, Camera.cpp. Delay slot is 70001628, the R5900 word t556 '
                       'measured as RETURN 0. PS2 slot 8 -> PC slot 6 at 0x00535258 = 0x00403900 = '
                       '33 c0 c2 04 00: returns 0 and takes ONE stack arg, matching UpdateObject(float). '
                       'No distinct PC body'),
    'cObject::PreparePhysics':
        ('0x00403910', 'PS2 002096b0 size 0x8, Camera.cpp. Delay slot 70001628 = RETURN 0. PS2 slot 11 -> '
                       'PC slot 9 at 0x00535264 = 0x00403910 = 33 c0 c3: returns 0, zero args. '
                       'No distinct PC body'),
    'cObject::UpdateCollision':
        ('0x004038d0', 'PS2 002096c0 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. PS2 slot 12 '
                       '-> PC slot 10 at 0x00535268 = 0x004038d0, the bare-ret hub: void, zero args. '
                       'No distinct PC body'),
    'cObject::PreRenderFunc':
        ('0x004038d0', 'PS2 002096d0 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. PS2 slot 13 '
                       '-> PC slot 11 at 0x0053526c = 0x004038d0, the bare-ret hub: void, zero args. '
                       'No distinct PC body'),
    'cObject::RenderDirectly':
        ('0x00403930', 'PS2 002096e0 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. PS2 slot 15 '
                       '-> PC slot 13 at 0x00535274 = 0x00403930 = c2 04 00: void taking ONE stack arg, '
                       'matching RenderDirectly(void*). The arity is what separates this hub from the '
                       'zero-arg bare-ret hub its siblings use. No distinct PC body'),
    # t578 -- Camera.cpp, the remaining 5 cObject defaults, held back at t577 only by the Tier-1 cap of 8.
    # Same correspondence as the t577 block above (PS2 cObject::__vt 0x0039AD90 <-> PC 0x00535240, offset
    # -2, six named controls). EVERY SLOT RE-MEASURED FROM THE IMAGE THIS TICK rather than quoted from
    # t577's dump, and the re-dump of slots 14..19 re-anchors the offset on its own named control:
    # slot 18 is cObject::LinkToOcclusion 0x004a30e0, exactly where PS2 slot 20 predicts.
    # Arity agrees on all five, which is what separates the four distinct hubs used here.
    'cObject::GetSpecialType':
        ('0x00403910', 'PS2 002096f0 size 0x8, Camera.cpp. Delay slot 70001628 = RETURN 0. PS2 slot 16 -> '
                       'PC slot 14 at 0x00535278 = 0x00403910 = 33 c0 c3: returns 0, zero args. '
                       'No distinct PC body'),
    'cObject::ProcessMessage':
        ('0x004038e0', 'PS2 00209700 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. PS2 slot 17 '
                       '-> PC slot 15 at 0x0053527c = 0x004038e0 = c2 08 00: void taking TWO stack args, '
                       'matching ProcessMessage(String24&,void*). No distinct PC body'),
    'cObject::GetCameraMode':
        ('0x00403910', 'PS2 00208960 size 0x8, Camera.cpp. Delay slot 70001628 = RETURN 0. PS2 slot 18 -> '
                       'PC slot 16 at 0x00535280 = 0x00403910 = 33 c0 c3: returns 0, zero args. '
                       'No distinct PC body'),
    'cObject::SpecialCameraControl':
        ('0x004038f0', 'PS2 00208970 size 0x8, Camera.cpp. Delay slot 70001628 = RETURN 0. PS2 slot 19 -> '
                       'PC slot 17 at 0x00535284 = 0x004038f0 = 33 c0 c2 08 00: returns 0 AND takes TWO '
                       'stack args, matching SpecialCameraControl(cCamera*,int&). The return value and '
                       'the arity together pick this hub out from the three neighbouring ones. '
                       'No distinct PC body'),
    'cObject::RelinkToOcclusion':
        ('0x00403930', 'PS2 00209710 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. PS2 slot 21 '
                       '-> PC slot 19 at 0x0053528c = 0x00403930 = c2 04 00: void taking ONE stack arg, '
                       'matching RelinkToOcclusion(cOcclusionDeterminer*). Note the CONTRAST with its '
                       'non-default sibling in the adjacent slot: cObject::LinkToOcclusion is a REAL body '
                       'at 0x004a30e0 (PC slot 18), so only the Relink variant is a defaulted no-op. '
                       'No distinct PC body'),
    # t579 -- Camera.cpp. cAtomPhysics defaults, and the STRUCTURE had to be corrected first.
    # BOTH cAtomPhysics (PS2 __vt 0x0039AD10) AND cMobilePhysics (0x0039AAE0) ARE ABSTRACT: slots 0-1 are
    # zero words, and an exhaustive installer scan over every candidate table finds NO installer that is
    # either class's own constructor -- every candidate is a DERIVED class's table installed by that
    # derived ctor. So there is no base table to read.
    # THE PHYSICS INTERFACE IS A SEPARATE MSVC SECONDARY VTABLE. PS2 CONCATENATES it into one long table
    # (cLegoWheel::__vt 0x003A0230 size 0xD4 = 53 slots: the cObject layout in 0..21, then a SECOND
    # zero-pair at 22/23 and the cAtomPhysics layout from 24), whereas MSVC emits a distinct secondary
    # table -- which is what the @88@ adjustor thunks exist to bridge.
    # cLegoWheel's PC secondary table is 0x00531a38, pinned by TWO independent .rdata scans that landed on
    # the same base (GetSurfacePropsAtPos 0x004a6460 at slot 3, cMobilePhysics::GetPosition 0x0042f2b0 at
    # slot 5). Offset is -2 again. VALIDATED ON ELEVEN NAMED CONTROLS WITH ZERO DISAGREEMENTS: IsMobile,
    # GetPhysicsGroup, GetSurfacePropsAtPos, GetPosition, GetRotationMat, GetQuaternion, SetPosition,
    # SetOrientation, GetpParentPhysics, StoreOldPQ, GetOldPQ. The overrides also land where PS2 says --
    # real cLegoWheel bodies at slots 4/13/14 and @88@ thunks at 11/12.
    'cAtomPhysics::CollisionCallBack':
        ('0x004038e0', 'PS2 00209660 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. This is the '
                       'ONE physics default that PS2 proves cLegoWheel INHERITS rather than overrides '
                       '(cLegoWheel::__vt sub-slot 39 still holds the cAtomPhysics address 0x00209660), '
                       'so its PC secondary slot carries the base default. cAtomPhysics slot 17 -> PC '
                       'slot 15 at 0x00531a74 = 0x004038e0 = c2 08 00: void taking TWO stack args, '
                       'matching CollisionCallBack(cCollisionInfo*,cPhysicsCollInfo&). No distinct PC '
                       'body. '
                       'DELIBERATELY NOT BANKED FROM THIS TABLE: the other six targets are all OVERRIDDEN '
                       'by cWheel/cLegoWheel here, so their slots show the OVERRIDE, not the default. '
                       'Slot 2 is the trap that proves the point -- it holds the return-0 hub 0x00403910, '
                       'which looks like a plausible default for CanBePutToSleep until you read the PS2 '
                       'body: cAtomPhysics::CanBePutToSleep is li v0,1, i.e. RETURN 1, so the real base '
                       'default must sit on 0x00403920. That slot is cWheel own trivial override folded '
                       'onto a different hub, and banking it would have recorded the wrong address'),
    # t580 -- Camera.cpp, the remaining SIX cAtomPhysics defaults. TIER-1 BATCH.
    # The problem t579 left: both cAtomPhysics and cMobilePhysics are abstract, and cLegoWheel OVERRIDES
    # six of the seven, so its secondary table shows the overrides rather than the defaults. Solved by
    # asking WHICH classes inherit them: every PS2 .vtables slot holding each base address was mapped back
    # to its owning ClassName::__vt, and six classes inherit ALL SIX (cCheckPoint, cAwardDisplay,
    # cLegoBrickObject, cLegoTerrain, cGeneralStatic, cTerrain2).
    # cLegoBrickObject was chosen because its PC secondary table has an UNAMBIGUOUS pin: an exhaustive
    # .text scan for 0x0052f318 returns exactly two installers and both are its own -- the ctor
    # cLegoBrickObject::cLegoBrickObject at 0x004038bc and the dtor at 0x004039a9. Offset -2 as always,
    # with slot 3 = cAtomPhysics::GetSurfacePropsAtPos 0x004a6460 as the named control.
    # ⭐ ALL SIX HUBS WERE PREDICTED FROM THE PS2 BODIES BEFORE THE TABLE WAS READ, AND ALL SIX MATCHED,
    # arity included. ⭐ CROSS-CHECK: slot 15 of this table holds 0x004038e0, independently re-confirming
    # the t579 cAtomPhysics::CollisionCallBack entry from a DIFFERENT class's table.
    # ⭐⭐ AND THIS SETTLES THE t579 TRAP BY MEASUREMENT: slot 2 here is 0x00403920 (return 1) while
    # cLegoWheel's slot 2 was 0x00403910 (return 0). The two tables disagree at exactly the slot PS2 marks
    # overridden and agree everywhere else, proving cLegoWheel's was cWheel's folded OVERRIDE and that
    # refusing to bank it was correct.
    'cAtomPhysics::CanBePutToSleep':
        ('0x00403920', 'PS2 00209610 size 0x8, Camera.cpp. Delay slot 24020001 = li v0,1, i.e. RETURN 1. '
                       'cAtomPhysics slot 4 -> PC slot 2 at 0x0052f320 = 0x00403920 = b8 01 00 00 00 c3, '
                       'the return-1 hub: returns 1, zero args. THE HUB IDENTITY IS THE WHOLE POINT HERE '
                       '-- cLegoWheel secondary table holds the return-ZERO hub 0x00403910 in this same '
                       'slot because cWheel overrides it with its own trivial body, so reading the base '
                       'default off the wrong table would have banked the wrong address. No distinct PC '
                       'body'),
    'cAtomPhysics::CollisionEffectCallBack':
        ('0x00403930', 'PS2 00209620 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. cAtomPhysics '
                       'slot 6 -> PC slot 4 at 0x0052f328 = 0x00403930 = c2 04 00: void taking ONE stack '
                       'arg, matching CollisionEffectCallBack(cCollisionInfo*). No distinct PC body'),
    'cAtomPhysics::UpdatePhysics':
        ('0x00403910', 'PS2 00209720 size 0x8, Camera.cpp. Delay slot 70001628 = RETURN 0. cAtomPhysics '
                       'slot 13 -> PC slot 11 at 0x0052f344 = 0x00403910 = 33 c0 c3: returns 0, zero '
                       'args. No distinct PC body'),
    'cAtomPhysics::PreparePhysics':
        ('0x00403910', 'PS2 00209630 size 0x8, Camera.cpp. Delay slot 70001628 = RETURN 0. cAtomPhysics '
                       'slot 14 -> PC slot 12 at 0x0052f348 = 0x00403910 = 33 c0 c3: returns 0, zero '
                       'args. Sibling of UpdatePhysics above and on the same hub. No distinct PC body'),
    'cAtomPhysics::PreventCollisionImpulse':
        ('0x00403900', 'PS2 00209640 size 0x8, Camera.cpp. Delay slot 70001628 = RETURN 0. cAtomPhysics '
                       'slot 15 -> PC slot 13 at 0x0052f34c = 0x00403900 = 33 c0 c2 04 00: returns 0 AND '
                       'takes ONE stack arg, matching PreventCollisionImpulse(cCollisionInfo*). The arity '
                       'is what separates it from the zero-arg return-0 hub its neighbours use. '
                       'No distinct PC body'),
    'cAtomPhysics::StoreSpecialContact':
        ('0x00403930', 'PS2 00209650 size 0x8, Camera.cpp. Body is jr ra + nop, i.e. EMPTY. cAtomPhysics '
                       'slot 16 -> PC slot 14 at 0x0052f350 = 0x00403930 = c2 04 00: void taking ONE '
                       'stack arg, matching StoreSpecialContact(cCollisionInfo*). No distinct PC body'),
    # t581 -- Camera.cpp. cCamera's OWN table, and none of these three is a plain no-op hub.
    # PC cCamera primary table is 0x00536050, pinned by an exhaustive .text scan returning cCamera's own
    # dtor 0x004ba16e plus one unrowed body at 0x004b9f47 (almost certainly the still-open ctor). The
    # cObject-layout region uses offset -2 and is validated on SEVEN named controls with zero
    # disagreements: ~cCamera 2->0, StoreSubFrameState 3->1, InitialiseObject 6->4, UpdatePhysics 10->8,
    # cObject::Render 14->12, GetCameraMode 18->16 (b8 03 00 00 00 c3, returns 3), LinkToOcclusion 20->18.
    # The table runs 27 slots: PS2 44..50 map onto PC 20..26 at offset -24, giving FIVE more named
    # controls (GetObjectSize, GetTargetCameraMode, GetBackAndAboveParams, GetPoleParams, plus the folded
    # interpolant pair appearing at PC 22 AND 24 exactly where PS2 puts its two distinct addresses).
    'cCamera::ShutDownObject':
        ('0x004ba270', 'PS2 00208130 size 0x8, Camera.cpp. NOT a no-op: the body is j 0x00216380 + nop, a '
                       'TAIL JUMP to cObject::ShutDownObject. PS2 slot 9 -> PC slot 7 at 0x0053606c = '
                       '0x004ba270, which is e9 6b 8d fe ff -- a five-byte JMP thunk. Target decoded '
                       'mechanically rather than by hand: rel = -94869, so 0x004ba270 + 5 - 94869 = '
                       '0x004a2fe0 = cObject::ShutDownObject(), mirroring the PS2 tail jump exactly. '
                       'That thunk is ICF-SHARED by every class whose ShutDownObject merely forwards to '
                       'the base; the ledger currently carries it under cSpinner::ShutDownObject, which '
                       'is why this is recorded as a FOLD and no row is renamed. No distinct PC body'),
    'cCamera::GetRequiredQuat':
        ('0x00403910', 'PS2 00208b40 size 0x8, Camera.cpp. Delay slot 70001628 = RETURN 0. PS2 slot 47 -> '
                       'PC slot 23 at 0x005360ac = 0x00403910 = 33 c0 c3: returns 0, zero args. Sits in '
                       'the extra region mapped at offset -24, whose neighbours on both sides are named '
                       'controls (GetTargetCameraMode, GetBackAndAboveParams, GetPoleParams). '
                       'No distinct PC body'),
    'cCamera::GetTargetInterpolant':
        ('0x004ba130', 'PS2 00209440 size 0xC, Camera.cpp. THE PC BODY IS ALREADY ROWED -- 0x004ba130 is '
                       'byte-DONE with ps2_name "cCamera::GetRequiredQuatInterpolant() / '
                       'cCamera::GetTargetInterpolant() [ICF-folded, 2 methods -> 1 OG fn]" -- but that '
                       'row ps2_addr is the SIBLING 0x00208b30, so this address has no row of its own and '
                       'the probe reports it unrowed. This entry records the fold partner; it is NOT new '
                       'work and NOTHING was renamed. '
                       'THE FOLD IS CONFIRMED SEMANTICALLY, NOT ASSUMED: both PS2 bodies are byte '
                       'identical, 44800000 (mtc1 zero,f0) + jr ra, i.e. both RETURN 0.0f, and the PC '
                       'body d9 05 f0 f2 52 00 c3 loads the float at 0x0052f2f0, whose value was read and '
                       'is 0.0. Structurally corroborated too: the PC table holds 0x004ba130 at BOTH slot '
                       '22 and slot 24, exactly where PS2 places GetTargetInterpolant (46) and '
                       'GetRequiredQuatInterpolant (48). No distinct PC body'),
    # t582 -- Camera.cpp. The two cClassRegistration base defaults, read off TWO independent PC tables.
    # cClassRegistration::__vt is PS2 0x0039B5F0 size 0x18 (6 slots) and every cRegister* table is the
    # same shape: slot 2 GetName (inherited), slot 3 MakeGameObj (PURE in the base -- it is ZERO there and
    # non-zero in every derived), slot 4 GetVersionNum (inherited), slot 5 ConvertInitDataToNewFormat.
    # TWO PC tables were pinned independently, each by a single installer, and they AGREE SLOT FOR SLOT:
    # cRegisterLayerManager 0x00536be0 (named control slot 1 = cRegisterLayerManager::MakeGameObj
    # 0x004e6510) and cRegisterAwardDisplay 0x00530ad0 (slot 1 = cRegisterAwardDisplay::MakeGameObj
    # 0x00439120). Offset -2. Arity corroborates: slot 3 is 0x0040eca0 = 33 c0 c2 10 00, returning 0 and
    # taking FOUR stack args, matching ConvertInitDataToNewFormat(void*,unsigned int&,int,unsigned int).
    # Incidental: 0x00536be0 is why t576 saw a "merged run" around cLayerManager -- this table sits
    # immediately before cLayerManager's own 0x00536bf0.
    'cClassRegistration::GetVersionNum':
        ('0x00403910', 'PS2 00209a20 size 0x8, Camera.cpp. Delay slot 70001628 = RETURN 0. PS2 slot 4 -> '
                       'PC slot 2, measured as 0x00403910 = 33 c0 c3 in BOTH independent tables '
                       '(0x00536be8 and 0x00530ad8): returns 0, zero args. Predicted before the tables '
                       'were read, and confirmed. Referenced from 72 PS2 vtables, i.e. the class-wide '
                       'default. No distinct PC body'),
    'cClassRegistration::GetName':
        ('0x0040ec90', 'PS2 00209a10 size 0x8, Camera.cpp. PS2 slot 2 -> PC slot 0, measured as '
                       '0x0040ec90 = 8d 41 04 c3 in BOTH independent tables (0x00536be0 and 0x00530ad0), '
                       'i.e. lea eax,[ecx+4]; ret -- it returns THIS+4. The ledger already describes that '
                       'address as a massive non-class-specific ICF fold hub for 4-byte accessors, which '
                       'is why this is recorded as a fold and no row is renamed. '
                       'NOTE THE PLATFORM DIFFERENCE, WHICH IS EXPLAINED RATHER THAN GLOSSED: the PS2 '
                       'delay slot is 70801628, the word this project reads as returning the a0-derived '
                       'value, i.e. THIS+0. The four-byte discrepancy is exactly the MSVC vptr that sits '
                       'at offset 0 where gcc does not put it (t575 measured gcc storing cLegoWorld vptr '
                       'at this+0x54). Both platforms return the address of the name buffer embedded at '
                       'the start of the object; only the offset of that buffer differs. '
                       'I PREDICTED 8b c1 c3 (return this) FROM THE PS2 BODY AND THAT PREDICTION WAS '
                       'WRONG IN THE OFFSET -- recorded because the measurement, not the prediction, is '
                       'the evidence. Referenced from 77 PS2 vtables. No distinct PC body'),
    # t583 -- Rigid Physics.cpp (new seam). Four more cAtomPhysics defaults, off the SAME cLegoBrickObject
    # secondary table 0x0052f318 that t580 validated -- reused rather than re-derived, but every slot was
    # re-measured from the image. cLegoBrickObject is confirmed to INHERIT all four: its PS2 table
    # 0x0039CC80 holds the cAtomPhysics addresses at sub-slots 25, 40, 41 and 43.
    # The table's extent is now pinned on both sides: PS2 sub-table slots 24..43 = 20 entries map to PC
    # 0..19, PC slot 18 is cLegoBrickObject::~cLegoBrickObject [@88@ MI adjustor thunk] exactly where PS2
    # slot 42 puts @88@__dt__16cLegoBrickObjectFv (a NAMED CONTROL), and PC 0x0052f368 begins a NEW table
    # whose slots 0 and 1 are a ??_G plus cObject::StoreSubFrameState -- i.e. the cObject-layout PRIMARY.
    # Arity agrees on all four; GetOldPQ is the discriminating one.
    'cAtomPhysics::GetPhysicsGroup':
        ('0x00403910', 'PS2 00215380 size 0x8, Rigid Physics.cpp. Delay slot 70001628 = RETURN 0. '
                       'cAtomPhysics slot 3 -> PC slot 1 at 0x0052f31c = 0x00403910 = 33 c0 c3: returns '
                       '0, zero args. No distinct PC body'),
    'cAtomPhysics::StoreOldPQ':
        ('0x004038d0', 'PS2 00215bd0 size 0x8, Rigid Physics.cpp. Body is jr ra + nop, i.e. EMPTY. '
                       'cAtomPhysics slot 18 -> PC slot 16 at 0x0052f358 = 0x004038d0, the bare-ret hub: '
                       'void, zero args. NOTE the contrast with cMobilePhysics, which OVERRIDES this with '
                       'a real body (0x0042f190, seen in cLegoWheel secondary table) -- the default is '
                       'only visible from a non-mobile class, which is why cLegoBrickObject was used. '
                       'No distinct PC body'),
    'cAtomPhysics::GetOldPQ':
        ('0x004038f0', 'PS2 00215be0 size 0x8, Rigid Physics.cpp. Delay slot 70001628 = RETURN 0. '
                       'cAtomPhysics slot 19 -> PC slot 17 at 0x0052f35c = 0x004038f0 = 33 c0 c2 08 00: '
                       'returns 0 AND takes TWO stack args, matching GetOldPQ(Vector&,Quaternion&). The '
                       'arity is what separates this hub from the three others used in the same table. '
                       'cMobilePhysics overrides it with a real body at 0x0042f1d0. No distinct PC body'),
    'cAtomPhysics::ZeroKineticEnergy':
        ('0x004038d0', 'PS2 00215bf0 size 0x8, Rigid Physics.cpp. Body is jr ra + nop, i.e. EMPTY. '
                       'cAtomPhysics slot 21 -> PC slot 19 at 0x0052f364 = 0x004038d0, the bare-ret hub: '
                       'void, zero args. It is the LAST slot of the secondary table, and the boundary is '
                       'measured rather than assumed -- the very next dword begins a different table. '
                       'No distinct PC body'),
    # t584 -- Rigid Physics.cpp. The two NON-VIRTUAL stubs, settled by the ROWED-CALLER test after
    # climbing TWO levels of the call tree, because the immediate caller of each is itself unrowed.
    # ⛔ THE HUB WAS *NOT* THE FAMILIAR 0x00403910. Both fold onto 0x00473140, which is also 33 c0 c3
    # (return 0, pc_size 3). IDENTICAL STUBS EXIST AT SEVERAL ADDRESSES IN THIS IMAGE -- ICF did not merge
    # them all -- so the CALL SITE decides which one, never the shape. Assigning by shape would have put
    # both of these on the wrong address while looking perfectly correct.
    # HOW THE CALLER WAS REACHED: each stub has exactly ONE PS2 caller (StandardPreparePhysics 0x00214a80
    # and StandardUpdatePhysics 0x00214b50) and both of those are unrowed, so the test climbed one level
    # further to their callers. cWalkerSkeleton::PreparePhysics is rowed at PC 0x00452dd0 and its only
    # call is 0x004a6620; cWalkerSkeleton::UpdatePhysics is rowed at PC 0x00452fc0 and its only repeated
    # call is 0x004a67b0. INFERENCE, STATED AS SUCH: those two unrowed bodies are taken to be the PC
    # Standard*Physics pair on four strands -- each is called from the rowed PS2-twin caller at the
    # position PS2 makes its Standard* call, the two are ADJACENT on PC exactly as 0x00214a80/0x00214b50
    # are adjacent on PS2, and BOTH open with the same mov eax,[this+0xa4] / test / jz shape, i.e. the
    # attached-parent-physics check that guards the Attached* call on PS2. They are used as caller context
    # only; NEITHER WAS ROWED.
    'cMobilePhysics::AttachedPreparePhysics':
        ('0x00473140', 'PS2 00215b60 size 0x8, Rigid Physics.cpp. Delay slot 70001628 = RETURN 0. '
                       'NON-VIRTUAL -- it appears in ZERO vtables, so the slot method is inapplicable and '
                       'the caller test is the only route. Its sole PS2 caller is StandardPreparePhysics '
                       'at +0x14. In the PC counterpart 0x004a6620 the CALL SURVIVED: mov eax,[ecx+0xa4] '
                       '/ test eax,eax / jz / call 0x00473140, on exactly the attached branch PS2 guards '
                       'its jal with. 0x00473140 is 33 c0 c3, a return-0 stub, agreeing with the PS2 '
                       'body. No distinct PC body. '
                       'LEDGER-HYGIENE NOTE, NOT ACTED ON: the row at 0x00473140 currently reads '
                       '(BuildCurveFormat -- PC-only DirectInput DIDATAFORMAT builder, no PS2 twin) with '
                       'pc_size 0x3. A three-byte xor eax,eax / ret cannot be a DIDATAFORMAT builder, so '
                       'that name looks like an over-claim on a shared stub -- but per the standing rule '
                       'the fold is recorded and NO row is renamed'),
    'cMobilePhysics::AttachedUpdatePhysics':
        ('0x00473140', 'PS2 00215b50 size 0x8, Rigid Physics.cpp. Delay slot 70001628 = RETURN 0. '
                       'NON-VIRTUAL, zero vtable slots. Sole PS2 caller is StandardUpdatePhysics at '
                       '+0x3c; the PC counterpart 0x004a67b0 opens mov eax,[esi+0xa4] / test eax,eax / '
                       'jz / call 0x00473140 -- the SAME stub as its sibling above, which is the expected '
                       'outcome since the two PS2 bodies are byte identical and therefore fold together. '
                       'The two folding to one address means the fold does not distinguish them, which is '
                       'why this is recorded as a fold and no name is picked. No distinct PC body'),
    # t586 -- Rigid Physics.cpp. cWorldProperties dtor: the t575 method, fourth clean application.
    # The class's PC ctor 0x004a7190 calls cObject::cObject 0x004a2e20 then does mov [esi],0x5353ec, and
    # an exhaustive .text scan for 0x005353ec returns EXACTLY ONE installer -- that ctor. Since MSVC6
    # opens every dtor of a polymorphic class with the same store, no distinct PC dtor body can exist.
    'cWorldProperties::~cWorldProperties':
        ('0x004534e0', 'PS2 00215b70 size 0x60, Rigid Physics.cpp. PS2 slot 2 of cWorldProperties::__vt '
                       '0x0039ACB0 (the body itself names that table: lui/addiu build 0x0039acb0 and the '
                       'aligned-dword scan puts the function at 0x0039acb8, i.e. slot 2). PC slot 0 at '
                       '0x005353ec holds 0x004534e0, rowed byte-DONE as cObject::~cObject [scalar '
                       'deleting destructor] -- the base entry reused. PC slots 0..4 of this table are '
                       'byte-identical to cObject own slots 0..4, a free check needing no name join. '
                       'THE SEMANTIC CHECK PASSES: the 0x60 PS2 body is entirely ABI bookkeeping -- ONE '
                       'vptr store of 0x0039acb0 at this+0x54, jal cObject::~cObject 0x00216170, then the '
                       'conditional operator delete 0x002006a0. No member destruction, i.e. a TRIVIAL '
                       'derived destructor, exactly what MSVC elides. The single vptr store names cObject '
                       'as the DIRECT base, which the constructor independently confirms by calling '
                       'cObject::cObject. No distinct PC body'),
    # t592 -- Camera.cpp. The LAST THREE cAtomPhysics defaults, the ones t578/t579 had to defer because
    # cMobilePhysics OVERRIDES all three with real bodies (0x0042f2b0 / 0x0042f2d0 / 0x0042f2f0), so no
    # mobile class could show the base version. cLegoBrickObject INHERITS them -- its PS2 table 0x0039CC80
    # holds the cAtomPhysics addresses at sub-slots 29, 30 and 31 -- so they are readable off the same
    # secondary table 0x0052f318 validated at t580 and extent-pinned at t583.
    # ⭐ THE DECISIVE CROSS-CHECK IS THAT EACH GETTER RETURNS THE FIELD ITS SETTER WRITES, and the setter
    # offsets were measured independently at t587: cAtomPhysics::SetPosition copies three dwords to
    # this+0x20, and SetOrientation copies four to this+0x10 then builds the matrix at this+0x2c.
    # The three hubs return exactly those three addresses. Each is a nullary const accessor returning a
    # pointer, so a bare ret with no stack cleanup is the correct arity.
    'cAtomPhysics::GetPosition':
        ('0x00403940', 'PS2 00208b10 size 0x8, Camera.cpp. cAtomPhysics slot 7 -> PC slot 5 at 0x0052f32c '
                       '= 0x00403940 = 8d 41 20 c3, i.e. lea eax,[ecx+0x20]; ret -- it returns the '
                       'address of the field at this+0x20, which is exactly where '
                       'cAtomPhysics::SetPosition (rowed t587 at 0x004a63b0) copies its three Vector '
                       'dwords. Shared lea eax,[ecx+K] accessor hub, not class-specific, so the fold is '
                       'recorded and no name is picked. No distinct PC body'),
    'cAtomPhysics::GetRotationMat':
        ('0x00403950', 'PS2 00208cf0 size 0x8, Camera.cpp. cAtomPhysics slot 8 -> PC slot 6 at 0x0052f330 '
                       '= 0x00403950 = 8d 41 2c c3, i.e. lea eax,[ecx+0x2c]; ret. this+0x2c is where '
                       'cAtomPhysics::SetOrientation (rowed t587 at 0x004a63f0) does lea ecx,[esi+0x2c] '
                       'before calling the rotation-matrix build 0x004a4d30 -- so the getter returns the '
                       'matrix the setter rebuilds. Shared accessor hub. No distinct PC body'),
    'cAtomPhysics::GetQuaternion':
        ('0x00403960', 'PS2 00208b20 size 0x8, Camera.cpp. cAtomPhysics slot 9 -> PC slot 7 at 0x0052f334 '
                       '= 0x00403960 = 8d 41 10 c3, i.e. lea eax,[ecx+0x10]; ret. this+0x10 is where '
                       'SetOrientation copies its four Quaternion dwords. THE THREE OFFSETS ALSO '
                       'DISCRIMINATE THE THREE SLOTS FROM EACH OTHER without relying on the mapping: '
                       '0x20 position, 0x2c matrix, 0x10 quaternion are three distinct constants and each '
                       'matches its own setter. Shared accessor hub. No distinct PC body'),
    # t599 -- Camera.cpp. AN OVERLOAD THE BARE-NAME KEY WAS SILENTLY COVERING.
    # ⚠ KEYED ON THE **FULL SIGNATURE**, DELIBERATELY. t571 added a bare `Vector::Vector` entry for the
    # DEFAULT constructor (folded onto the trivial-ctor hub 0x00409190). Camera.cpp has THREE Vector
    # constructors, and the bare key silently marked all three suppressed although only one was ever
    # evidenced -- the t426/t598 collision. Consumers must therefore try the FULL signature as a key
    # before falling back to the bare name, and must refuse a bare-name match when the compiland holds
    # more than one oracle entry sharing that bare name.
    'Vector::Vector(float,float,float)':
        ('0x00404100', 'PS2 00209a50 size 0x14, Camera.cpp. The body is three swc1 stores of the FLOAT '
                       'ARGUMENT registers -- swc1 f12,0(a0) / swc1 f13,4(a0) / swc1 f14,8(a0) -- then '
                       'jr ra with the return-this word: a three-float field-init constructor. '
                       'PC 0x00404100 is 8b 54 24 08 / 8b c1 / 8b 4c 24 04 / 89 08 / 8b 4c 24 0c / '
                       '89 50 04 / 89 48 08 / c2 0c 00 -- it loads THREE stack args, stores them at +0, '
                       '+4 and +8, returns this in EAX, and ret 0xc confirms three 4-byte args. Exact '
                       'semantic and arity match. '
                       'IT IS A SHARED ICF HUB, NOT THIS CLASS OWN BODY: t576 measured dozens of callers '
                       'on that address, two inside the rowed cLegoBrickUtils::CreateALegoBrick plus a '
                       'dense cluster at 0x00466eab..0x0046727c. Every three-int-or-float POD ctor in the '
                       'image compiles to those exact bytes and ICF merges them, so the fold is recorded '
                       'and no name is picked -- the same disposition t576 gave '
                       'sAppGraphicsSettings::sAppGraphicsSettings, which is almost certainly folded here '
                       'too. No distinct PC body. '
                       'STILL OPEN, RECORDED SO IT IS NOT LOST AGAIN: the sibling '
                       'Vector::Vector(const Vector&) PS2 00209a30 size 0x20 copies THREE floats from a '
                       'source pointer and needs a ONE-arg ret 4 body; 0x00404120 was checked and '
                       'REJECTED because it takes TWO args (ret 8) and copies FOUR dwords.'),
    # t568 -- Timing.cpp. THREE PS2-ONLY VSYNC-INTERRUPT FUNCTIONS, EACH JUDGED ON A MEASURED CALLER OR
    # AN EE-ONLY INSTRUCTION, PLUS ONE FOLD. The PC keeps time with the x86 timestamp counter, not a
    # VSync IRQ: the PC Timing.cpp cluster 0x004b2960..0x004b2d01 is densely rowed with only alignment
    # padding (largest hole 29 bytes) and ALREADY CONTAINS a row the ledger describes as
    # `ReadTSC -- PC-only x86 rdtsc reader, no PS2 twin`. So the PS2 VSync counter machinery has no PC
    # counterpart, and that is a platform difference rather than missing work.
    'StartTimingSystem':
        ('PS2-ONLY', 'PS2 00207500 size 0x16c, Timing.cpp. Sets up the PS2 VSync timing system. Its ONLY '
                     'jal caller in the whole image is 0x002254bc, inside cPS2Renderer::ResetGraph in '
                     'PS2 Renderer Setup.cpp -- a compiland that is PS2-only by its own name. Nothing '
                     'outside the PS2 renderer reaches it'),
    'GetVFrameNumber':
        ('PS2-ONLY', 'PS2 00207910 size 0x58, Timing.cpp. Reads the VSync-maintained frame counter using '
                     'EE 64-bit ld/sd against gp-relative globals. Its ONLY jal caller in the whole image '
                     'is 0x00225a98, inside cPS2Renderer::BeginRendering in PS2 Renderer Setup.cpp. Same '
                     'PS2-only reachability as StartTimingSystem above'),
    'VSyncInteruptFunction':
        ('PS2-ONLY', 'PS2 00207670 size 0x24, Timing.cpp. The VSync interrupt handler itself: it loads a '
                     'gp-relative global, does a 64-bit ld / daddiu / sd increment and then a sync '
                     'instruction -- EE-only encodings with no x86 equivalent in this shape -- and '
                     'returns 0. It has ZERO jal callers, which is expected for a handler installed by '
                     'address rather than called. NOT CLAIMED: I did not locate the installation site '
                     'that takes its address'),
    # The fourth entry is NOT PS2-only; it is a fold, and the two must not be conflated.
    'cTimer::GetVFrame':
        ('0x004b2b50', 'PS2 002079c0 size 0x8, Timing.cpp. Body is jr ra with 0x70001628 in the delay '
                       'slot, i.e. RETURN 0. cTimer is an abstract base: its PS2 vtable region around '
                       '0x0039aa00 is almost entirely ZERO words -- gcc emits 0 for pure virtuals -- with '
                       'this the only implemented slot. On PC the derived cMDTimer::GetVFrame is rowed '
                       'byte-DONE at 0x004b2b50 and its body is 33 c0 33 d2 c3, i.e. xor eax,eax / '
                       'xor edx,edx / ret -- a 64-bit ZERO return. A base method that also returns 0 '
                       'compiles to exactly those bytes, so it folds onto that body. Corroboration: '
                       '0x004b2b50 has exactly ONE aligned dword slot image-wide (0x00535c8c, the cMDTimer '
                       'vtable), so there is no separate cTimer vtable slot pointing at a distinct body. '
                       'ALTERNATIVE ACKNOWLEDGED: MSVC may simply never emit the abstract base method at '
                       'all. Both readings agree that there is NO distinct PC body, which is what this '
                       'entry records'),
    # t566 -- Lego Weapons.cpp. THE CORRESPONDENCE HERE HAS *TWO* REGIONS, NOT ONE OFFSET, AND THAT IS
    # A STRUCTURAL FACT RATHER THAN A FUDGE. PS2 cLegoWeapon vtable base 0x0039e098, PC base 0x005334ec
    # (the PC table ends at slot 25; slot 26 is not a .text pointer).
    #   * slots 0..~21  map at offset  0   -- the cObject block. Controls: slot 0 dtor, 1
    #     StoreSubFrameState, 4 InitialiseObject, 18 LinkToOcclusion all land on the same-named PC body.
    #   * slots 42..47  map at offset -22  -- the class's own methods. Controls: 42 GetObjectSize -> PC
    #     20, 44 ActivateWeapon -> PC 22, 46 DeactivateWeapon -> PC 24, all three landing on the
    #     correspondingly-named rowed PC body.
    # THE 22-SLOT GAP IS THE cMobilePhysics/cAtomPhysics INTERFACE: gcc inlines the secondary base's
    # virtuals into the primary table, MSVC keeps them in a separate secondary table. A single offset
    # therefore CANNOT fit, and t565's "the offset is per class" sharpens to "it can also be per REGION".
    # The three entries below are all read from the -22 or 0 region on validated controls.
    'cLegoWeapon::ShutDownObject':
        ('0x00451be0', 'PS2 002e7a40 size 0x8, Lego Weapons.cpp. Body is j 0x00303760 + nop, a bare '
                       'TAIL-JUMP to the base implementation. VIRTUAL at PS2 0x0039e0b4 = slot 7 of the '
                       'table based at 0x0039e098; under the offset-0 cObject region that is PC slot 7 at '
                       '0x00533508, holding 0x00451be0 -- itself a five-byte e9 tail-jmp, already rowed '
                       'byte-DONE as cThePits::ShutDownObject. Both sides are a single tail-jump, the '
                       'classic fold magnet. THIS FOLD WAS ALREADY DOCUMENTED in the byte-gate exempt '
                       'allowlist for _ShutDownObject_cLegoWeapon__QAEXXZ.match, which records the two '
                       'golden files as byte-identical; this entry is the answer-key half of that same '
                       'finding. No distinct PC body'),
    'cLegoWeapon::UseWeapon':
        ('0x00479030', 'PS2 002e7b90 size 0x8, Lego Weapons.cpp. Body is jr ra + nop, i.e. EMPTY. VIRTUAL '
                       'at PS2 0x0039e14c = slot 45; under the -22 region that is PC slot 23 at '
                       '0x005335a8, holding 0x00479030, a ONE-byte c3 already rowed byte-DONE as '
                       'cMenuItem::ShutDown. An empty no-argument member compiles to exactly that, so the '
                       'semantics agree independently of the slot arithmetic. No distinct PC body'),
    'cLegoWeapon::GetTotalWeaponEffectTime':
        ('0x004ba130', 'PS2 002e7cd0 size 0xc, Lego Weapons.cpp. Body is the COP1 word 0x44800000, which '
                       'is mtc1 zero,f0 -- load 0.0f into the float return register -- then jr ra + nop, '
                       'i.e. RETURN 0.0f. VIRTUAL at PS2 0x0039e144 = slot 43; under the -22 region that '
                       'is PC slot 21 at 0x00533540, holding 0x004ba130, which is '
                       'd9 05 f0 f2 52 00 c3 = fld dword ptr [0x0052f2f0] then ret. THE CONSTANT AT '
                       '0x0052f2f0 WAS READ AND IS 0.0, so both sides return the same float and the '
                       'semantics agree independently of the slot arithmetic. That hub is already rowed '
                       'byte-DONE as an ICF fold of two cCamera interpolant getters. No distinct PC body'),
    # t565 -- Weapon Pickups.cpp, and here the slot correspondence DID validate, at offset ZERO.
    # PS2 cWeaponPickup vtable base is 0x0039de08 (its slot 0 is the destructor and slot 1
    # cObject::StoreSubFrameState, the same canonical cObject layout cLegoTerrain uses), so
    # ProcessMessage at 0x0039de44 is SLOT 15. The PC table is 0x00533a38, recorded in
    # include/WeaponPickups.h, and slot 15 is 0x00533a74 -> 0x00489970.
    # THE OFFSET WAS VALIDATED BEFORE IT WAS USED, on seven NAMED controls: slot 0 destructor, 1
    # StoreSubFrameState, 4 InitialiseObject, 6 UpdateObject, 7 ShutDownObject, 12 Render and 18
    # LinkToOcclusion all land on the correspondingly-named PC body. Four further slots corroborate by
    # ARITY without being used to derive the offset: ReInitialisable on the return-1 hub, GetSpecialType
    # on return-0, SpecialCameraControl (two arguments) on 33 c0 c2 08 00, and RelinkToOcclusion (one
    # argument) on the ret 4 hub.
    # ⚠ NOTE THE OFFSET IS PER CLASS: cLegoTerrain needed +2 at t561 because its PC table carries two
    # extra leading slots. That is exactly why it must be re-validated for every class rather than
    # carried forward.
    'cWeaponPickup::ProcessMessage':
        ('0x00489970', 'PS2 002e11b0 size 0x8, Weapon Pickups.cpp. Body is jr ra + nop, i.e. EMPTY, and '
                       'it is VIRTUAL (PS2 slot 0x0039de44 = slot 15 of the table based at 0x0039de08). '
                       'Under the offset-0 correspondence validated on seven named controls, PC slot 15 '
                       'at 0x00533a74 holds 0x00489970, a three-byte c2 08 00 -- a two-argument void '
                       'stub, which is exactly what an empty ProcessMessage(String24&,void*) compiles to. '
                       'That body is already rowed byte-DONE under cAISupervisor::SetAIObjectSleeping, '
                       'itself a two-argument void, so this is an ICF fold onto it and NOT a rename: one '
                       'PC body, two oracle symbols. Position corroborates independently -- 0x00489970 '
                       'sits between the rowed UpdateFloatingBrick 0x004898a0 and Render 0x00489980, '
                       'which is where PS2 link order puts ProcessMessage 0x2e11b0 between '
                       'UpdateFloatingBrick 0x2e10b0 and Render 0x2e11c0. No distinct PC body'),
    # t563 -- THE ONE GetObjectSize THAT RETURNS ZERO, AND THEREFORE THE ONE WITH NO PC BODY.
    # t561 refused this entry twice for want of a vtable slot correspondence. The correspondence turned
    # out to be unnecessary: the FAMILY settles it.
    #   1. PS2 cTerrain2::GetObjectSize is 8 bytes, jr ra with 0x70001628 in the delay slot -- the R5900
    #      word t556 measured, via the cApplication hub alignment, as RETURN 0.
    #   2. On PC every class implements GetObjectSize as its own 6-byte `b8 <imm32> c3`, i.e.
    #      mov eax,<sizeof>; ret. SIXTY-NINE of them are rowed byte-DONE, every one opens with 0xb8, and
    #      NOT ONE of them returns zero -- measured across all 69, not sampled.
    #   3. A no-argument member returning 0 does not compile to `b8 00 00 00 00 c3`; MSVC emits
    #      `33 c0 c3`, which IS the shared hub 0x00403910, already rowed byte-DONE.
    #   4. Confirming that nothing distinct was emitted: a whole-image byte scan for
    #      `b8 f0 4a 00 00 c3` (mov eax,0x4af0 -- the cTerrain2 object size the LegoTerrain source
    #      records) returns ZERO hits.
    #   5. Corroboration from the tables: cTerrain2 PC secondary vtable 0x00536744 and cLegoTerrain
    #      0x00531970 are byte-identical and both hold 0x00403910 in the region where the PS2 secondary
    #      places GetObjectSize.
    # ⚠ THE SLOT INDEX IS STILL NOT CLAIMED. The PS2 secondary tables have 4 live entries and the PC ones
    # at least 10, no constant offset satisfies both measurable constraints (GetObjectSize returns 0;
    # GetSurfacePropsAtPos takes 3 arguments), and there is no rowed control in the PC secondary. The
    # fold conclusion above does not depend on the slot, which is why it can be banked while the slot
    # correspondence stays refused.
    'cTerrain2::GetObjectSize':
        ('0x00403910', 'PS2 002f6090 size 0x8, Lego Terrain.cpp. Body is jr ra with 0x70001628 in the '
                       'delay slot, i.e. return 0. Every other class emits its own 6-byte b8 imm32 c3 for '
                       'GetObjectSize -- 69 are rowed byte-DONE and NONE returns zero -- while a no-arg '
                       'member returning 0 compiles to 33 c0 c3, which is the shared hub 0x00403910 rowed '
                       'byte-DONE. A whole-image scan for b8 f0 4a 00 00 c3, the cTerrain2 object size, '
                       'finds no such body, so nothing distinct was emitted. Folded onto the return-0 '
                       'hub. SLOT INDEX NOT CLAIMED: the PS2 and PC secondary vtables have incompatible '
                       'lengths and no offset satisfies both constraints, but the fold does not rest on '
                       'the slot'),
    # t562 -- the derived destructor was ELIDED and its vtable slot reuses the BASE class's scalar
    # deleting destructor. Chain of measurements, in order:
    #   1. The validated +2 correspondence puts PS2 primary slot 0 (cLegoTerrain::~cLegoTerrain) on PC
    #      slot 2, which holds 0x0044b190.
    #   2. 0x0044b190 is a textbook MSVC ??_G: PUSH ESI / MOV ESI,ECX / CALL 0x004c9210 /
    #      TEST byte ptr [ESP+8],1 / JZ / PUSH ESI / CALL operator delete / MOV EAX,ESI / RET 4.
    #   3. THE DECISIVE STEP IS WHOSE REAL DTOR IT CALLS. 0x004c9210 opens by restoring
    #      MOV [ESI],0x536794 and MOV [EBP],0x536744 with EBP = ESI+0x58 -- cTerrain2 vtables. It does
    #      NOT restore cLegoTerrain 0x005319c0 / 0x00531970, the two vptrs cLegoTerrain ctor installs.
    #      So 0x004c9210 is cTerrain2 real dtor and 0x0044b190 is cTerrain2 own ??_G.
    # cLegoTerrain therefore has NO distinct PC destructor body: MSVC emitted nothing for it because the
    # class adds no member needing destruction, and the derived vtable simply points at the base ??_G.
    # ⚠ THE PLATFORMS LEGITIMATELY DIFFER HERE and that is not evidence against the reading: PS2 gcc DOES
    # emit a derived dtor (0x002f6010, 0x6c) which restores vptrs at +0x54 and +0xb0 before chaining to
    # cTerrain2 at 0x00307ae0. MSVC omits vptr restoration when the dtor calls no virtuals, which makes
    # the derived dtor degenerate and removable.
    # RECORDED AS A FOLD RATHER THAN A RENAME: 0x0044b190 keeps its cTerrain2 name and this entry records
    # that the cLegoTerrain oracle symbol maps onto the same body -- one PC body, two oracle symbols.
    'cLegoTerrain::~cLegoTerrain':
        ('0x0044b190', 'PS2 002f6010 size 0x6c, Lego Terrain.cpp. VIRTUAL, PS2 primary vtable 0x0039e4c8 '
                       'SLOT 0; under the +2 correspondence validated on 6 controls that is PC slot 2 at '
                       '0x005319c0, holding 0x0044b190 -- already rowed byte-DONE as cTerrain2 scalar '
                       'deleting destructor. That ??_G calls 0x004c9210, which restores 0x536794 and '
                       '0x536744 (cTerrain2 vtables) and NOT 0x005319c0 / 0x00531970 (cLegoTerrain), so it '
                       'is the BASE real dtor. The derived destructor is elided on PC and the derived '
                       'vtable reuses the base ??_G. No distinct PC body'),
    'cLegoTerrain::ReInitialisable':
        ('0x00403920', 'PS2 002f6080 size 0x8, Lego Terrain.cpp. Body is jr ra with li v0,1 in the delay '
                       'slot, i.e. return 1. VIRTUAL: PS2 vtable 0x0039e4c8 SLOT 5 (at 0x0039e4dc). Under '
                       'the +2 correspondence validated on 6 controls with zero disagreements, that is PC '
                       'slot 7 at 0x005319d4, which holds 0x00403920 -- the shared mov eax,1; ret hub, '
                       'already rowed byte-DONE as cMultiFrameTexture::IsAnimated. The hub returns 1 and '
                       'the PS2 body returns 1, so the semantics agree independently of the slot maths. '
                       'No distinct PC body'),
    # ==================================================================================================
    # t558 -- Object Control.cpp. AN EMPTY MEMBER THAT MSVC DID *NOT* INLINE AWAY, WHICH IS THE POINT.
    # cObject::DontUnlinkMe() is PS2 0x00216530, size 8, decoding to `jr ra` + `nop` -- empty. It has
    # ZERO aligned dword slots anywhere in the PS2 image, so it is NOT virtual, which is what makes its
    # direct-caller count meaningful (contrast t554/t556, where that precondition was missing). It has
    # exactly TWO callers, both `jal` at +0xc, i.e. immediately after the prologue:
    #   0x00265d9c inside ForceEngineObjectLinking()  (Engine Linking.cpp)
    #   0x00269e4c inside ForceGameObjectLinking()    (Ensure Objects Linked.cpp)
    # BOTH of those are rowed byte-DONE on PC, and BOTH open with the same two instructions:
    #   ForceGameObjectLinking   0x0049a490:  b9 f8 43 55 00  MOV ECX,0x005543f8 / e8 ..  CALL 0x00479030
    #   ForceEngineObjectLinking 0x004e7080:  b9 18 a3 67 00  MOV ECX,0x0067a318 / e8 ..  CALL 0x00479030
    # A this-pointer load of a global followed by a direct call, at the top of the function, in both --
    # exactly where PS2 puts the jal. 0x00479030 is a ONE-byte body, `c3`, already rowed byte-DONE as
    # cMenuItem::ShutDown(): a bare-ret ICF hub.
    # ⚠ SO THE DEFAULT "EMPTY MEMBER => INLINED AWAY => NOT-EMITTED" IS WRONG HERE. MSVC kept the call
    # and let the linker fold the empty body onto a shared `ret`. That is a FOLD, not an omission, and
    # the four older KNOWN_NON_WORK entries of the form `PS2 0x8 empty stub, inlined on PC`
    # (cLegoFontManager::Initialise, cCarUpgradeAwards::Reset, cStoryManager::Initialise/ShutDown) are
    # worth re-checking against their PC callers -- NOT re-checked here, and NOT asserted to be wrong.
    'cObject::DontUnlinkMe':
        ('0x00479030', 'PS2 00216530 size 0x8, Object Control.cpp. Empty (jr ra + nop) and NOT virtual '
                       '(zero aligned dword slots image-wide). Its two callers, ForceEngineObjectLinking '
                       'and ForceGameObjectLinking, both call jal at +0xc on PS2 and both open on PC with '
                       'MOV ECX,<global> then CALL 0x00479030, a 1-byte c3 body already rowed byte-DONE '
                       'as cMenuItem::ShutDown. Folded onto that shared bare-ret hub; no distinct PC body'),
    # ==================================================================================================
    # t489 -- THREE HUB FOLDS FOUND BY RESOLVING THE @88@ THUNK JMP (the t487 lever). Each of these
    # is an oracle .text entry of PS2 size 0x8 -- i.e. a trivial constant-return body -- whose PC
    # counterpart the linker ICF-folded onto a shared stub that is ALREADY ROWED under another
    # name. The thunk row is byte-DONE and attested; its JMP names the target with no inference:
    #   0x0048da00 + 8 + (-0x8a8f8)  = 0x00403910   cWeaponSensor::PreparePhysics
    #   0x0048d9f0 + 8 + (-0x1a8b8)  = 0x00473140   cWeaponSensor::UpdatePhysics
    #   0x00486a80 + 8 + (-0x18)     = 0x00486a70   cWeaponIcespikes::UpdatePhysics
    # NO PC ADDRESS OF THEIR OWN, but the fold target IS an address, so these are
    # CODEGEN_FOLDED_THUNK and not KNOWN_NON_WORK (t439 discriminator).
    'cWeaponSensor::PreparePhysics':
        ('0x00403910', 'Weapon Slizer.cpp, oracle PS2 size 0x8. The @88@ thunk row 0x0048da00 '
                       '(83 e9 58 then e9 08 5f f7 ff) JMPs here. 0x00403910 is a 3-byte stub '
                       'already rowed byte-DONE as cTexture::IsAnimated() in Textures.cpp and is '
                       'the known return-0 hub, so this is a multi-class ICF fold onto it, not a '
                       'body of its own. WARNING -- the 3 target bytes were NOT re-read this tick; '
                       'the size 0x3 and the name are quoted from the ledger row'),
    'cWeaponSensor::UpdatePhysics':
        ('0x00473140', 'Weapon Slizer.cpp, oracle PS2 size 0x8. The @88@ thunk row 0x0048d9f0 '
                       '(83 e9 58 then e9 48 57 fe ff) JMPs here. The target bytes WERE read this '
                       'tick and are 33 c0 c3 = XOR eax,eax / RET, a 3-byte return-0 stub. It is '
                       'rowed byte-DONE under the DESCRIPTIVE prose label (BuildCurveFormat -- '
                       'PC-only DirectInput DIDATAFORMAT builder, no PS2 twin) owned by '
                       'DirectInput.cpp; that label is not an attested oracle name and the body is '
                       'plainly a shared return-0 stub, so this is an ICF fold onto it'),
    'cWeaponIcespikes::UpdatePhysics':
        ('0x00486a70', 'Weapon Icespikes.cpp, oracle PS2 size 0x8. The @88@ thunk row 0x00486a80 '
                       '(83 e9 58 then e9 e8 ff ff ff) JMPs BACKWARDS by 0x18 to the body 0x10 '
                       'below itself. 0x00486a70 is already rowed IDENTIFIED as the shared '
                       'mov eax,1 / ret stub, owner SHARED ICF STUB (multi-class), pc_size 0x6 -- '
                       'a return-1 hub with no single oracle name. WARNING -- the 6 target bytes '
                       'were NOT re-read this tick; size and description are quoted from the row'),

    # t493 -- THREE HUB FOLDS READ STRAIGHT OUT OF THE cBodypartManager VTABLE 0x0052f584. The slot
    # map was validated on TWO anchors before any slot was trusted: slot 4 holds 0x0044cd00, which
    # is the rowed cBodypartManager::InitialiseObject(), and slot 20 holds 0x00407f30, which is the
    # rowed cBodypartManager::GetObjectSize(). All three entries below are oracle .text rows of PS2
    # size 0x8 -- trivial bodies -- whose PC counterparts the linker ICF-folded onto tiny shared
    # stubs that are ALREADY ROWED under some OTHER class's name, which is the classic multi-class
    # fold tell. Fold target is an ADDRESS, so CODEGEN_FOLDED_THUNK and not KNOWN_NON_WORK (t439).
    'cBodypartManager::ReInitialisable':
        ('0x00403910', 'Minifig Bodyparts.cpp, oracle PS2 size 0x8, vtable 0x0052f584 SLOT 5 (the '
                       'cObject ReInitialisable slot). 0x00403910 is a 3-byte return-0 stub already '
                       'rowed byte-DONE as cTexture::IsAnimated() in Textures.cpp -- a known hub'),
    'cBodypartManager::UpdateObject':
        ('0x004047a0', 'Minifig Bodyparts.cpp, oracle PS2 size 0x8, vtable 0x0052f584 SLOT 6 (the '
                       'cObject UpdateObject slot). 0x004047a0 is a 5-byte stub already rowed '
                       'byte-DONE as cLegoUniqueBlocks::UpdateObject(float) -- a DIFFERENT class, '
                       'i.e. the shared one-arg do-nothing body. The 5-byte size is consistent with '
                       'a ret 4 that a one-parameter __thiscall needs'),
    'cBodypartManager::ShutDownObject':
        ('0x004ba270', 'Minifig Bodyparts.cpp, oracle PS2 size 0x8, vtable 0x0052f584 SLOT 7 (the '
                       'cObject ShutDownObject slot). 0x004ba270 is a 5-byte stub already rowed '
                       'byte-DONE as cSpinner::ShutDownObject() -- again a DIFFERENT class, so a '
                       'multi-class fold. WARNING -- that row records pc_size with a leading zero, '
                       '0x05, so match its ledger string exactly if asserting on it'),

    # t497 -- TWO HUB FOLDS READ OUT OF THE cWeaponNemesis VTABLE 0x00533898.
    # WARNING -- SLOT INDICES CORRECTED AT t500. The t497 text claimed this vtable was NOT the plain
    # cObject layout, with Render at slot 13 and GetObjectSize at 21 and "one extra slot inserted
    # between 7 and 12". THAT WAS A HAND-COUNTING ERROR: every index from slot 9 upward was one too
    # high. Recomputed programmatically from the slot ADDRESS (base + 4*i) rather than by counting
    # dwords, the map is the PLAIN cObject LAYOUT -- slot 4 InitialiseObject 0x00486c60 @005338A8,
    # slot 6 UpdateObject 0x004878b0, slot 7 ShutDownObject 0x00487690, slot 9 PreparePhysics
    # 0x00487e20, slot 12 Render 0x004882e0 @005338C8, slot 20 GetObjectSize 0x00486c30 @005338E8,
    # slot 21 GetTotalWeaponEffectTime 0x00486c40, slot 22 ActivateWeapon, slot 23 UseWeapon
    # 0x00487730, slot 24 DeactivateWeapon 0x00487860, slot 25 the unrowed stub 0x00403900.
    # NO SLOT IS INSERTED and nothing here diverges from cObject. The ADDRESSES were always read
    # correctly, so both fold entries below and the t497 UseWeapon row stand; only the index LABELS
    # were wrong. ALWAYS DERIVE A SLOT INDEX FROM ITS ADDRESS, NEVER FROM COUNTING.
    'cWeaponNemesis::ReInitialisable':
        ('0x00403910', 'Weapon Nemesis.cpp, oracle PS2 size 0x8, vtable 0x00533898 SLOT 5 @005338AC '
                       '(the cObject ReInitialisable slot). 0x00403910 is the 3-byte return-0 hub, '
                       'already rowed byte-DONE as cTexture::IsAnimated() in Textures.cpp. Slot '
                       'index unchanged by the t500 correction -- 5 was below the mis-count'),
    'cWeaponNemesis::ActivateWeapon':
        ('0x0048e020', 'Weapon Nemesis.cpp, oracle PS2 size 0x8, vtable 0x00533898 SLOT 22 '
                       '@005338F0 (CORRECTED at t500 from the t497 figure of 23). The fold target '
                       'is 0x0048e020, already rowed byte-DONE as '
                       'cWeaponStealth::ActivateWeapon(cLegoRacer*), pc_size 0xd -- the SAME METHOD '
                       'NAME on a DIFFERENT CLASS, which is the cleanest possible form of the '
                       'multi-class ICF fold tell: two weapon classes whose ActivateWeapon bodies '
                       'are byte-identical get one shared body. Slot 22 is bracketed by slot 21 '
                       'GetTotalWeaponEffectTime and slot 24 DeactivateWeapon, both rowed, and the '
                       'oracle orders ActivateWeapon (entry 5) before UseWeapon (entry 6) before '
                       'DeactivateWeapon (entry 7), matching slots 22, 23, 24. The VERB-GROUP '
                       'reasoning is unaffected by the correction: the three stayed consecutive and '
                       'in oracle order, only their absolute indices shifted down by one'),

    # t507 -- Weapon Nemesis.cpp. The NINE-WAY cGeneralMobile-family dtor thunk, and the exact
    # counterpart of the t505 Walker Skeleton case: the NAME has no row, and the PC body it folds
    # onto belongs to a different class in a different TU.
    # ROUTE: t498 established that all nine cGeneralMobile-family vtables hold the same ??_G
    # 0x00473b10 at slot 0, including cWeaponNemesis vtable 0x00533898.
    # references_to(0x00473b10) returns exactly NINE vtable slot-0 DATA refs plus ONE code hit, an
    # UNCONDITIONAL_CALL at 0x0048da43 -- so the single shared thunk begins at 0x0048da40 and reads
    # 83 e9 58 = SUB ECX,0x58 then JMP 0x00473b10, satisfying the self-verifying test.
    # PARALLEL-OFFSET CHECK, NINE FOR NINE: references_to(0x0048da40) returns nine DATA refs and
    # each is EXACTLY 8 BYTES BELOW its primary twin -- 00532e40/48, 005334e4/ec, 005335d8/e0,
    # 005337ac/b4, 00533890/98, 00533964/6c, 00533b00/08, 00533c2c/34, 005362ac/b4.
    # WARNING -- the same address 0x0048da40 also answers GenMobile.cpp's own open entry
    # @88@__dt__14cGeneralMobileFv, but THAT name IS this row, so it is a decision-1 join failure and
    # must NOT be given a table entry (the t505 same-address-opposite-verdicts trap).
    '@88@__dt__14cWeaponNemesisFv':
        ('0x0048da40', 'Weapon Nemesis.cpp, oracle PS2 002E0780 size 0x8. Genuine ICF fold: the PC '
                       'body at 0x0048da40 is ALREADY ROWED byte-DONE as '
                       'cGeneralMobile::~cGeneralMobile [@88@ MI adjustor thunk] in GenMobile.cpp, '
                       'a DIFFERENT CLASS in a DIFFERENT TU -- one PC body carrying nine oracle '
                       'symbols, one per cGeneralMobile-family vtable. Consistent with the t498 '
                       'finding that cWeaponNemesis has no destructor of its own and is destroyed '
                       'as a cGeneralMobile. Fold target IS an address, so CODEGEN_FOLDED_THUNK not '
                       'KNOWN_NON_WORK (t439). See the block comment above for the nine-way '
                       'parallel-offset verification'),

    # t505 -- Walker Skeleton.cpp, its ONLY unrowed entry, resolved with the t504 instrument.
    # ROUTE: the rowed ctor cWalkerSkeleton::cWalkerSkeleton(sInitSkeleton&) 0x00452460 pc_size 0x4a
    # stores 0x531e78 at this+0 and 0x531e28 at this+0x58, giving both vtables and the 0x58 MI
    # offset in one read. Primary 0x00531e78 SLOT 0 holds 0x0042f3a0, and references_to(0x0042f3a0)
    # returns TEN vtable slot-0 DATA refs plus exactly ONE code hit, an UNCONDITIONAL_CALL at
    # 0x00493443 -- i.e. the thunk begins at 0x00493440, which is secondary vtable 0x00531e28 SLOT
    # 18 (@0x00531e70, since (0x00531e70-0x00531e28)/4 = 18). Reading it gives 83 e9 58 = SUB
    # ECX,0x58 then JMP 0x0042f3a0, the standing self-verifying test for a dtor thunk: it restores
    # the primary vptr's own ??_G at +0x58.
    # THE TWO HUBS ARE A MEASURED PARALLEL TEN-WAY PAIR, verified the same way as t504's five-way:
    # references_to(0x00493440) returns ten DATA refs and each sits EXACTLY 8 BYTES BELOW its
    # primary twin in all ten cases -- 00530828/30, 005308c8/d0, 00531368/70, 00531504/0c,
    # 00531700/08, 00531b88/90, 00531e70/78, 00534234/3c, 00536548/50, 005366c8/d0. The hub
    # 0x0042f3a0 is itself already rowed IDENTIFIED, pc_size 0x2b, as an ICF fold hub at slot 0 of
    # ten vtables, so this measurement agrees with what was already on record.
    '@88@__dt__15cWalkerSkeletonFv':
        ('0x00493440', 'Walker Skeleton.cpp, oracle PS2 0034BD30 size 0x8. Genuine ICF fold: the PC '
                       'body at 0x00493440 is ALREADY ROWED byte-DONE as '
                       'cGeneralMobileFadable::~cGeneralMobileFadable [@88@ MI adjustor thunk] in '
                       'GenMobile.cpp, i.e. it belongs to a DIFFERENT CLASS in a DIFFERENT TU -- '
                       'one PC body carrying ten oracle symbols. Fold target IS an address, so '
                       'CODEGEN_FOLDED_THUNK not KNOWN_NON_WORK (t439). Reached from cWalkerSkeleton '
                       'secondary vtable 0x00531e28 SLOT 18; see the block comment above for the '
                       'ctor route and the ten-way parallel-offset verification'),

    # t502 -- THE LAST TWO ORDINARY GenMobile.cpp ENTRIES, both cGeneralMobileReplayChecker methods,
    # both PS2 size 0x8 trivials, both folded onto shared do-nothing stubs. THE ROUTE WAS THE CLASS'S
    # STATIC INSTANCE: t501 banked the constructor at 0x004bcdb0 and identified the file-scope object
    # at 0x0067a090, and references_to(0x0067a090) returns FIVE hits -- the two known init/term
    # thunks 0x004bcde0 and 0x004bce00, plus THREE CALL SITES at 0x0040bb94, 0x004e6806 and
    # 0x004e69e3. A body entered with ecx pointing at that object is a method of this class, and the
    # PUSH COUNT at the call site gives its arity. WARNING -- the third site 0x004e69e3 was NOT read;
    # the two that were read are enough to separate the two entries by arity.
    'cGeneralMobileReplayChecker::SetMobileReplayCheckerMode':
        ('0x004ef550', 'GenMobile.cpp entry 3, oracle PS2 size 0x8, ONE int parameter. TWO CALL '
                       'SITES, and the first is the class its own constructor: the rowed '
                       'cGeneralMobileReplayChecker::cGeneralMobileReplayChecker() 0x004bcdb0 does '
                       '6a 00 = PUSH 0 with ecx = this and CALLs 0x004ef550 (e8 96 27 03 00 ending '
                       'at 0x004BCDBA, target 0x004EF550), i.e. it initialises the mode to 0 during '
                       'construction. The second is inside the rowed '
                       'cRaceManager::UpdateObject(float) 0x0040bb20: at 0x0040BB94 it does MOV '
                       'ecx,0x0067a090 -- the class static instance -- then PUSH eax then CALL '
                       '0x004ef550. ONE pushed argument at both sites, and this class has exactly '
                       'ONE one-int method in the oracle. The target is a THREE-BYTE body, c2 04 00 '
                       '= RET 4, matching one parameter and the trivial PS2 size; it is UNROWED but '
                       'is plainly a shared hub -- references_to(0x004ef550) returns 5 CALL sites '
                       'and 11 DATA vtable-slot references. Fold target IS an address, so '
                       'CODEGEN_FOLDED_THUNK not KNOWN_NON_WORK (t439). WARNING -- this CORRECTS a '
                       'LEAD recorded in the t501 ctor row, which guessed 0x004EF550 was a base '
                       'constructor or member initialiser; it is neither'),
    'cGeneralMobileReplayChecker::DoMobileReplayCheck':
        ('0x00489970', 'GenMobile.cpp entry 4, oracle PS2 size 0x8, TWO int parameters. The call '
                       'site at 0x004E6806 does PUSH 0x0a then PUSH eax then MOV ecx,0x0067a090 -- '
                       'the class static instance -- then CALL (e8 60 31 fa ff ending at 0x004E6810, '
                       'target 0x00489970). TWO pushed arguments, and this class has exactly ONE '
                       'two-int method in the oracle. The target is a THREE-BYTE body, c2 08 00 = '
                       'RET 8, matching two parameters and the trivial PS2 size, and it is ALREADY '
                       'ROWED byte-DONE as cAISupervisor::SetAIObjectSleeping(cGeneralMobile*,int) '
                       'with pc_size 0x3 -- a DIFFERENT CLASS whose method also takes two '
                       'parameters, which is the standard multi-class ICF fold tell'),

    # t501 -- TWO GenMobile.cpp FOLDS. Slot indices below were derived from the ADDRESS,
    # i = (slot_addr - vtable_base) / 4, never by counting dwords (the t500 rule).
    'cGeneralMobile::ShutDownObject':
        ('0x004bcef0', 'GenMobile.cpp entry 8, oracle PS2 size 0x2c. The fold target 0x004bcef0 is '
                       'already rowed byte-DONE as cGeneralStatic::ShutDownObject(), pc_size 0x12 '
                       '-- the SAME METHOD NAME on a DIFFERENT CLASS, the strongest fold tell. TWO '
                       'INDEPENDENT CONFIRMATIONS. (1) POSITION: 0x004bcef0 sits exactly where the '
                       'oracle order puts it, between the rowed cGeneralMobile::InitialiseObject() '
                       '0x004bced0 (entry 7) and the rowed cGeneralMobile::UpdatePhysics() '
                       '0x004bcf10 (entry 9). (2) VTABLE SLOT: references_to(0x004bcef0) returns '
                       'seven DATA references, and two of them resolve against the t498 '
                       'cGeneralMobile-family vtable bases -- 0x00532E64 is base 0x00532E48 slot 7 '
                       'and 0x005362D0 is base 0x005362B4 slot 7 -- i.e. the cObject '
                       'ShutDownObject slot in two of the nine vtables that share cGeneralMobile '
                       '??_G. WARNING -- the other five DATA refs belong to vtables whose bases are '
                       'not in that family list and were NOT resolved; the two that were are enough'),
    'cGeneralMobileReplayChecker::~cGeneralMobileReplayChecker':
        ('0x00479030', 'GenMobile.cpp entry 2, oracle PS2 size 0x44. THE STATIC-OBJECT INIT/TERM '
                       'PAIR IS THE EVIDENCE. The TU has a file-scope cGeneralMobileReplayChecker '
                       'instance at 0x0067a090, and the compiler emitted the standard pair around '
                       'it: 0x004BCDE0 is MOV ecx,0x0067a090 then JMP to 0x004BCDB0, the '
                       'constructor banked as a row this same tick, while 0x004BCDF0 does PUSH '
                       '0x004BCE00 then CALL 0x00519F5E atexit, and 0x004BCE00 is MOV '
                       'ecx,0x0067a090 then JMP to 0x00479030. SAME OBJECT ADDRESS IN BOTH THUNKS, '
                       'one to the constructor and one to the destructor. 0x00479030 is rowed '
                       'byte-DONE as cMenuItem::ShutDown() with pc_size 0x1 -- a single-byte bare '
                       'RET, i.e. a do-nothing hub carrying another class name. So the PC '
                       'destructor is a no-op folded onto that hub. WARNING -- the PS2 body is 0x44 '
                       'and NOT trivial; the likely cause is the same toolchain difference recorded '
                       'at t494, MetroWerks emitting a real destructor where MSVC emits nothing for '
                       'a trivial one. Fold target IS an address, so CODEGEN_FOLDED_THUNK not '
                       'KNOWN_NON_WORK (t439)'),

    'cBonusVortex::@88@PreventCollisionImpulse':
        ('0x00439b10', 'folded into cBonusVortex::PreventCollisionImpulse; secondary vtable '
                       '0x00530bb0 slot 13'),
    'cThePits::@88@PreventCollisionImpulse':
        ('0x00451bf0', 'folded into cThePits::PreventCollisionImpulse; secondary vtable '
                       '0x00531ca0 slot 13'),

    # t434 -- THREE ORACLE NAMES, ONE PC BODY: an ICF fold that was ALREADY proven and byte-DONE
    # before this entry existed. 0x00423a00 is rowed DONE with a golden under the descriptive name
    # `cMessageBox teardown [ICF FOLD HUB: ShutDown/End/dtor share one PC body]`, pc_size 0x24 --
    # and because that label contains none of the three oracle names as a substring, the bare-name
    # join reported all three as UNROWED. (A FIFTH flavour of the name-join failure, after overload
    # collision t426, thunk spelling t319, CANDIDATE hedge t429 and invented class name t430.)
    # The body is a two-iteration loop releasing the owned pointers at [this+4] and [this+0] through
    # 0x004b3920, zeroing each slot, then a BARE RET -- exactly a shared ShutDown/End/destructor.
    # t434 re-measured the extent independently and got 0x24, matching the existing row.
    # ⚠ Message Box.cpp still owes cMessageBox::Initialise() (PS2 0x8) -- NOT suppressed, no fold
    # search has been run for it.
    'cMessageBox::~cMessageBox':
        ('0x00423a00', 'ICF fold: ShutDown/End/dtor share one PC body, rowed byte-DONE as the '
                       'cMessageBox teardown hub'),
    'cMessageBox::ShutDown':
        ('0x00423a00', 'ICF fold: ShutDown/End/dtor share one PC body, rowed byte-DONE as the '
                       'cMessageBox teardown hub'),
    'cMessageBox::End':
        ('0x00423a00', 'ICF fold: ShutDown/End/dtor share one PC body, rowed byte-DONE as the '
                       'cMessageBox teardown hub'),

    # t435 -- cMessageBox::Initialise() is EMPTY, and the CALLER names the hub it folded onto.
    # THREE INDEPENDENT CONFIRMATIONS, none of them a size fit:
    #  (1) THE PS2 BODY WAS READ. 0x00336480 is 08 00 e0 03 / 00 00 00 00 = `jr ra` + `nop` --
    #      the EMPTY class of the PS2 size-0x8 taxonomy. The function is `void Initialise() {}`.
    #      An empty nullary __thiscall compiles on PC to a single 0xC3, which MUST ICF-fold.
    #  (2) THE COMPILAND IS FULLY ACCOUNTED (t434): between the boundary thunks 0x004239d0 and
    #      0x00423e10 every byte belongs to the rowed ctor (0xc), the teardown fold hub 0x00423a00
    #      (0x24), Begin 0x00423a30 (0x2CA), SetClipWindow 0x00423d00 (0x2d) and GetBounds
    #      0x00423d30 (0xe0, ending EXACTLY on the upper thunk). Initialise has no body of its own.
    #  (3) THE SOLE CALLER OF THE CTOR NAMES THE TARGET, which is what breaks the two-hub tie --
    #      0x004038d0 and 0x00479030 are BOTH one-byte bare-ret hubs (each `c3` + padding), so the
    #      hub could NOT be chosen without this. At 0x0042740e: PUSH 0x8 / CALL operator new
    #      0x004a4190 / TEST+JZ / MOV ECX,EAX / CALL 0x004239f0 (the rowed cMessageBox ctor) /
    #      MOV [EBX+0x8c],EAX / MOV ECX,EAX / CALL 0x00479030 -- a nullary __thiscall on the
    #      freshly built object, with nothing pushed. That call is Initialise() and it goes to
    #      0x00479030, NOT 0x004038d0.
    # Corroboration: the PUSH 0x8 is sizeof(cMessageBox) = 8, and the teardown hub releases exactly
    # TWO pointer members at [this+0] and [this+4] -- 8 bytes. Allocation size and member count agree.
    # 0x00479030 is already rowed byte-DONE as cMenuItem::ShutDown; this records the fold rather than
    # putting a second oracle name on that address.
    'cMessageBox::Initialise':
        ('0x00479030', 'PS2 body is jr ra + nop (EMPTY); PC empty nullary is one 0xC3 and ICF-folded '
                       'onto the engine 1-byte bare-ret hub. Caller 0x0042740e calls it on the new '
                       'object right after the ctor'),

    # t436 -- a CONST-RETURN fold, and it introduced a hub that was not previously on the list.
    # PS2 0x0036C5A0 is 08 00 e0 03 / 02 00 02 24 = `jr ra` + `addiu v0,zero,2` = CONST RETURN 2.
    # ⚠ The standing hub list only had return-0 (0x00403910, xor eax,eax; ret) and return-1
    # (0x00403920, mov eax,1; ret), and the plan for this tick PREDICTED one of those. It is 2.
    # 0x0049a730 reads b8 02 00 00 00 c3 = MOV EAX,2 / RET -- A RETURN-2 HUB.
    # THREE-WAY AGREEMENT ON THE VALUE 2: the PS2 immediate, the PC hub's immediate, and the sibling
    # cRegisterSea::ConvertInitDataToNewFormat (banked t436 at 0x004ff8b0) which gates its migration
    # on CMP dword ptr [ESP+0xc],2.
    # PLACED BY THE VTABLE, WHOSE START THE DYNAMIC INITIALIZER NAMED RATHER THAN GUESSED: at
    # 0x004ff860, MOV ECX,0x6f9ac0 / CALL 0x004bd200 / MOV [0x006f9ac0],0x537304 constructs
    # gRegisterSea and installs vptr 0x00537304. LR2.MAP gives cRegisterSea::__vt as 0x18 = 4 slots;
    # they are 0x0040ec90, 0x004ff880 (rowed MakeGameObj), 0x0049a730 (THIS) and 0x004ff8b0.
    # ⚠ Pooled floats sit at 0x00537300 (0x3d99999a) and 0x00537314 (pi) either side of the table --
    # counting slots backwards without the initializer anchor would have run into them (t417).
    'cRegisterSea::GetVersionNum':
        ('0x0049a730', 'PS2 body is jr ra + addiu v0,zero,2 = CONST RETURN 2; folded onto the PC '
                       'return-2 hub MOV EAX,2 / RET. cRegisterSea::__vt slot 2 (vtable start '
                       '0x00537304, named by the gRegisterSea initializer at 0x004ff860)'),

    # t437 -- a CONST-RETURN-0 fold, PREDICTED at t436 and CONFIRMED here by the vtable slot.
    #  (1) PS2 0x0036C2A0 is 08 00 e0 03 / 28 16 00 70 = `jr ra` + `paddub v0,zero,zero` = RETURN 0.
    #      (Contrast cSeaGrid::cSeaGrid() 0x0036C230, whose delay slot is `paddub v0,a0,zero` -- the
    #      SAME mnemonic used as a register move, i.e. `return this`. Decode the operands.)
    #  (2) cSea::__vt on PC starts at 0x005372b0, DERIVED TWO WAYS AND THEY AGREE (t416): the rowed
    #      UpdateObject 0x004fe3b0 sits at 0x005372c8 and the rowed Render 0x004fe440 at 0x005372e0;
    #      standard slots 6 and 12 back-solve to the same base. FIVE rowed anchors then land on their
    #      standard slots -- 4 InitialiseObject 0x004fde10, 6 UpdateObject, 7 ShutDownObject
    #      0x004fe320, 12 Render, 13 RenderDirectly 0x004fe480 -- so the table is not in doubt.
    #      LR2.MAP gives cSea::__vt as 0x58 = 20 slots, ending 0x00537300, which is exactly where the
    #      pooled float 0x3d99999a sits before cRegisterSea::__vt at 0x00537304. Everything packs.
    #  (3) SLOT 5 (the standard ReInitialisable slot) holds 0x00403910 = `xor eax,eax; ret`, the
    #      engine return-0 hub -- rowed byte-DONE as cTexture::IsAnimated. PS2 return value and PC
    #      slot content agree.
    #  (4) There is NO ROOM for a body: the Sea.cpp run ends at a boundary thunk 0x004ff850 and the
    #      rowed CreateRequiredGrids 0x004fed90 (0xab1) ends 0x004ff841 -- fifteen pad bytes.
    'cSea::ReInitialisable':
        ('0x00403910', 'PS2 body is jr ra + paddub v0,zero,zero = CONST RETURN 0; folded onto the '
                       'engine return-0 hub xor eax,eax / ret. cSea::__vt slot 5 (vtable start '
                       '0x005372b0, derived two ways from the rowed UpdateObject and Render slots)'),

    # t438 -- NOT an ICF fold. cSea declares NO DESTRUCTOR on PC, so its vtable dtor slot INHERITS the
    # base class's scalar-deleting destructor. t437 REFUSED this and was right to: the refusal was
    # "the PS2 dtor is 0x60 bytes of real work, and cObject's ??_G would not run cSea member cleanup."
    # Reading the PS2 body DISSOLVED that objection rather than confirming it.
    #  (1) PS2 cSea::~cSea() 0x0036C240, all 24 instructions decoded, does NO MEMBER CLEANUP:
    #        this=a0, flag=a1
    #        if (this == 0) return 0;                 beq s1,zero / paddub s0,a1,zero
    #        [this+0x54] = 0x003A0F00                 lui v0,0x3a / addiu v0,v0,0xf00 / sw v0,0x54(s1)
    #        <base dtor>(this, 0)                     jal 0x00216170 / paddub a1,zero,zero
    #        if ((short)flag > 0) free(this)          dsll32/dsra32/blez / jal 0x002006A0
    #        return this;                             paddub v0,s1,zero
    #      That is the standard deleting-destructor boilerplate end to end -- a vptr store, a base
    #      call, a flag-gated free. NOT ONE MEMBER IS RELEASED, so nothing cSea-specific is lost by
    #      dispatching through the base's ??_G. The 0x60 bytes are boilerplate, not work.
    #  (2) cSea::__vt slot 0 (the dtor slot; vtable start 0x005372b0, established at t437 from two
    #      independent rowed anchors) holds 0x004534e0, which the ledger rows byte-DONE as
    #      cObject::~cObject() [scalar deleting destructor] -- body PUSH ESI / MOV ESI,ECX /
    #      CALL 0x004a2ed0 / TEST byte ptr [ESP+8],1 / ...
    #  (3) THIS IS A SHARED SLOT, NOT A FOLD ONTO A HUB. Searching .rdata 0x00520000..0x00580000 for
    #      0x004534e0 returned AT LEAST 40 hits (the result paginated -- a total was NOT measured),
    #      i.e. dozens of vtables carry it in slot 0. That is the generic MSVC outcome for a class
    #      that declares no destructor of its own: it never emits a ??_G, and the slot inherits.
    #      A cSea-specific ??_G could not fold here anyway -- it would have to store cSea's OWN vptr
    #      0x005372b0, a different constant, so it could never be byte-identical to cObject's.
    #  (4) No room in the compiland regardless: the run ends at boundary thunk 0x004ff850 and the
    #      rowed CreateRequiredGrids 0x004fed90 (0xab1) ends 0x004ff841 -- fifteen pad bytes.
    # t448 -- an EMPTY function folded onto a bare-ret hub, and the CALLER named WHICH hub. The tie
    # between the two known one-byte c3 hubs (0x004038d0 and 0x00479030) cannot be broken from an empty
    # body, so it was broken from the call site exactly as t435 prescribes.
    #  (1) PS2 0x002DBE20 is 08 00 e0 03 / 00 00 00 00 = jr ra + nop -- the EMPTY class of the size-8
    #      taxonomy. An empty nullary thiscall compiles on PC to a single 0xC3 and MUST ICF-fold.
    #      (This is also why Script Parsing.cpp's first gap held TWO bodies for THREE oracle names at
    #      t447: Barf occupies nothing, so the count reconciled exactly.)
    #  (2) THE CALL SITE IS UNIQUE. Encoding the PS2 jal to 0x002DBE20 gives 0x0C0B6F88, bytes
    #      88 6f 0b 0c, and searching SLES_504.43 returns exactly ONE hit inside the loaded range:
    #      0x002dbd34. (Two further hits at 0x202dbd34 and 0x303dbd34 lie outside it and were
    #      discarded -- always filter to the loaded range.) That address sits below the start of
    #      cEventList::GetNextEventTime (0x002DBE20 - 0x64 = 0x002DBDBC), so the caller is the entry
    #      before it, cEventList::Build(). LR2.MAP's tree agrees: Barf sits at depth 14 among the
    #      Keyword* functions, i.e. it shares their parent.
    #  (3) cEventList::Build() IS ROWED BYTE-DONE ON PC AT 0x0047cd00, and decompiling it shows it IS
    #      the keyword dispatch switch. Its DEFAULT case calls 0x00479030 -- the hub. Semantically
    #      exact: an unrecognised keyword falls through to Barf.
    #  (4) THE SAME SWITCH INDEPENDENTLY CONFIRMS THE t447 IDENTIFICATIONS, which is a strong positive
    #      control on that whole segmentation. Its arms are case 0 -> 0x0047d650 KeywordGlobal, case 1
    #      -> 0x0047dce0 KeywordTime, case 2 -> 0x0047db60 KeywordSound, case 3 -> 0x0047dc30
    #      KeywordSubtitle, case 4 -> 0x0047d100 KeywordActor (banked t447), case 5 -> 0x0047d420
    #      KeywordCinematic (banked t447), case 0x1b -> 0x0047dcf0 KeywordYesNo, case 0x1d ->
    #      0x0047dd40 KeywordEffect, case 0x22 -> 0x0047de80 KeywordSpinner, case 0x25 -> 0x0047dee0
    #      KeywordMobile (banked t447), case 0x26 -> 0x0047e020 KeywordJibber, case 0x28 -> 0x0047e080
    #      KeywordRenderSleep, case 0x29 -> 0x0047e0e0 KeywordSparkyMenu, default -> 0x00479030 Barf.
    #      Eleven rowed parsers at their known addresses and three t447 banks at the addresses banked.
    #      NOTE KeywordSetSound 0x0047d8e0 is NOT an arm of this switch -- it is reached some other way
    #      (a sub-keyword under KeywordSound is the obvious guess, NOT verified); its placement rests on
    #      the t447 segmentation, where it was the only body in the only gap left for it.
    #  (5) 0x00479030 is already rowed byte-DONE as cMenuItem::ShutDown, so this is recorded as a FOLD
    #      rather than as a row -- the documented exception to one-name-per-address.
    'cEventList::Barf':
        ('0x00479030', 'PS2 body is jr ra + nop = EMPTY, so on PC it is a single 0xC3 that ICF-folds. '
                       'WHICH hub was named by the caller, not guessed: the sole PS2 jal to Barf sits '
                       'in cEventList::Build(), whose PC twin 0x0047cd00 is the rowed keyword dispatch '
                       'switch, and that switch DEFAULT case calls 0x00479030 -- an unrecognised '
                       'keyword falls through to Barf. The same switch also calls the t447-banked '
                       'KeywordActor, KeywordCinematic and KeywordMobile at their banked addresses'),

    # t443 -- cLightning. The THIRD instance of the identical PS2 deleting-destructor boilerplate, and
    # the word-diff method is now routine: read the ONE differing word and check it against the class's
    # own .vtables line.
    #  (1) PS2 0x00371E80 (0x60) matches cSea::~cSea 0x0036C240 and cSpotLightLinker::~cSpotLightLinker
    #      0x00334110 word for word EXCEPT the vptr immediate: 80104224 = addiu v0,v0,0x1080 -> vptr
    #      0x003A1080. LR2.MAP line 22315 reads "003A1080 00000058 .vtables cLightning::__vt
    #      (Lightning.cpp)" -- the stored constant IS this class's own PS2 vtable. Null check, vptr
    #      store at 0x54(s1), jal 0x00216170 to cObject::~cObject, flag-gated free, return this.
    #      ZERO MEMBER CLEANUP.
    #  (2) cLightning::__vt on PC is 0x00537244, DERIVED TWO WAYS AND THEY AGREE (the t437 rule): the
    #      rowed InitialiseObject 0x004fd730 appears once in .rdata at 0x00537254 (standard slot 4) and
    #      the rowed Render 0x004fdb20 once at 0x00537274 (standard slot 12); the hits are 0x20 = eight
    #      slots apart and the slot numbers are also eight apart, so both back-solve to 0x00537244.
    #      FIVE rowed anchors then land on their standard slots -- 4 InitialiseObject, 6 UpdateObject
    #      0x004fda30, 7 ShutDownObject 0x004fdc10, 12 Render, 13 RenderDirectly 0x004fdbd0.
    #  (3) SLOT 0 holds 0x004534e0, the base cObject scalar-deleting destructor carried in slot 0 by at
    #      least 40 vtables. INHERITANCE, not a fold -- see the cSea entry below for why a class's own
    #      ??_G can never be byte-identical to its base's.
    #  (4) The register vtable sits ADJACENT at 0x00537294 (20 slots = 0x50 after 0x00537244, matching
    #      the LR2.MAP __vt size 0x58) and its slot 1 is the ROWED cRegisterLightning::MakeGameObj
    #      0x004fdce0 -- the class-__vt-then-register-__vt packing seen for cSea and cSpotLightLinker.
    'cLightning::~cLightning':
        ('0x004534e0', 'NOT a fold: cLightning declares no destructor on PC, so cLightning::__vt slot 0 '
                       '(vtable 0x00537244, derived two ways from the rowed InitialiseObject and Render '
                       'slots) inherits the base cObject::~cObject [scalar deleting destructor]. The PS2 '
                       'dtor 0x00371E80 is identical to cSea::~cSea except the vptr immediate 0x003A1080, '
                       'which LR2.MAP gives as cLightning::__vt, so it does NO member cleanup'),

    # t443 -- a CONST-RETURN-0 fold, PREDICTED from the PS2 body and CONFIRMED by the vtable slot in
    # the same tick (the t436/t437 pairing).
    #  (1) PS2 0x00371EE0 is 0800e003 / 28160070 = jr ra + paddub v0,zero,zero. Decode the OPERANDS:
    #      rs=zero, rt=zero, rd=v0, so this materialises 0 -- a CONST RETURN 0. (Contrast
    #      paddub v0,a0,zero, the same mnemonic used as a register move meaning `return this`.)
    #  (2) cLightning::__vt slot 5 is the standard ReInitialisable slot and it holds 0x00403910, the
    #      engine return-0 hub (xor eax,eax / ret), rowed byte-DONE as cTexture::IsAnimated. PS2 return
    #      value and PC slot content agree, measured on opposite binaries.
    'cLightning::ReInitialisable':
        ('0x00403910', 'PS2 body is jr ra + paddub v0,zero,zero = CONST RETURN 0; folded onto the '
                       'engine return-0 hub xor eax,eax / ret. cLightning::__vt slot 5 (vtable start '
                       '0x00537244, derived two ways from the rowed InitialiseObject and Render slots)'),

    # t442 -- THE SAME MECHANISM AS cSea::~cSea BELOW, and this one PROVES the shape rather than
    # arguing it. A prediction recorded at t441, before the body was read, HELD.
    #  (1) The PS2 body 0x00334110 (0x60) is BYTE-FOR-BYTE IDENTICAL to cSea::~cSea 0x0036C240 across
    #      all 24 instructions EXCEPT ONE WORD -- the vptr immediate:
    #        cSea             ... 3a00023c 000f4224 540022ae ...  addiu v0,v0,0x0f00 -> 0x003A0F00
    #        cSpotLightLinker ... 3a00023c f0fa4224 540022ae ...  addiu v0,v0,0xfaf0 -> 0x0039FAF0
    #      and LR2.MAP gives cSpotLightLinker::__vt as 0x0039FAF0 size 0x58 -- the stored constant IS
    #      this class's own PS2 vtable. Same null check, same sw v0,0x54(s1), same jal 0x00216170 to
    #      cObject::~cObject, same flag-gated free, same paddub v0,s1,zero. ZERO MEMBER CLEANUP.
    #  (2) THAT IS ALSO THE DEMONSTRATION OF WHY THIS CAN NEVER BE AN ICF FOLD: two classes' deleting
    #      destructors differ ONLY in the vptr immediate, so a class's own ??_G is never byte-identical
    #      to the base's. The slot holds the base's ??_G because the class DECLARES NO DESTRUCTOR.
    #  (3) cSpotLightLinker::__vt on PC is 0x005374a8 (established t441 from the ctor's vptr store, and
    #      cross-checked: it sits exactly 0x50 = 20 slots below the register vtable 0x005374f8, matching
    #      the LR2.MAP __vt size 0x58). Its SLOT 0 -- the destructor slot -- holds 0x004534e0, the same
    #      base cObject scalar-deleting destructor that at least 40 other vtables carry in slot 0.
    'cSpotLightLinker::~cSpotLightLinker':
        ('0x004534e0', 'NOT a fold: cSpotLightLinker declares no destructor on PC, so cSpotLightLinker'
                       '::__vt slot 0 (vtable 0x005374a8) inherits the base cObject::~cObject [scalar '
                       'deleting destructor]. The PS2 dtor 0x00334110 was read in full and is IDENTICAL '
                       'to cSea::~cSea except the vptr immediate 0x0039FAF0 (= this class PS2 __vt), so '
                       'it does NO member cleanup and nothing is lost by dispatching to the base'),

    # t476 -- cSplineLinker, and it is the CLOSEST POSSIBLE SIBLING of the cSpotLightLinker entry
    # above: the PS2 dtor 0x002C7470 (0x60) is BYTE-FOR-BYTE IDENTICAL to the cScreenPrint dtor read
    # at t471 EXCEPT the one vptr immediate --
    #    cScreenPrint    ... 3a00023c c0bb4224 540022ae 5c58080c ...  -> 0x003ABBC0
    #    cSplineLinker   ... 3a00023c a0d14224 540022ae 5c58080c ...  -> 0x003AD1A0
    # Same null check, same sw v0,0x54(s1), same jal 0x00216170 to cObject::~cObject, same
    # sign-extended delete flag, same blez, same jal 0x002006A0 to free, same paddub v0,s1,zero.
    # ZERO MEMBER CLEANUP, so nothing cSplineLinker-specific is lost by dispatching to the base.
    # THE PC VTABLE WAS BACK-SOLVED AND CROSS-CHECKED ON TWO ROWED SLOTS: a .rdata search for the
    # rowed cSplineLinker::UpdateObject 0x004d6e30 returns exactly one hit, 0x00536ad8, which as
    # cObject slot 6 puts the vtable at 0x00536AC0 -- and slot 4 (+0x10) is then 0x004d6c00, the
    # rowed cSplineLinker::InitialiseObject. Slot 0 of that vtable is 0x004534e0, the base cObject
    # scalar deleting destructor. (Slot 5 is the return-1 hub 0x00403920 and slot 7 is 0x004a2fe0
    # cObject::ShutDownObject, i.e. this class inherits several base slots.)
    # WARNING -- 0x003AD1A0 was NOT found in LR2.MAP's addressed .vtables section (searched
    # `003AD1A0`), exactly as happened for cScreenPrint's 0x003ABBC0 at t471, so the PS2 vtable
    # address is reported from the instruction immediate only and is not oracle-confirmed.
    'cSplineLinker::~cSplineLinker':
        ('0x004534e0', 'NOT a fold: cSplineLinker declares no destructor on PC, so its vtable '
                       '(0x00536AC0, back-solved from the rowed UpdateObject and cross-checked on '
                       'the rowed InitialiseObject) has 0x004534e0 in slot 0 -- the base '
                       'cObject::~cObject [scalar deleting destructor]. The PS2 dtor 0x002C7470 was '
                       'read in full and does NO member cleanup: vptr store at +0x54, jal to '
                       'cObject::~cObject, flag-gated free'),

    'cSea::~cSea':
        ('0x004534e0', 'NOT a fold: cSea declares no destructor on PC, so cSea::__vt slot 0 inherits '
                       'the base cObject::~cObject [scalar deleting destructor], an address at least '
                       '40 other vtables also carry in slot 0. The PS2 dtor 0x0036C240 was read in '
                       'full and does NO member cleanup -- vptr store, base call, flag-gated free -- '
                       'so nothing cSea-specific is lost by dispatching there'),

    # t468 -- A REAL ICF FOLD, PROVEN FROM BOTH SIDES. cQuadRing::cQuadRing() and cCloud::cCloud()
    # compiled to byte-identical code and the linker merged them into ONE body at 0x0046ae60, already
    # rowed byte-DONE as cCloud::cCloud() (Clouds.cpp, pc_size 0x34, golden __0cCloud__QAE_XZ.match).
    # Laser.cpp therefore has no ctor body of its own, and the 8-byte gap where entry 4 would have sat
    # WAS READ: 0x00478618 is 8 x 0x90, pure padding, not the `2 pad + 5-byte link stub` shape.
    #  (1) BOTH COMPILANDS REACH THE SAME BODY -- this is what makes it a fold rather than a guess.
    #      references_to 0x0046ae60 returns exactly two sites, and they are the two classes' own
    #      InitialiseObject methods:
    #        0x0046aba2  UNCONDITIONAL_CALL  inside cClouds::InitialiseObject()      (row 0x0046aab0)
    #        0x004782e2  DATA (a push)       inside cLaserEffect::InitialiseObject() (row 0x004782a0)
    #  (2) THE LASER SIDE NAMES THE ELEMENT SIZE -- the t446 vector-ctor-iterator lever:
    #        0x004782e2  68 60 ae 46 00     PUSH 0x0046AE60  <- element ctor
    #        0x004782e7  6a 08              PUSH 8           <- count
    #        0x004782e9  6a 70              PUSH 0x70        <- ELEMENT SIZE
    #        0x004782eb  57                 PUSH EDI         <- array base
    #        0x004782ec  e8 2f 8d f8 ff     CALL 0x00401020  <- vector constructor iterator
    #        0x004782f1  81 c7 84 03 00 00  ADD EDI,0x384    <- outer stride = 8*0x70 + 4
    #      An image-wide search for `68 60 ae 46 00` returns this ONE hit.
    #  (3) THE BODY IS SELF-CONSISTENTLY A 0x70 OBJECT: [this]=2, word [this+8]=0, then four 8-byte
    #      sub-objects at [this+0x20 + i*0x18] through the same iterator -- the last starts at +0x68
    #      and ends at EXACTLY +0x70, matching the element size the caller passes. Ratio PC 0x34 vs
    #      PS2 0x0035C490 (0x64) = 0.52, in band.
    # ⚠ The Clouds.cpp row is NOT touched. A fold has no preferred name, so the incumbent stands and
    # this table records the second oracle symbol (the t434 precedent).
    'cQuadRing::cQuadRing':
        ('0x0046ae60', 'ICF fold: byte-identical to cCloud::cCloud(), merged into one PC body that is '
                       'rowed byte-DONE under the cCloud name in Clouds.cpp. BOTH compilands reach it '
                       '-- cClouds::InitialiseObject CALLs it at 0x0046aba2, and cLaserEffect::'
                       'InitialiseObject passes it as the element ctor to the vector constructor '
                       'iterator 0x00401020 with element size 0x70 and count 8 at 0x004782e2. The '
                       'body constructs an object ending exactly at +0x70'),

    # t470 -- THE SIX DERIVED WAVEFORM DESTRUCTORS. The same t442 mechanism as cSpotLightLinker and
    # cSea above, and like t442 this one PROVES the shape rather than arguing it. It is NOT an ICF
    # fold: a fold would require a derived body storing the DERIVED vptr, and no such PC body exists.
    #  (1) ALL SIX PS2 BODIES WERE READ IN FULL (0x0035D680..0x0035D8C0, six contiguous 0x60 blocks)
    #      and they are BYTE-IDENTICAL TO ONE ANOTHER EXCEPT ONE WORD -- the addiu that builds the
    #      derived vptr:
    #        Noise    0035D680  244208f0 -> 0x003A08F0      Square   0035D7A0  24420950 -> 0x003A0950
    #        InvSaw   0035D6E0  24420910 -> 0x003A0910      Triangle 0035D800  24420970 -> 0x003A0970
    #        Saw      0035D740  24420930 -> 0x003A0930      Sin      0035D860  24420990 -> 0x003A0990
    #      and LR2.MAP .vtables names EXACTLY those six addresses cWaveFormNoise::__vt,
    #      cWaveFormInvSaw::__vt, cWaveFormSaw::__vt, cWaveFormSquare::__vt, cWaveFormTriangle::__vt
    #      and cWaveFormSin::__vt -- 6 for 6, each matching its own .text destructor name. The free
    #      self-check of t438/t442/t443, paid in full.
    #  (2) THE BODY DOES ZERO MEMBER CLEANUP. In full: null-check this, store the DERIVED vptr, store
    #      the BASE vptr 0x003A0870 (= cWaveForm::__vt, identical in all six and independently the
    #      value t468 read out of the base destructor 0x0035C560), sign-extend the delete flag in a1,
    #      blez, jal 0x002006A0 to free, return this. The two vptr stores are the whole function.
    #      Size arithmetic confirms it: the base dtor is 0x4c and these are 0x60, a difference of
    #      0x14 = exactly the five extra words of the second vptr store.
    #  (3) ON PC THE VTABLE SLOT ROUTES TO THE BASE. All six PC vtables (0x0053312c, 0x00533138,
    #      0x00533144, 0x00533150, 0x0053315c, 0x00533168 -- 3 slots each, stride 0xc) carry
    #      0x0047aed0 in slot 0, read out of .rdata at t468. That body stores 0x00533174, which is
    #      the BASE cWaveForm::__vt (its slots 1 and 2 are both 0x0051a08f, i.e. _purecall, matching
    #      an abstract base whose PhaseEvaluate/Evaluate are pure). A DERIVED destructor would store
    #      a DERIVED vtable; this one does not, so it is the base's ??_G and the derived classes
    #      simply declare no destructor on PC.
    #  (4) NO DERIVED PC BODY EXISTS. The Waveforms.cpp PC region 0x0047aed0..0x0047b230 was read
    #      whole at t469 and every byte is assigned (the base ??_G 0x20, the twelve vtable methods,
    #      an e9 link stub at 0x0047b210, a file-scope initializer at 0x0047b220). An image-wide
    #      search for the exact ??_G prologue `8a 44 24 04 56 8b f1 a8 01 c7 06` returned 11 hits --
    #      a strong positive control, since that is the generic MSVC shape used by many classes --
    #      and EXACTLY ONE of them, 0x0047aed0, lies in this region. None of the other ten can be a
    #      waveform destructor, because a class's ??_G is reached only through its own vtable slot 0
    #      and all six of those slots were measured to hold 0x0047aed0.
    # ⚠ Nothing derived-specific is lost by dispatching to the base: the only derived-specific
    # instruction in the PS2 body is a vptr store that is dead in a destructor.
    'cWaveFormSin::~cWaveFormSin':
        ('0x0047aed0', 'NOT a fold: cWaveFormSin declares no destructor on PC, so cWaveFormSin::__vt '
                       '(0x0053312c) slot 0 inherits the base cWaveForm::~cWaveForm [scalar deleting '
                       'destructor] 0x0047aed0, which stores the BASE vptr 0x00533174. The PS2 dtor '
                       '0x0035D860 was read in full: it does NO member cleanup, only a store of '
                       'cWaveFormSin::__vt 0x003A0990 then of the base 0x003A0870'),
    'cWaveFormTriangle::~cWaveFormTriangle':
        ('0x0047aed0', 'NOT a fold: cWaveFormTriangle declares no destructor on PC, so '
                       'cWaveFormTriangle::__vt (0x00533168) slot 0 inherits the base '
                       'cWaveForm::~cWaveForm [scalar deleting destructor] 0x0047aed0. The PS2 dtor '
                       '0x0035D800 was read in full: NO member cleanup, only a store of '
                       'cWaveFormTriangle::__vt 0x003A0970 then of the base 0x003A0870'),
    'cWaveFormSquare::~cWaveFormSquare':
        ('0x0047aed0', 'NOT a fold: cWaveFormSquare declares no destructor on PC, so '
                       'cWaveFormSquare::__vt (0x0053315c) slot 0 inherits the base '
                       'cWaveForm::~cWaveForm [scalar deleting destructor] 0x0047aed0. The PS2 dtor '
                       '0x0035D7A0 was read in full: NO member cleanup, only a store of '
                       'cWaveFormSquare::__vt 0x003A0950 then of the base 0x003A0870'),
    'cWaveFormSaw::~cWaveFormSaw':
        ('0x0047aed0', 'NOT a fold: cWaveFormSaw declares no destructor on PC, so cWaveFormSaw::__vt '
                       '(0x00533150) slot 0 inherits the base cWaveForm::~cWaveForm [scalar deleting '
                       'destructor] 0x0047aed0. The PS2 dtor 0x0035D740 was read in full: NO member '
                       'cleanup, only a store of cWaveFormSaw::__vt 0x003A0930 then of the base '
                       '0x003A0870'),
    'cWaveFormInvSaw::~cWaveFormInvSaw':
        ('0x0047aed0', 'NOT a fold: cWaveFormInvSaw declares no destructor on PC, so '
                       'cWaveFormInvSaw::__vt (0x00533144) slot 0 inherits the base '
                       'cWaveForm::~cWaveForm [scalar deleting destructor] 0x0047aed0. The PS2 dtor '
                       '0x0035D6E0 was read in full: NO member cleanup, only a store of '
                       'cWaveFormInvSaw::__vt 0x003A0910 then of the base 0x003A0870'),
    'cWaveFormNoise::~cWaveFormNoise':
        ('0x0047aed0', 'NOT a fold: cWaveFormNoise declares no destructor on PC, so '
                       'cWaveFormNoise::__vt (0x00533138) slot 0 inherits the base '
                       'cWaveForm::~cWaveForm [scalar deleting destructor] 0x0047aed0. The PS2 dtor '
                       '0x0035D680 was read in full: NO member cleanup, only a store of '
                       'cWaveFormNoise::__vt 0x003A08F0 then of the base 0x003A0870'),

    # t471 -- THE THREE cScreenPrint VIRTUALS THAT HAVE NO BODY OF THEIR OWN. cScreenPrint::__vt is
    # PC 0x005325b8, back-solved from THREE rowed methods sitting on their standard cObject slots and
    # cross-checked against one another: slot 4 (+0x10) = 0x0045f7a0 InitialiseObject, slot 6 (+0x18)
    # = 0x0045f8a0 UpdateObject, slot 7 (+0x1c) = 0x0045f870 ShutDownObject. The vtable ENDS at slot
    # 20 (+0x50) -- the last cObject virtual, GetObjectSize -- which corroborates the base again.
    # All three names are (func,multidef) COMDATs in LR2.MAP, which is what lets their single copy be
    # shared or placed elsewhere (t449).
    #  * SLOT 0 = 0x004534e0, the cObject scalar deleting destructor -- the SAME hub cSea and
    #    cSpotLightLinker inherit above. The PS2 dtor 0x00278670 (0x60) was read in full and is the
    #    generic shape with ZERO member cleanup: null-check, sw v0,0x54(s1) storing the class vptr
    #    0x003ABBC0, jal 0x00216170 to cObject::~cObject, sign-extended flag, blez, jal 0x002006A0 to
    #    free, return this. Same 0x54 vptr offset as the cSea/cSpotLightLinker bodies. So nothing
    #    cScreenPrint-specific is lost by dispatching to the base. ⚠ 0x003ABBC0 was NOT found in
    #    LR2.MAP's addressed .vtables section (searched `003ABBC0` and `003ABB.0`), so the PS2 vtable
    #    address is reported from the instruction immediate only, not oracle-confirmed.
    #  * SLOT 5 = 0x00403910, the return-0 hub (rowed byte-DONE under cTexture::IsAnimated). The PS2
    #    body 0x002786D0 is 0x8 and decodes to 03e00008 jr ra + 70001628 paddub v0,zero,zero -- the
    #    RETURN 0 variant of the size-0x8 taxonomy. A `return false` compiles to one shared PC body.
    #  * SLOT 20 = 0x00410380, rowed byte-DONE under cStartOfRace::GetObjectSize(). THE FOLD IS
    #    MEASURED, NOT ASSUMED: that body is literally b8 68 00 00 00 / c3 = MOV EAX,0x68; RET, and
    #    the PS2 body 0x002786E0 is 0x8 = 03e00008 jr ra + 24020068 addiu v0,zero,0x68 -- the CONST
    #    RETURN N variant, with N = 0x68 on BOTH platforms. Two classes' GetObjectSize fold only if
    #    they return the same size, and here they demonstrably do.
    'cScreenPrint::~cScreenPrint':
        ('0x004534e0', 'NOT a fold: cScreenPrint declares no destructor on PC, so cScreenPrint::__vt '
                       '(0x005325b8) slot 0 inherits the base cObject::~cObject [scalar deleting '
                       'destructor] 0x004534e0. The PS2 dtor 0x00278670 was read in full and does NO '
                       'member cleanup -- vptr store at +0x54, jal to cObject::~cObject, flag-gated '
                       'free -- so nothing cScreenPrint-specific is lost'),
    'cScreenPrint::ReInitialisable':
        ('0x00403910', 'ICF fold onto the shared return-0 body, rowed byte-DONE under the name '
                       'cTexture::IsAnimated(). cScreenPrint::__vt (0x005325b8) slot 5 holds '
                       '0x00403910, and the PS2 body 0x002786D0 is the size-0x8 RETURN 0 variant '
                       '(jr ra + paddub v0,zero,zero)'),
    'cScreenPrint::GetObjectSize':
        ('0x00410380', 'ICF fold onto a shared MOV EAX,0x68 / RET body, rowed byte-DONE under the '
                       'name cStartOfRace::GetObjectSize(). cScreenPrint::__vt (0x005325b8) slot 20 '
                       'holds 0x00410380, the vtable ends there, and the PS2 body 0x002786E0 is the '
                       'size-0x8 CONST RETURN variant addiu v0,zero,0x68 -- the same constant 0x68 '
                       'on both platforms, which is what makes the fold legitimate'),

    # t473 -- THE TWO EMPTY cMouseControl METHODS. Both PS2 bodies were read at t472 and both are
    # 03e00008 jr ra + 00000000 nop -- the EMPTY variant of the size-0x8 taxonomy. An empty nullary
    # __thiscall is one 0xC3 on PC and must ICF-fold. THE HUB IS NAMED: 0x00479030, the same one-byte
    # bare-ret hub cMessageBox::Initialise folded onto at t435.
    # THE PS2 SIDE SUPPLIES THE CALLERS (the t448 encode-the-jal lever). jal 0x003338B0 encodes to
    # 0c0cce2c and jal 0x003338C0 to 0c0cce30; each returns exactly one hit inside the loaded range
    # (the other two hits are the 0x20.. and 0x30.. mirrors and were filtered):
    #    0x002a12b8, inside cSecondaryManager::InitialiseObject() 0x002A1160 +0x56c
    #    0x002a1978, inside cSecondaryManager::ShutDownObject()   0x002A16D0 +0x344
    # Both PC twins are rowed (0x004270a0 and 0x00427480), so both were read in full and EVERY e8
    # target resolved.
    #  * ShutDown IS PINNED BY THE MEMBER OFFSET, which is the strongest form here. cMouseControl is
    #    the member at [cSecondaryManager + 0x7c]: t472 measured Begin and End both being called as
    #    MOV ECX,[ESI+0x7c] (0x0042a266 and 0x0042a3be), and that caller is a cSecondaryManager method
    #    because the PS2 jal to cMouseControl::Begin (0c0cce34) lands inside
    #    cSecondaryManager::StartFrontEnd(int). In cSecondaryManager::ShutDownObject, ESI is `this`
    #    (the body opens 55 56 8b f1) and 0x00427671 is MOV ECX,[ESI+0x7c] / CALL 0x00479030.
    #    WARNING -- this site is INVISIBLE to a `8b 4e 7c e8` scan: the real encoding is
    #    8b 4e 7c / 3b cd / 74 18 / e8, i.e. a null check sits between the MOV and the CALL. t472's
    #    scan found only the two sites where the CALL immediately follows, and said so.
    #  * Initialise is pinned by ELIMINATION PLUS POSITION, which is weaker and is recorded as such.
    #    cSecondaryManager::InitialiseObject contains EXACTLY TWO calls into a bare-ret hub, both to
    #    0x00479030: 0x004271a2 and 0x0042742f. The later one immediately follows
    #    cMessageBox::cMessageBox() at 0x0042741e and is therefore cMessageBox::Initialise, which is
    #    already recorded above from t435 -- a built-in positive control for the whole method. The PS2
    #    jal to cMouseControl::Initialise sits at offset 0x158 of 0x56c (24% through) and 0x004271a2
    #    sits at offset 0x102 of 0x3cf (25% through), so the surviving hub call is the right one by
    #    position as well as by elimination.
    # WARNING -- what is NOT proven for Initialise: that no THIRD class's empty Initialise is called
    # from this function with cMouseControl's own call inlined away instead. The two-hub-call count
    # plus the positional agreement make that unlikely but it was not independently excluded.
    'cMouseControl::ShutDown':
        ('0x00479030', 'ICF fold onto the one-byte bare-ret hub. PS2 0x003338C0 is jr ra + nop '
                       '(EMPTY), and the PC call site is pinned by the member offset: '
                       'cSecondaryManager::ShutDownObject 0x00427671 is MOV ECX,[ESI+0x7c] / CALL '
                       '0x00479030, and [ESI+0x7c] is the cMouseControl member that Begin and End '
                       'are also called on'),
    'cMouseControl::Initialise':
        ('0x00479030', 'ICF fold onto the one-byte bare-ret hub. PS2 0x003338B0 is jr ra + nop '
                       '(EMPTY). cSecondaryManager::InitialiseObject holds exactly two bare-ret hub '
                       'calls; the later (0x0042742f) is cMessageBox::Initialise by ctor adjacency, '
                       'leaving 0x004271a2, which also matches the PS2 jal position (25 percent vs '
                       '24 percent through the body)'),

    # t480 -- A VIRTUAL const QUERY THAT RETURNS 0, FOLDED ONTO THE RETURN-0 HUB. This one needed the
    # vtable route because the usual call-site evidence does not exist: an encoded jal search for
    # 0x00219A40 (0x00219A40 >> 2 = 0x086690, bytes 90 66 08 0c) returns ZERO hits. That is because
    # it is reached through a SLOT, not a call -- which is exactly why zero call sites was never
    # sufficient to call it inlined.
    #  (1) IT IS VIRTUAL. Searching the PS2 image for its address as a raw dword (40 9a 21 00) gives
    #      one in-range hit, 0x0039ba3c (the 0x20.. and 0x30.. mirrors filtered), and LR2.MAP places
    #      that inside cApplication::__vt 0x0039BA00 size 0xa0 (Load World.cpp).
    #  (2) THE SLOT INDEX. That PS2 vtable opens with two ZERO header words, so method slots start at
    #      index 2 and 0x00219A40 at +0x3c is METHOD SLOT 13. The vtable holds 38 method slots, and
    #      the PC vtables in this family are 0x98 = 38 slots -- a structural match.
    #  (3) WHICH PC VTABLE. There are TWO PC vtables 0x98 apart, 0x0053499c and 0x00534A34, and they
    #      are IDENTICAL at slots 0, 6 and 28 (cApplication::~cApplication 0x0049a6b0,
    #      ::MessageIsNotASpecialCase 0x0049a640, ::GetSecondsPerFrame 0x0049a670), so those anchors
    #      cannot separate them. SLOT 13 DOES: 0x0053499c holds 0x0049a7f0, a body already rowed as a
    #      cLegoRacer2Application override, so THAT is the derived vtable; 0x00534A34 holds
    #      0x00403910, the return-0 hub, so that is cApplication::__vt and slot 13 is the fold.
    # WARNING -- THE FIRST ALIGNMENT ATTEMPT PICKED THE WRONG VTABLE OF THE PAIR and was caught only
    # because the ledger already had a name on 0x0049a7f0. Two shared anchors looked like
    # confirmation; only a slot where the two vtables DIFFER could tell them apart.
    # WARNING -- OPEN LEAD, NOT ACTED ON: 0x0049a7f0 sits at slot 13 of the DERIVED vtable, i.e. the
    # DrawOverdrawMap slot, yet it is rowed as cLegoRacer2Application::GetMainIconHandle() const
    # with a [derived-class override] caveat. PS2 cApplication::GetMainIconHandle is 0x0026B090,
    # which is method slot 15, not 13. That row may therefore be misnamed and may actually be
    # cLegoRacer2Application::DrawOverdrawMap() const -- but it is byte-DONE, it is not this
    # compiland's entry, and the alignment reasoning that suggests it is the same kind that just
    # produced a wrong answer, so it is recorded for a future tick rather than changed here.
    'cApplication::DrawOverdrawMap':
        ('0x00403910', 'ICF fold onto the shared return-0 body, rowed byte-DONE under the name '
                       'cTexture::IsAnimated(). PS2 0x00219A40 is jr ra + paddub v0,zero,zero '
                       '(RETURN 0) and is VIRTUAL: its address appears in cApplication::__vt '
                       '0x0039BA00 at method slot 13, which is why an encoded jal search finds zero '
                       'call sites. The PC cApplication::__vt is 0x00534A34 (identified against its '
                       'derived twin 0x0053499c by slot 13 itself, the two being identical at slots '
                       '0, 6 and 28), and its slot 13 holds 0x00403910'),

    # t474 -- THE TWO EMPTY cEffectCameraShaker METHODS. Same shape as the cMouseControl pair above
    # and the same hub, but this one is pinned MUCH harder, by the allocation site.
    # Both PS2 bodies were read: 0x002EB260 and 0x002EB270 are each 03e00008 jr ra + 00000000 nop,
    # the EMPTY variant of the size-0x8 taxonomy. An empty nullary __thiscall is one 0xC3 on PC and
    # must ICF-fold; the hub is 0x00479030, the engine one-byte bare-ret hub.
    # THE PS2 jal NAMES THE CALLERS (t448/t473). jal 0x002EB260 encodes to 0c0bac98 and jal
    # 0x002EB270 to 0c0bac9c; each returns exactly one hit in the loaded range (the 0x20.. and 0x30..
    # mirrors were filtered):
    #    0x002cf76c, 33 percent through cEffectsManager::InitialiseObject() 0x002CF650 +0x358
    #    0x002cfaa0, 70 percent through cEffectsManager::ShutDownObject()   0x002CF9B0 +0x158
    # Both PC twins are byte-DONE in Effects Manager.cpp (a CLOSED compiland): 0x00470ce0 +0x261 and
    # 0x00470f50 +0x12f. Both were read in full and EVERY e8 target resolved. EACH CONTAINS EXACTLY
    # ONE call into a bare-ret hub, and both go to 0x00479030:
    #    0x00470d96, 30 percent through InitialiseObject   (PS2 jal was at 33 percent)
    #    0x00471033, 75 percent through ShutDownObject     (PS2 jal was at 70 percent)
    # THE ALLOCATION SITE IS THE DECISIVE EVIDENCE, not the position. Immediately before the
    # Initialise call:
    #    68 84 06 00 00        PUSH 0x684              <- operator new(0x684)
    #    e8 .. / 83 c4 04 / 3b c3 / 74 0a
    #    89 98 80 06 00 00     MOV [EAX+0x680],EBX     <- zero the shake COUNT
    #    8b c8 / eb 02 / 33 c9
    #    89 4e 68              MOV [ESI+0x68],ECX      <- store as cEffectsManager member +0x68
    #    e8 95 82 00 00        CALL 0x00479030
    # An object of 0x684 bytes whose counter lives at +0x680 is exactly the layout the four bodies
    # banked at t474 index (Update, GetNextShake, StopAShake all use [this+0x680] with a 0x34 record
    # stride), so the allocated object IS a cEffectCameraShaker. ShutDownObject then calls the same
    # hub on the SAME member, 0x00471033 being MOV ECX,[ESI+0x68] / CALL 0x00479030 -- a member
    # offset, which is the strongest available pin (t473).
    'cEffectCameraShaker::Initialise':
        ('0x00479030', 'ICF fold onto the one-byte bare-ret hub. PS2 0x002EB260 is jr ra + nop '
                       '(EMPTY). cEffectsManager::InitialiseObject allocates the object with '
                       'operator new(0x684), zeroes its shake count at +0x680, stores it as member '
                       '[ESI+0x68] and CALLs 0x00479030 at 0x00470d96 -- the only bare-ret hub call '
                       'in that function, and the 0x684/+0x680 layout is the one the banked '
                       'cEffectCameraShaker bodies index'),
    'cEffectCameraShaker::Shutdown':
        ('0x00479030', 'ICF fold onto the one-byte bare-ret hub. PS2 0x002EB270 is jr ra + nop '
                       '(EMPTY). cEffectsManager::ShutDownObject calls 0x00479030 at 0x00471033 as '
                       'MOV ECX,[ESI+0x68] / CALL -- the same member the Initialise site stores the '
                       'newly allocated cEffectCameraShaker into, and the only bare-ret hub call in '
                       'that function'),
    # t546 -- the reverb-gateway per-frame update is a `return 1` stub on BOTH platforms, so there is
    # nothing for it to be but a fold onto the return-1 hub. Recorded, not named: see the note.
    'cReverbGateway::UpdateObject':
        ('0x0049a640', 'cReverbArea.cpp entry, oracle UpdateObject__14cReverbGatewayFf PS2 0x003577f0 '
                       'size 0x8. NO DISTINCT PC BODY -- ICF fold onto the return-1 hub at 0x0049a640, '
                       'whose ENTIRE body is b8 01 00 00 00 c2 04 00 = MOV EAX,1 / RET 4: one 4-byte '
                       'stack argument and a true return. That address is already rowed byte-DONE with '
                       'a golden as cApplication::MessageIsNotASpecialCase(void*) const (PS2 '
                       '0x0026b050), and it appears in FIVE .rdata tables. HELD AT cReverbGateway '
                       'VTABLE 0x005311f8 SLOT 6 = +0x18 (address 0x00531210), which is the '
                       'UpdateObject slot -- verified against an UNDISPUTED anchor at t542: the '
                       'cReverbAreaManager vtable begins at 0x00531248 and its attested UpdateObject '
                       '0x0043d8d0 sits at 0x00531260, so +0x18 is slot 6. THE TWO SIGNATURES AGREE ON '
                       'EVERYTHING CODEGEN CAN SEE -- one 4-byte stack argument (a float here, a void* '
                       'there, indistinguishable once pushed) and a nonzero return -- so the two bodies '
                       'are necessarily byte-identical and the linker merged them. This is the t542 '
                       'count test in the affirmative direction: 0x0049a640 occurs only FIVE times, so '
                       'unlike the 97-occurrence shared cObject default at 0x00403900 it is a genuine '
                       'per-class override rather than an inherited base body. WARNING -- the PS2 twin '
                       'being 8 bytes is two MIPS instructions, consistent with jr ra plus li v0,1 in '
                       'the delay slot, but that encoding is INFERRED FROM THE SIZE and was NOT read '
                       'out of the PS2 image. RECORDED AS A FOLD RATHER THAN GIVEN A ROW: a second row '
                       'at 0x0049a640 would put two oracle names on one address and trip '
                       'check_dup_addr, and the existing row is byte-DONE and must not be disturbed'),
    # t547 -- INHERITANCE, not an ICF fold, recorded here on the cGoldenBrick precedent above (both
    # tables are consumed identically at the bare-name lookup, and this one DOES resolve to a real PC
    # address, so it is not a KNOWN_NON_WORK case).
    'cReverbInit::~cReverbInit':
        ('0x004534e0', 'cReverbArea.cpp entry, oracle __dt__11cReverbInitFv PS2 0x00357140 size 0x60. '
                       'NO PC BODY OF ITS OWN. cReverbInit VTABLE 0x005312a8 SLOT 0 holds 0x004534e0, '
                       'which is rowed byte-DONE as cObject::~cObject scalar deleting destructor -- '
                       'i.e. the class INHERITS the base destructor slot outright. '
                       'THE VTABLE IS cReverbInit ON TWO ANCHORS: slot 4 is 0x0043dd60 '
                       'cReverbInit::InitialiseObject (PS2 0x003571a0) and slot 7 is 0x0043dda0 '
                       'cReverbInit::ShutDownObject (PS2 0x00357220), both already rowed. A '
                       'whole-image scan finds exactly ONE code site storing 0x005312a8, at '
                       '0x0043dd4b, which lies inside cRegisterReverbInit::MakeGameObj (0x0043dd20, '
                       '0x3b) -- the constructor is INLINED into the factory, exactly as '
                       'cRegisterReverbGateway MakeGameObj inlines its own. One installer and no '
                       'second site means there is no class-specific destructor anywhere. '
                       'THE t546 COUNT TEST SEPARATES THE THREE SIBLINGS CLEANLY: 0x004534e0 occurs '
                       '55 times in .rdata (a shared base body, so showing it means INHERITED), while '
                       'the cReverbArea ??_G 0x0043ce60 and the cReverbGateway ??_G 0x0043d290 each '
                       'occur exactly ONCE -- their own vtable only. Those two classes earned their '
                       'own ??_G because their destructors do real work (each calls 0x0043d750 then '
                       '0x004a2ed0); cReverbInit adds no teardown beyond the base, so MSVC emitted '
                       'nothing. The PS2 side still has a 0x60 body because EGCS emits a per-class '
                       'destructor even when it only resets the vptr and chains to the base -- the '
                       'ASYMMETRY IS THE COMPILER, not a missing PC function. '
                       'THIS IS INHERITANCE AND NOT AN ICF FOLD, by the t494 argument reused from the '
                       'cGoldenBrick entry above: a class-specific ??_G must CALL a class-specific '
                       'real destructor, a different reloc target, so the bodies could not have been '
                       'byte-identical and the linker could not have merged them. '
                       'WARNING -- the region right after ShutDownObject looked like a candidate body '
                       'and is NOT one: 0x0043ddd0, 0x0043ddf0 and 0x0043de10 are each e9 0b 00 00 00, '
                       'a five-byte JMP link stub followed by 11 pad bytes, and the tiny float '
                       'routines between them (0x0043dde0, 0x0043de00, 0x0043de20) belong to another '
                       'compiland. A pad-run segmenter merges ShutDownObject with the stub and reports '
                       'one 0x4f chunk; the row pc_size 0x30 is what catches it'),
    # t617 -- Car AI.cpp. Two cLegoAIObject trivials read off a DERIVED table that INHERITS them.
    # FULL SIGNATURE keys (t599 convention).
    'cLegoAIObject::SwitchingToAIControl()':
        ('0x004038d0', 'PS2 002814b0 size 0x8, Car AI.cpp. cLegoAIObject vtable SLOT 22; the PC slot holds '
                       'the shared bare ret (no-arg void) hub. No distinct PC body. '
                       'THE SLOT WAS READ OFF A DERIVED TABLE THAT INHERITS IT, WHICH IS WHY IT COULD BE '
                       'RESOLVED AT ALL. cLegoAIObject has only two class-specific rowed slots of its own, '
                       'too few to anchor its own table safely -- and the first PC table found by '
                       'searching on one of them turned out to belong to cBergAIObject, matching at slots '
                       '30 and 31 ONLY BECAUSE THOSE ARE INHERITED. That is the documented same-slot '
                       'different-layout trap, and it was avoided by aligning against the PS2 table of the '
                       'DERIVED class instead. '
                       'THE ALIGNMENT: PS2 cBergAIObject::__vt 0x003a0a10 against the PC 32-entry run at '
                       '0x00531f20, PC index = PS2 dump index + 2, validated on FOUR named rowed slots -- '
                       'cBergAIObject::GetObjectSize (dump 23 -> PC [25] 0x004534d0), '
                       'cBergAIObject::StartSequenceInitiated (dump 25 -> PC [27] 0x00453620), '
                       'cLegoAIObject::EndCutScene (dump 28 -> PC [30] 0x004534b0) and '
                       'cLegoAIObject::HasAIReachedTarget (dump 29 -> PC [31] 0x00455d10). PS2 dump 24 is '
                       'cLegoAIObject::SwitchingToAIControl, inherited unchanged by Berg, and its PC '
                       'counterpart is [26] = 0x004038d0. cMechAIObject inherits the same slot, so two '
                       'independent derived classes agree. '
                       'THE SEMANTICS ARE THE SECOND LEG AND THEY MATCH THE HUB EXACTLY: the PS2 body is '
                       'two words, jr ra plus nop -- an EMPTY nullary member -- and 0x004038d0 is the bare '
                       'ret no-arg void stub. Empty and nullary on both sides. '
                       'RECORDED AS A FOLD, NOT A RENAME -- the hub already carries other oracle names and '
                       'no ledger row is given this one'),
    'cLegoAIObject::BeginCutScene(Vector&,Vector&)':
        ('0x004038e0', 'PS2 00281480 size 0x8, Car AI.cpp. cLegoAIObject vtable SLOT 25; the PC slot holds '
                       'the shared ret 8 (two-arg void) hub. No distinct PC body. '
                       'SAME ALIGNMENT AND CONTROLS AS cLegoAIObject::SwitchingToAIControl above -- PS2 '
                       'cBergAIObject::__vt 0x003a0a10 against the PC run at 0x00531f20, PC index = PS2 '
                       'dump index + 2, four named rowed anchors. PS2 dump 27 is '
                       'cLegoAIObject::BeginCutScene, inherited unchanged by both cBergAIObject and '
                       'cMechAIObject, and its PC counterpart is [29] = 0x004038e0. '
                       'THE ARITY IS WHAT MAKES THIS PAIR SELF-CHECKING RATHER THAN A SINGLE COINCIDENCE. '
                       'Both PS2 bodies are the identical two words jr ra plus nop, so shape alone cannot '
                       'tell them apart -- but they land on DIFFERENT hubs, and the difference is exactly '
                       'their signatures: SwitchingToAIControl() is nullary and lands on the bare-ret '
                       'stub, while BeginCutScene(Vector&,Vector&) takes two arguments and lands on the '
                       'ret 8 two-arg stub. Two empty functions, two different hubs, each matching its own '
                       'arity. '
                       'RECORDED AS A FOLD, NOT A RENAME'),
    # t616 -- Car AI.cpp. cCarAIObject vtable slot 27; the derived override folded onto the BASE body.
    # FULL SIGNATURE key (t599 convention).
    'cCarAIObject::HasAIReachedTarget()':
        ('0x00455d10', 'PS2 00281410 size 0x8, Car AI.cpp. cCarAIObject vtable SLOT 27; the PC slot holds '
                       '0x00455d10, which is ALREADY ROWED BYTE-DONE as '
                       'cLegoAIObject::HasAIReachedTarget(). No distinct PC body. '
                       'THE SLOT CORRESPONDENCE WAS VALIDATED ON SIX NAMED ROWED SLOTS FIRST. '
                       'cCarAIObject::__vt is PS2 0x0039be20 size 0x78 = 30 dwords, so 28 real slots after '
                       'the two-word gcc header; the PC table is a 32-entry run at 0x00532170 whose class '
                       'table begins at run index 4, giving PC index = PS2 slot + 4. The controls: slot 0 '
                       '~cCarAIObject -> [4] the scalar deleting destructor 0x00455d20; slot 4 '
                       'InitialiseObject -> [8] 0x00455d60; slot 6 UpdateObject(float) -> [10] 0x004560f0; '
                       'slot 21 GetObjectSize -> [25] 0x00455ce0; slot 22 SwitchingToAIControl -> [26] '
                       '0x00458cf0; slot 26 EndCutScene -> [30] 0x00455cf0. All six already carry rows at '
                       'those exact addresses, and cObject::ReInitialisable at [9] independently lands on '
                       'the return-1 hub 0x00403920 recorded at t611. '
                       'THE SEMANTICS CONFIRM THE FOLD INDEPENDENTLY OF THE SLOT NUMBER, WHICH IS THE '
                       'SECOND LEG A FOLD NEEDS. PS2 cCarAIObject::HasAIReachedTarget is two words, jr ra '
                       'plus lw v0,676(a0) -- it returns the member at this+0x2a4 and does nothing else. '
                       'PC 0x00455d10 is 8b 81 a4 02 00 00 c3, mov eax,[ecx+0x2a4] / ret -- the SAME '
                       'member offset, the same single load, the same return. The derived override is '
                       'byte-identical to the base one, so the linker merged them. '
                       'ps2info reports this address as VIRTUAL (appears in a table), so its zero direct '
                       'caller count proves nothing either way and was not used. '
                       'RECORDED AS A FOLD, NOT A RENAME -- 0x00455d10 keeps its cLegoAIObject name and no '
                       'ledger row is given this one'),
    # t612 -- Terrain Generic.cpp. cRenderTerrain vtable slot 0. FULL SIGNATURE key (t599 convention).
    'cRenderTerrain::~cRenderTerrain()':
        ('0x0043b8a0', 'PS2 0030c2e0 size 0x60, Terrain Generic.cpp. cRenderTerrain vtable SLOT 0; the PC '
                       'slot holds 0x0043b8a0, which is ALREADY ROWED BYTE-DONE as '
                       'cRenderObject::~cRenderObject() [scalar deleting destructor]. No distinct PC body. '
                       'THE TABLE WAS IDENTIFIED WITH A BASE-CLASS CONTROL, NOT BY GUESSWORK. '
                       'cRenderTerrain::__vt is PS2 0x0039ede0, four words = gcc header plus two real '
                       'slots, [0] ~cRenderTerrain and [1] Render. MSVC emits no header, so the PC table '
                       'is a run of EXACTLY TWO .text pointers; an image-wide scan returns eighteen such '
                       'runs, of which 0x00530f98 is [0x0043b8a0, cRenderObject::Render()] -- the BASE '
                       'class table, which fixes the {dtor, Render} layout -- and 0x005367f0 is '
                       '[0x0043b8a0, 0x004c8f90], the derived table, whose slot 1 is banked separately as '
                       'cRenderTerrain::Render() on independent body evidence (it loads the same +0xe4 '
                       'member the PS2 body loads first). '
                       'WHY THE SLOT HOLDS THE BASE DESTRUCTOR: 0x0043b8a0 is a textbook MSVC scalar '
                       'deleting destructor -- push esi / mov esi,ecx / call the real destructor / test '
                       'the low bit of the flag argument / conditionally call the deallocator / return '
                       'this / ret 4. Its inner call resolves to 0x004a9870, rowed byte-DONE as '
                       'cRenderObject::~cRenderObject(). So the derived class contributes no destructor '
                       'body of its own on PC and its slot reuses the base one. On PS2, where gcc puts the '
                       'REAL destructor in the slot, the derived one is emitted separately at 0x0030c2e0. '
                       'RECORDED AS A FOLD, NOT A RENAME -- 0x0043b8a0 keeps its existing cRenderObject '
                       'name and no ledger row is given this one'),
    # t611 -- Terrain Generic.cpp. cTerrain2 vtable slot 5. KEYED ON THE FULL SIGNATURE (t599 convention).
    'cTerrain2::ReInitialisable()':
        ('0x00403920', 'PS2 0030c2d0 size 0x8, Terrain Generic.cpp. cTerrain2 vtable SLOT 5; the PC slot '
                       'holds the shared mov eax,1; ret (return 1) hub. No distinct PC body. '
                       'THE SLOT CORRESPONDENCE WAS ANCHORED ON FOUR NAMED CONTROLS BEFORE THIS SLOT WAS '
                       'READ, which is the whole basis for the claim. LR2.MAP gives cTerrain2::__vt at '
                       'PS2 0x0039ed20 size 0xb8; dropping the two-word gcc header, PS2 slot 0 is '
                       '~cTerrain2, slot 1 cObject::StoreSubFrameState, slot 4 cTerrain2::InitialiseObject '
                       'and slot 7 cTerrain2::ShutDownObject. On the PC side those four land on '
                       '0x0044b190 (the cTerrain2 scalar deleting destructor, which is what MSVC puts in '
                       'the slot where gcc puts the real dtor), cObject::StoreSubFrameState, '
                       'cTerrain2::InitialiseObject 0x004c84c0 and cTerrain2::ShutDownObject 0x004c8fe0 -- '
                       'all four already rowed, all four at the matching index once the PC table base is '
                       'taken as 0x00536794. Slots 2, 3 and 6 corroborate without being needed: the two '
                       'empty cObject hooks land on the bare-ret hub and the one-argument '
                       'cObject::UpdateObject(float) lands on 0x00403900, the one-argument return-0 stub. '
                       'THE HUB CONFIRMS THE PS2 BODY INDEPENDENTLY OF THE SLOT NUMBER: PS2 '
                       'ReInitialisable is literally jr ra + li v0,1, a nullary return 1, and the PC hub '
                       '0x00403920 is b8 01 00 00 00 c3, a nullary return 1. Same semantics, same arity. '
                       'RECORDED AS A FOLD, NOT A RENAME -- 0x00403920 is a shared ICF hub already '
                       'carrying other oracle names, and no ledger row is being given this name'),

    # t771 -- the last three cRegister*::GetVersionNum folds, closing the family. Method, and the
    # reason these are safe to record in one batch: the PC cClassRegistration vtable was rebuilt
    # empirically from ALL 76 registration constructors found by the t767 name-string idiom (base
    # ctor 0x004bd200). It is FOUR words -- +0x00 GetName (0x0040ec90, byte-identical across all 76),
    # +0x04 MakeGameObj (74 distinct), +0x08 GetVersionNum, +0x0c ConvertInitDataToNewFormat
    # (0x0040eca0 default in 65). GetVersionNum is folded BY RETURN VALUE onto four hubs:
    # 0x00403910 = 0 (71 classes), 0x00403920 = 1, 0x0049a730 = 2, 0x004ba110 = 3.
    # EACH ENTRY BELOW IS VERIFIED ON BOTH SIDES, not inferred from the PC alone: the 8-byte PS2 stub
    # was decoded out of SLES_504.43 and must return the SAME constant as the PC hub. All three agree,
    # and the two already-recorded entries (cRegisterSea = 2, cRegisterAISupervisor = 3) reproduce as
    # controls under the same probe. RECORDED AS FOLDS, NOT RENAMES -- every hub is a shared ICF body
    # already rowed under another oracle name, so no ledger row is created for any of these.
    'cRegisterCheckPointSupervisor::GetVersionNum()':
        ('0x004ba110', 'CheckPoint.cpp, PS2 0x00265D20 size 8 = jr ra + addiu v0,zero,3 = CONST '
                       'RETURN 3; folded onto the PC return-3 hub b8 03 00 00 00 c3, which is rowed '
                       'as cCamera::GetCameraMode(). SLOT: cRegisterCheckPointSupervisor::__vt '
                       '0x00536228 (named by its rowed constructor 0x004bcc20) word 2 holds '
                       '0x004ba110, with its rowed MakeGameObj 0x004bcc40 in word 1 as the anchor'),
    'cRegisterWaterSheet::GetVersionNum()':
        ('0x0049a730', 'Water.cpp, PS2 0x002C94E0 size 8 = jr ra + addiu v0,zero,2 = CONST RETURN 2; '
                       'folded onto the PC return-2 hub b8 02 00 00 00 c3, rowed as '
                       'cApplication::GetInputPhysicsTicks() const -- the SAME hub cRegisterSea uses, '
                       'which is the control for this entry. SLOT: cRegisterWaterSheet::__vt '
                       '0x00537148 (named by its rowed constructor 0x004f8270) word 2, with its '
                       'rowed MakeGameObj 0x004f8290 in word 1 as the anchor'),
    # t783 -- the LAST SEVEN folds of the t781 wide sweep, which drains it (AGREE 0 afterwards).
    # Same method as t782: PS2 address re-read from LR2.MAP for that class, unique __vt index, origin
    # earned on >= 2 rowed anchors OF THAT CLASS with spread >= 8, every anchor slot verified,
    # padding-validated extent, arity == declared parameter count.
    # UNLIKE t782 this batch has only ONE kind of fold justification -- every body is already rowed
    # under a different class's name -- so its self-control is stated differently: seven targets
    # resolve to SEVEN DISTINCT bodies rowed under SIX DIFFERENT class names across two arities, and
    # a systematic slot-origin error would have to hit that many separate correct bodies by chance.
    #
    # THE LAST TWO WERE HELD BACK AT t782 AND ARE RESOLVED HERE. cLegoBergRacer::GetPosition and
    # ::GetOrientation are both 7 bytes and ret 0, so size, arity, ratio and neighbourhood are all
    # blind, and the names lining up with cLegoRacer::GetPosition/GetOrientation is NOT evidence --
    # t780 showed two symmetric members can swap with nothing measurable changing. Two independent
    # structural checks settle it and agree:
    #  (1) MEMBER OFFSET, and it is IDENTICAL ACROSS PLATFORMS: the PC body 0x00445f10 is
    #      8d 81 4c 01 00 00 c3 = lea eax,[ecx+0x14c], and the PS2 GetPosition body loads +0x14c;
    #      0x00445f20 is lea eax,[ecx+0x158] and the PS2 GetOrientation body loads +0x158.
    #  (2) BASE-CLASS SLOT: cLegoRacer's OWN vtable origin, earned independently from 7/7 anchors
    #      with spread 18, holds 0x00445f10 at slot 23 and 0x00445f20 at slot 24 -- exactly what
    #      cLegoBergRacer's slots hold, i.e. Berg inherits these and does not override them.
    'cBergAIObject::InitialiseObject()':
        ('0x00459950', 'Berg AI.cpp, PS2 0x0035DF80. __vt index 6; origin from 5/5 anchors, spread '
                       '18. Body 0x49 bytes, nullary. ALREADY ROWED as '
                       'cMechAIObject::InitialiseObject()'),
    'cNetworkControl::InitialiseObject()':
        ('0x0043a3c0', 'Network Control.cpp, PS2 0x00303BE0. __vt index 6; origin from 3/3 anchors, '
                       'spread 20. Body 0x41 bytes, nullary. ALREADY ROWED as '
                       'cFoyerManager::InitialiseObject()'),
    'cNetworkControl::ShutDownObject()':
        ('0x004ba270', 'Network Control.cpp, PS2 0x00303BD0. __vt index 9; origin from 3/3 anchors, '
                       'spread 20. Body 0xff bytes, nullary. ALREADY ROWED as '
                       'cSpinner::ShutDownObject()'),
    'cWorldSnowManager::UpdateObject(float)':
        ('0x0046d6f0', 'Snow.cpp, PS2 0x0026CE40. __vt index 8; origin from 3/3 anchors, spread 8. '
                       'Body 0x32 bytes, ret 4 = one dword matching the single float parameter. '
                       'ALREADY ROWED as cWorldRainManager::UpdateObject(float) -- rain and snow '
                       'share an identical per-frame update'),
    'cSpotLight::~cSpotLight()':
        ('0x0042a330', 'Lego Normal Racer.cpp, PS2 0x0032BBE0. __vt index 2; origin from 2/2 '
                       'anchors, spread 16. Body 0x4d bytes, nullary. ALREADY ROWED as '
                       'cWorld::~cWorld() -- two unrelated destructors that compiled identically, '
                       'which is what ICF folds on'),
    'cLegoBergRacer::GetPosition()':
        ('0x00445f10', 'Lego Berg Racer.cpp, PS2 0x00361030. __vt index 23; origin from 6/6 anchors, '
                       'spread 28. Body 8d 81 4c 01 00 00 c3 = lea eax,[ecx+0x14c] / ret, and the '
                       'PS2 body loads THE SAME member offset +0x14c. ALREADY ROWED as '
                       'cLegoRacer::GetPosition(), and cLegoRacer OWN vtable slot 23 holds this same '
                       'body, so Berg inherits rather than overrides. See the t783 note above -- the '
                       'name agreement with its sibling accessor was NOT what settled this'),
    'cLegoBergRacer::GetOrientation()':
        ('0x00445f20', 'Lego Berg Racer.cpp, PS2 0x003607D0. __vt index 24; origin from 6/6 anchors, '
                       'spread 28. Body 8d 81 58 01 00 00 c3 = lea eax,[ecx+0x158] / ret, and the '
                       'PS2 body loads THE SAME member offset +0x158 -- a DIFFERENT member from '
                       'GetPosition on both platforms, which is what distinguishes this pair. '
                       'ALREADY ROWED as cLegoRacer::GetOrientation(), and cLegoRacer OWN vtable '
                       'slot 24 holds this same body'),

    # t782 -- EIGHT folds from the wide earned-slot sweep (t781), the racer-override group.
    # METHOD, identical for all eight: PS2 address re-read from LR2.MAP for THAT class; unique PS2
    # __vt index; PC slot origin earned from >= 2 rowed methods OF THAT SAME CLASS with an anchor
    # SPREAD of 28 slots (so an off-by-one origin is impossible), every anchor slot verified to hold
    # its rowed PC body; extent padding-validated; terminator arity equal to the declared parameter
    # list.
    # TWO DIFFERENT FOLD JUSTIFICATIONS IN ONE BATCH, which is what makes it self-checking:
    #  (a) FIVE targets land on UNROWED hubs that carry SEVERAL oracle names -- 0x00446630 takes all
    #      three racers SetIgnorePlayerInputs, 0x00446640 takes two SetPosition -- so those hubs stay
    #      unrowed and every name on them is a fold (the t778 rule: count names per body IMAGE-WIDE,
    #      never within one class, which is exactly the error the t781 sweep made on its first cut);
    #  (b) THREE land on bodies ALREADY ROWED under a different class's name.
    # NOT recorded here: cLegoBergRacer::GetPosition/GetOrientation, a near-identical pair (both 0x7,
    # ret 0) whose pairing must be settled by the t780 forwarder check, not by name agreement.
    'cLegoBergRacer::SetIgnorePlayerInputs(int)':
        ('0x00446630', 'Lego Berg Racer.cpp, PS2 0x00360AC0. __vt index 33; origin from 6/6 anchors, '
                       'spread 28. Body 0xd bytes, ret 4 = one dword, matching the single int '
                       'parameter. THE HUB IS UNROWED BUT TAKES THREE ORACLE NAMES -- all three '
                       'racers SetIgnorePlayerInputs -- so it stays unrowed and all three are folds'),
    'cLegoMechRacer::SetIgnorePlayerInputs(int)':
        ('0x00446630', 'Lego Mech Racer.cpp, PS2 0x00330610. __vt index 33; origin from 6/6 anchors, '
                       'spread 28. Second of the three names on this hub'),
    'cLegoNormalRacer::SetIgnorePlayerInputs(int)':
        ('0x00446630', 'Lego Normal Racer.cpp, PS2 0x0032C4E0. __vt index 33; origin from 12/12 '
                       'anchors, spread 28. Third of the three names on this hub'),
    'cLegoBergRacer::SetPosition(const Vector&,int)':
        ('0x00446640', 'Lego Berg Racer.cpp, PS2 0x00360AE0. __vt index 25; origin from 6/6 anchors, '
                       'spread 28. Body 0x6e bytes, ret 8 = two dwords, matching (const Vector&, '
                       'int). The hub is UNROWED but takes TWO oracle names -- both racers '
                       'SetPosition -- so it stays unrowed and both are folds'),
    'cLegoMechRacer::SetPosition(const Vector&,int)':
        ('0x00446640', 'Lego Mech Racer.cpp, PS2 0x00330630. __vt index 25; origin from 6/6 anchors, '
                       'spread 28. The other name on this two-name hub'),
    'cLegoBergRacer::GetObjectSize()':
        ('0x00445f30', 'Lego Berg Racer.cpp, PS2 0x00361000. __vt index 22; origin from 6/6 anchors, '
                       'spread 28. Body 6 bytes, nullary, ALREADY ROWED as '
                       'cLegoMechRacer::GetObjectSize() -- the two racers allocate the same size, so '
                       'the constant-returning getters fold together'),
    'cLegoNormalRacer::GetObjectSize()':
        ('0x004472f0', 'Lego Normal Racer.cpp, PS2 0x0032CDE0. __vt index 22; origin from 12/12 '
                       'anchors, spread 28. Body 6 bytes, nullary, ALREADY ROWED as '
                       'cHUD::GetObjectSize() -- a different class that happens to return the same '
                       'constant, which is what ICF folds on'),
    'cLegoMechRacer::SetOrientation(const Quaternion&,int)':
        ('0x0043e710', 'Lego Mech Racer.cpp, PS2 0x003306E0. __vt index 26; origin from 6/6 anchors, '
                       'spread 28. Body 0x5e bytes, ret 8 = two dwords, matching (const Quaternion&, '
                       'int). ALREADY ROWED as cLegoBergRacer::SetOrientation(const Quaternion&,int)'),

    # t779 -- the LAST SIX AGREE candidates from the t775 8/0xc stub sweep. With these recorded the
    # sweep drops to 0 AGREE and the vein is worked out: what remains is 198 NO-ANCHORS (classes with
    # fewer than two rowed methods in their own PS2 vtable), 28 MISMATCH, 14 TIE-DISAGREE and 5
    # NOT-IN-VT -- all refusals, none of them actionable by this method.
    # Same discipline as t778 (unique __vt index, origin earned on >= 2 rowed anchors of the class,
    # tie-robustness, PS2 stub decoded from SLES_504.43, arity equal to the declared parameter list).
    # BATCH SELF-CONTROL: FOUR distinct hubs with four shapes -- bare ret, one-dword return 0,
    # nullary return 0, and a return-2 body -- so a wrong slot offset could not have produced this.
    # All four hubs are shared or already rowed, so all six are FOLDS.
    'cTexture::Update()':
        ('0x004038d0', 'Textures.cpp, PS2 0x00210B30 size 8 = jr ra + nop, a do-nothing void '
                       'override. __vt index 4; PC origin from 2/2 rowed anchors, unique. Folded '
                       'onto the shared no-arg void stub 0x004038d0 (bare ret), nullary on both '
                       'sides. Shared with cShockwaveRing::Render and both racers RepairRacer'),
    'cShockwaveRing::Render()':
        ('0x004038d0', 'Weapon Shockwave.cpp, PS2 0x002E7850 size 8 = jr ra + nop. __vt index 4; PC '
                       'origin from 3/3 rowed anchors, unique. The same bare-ret hub as '
                       'cTexture::Update above; nullary on both sides'),
    'cLegoWeapon::GetWeaponTarget(cLegoRacer*&)':
        ('0x00403900', 'Weapon Nemesis.cpp, PS2 0x002E0760 size 8 = CONST RETURN 0 -- an accessor '
                       'that always answers null. __vt index 49; PC origin from 3 of 5 rowed '
                       'anchors, unique. Hub 33 c0 c2 04 00 = xor eax,eax / ret 4, whose one dword '
                       'matches the single reference parameter. That hub is unrowed but carries SIX '
                       'oracle names image-wide (see the t778 note), so it stays unrowed'),
    'cWeaponSlizer::ReInitialisable()':
        ('0x00403910', 'Weapon Slizer.cpp, PS2 0x002FDB10 size 8 = CONST RETURN 0. __vt index 7 -- '
                       'the same index as every other ReInitialisable in this table. PC origin from '
                       '6 of 13 rowed anchors, unique. Hub 33 c0 c3, rowed as cTexture::IsAnimated()'),
    'cWheel::CanBePutToSleep()':
        ('0x00403910', 'Wheel.cpp, PS2 0x00222DB0 size 8 = CONST RETURN 0 -- a nullary predicate '
                       'answering false, i.e. this wheel never sleeps. __vt index 49; PC origin from '
                       '3 of 9 rowed anchors, unique. Same return-zero hub'),
    'cSkeleton::GetCameraMode()':
        ('0x004c8150', 'skeleton.cpp, PS2 0x002209B0 size 8 = CONST RETURN 2. __vt index 18; PC '
                       'origin from 5 of 6 rowed anchors, unique. Folded onto 0x004c8150, which is '
                       'ALREADY ROWED as cCar::GetCameraMode() and is a nullary return-2 body -- so '
                       'the two names agree in value as well as shape, and this is a fold rather '
                       'than a row because that body already carries another oracle name'),

    # t778 -- eight more folds from the t775 sweep, each re-derived independently by verify778.py:
    # PS2 __vt index unique, PC slot origin earned from >= 2 rowed anchors OF THAT CLASS (one free
    # parameter), tie-robustness where the origin ties, PS2 stub decoded from SLES_504.43, and the
    # PC stub's arity equal to the declared parameter count.
    # BATCH SELF-CONTROL: these eight span THREE different hubs with three different arities --
    # 0x00403910 (nullary return 0), 0x00403900 (one dword, return 0) and 0x00403930 (one dword,
    # void). A wrong slot offset would have collapsed them onto one hub instead of splitting 6/1/1.
    # FOLD-vs-ROW: 0x00403910 and 0x00403930 are already rowed; 0x00403900 is unrowed but carries SIX
    # oracle names image-wide (cAtomPhysics::IsMobile and cLegoWeapon::GetWeaponTarget here, plus
    # cObject::UpdateObject, cAtomPhysics::PreventCollisionImpulse,
    # cKillSphereSupervisor::UpdateObject and cBonusAIObject::UpdateObject already recorded), so it
    # stays unrowed. All eight are folds.
    'cCinematicCamera::ReInitialisable()':
        ('0x00403910', 'CinematicCamera.cpp, PS2 0x0027C3E0 size 8 = CONST RETURN 0. __vt index 7; '
                       'PC origin from 3/3 rowed anchors, unique. Hub 33 c0 c3, rowed as '
                       'cTexture::IsAnimated()'),
    'cCinematicDirector::ReInitialisable()':
        ('0x00403910', 'CinematicDirector.cpp, PS2 0x00279D70 size 8 = CONST RETURN 0. __vt index 7; '
                       'PC origin from 4/4 rowed anchors, unique'),
    'cNetworkControl::ReInitialisable()':
        ('0x00403910', 'Network Control.cpp, PS2 0x00305DE0 size 8 = CONST RETURN 0. __vt index 7; '
                       'PC origin from 3/3 rowed anchors, unique'),
    'cWorldRainManager::ReInitialisable()':
        ('0x00403910', 'Rain.cpp, PS2 0x002F4000 size 8 = CONST RETURN 0. __vt index 7; PC origin '
                       'from 3/3 rowed anchors, unique'),
    'cWorldSnowManager::ReInitialisable()':
        ('0x00403910', 'Snow.cpp, PS2 0x0026D010 size 8 = CONST RETURN 0. __vt index 7; PC origin '
                       'from 3/3 rowed anchors, unique'),
    'cAtomPhysics::GetpParentPhysics()':
        ('0x00403910', 'Base Force Objects.cpp, PS2 0x002129B0 size 8 = CONST RETURN 0 -- an '
                       'accessor that always answers null. __vt index 12; PC origin from 3/3 rowed '
                       'anchors, TIED 9 ways because cAtomPhysics is a base class whose slots recur '
                       'in derived tables, and ALL NINE tied origins give this same body, so the tie '
                       'is harmless'),
    'cAtomPhysics::IsMobile(int) const':
        ('0x00403900', 'Base Force Objects.cpp, PS2 0x002124B0 size 8 = CONST RETURN 0. __vt index '
                       '2; PC origin from 3/3 rowed anchors, tied 9 ways and all nine agree. Hub '
                       '33 c0 c2 04 00 = xor eax,eax / ret 4, whose one dword matches the single int '
                       'parameter. That hub is UNROWED but carries SIX oracle names image-wide, so '
                       'it stays unrowed and this is a fold'),
    'cBonusGameManager::StaticCollision(float)':
        ('0x00403930', 'Lego Car.cpp, PS2 0x00287400 size 8 = jr ra + nop, a do-nothing void '
                       'override. __vt index 30; PC origin from 17 of 18 rowed anchors of this '
                       'class, unique. Hub c2 04 00 = one-dword void, matching the single float '
                       'parameter; already rowed as the shared ONE-arg void stub'),

    # t777 -- the cLegoMechRacer half of the racer-override cluster, the twins of the five t776 Berg
    # folds: same five hubs, same five PS2 __vt indices (27, 28, 29, 31, 32), same 8-byte
    # jr ra + nop do-nothing shape, PC slot origin solved from 5 of 5 rowed anchors of THIS class and
    # resolving uniquely. All five hubs are shared or already rowed, so all five are FOLDS.
    # Every PS2 address below was re-read out of LR2.MAP for THIS class rather than carried over from
    # the Berg twins -- at t776 five Berg addresses were written from memory and all five were wrong,
    # so the numbers in these strings are checked against the oracle, not inferred from a sibling.
    'cLegoMechRacer::HitThePits(float)':
        ('0x00403930', 'Lego Mech Racer.cpp, PS2 0x003317D0 size 8 = jr ra + nop, a do-nothing void '
                       'override. Folded onto the shared ONE-ARG void stub 0x00403930 (c2 04 00), '
                       'whose ret 4 matches the single float parameter. __vt index 28. Shared with '
                       'cLegoBergRacer::HitThePits and cBonusGameManager::StaticCollision'),
    'cLegoMechRacer::KillPlayerMotion()':
        ('0x00479030', 'Lego Mech Racer.cpp, PS2 0x00330600 size 8 = jr ra + nop. Folded onto the '
                       'bare-ret stub 0x00479030, already rowed as cMenuItem::ShutDown(); nullary on '
                       'both sides. __vt index 32. Shared with cLegoBergRacer::KillPlayerMotion'),
    'cLegoMechRacer::RepairRacer()':
        ('0x004038d0', 'Lego Mech Racer.cpp, PS2 0x003317C0 size 8 = jr ra + nop. Folded onto the '
                       'shared no-arg void stub 0x004038d0 (bare ret); nullary on both sides. __vt '
                       'index 27. Shared with cLegoBergRacer::RepairRacer, cTexture::Update and '
                       'cShockwaveRing::Render'),
    'cLegoMechRacer::StopPlayerMoving(int)':
        ('0x004ef550', 'Lego Mech Racer.cpp, PS2 0x003305F0 size 8 = jr ra + nop. Folded onto the '
                       'one-dword void stub 0x004ef550 (c2 04 00), matching the single int '
                       'parameter. __vt index 31. THIS HUB TAKES FOUR ORACLE NAMES -- both racers '
                       'times StopPlayerMoving and TurboBoost -- so it is left UNROWED and all four '
                       'are recorded as folds'),
    'cLegoMechRacer::TurboBoost(float)':
        ('0x004ef550', 'Lego Mech Racer.cpp, PS2 0x00330620 size 8 = jr ra + nop. The same four-way '
                       'hub as StopPlayerMoving above; ret 4 matches the single float parameter. '
                       '__vt index 29'),

    # t776 -- the cLegoBergRacer half of the racer-override cluster: five do-nothing virtual
    # overrides, each an 8-byte PS2 `jr ra` + `nop` folded onto a shared PC stub. Method is the t775
    # one: PS2 __vt index, PC slot origin solved from 5 of 5 rowed anchors OF THIS CLASS (unique, no
    # tie), and the PC stub's arity must match the declared parameter list.
    # WHY THESE FIVE ARE FOLDS AND THE SIXTH IS A ROW: count the oracle names that can reach each PC
    # body. All five hubs below are either shared by several oracle names or already rowed under
    # another name. The sixth, HitRacerWithWeapon, reaches a body (0x004c1d20) that exactly ONE
    # oracle name can occupy -- cLegoMechRacer's namesake is a real 0x14 body and cLegoNormalRacer's
    # is 0x438 and already rowed -- so it was banked as a LEDGER ROW at t776 instead.
    # The cLegoMechRacer half (5 more, same hubs, same slots) is verified and queued.
    'cLegoBergRacer::HitThePits(float)':
        ('0x00403930', 'Lego Berg Racer.cpp, PS2 0x00361020 size 8 = jr ra + nop, a do-nothing void '
                       'override. Folded onto the shared ONE-ARG void stub 0x00403930 (c2 04 00), '
                       'whose ret 4 matches the single float parameter. __vt index 28. Shared with '
                       'cLegoMechRacer::HitThePits and cBonusGameManager::StaticCollision'),
    'cLegoBergRacer::KillPlayerMotion()':
        ('0x00479030', 'Lego Berg Racer.cpp, PS2 0x00360AB0 size 8 = jr ra + nop. Folded onto the '
                       'bare-ret stub 0x00479030, already rowed as cMenuItem::ShutDown(); nullary on '
                       'both sides. __vt index 32. Shared with cLegoMechRacer::KillPlayerMotion'),
    'cLegoBergRacer::RepairRacer()':
        ('0x004038d0', 'Lego Berg Racer.cpp, PS2 0x00361010 size 8 = jr ra + nop. Folded onto the '
                       'shared no-arg void stub 0x004038d0 (bare ret); nullary on both sides. __vt '
                       'index 27. Shared with cLegoMechRacer::RepairRacer, cTexture::Update and '
                       'cShockwaveRing::Render'),
    'cLegoBergRacer::StopPlayerMoving(int)':
        ('0x004ef550', 'Lego Berg Racer.cpp, PS2 0x00360AA0 size 8 = jr ra + nop. Folded onto the '
                       'one-dword void stub 0x004ef550 (c2 04 00), matching the single int '
                       'parameter. __vt index 31. THIS HUB TAKES FOUR ORACLE NAMES -- both racers '
                       'times StopPlayerMoving and TurboBoost, which share a signature shape -- so '
                       'it is left UNROWED and all four are recorded as folds'),
    'cLegoBergRacer::TurboBoost(float)':
        ('0x004ef550', 'Lego Berg Racer.cpp, PS2 0x00360AD0 size 8 = jr ra + nop. The same four-way '
                       'hub as StopPlayerMoving above; ret 4 matches the single float parameter. '
                       '__vt index 29'),

    # t775 -- EIGHT ReInitialisable() folds in one batch, from the generalised slot-earner.
    # METHOD (identical for all eight, so it is stated once here rather than repeated):
    #  (1) the class's PS2 __vt gives the target's index -- exactly one occurrence in every case, and
    #      it is index 7 for all eight, which is itself a consistency check across eight tables;
    #  (2) the PC slot ORIGIN is solved from >= 2 rowed methods OF THAT SAME CLASS appearing in
    #      .rdata (one free parameter, slot = origin + 4*index) -- no delta is borrowed from another
    #      class, and every one of the eight resolved to a UNIQUE origin (no ties to disambiguate);
    #  (3) the 8-byte PS2 stub is decoded out of SLES_504.43 and must return the SAME constant as the
    #      PC body -- all eight agree;
    #  (4) every hub is already rowed under another oracle name, so each of these is a FOLD, not a
    #      row, and no ledger row is created for any of them.
    # THE BATCH CARRIES ITS OWN CONTROL: cCheckPoint lands on the return-ONE hub while the other
    # seven land on return-ZERO. If the slot were being read at a wrong offset, all eight would agree
    # with each other instead of splitting 7/1. The method was separately validated by re-deriving
    # the two already-settled folds (cWaterSheet::ReInitialisable, cObject::UpdatePhysics).
    'cCheckPointSupervisor::ReInitialisable()':
        ('0x00403910', 'CheckPoint.cpp, PS2 0x00265B30 size 8 = CONST RETURN 0. PS2 __vt index 7; PC '
                       'origin from 5/5 rowed anchors of this class, unique. Hub 33 c0 c3, rowed as '
                       'cTexture::IsAnimated(). See the t775 method note above'),
    'cCheckPoint::ReInitialisable()':
        ('0x00403920', 'CheckPoint.cpp, PS2 0x00265BC0 size 8 = CONST RETURN 1 -- the ODD ONE OUT of '
                       'the t775 batch and its control: this slot holds the return-ONE hub '
                       'b8 01 00 00 00 c3 (rowed as cMultiFrameTexture::IsAnimated()) while the '
                       'other seven hold return-zero, so the slot demonstrably discriminates. PS2 '
                       '__vt index 7; PC origin from 2/3 rowed anchors, unique'),
    'cSecondaryManager::ReInitialisable()':
        ('0x00403910', 'Secondaries.cpp, PS2 0x002A7A80 size 8 = CONST RETURN 0. PS2 __vt index 7; '
                       'PC origin from 5/5 rowed anchors, unique. See the t775 method note above'),
    'cTextBox::ReInitialisable()':
        ('0x00403910', 'Text Box.cpp, PS2 0x00340CF0 size 8 = CONST RETURN 0. PS2 __vt index 7; PC '
                       'origin from 5/5 rowed anchors, unique. See the t775 method note above'),
    'cWaterCourse::ReInitialisable()':
        ('0x00403910', 'Water Courses.cpp, PS2 0x003475B0 size 8 = CONST RETURN 0. PS2 __vt index 7; '
                       'PC origin from 5/5 rowed anchors, unique. See the t775 method note above'),
    'cSteamPoint::ReInitialisable()':
        ('0x00403910', 'Waterfalls.cpp, PS2 0x003294B0 size 8 = CONST RETURN 0. PS2 __vt index 7; PC '
                       'origin from 5/5 rowed anchors, unique. See the t775 method note above'),
    'cWaterFall::ReInitialisable()':
        ('0x00403910', 'Waterfalls.cpp, PS2 0x00329520 size 8 = CONST RETURN 0. PS2 __vt index 7; PC '
                       'origin from 5/5 rowed anchors, unique. See the t775 method note above'),
    'cWeaponOilslick::ReInitialisable()':
        ('0x00403910', 'Weapon Oilslick.cpp, PS2 0x00361B90 size 8 = CONST RETURN 0. PS2 __vt index '
                       '7; PC origin from 4/5 rowed anchors, unique. See the t775 method note above'),

    # t774 -- a BASE-CLASS slot, where the vtable origin is genuinely ambiguous and it does not
    # matter. A base class's method addresses recur at the same relative offsets inside every derived
    # vtable that does not override them, so cObject's six rowed anchors score 6/6 on TWELVE tied
    # origins and cannot pick out cObject's own table. Rather than guess one, the target slot was read
    # under ALL TWELVE: every one holds 0x00403910. The identification therefore does not depend on
    # resolving the tie, which is what makes this recordable. (cForceContact::GetSpecialType(), the
    # other candidate in this compiland, was REFUSED the same tick: its 6-word PS2 vtable contains
    # ZERO rowed methods of its own class, so there are no anchors to earn an origin from at all.)
    'cObject::UpdatePhysics()':
        ('0x00403910', 'Force Objects.cpp, PS2 0x00213BD0 size 8 = jr ra + a return-zero delay slot. '
                       'Folded onto the shared nullary return-zero hub 0x00403910, body 33 c0 c3, '
                       'rowed as cTexture::IsAnimated(). SLOT: cObject::__vt PS2 0x0039AD90 (22 '
                       'words) has UpdatePhysics at index 10; the PC slot origin was solved from the '
                       'six rowed cObject methods that appear in that table, which agree 6/6 but tie '
                       'across 12 candidate origins because cObject is a base class. ALL TWELVE give '
                       'the same body at index 10, so the tie is harmless. Both sides return zero '
                       'and both are nullary. RECORDED AS A FOLD, NOT A RENAME -- 0x00403910 is a '
                       'shared ICF hub already carrying other oracle names'),

    # t772 -- the ONLY two eight-byte MakeGameObj symbols in the whole oracle, and they share ONE PC
    # body, so this is an ICF fold and neither name may be put on a ledger row. The sibling case in
    # the same compiland went the OTHER way and IS a row: cClassRegistration::ConvertInitDataToNewFormat
    # is the ONLY eight-byte Convert symbol image-wide, one name meeting one body, banked at
    # 0x0040eca0. Same tick, same TU, same stub shape -- the COUNT OF ORACLE NAMES PER BODY is what
    # separates a fold from a row.
    'cRegisterForceUniJoint::MakeGameObj(int,void*)':
        ('0x004038f0', 'Force Objects.cpp, PS2 0x00213BE0 size 8 = jr ra + a return-zero delay slot, '
                       'i.e. a factory that makes nothing. Folded onto the PC two-dword return-zero '
                       'stub 0x004038f0, body 33 c0 c2 08 00 = xor eax,eax / ret 8, whose arity '
                       'matches (int, void*) exactly. SLOT: cRegisterForceUniJoint::__vt 0x00537218 '
                       '(named by its constructor 0x004fc010, which pushes the class-name string '
                       'cForceUniJoint) holds 0x004038f0 in word 1, the MakeGameObj word of the '
                       'four-word registration vtable established over all 76 registration '
                       'constructors. 0x004038f0 is word 1 in EXACTLY TWO of those 76 -- this class '
                       'and cRegisterForceSpring -- which are also the only two eight-byte '
                       'MakeGameObj symbols in the oracle. TWO NAMES, ONE BODY: recorded as a FOLD, '
                       'and the hub is left unrowed because no single oracle name owns it'),
    'cRegisterForceSpring::MakeGameObj(int,void*)':
        ('0x004038f0', 'Force Objects.cpp, PS2 0x00213C00 size 8 = jr ra + a return-zero delay slot. '
                       'The other half of the same two-name fold. SLOT: cRegisterForceSpring::__vt '
                       '0x00537208 (constructor 0x004fbfe0, class-name string cForceSpring) holds '
                       '0x004038f0 in word 1. See the cRegisterForceUniJoint entry above for the '
                       'full argument -- the two stand or fall together'),

    # t771b -- CLOSES Water.cpp. Same fold shape, but the SLOT was not known in advance, so the
    # PS2-index -> PC-slot mapping was VERIFIED before it was used rather than borrowed from another
    # class: six rowed cWaterSheet methods (~cWaterSheet, InitialiseObject, UpdateObject(float),
    # ShutDownObject, Render, RenderDirectly) all land at PS2 index minus 2, unanimously. PS2
    # cWaterSheet::__vt is 0x0039D200 (22 words); the PC vtable 0x005370f4 was read from the vptr
    # store inside the cWaterSheet constructor 0x004f6f70, which the rowed
    # cRegisterWaterSheet::MakeGameObj 0x004f8290 delegates to (that factory stores no vptr itself).
    'cWaterSheet::ReInitialisable()':
        ('0x00403910', 'Water.cpp, PS2 0x002C9490 size 8 = 08 00 e0 03 / 28 16 00 70 = jr ra + '
                       'paddub v0,zero,zero = CONST RETURN 0 (the same PS2 MMI return-zero idiom '
                       'recorded in the t437 entry above); folded onto the PC return-0 hub '
                       '0x00403910, body 33 c0 c3, rowed as cTexture::IsAnimated(). SLOT: PS2 '
                       'cWaterSheet::__vt 0x0039D200 index 7 is ReInitialisable, and index minus 2 '
                       'is the mapping confirmed on SIX rowed methods of this same pair of tables, '
                       'so PC vtable 0x005370f4 slot 5 = 0x00403910. Both sides return 0, and the '
                       'arity matches -- a nullary predicate declining re-initialisation. RECORDED '
                       'AS A FOLD, NOT A RENAME: the hub is a shared ICF body already carrying other '
                       'oracle names, and no ledger row is given this name'),

    'cRegisterSkeleton::GetVersionNum()':
        ('0x00403920', 'skeleton.cpp, PS2 0x00220B70 size 8 = jr ra + addiu v0,zero,1 = CONST '
                       'RETURN 1; folded onto the PC return-1 hub b8 01 00 00 00 c3, rowed as '
                       'cMultiFrameTexture::IsAnimated(). This is the ONLY registration class in the '
                       'image whose GetVersionNum returns 1. SLOT: cRegisterSkeleton::__vt '
                       '0x005365a4 (named by its rowed constructor 0x004c2d70) word 2, with its '
                       'rowed MakeGameObj 0x004c2d90 in word 1 as the anchor'),
    'sDirectoryName::sDirectoryName()':
        ('0x004a2360', 'File Support Generic.cpp, PS2 0x00201110 size 0x28. ICF-folded onto the '
                       'byte-identical sFileName::sFileName() (PS2 0x00200FE0, same 0x28 size, same '
                       'compiland), which is the rowed body at 0x004a2360 (0x12, byte-DONE). Both ctors '
                       'are memset(this,0,128) via rep stosd and return this, with no class-specific '
                       'constant, so MSVC6 emitted one COMDAT and the linker folded them: exactly one '
                       '0x12 body exists in PC .text. Recorded 2026-10-18 while merging the duplicate '
                       'ledger rows 0x004a2360 and 0x004a2360#sFileName per docs/evidence/_audit/'
                       'dup-addr-adjudication-2026-10-18.md; the surviving row carries this name and its '
                       'retired v1 golden in notes/alias_goldens. No distinct PC body exists to '
                       'reconstruct (coordinator dup-addr merge)'),
}

d = json.loads(open(ST, 'rb').read().decode('latin-1'))['functions']
by_bare = {}
for a, v in d.items():
    nm = (v.get('ps2_name') or '').strip()
    if not nm:
        continue
    bare = nm.split('(')[0].strip()
    # strip a trailing " [note]" the ledger may carry on a thunk/variant spelling.
    # t512 -- \s+ NOT \s*. With \s* this also ate the BRACKETS THAT ARE PART OF THE NAME in
    # 'operator delete[]' / 'operator new[]', collapsing the ARRAY operators onto the SCALAR ones and
    # reporting a false OVERLOAD COLLISION against the correct Memory.cpp rows. An annotation suffix
    # is ALWAYS preceded by a space; an array operator's brackets never are. MEASURED before changing:
    # exactly 2 of 5802 oracle names move (the two array operators, which is the whole point) and 11
    # of 3073 ledger rows move -- all of them rows whose NAME BEGINS with a bracket ('[inferred] ...',
    # '[DirectShow ...]'), which went from bare '' to a long prose bare. Both forms are UNJOINABLE
    # (no oracle name is empty, and none equals that prose), so those 11 are unaffected in practice.
    bare = re.sub(r'\s+\[.*$', '', bare).strip()
    by_bare.setdefault(bare, []).append((a, v))

# t706 -- THE `name`-ONLY BLIND SPOT. t700 established that a claimed-name set must read EVERY
# name-bearing field; this join read ps2_name alone, so a row whose attested oracle name sits in `name`
# with ps2_name ABSENT reads as UNROWED and its symbol is reported as work that does not exist.
#
# MEASURED BEFORE CHANGING ANYTHING (probe706.py, whole oracle, not one TU): exactly 8 of 3428 rows
# carry a `name` and no ps2_name, and exactly ONE of the 5802 oracle .text symbols is claimed by one of
# them -- cSlider::FindMenuItemBounds() PS2 0x002A9020 on row 0x0041a170, whose five sibling
# FindMenuItemBounds overrides all carry ps2_name properly. So this is one row, not an epidemic.
#
# THE OTHER SEVEN ARE THE NEGATIVE CONTROL and they must KEEP reading as unrowed, because `name` is
# also where DELIBERATELY UNATTESTED prose lives: 'shared 4-byte accessor lea eax,[ecx+4]; ret ...',
# 'cMenuBox::Fn418230 (PC-only; PS2 inlines it)', 'Helper_45d480() [NAME UNATTESTED]',
# 'cSkeleton slot-11 virtual [NAME NOT ATTESTED]', and so on. Admitting those would silently mark real
# gaps as claimed -- the exact opposite failure.
#
# THE PREDICATE IS THEREFORE STRICT, NOT `ps2_name or name`: the value must look like a plain C++
# symbol -- Class::Method(args) with no space before the paren, no brackets, no prose. That accepts 1
# of the 8 and rejects 7, which is the split the measurement demands.
#
# ⚠ THE LEDGER ROW IS STILL INCONSISTENT WITH ITS OWN BATCH and that is NOT fixed here: moving an
# attested name into ps2_name would ADD A FIELD to an existing row, which is forbidden. Recorded for a
# tick that is explicitly authorised to normalise it.
# ⚠ NO SPACE IS ALLOWED OUTSIDE THE ARGUMENT LIST. A first form permitted spaces in the method segment
# and ACCEPTED 2 of 8: 'cMenuBox::Fn418230 (PC-only; PS2 inlines it)' passed, because the trailing space
# lived in the method name and the prose parenthetical read as an argument list. Retargeted, not
# loosened -- the split is now the measured 1 accept / 7 reject.
_PLAIN_SYMBOL = re.compile(r'^[A-Za-z_][A-Za-z0-9_]*(::~?[A-Za-z0-9_]+)?\([^()]*\)$')
NAME_FIELD_CLAIMS = {}
for a, v in d.items():
    if (v.get('ps2_name') or '').strip():
        continue
    nm = (v.get('name') or '').strip()
    if not nm or not _PLAIN_SYMBOL.match(nm):
        continue
    NAME_FIELD_CLAIMS[nm] = a
    by_bare.setdefault(nm.split('(')[0].strip(), []).append((a, v))

# t538 -- THE @N@__dt__ ADJUSTOR-THUNK DEMANGLER, and a FULL-NAME index for it to join against.
#
# ⛔ WHY THIS CANNOT USE `by_bare`. LR2.MAP spells an MI adjustor-thunk destructor raw-mangled,
# '@88@__dt__7cCameraFv', while the ledger spells it 'cCamera::~cCamera() [@88@ MI adjustor thunk]'.
# Bare-normalising the ledger form yields 'cCamera::~cCamera' -- which the PLAIN destructor and the
# ??_G ALSO collapse to. Joining there would bind the thunk's oracle entry to whichever of the three
# rows happened to be first. That is exactly why a bare-name ALIAS was never added, and it is why the
# demangler emits the FULL ledger name, suffix included, and matches on FULL names only.
#
# The length prefix makes the parse exact: '7' consumes precisely 'cCamera', leaving 'Fv'. Anything
# that does not fit returns None rather than guessing -- shape B ('cLegoWheel::@88@UpdatePhysics()',
# 38 entries in the map) is DELIBERATELY NOT HANDLED, because its correct ledger form has not been
# established and dropping the @88@ would bind a thunk onto the plain method's row.
# ⭐ @N@ IS A DECIMAL BYTE OFFSET: @88@ = 0x58, @396@ = 0x18c. It is carried into the output, so the
# two cLegoWheel thunks (@88@ and @396@) join to two DIFFERENT rows rather than colliding.
#
# MEASURED at t538 over the whole map: 41 shape-A entries; 17 join to existing ledger rows; 24 do not
# and are GENUINELY UNROWED work, not join failures. ZERO ps2_addr cross-check conflicts -- wherever a
# row also carried the address, it was the same row the name joined to.
by_fullname = {}
for a, v in d.items():
    nm = (v.get('ps2_name') or '').strip()
    if nm:
        by_fullname.setdefault(nm, []).append((a, v))

_DTOR_THUNK = re.compile(r'^@(\d+)@__dt__(\d+)(.+)$')


def demangle_dtor_thunk(sym):
    """'@88@__dt__7cCameraFv' -> 'cCamera::~cCamera() [@88@ MI adjustor thunk]', else None."""
    m = _DTOR_THUNK.match(sym)
    if not m:
        return None
    off, ln, rest = m.group(1), int(m.group(2)), m.group(3)
    if len(rest) < ln:
        return None
    cls, tail = rest[:ln], rest[ln:]
    if tail != 'Fv' or not re.match(r'^[A-Za-z_]\w*$', cls):
        return None
    return '%s::~%s() [@%s@ MI adjustor thunk]' % (cls, cls, off)


# t550 -- SHAPE B, the half t538 deliberately left unhandled. It is safe for exactly the reason t538
# gave for shape A: DO NOT drop the @N@ and join on the bare name (that would bind the thunk onto the
# PLAIN METHOD's row). Emit the FULL annotated ledger name, suffix and all, and join on FULL names.
# MEASURED at t550 over the whole map: 59 shape-B entries -- 14 already join via a RAW-spelled ledger
# row (cWheel::@88@UpdatePhysics()), 13 join ONLY through this normaliser (the ANNOTATED spelling), 7
# are table-covered, and 25 are genuinely bodyless. The 13 were being reported UNROWED although their
# rows existed: a join gap, not missing work.
# BOTH LEDGER SPELLINGS ARE IN LIVE USE AND NEITHER IS WRONG. The ANNOTATED form is CANONICAL FOR NEW
# ROWS because it matches the shape-A convention above; the raw form is left alone where it already
# sits, and this join handles both. Do not introduce a third spelling.
_METH_THUNK = re.compile(r'^([A-Za-z_]\w*)::@(\d+)@(.+)$')


def demangle_method_thunk(sym):
    """'cCamera::@88@UpdatePhysics()' -> 'cCamera::UpdatePhysics() [@88@ MI adjustor thunk]', else None."""
    m = _METH_THUNK.match(sym)
    if not m:
        return None
    cls, off, rest = m.group(1), m.group(2), m.group(3)
    if '@' in rest or '::' in rest or '[' in rest:
        return None
    return '%s::%s [@%s@ MI adjustor thunk]' % (cls, rest, off)


# CONTROLS for the shape-B normaliser (the standing t528 rule).
assert demangle_method_thunk('cCamera::@88@UpdatePhysics()') == \
    'cCamera::UpdatePhysics() [@88@ MI adjustor thunk]'
assert demangle_method_thunk('cBoulderObject::@88@CollisionCallBack(cCollisionInfo*,cPhysicsCollInfo&)') == \
    'cBoulderObject::CollisionCallBack(cCollisionInfo*,cPhysicsCollInfo&) [@88@ MI adjustor thunk]', \
    'the argument list must survive intact'
assert demangle_method_thunk('cLegoWheel::@396@Foo()') == \
    'cLegoWheel::Foo() [@396@ MI adjustor thunk]', 'the @N@ offset must be preserved'
assert demangle_method_thunk('@88@__dt__7cCameraFv') is None, 'shape A must be refused'
assert demangle_method_thunk('cCamera::UpdatePhysics()') is None, 'a plain method must be refused'
assert demangle_method_thunk('cCamera::UpdatePhysics() [@88@ MI adjustor thunk]') is None, \
    'an already-annotated name must be refused'
assert demangle_method_thunk('cA::@88@cB::@88@X()') is None, 'a doubled shape must be refused'
assert demangle_method_thunk('cCamera::@88@UpdatePhysics()').endswith('MI adjustor thunk]'), \
    'the output must carry the disambiguating suffix -- that is what stops it hitting the plain row'


# CONTROLS, inline and mandatory (the standing t528 rule for every new parser).
assert demangle_dtor_thunk('@88@__dt__7cCameraFv') == 'cCamera::~cCamera() [@88@ MI adjustor thunk]'
assert demangle_dtor_thunk('@396@__dt__10cLegoWheelFv') == \
    'cLegoWheel::~cLegoWheel() [@396@ MI adjustor thunk]', 'the @N@ offset must be preserved'
assert demangle_dtor_thunk('cLegoWheel::@88@UpdatePhysics()') is None, 'shape B must be refused'
assert demangle_dtor_thunk('cCamera::~cCamera()') is None, 'a plain dtor must be refused'
assert demangle_dtor_thunk('@88@__ct__7cCameraFv') is None, 'a constructor must be refused'
assert demangle_dtor_thunk('@88@__dt__99cCameraFv') is None, 'a wrong length prefix must be refused'
assert demangle_dtor_thunk('@88@__dt__6cCameraFv') is None, 'a short length prefix must be refused'
assert demangle_dtor_thunk('@88@__dt__7cCameraFi') is None, 'a non-void arg list must be refused'
assert demangle_dtor_thunk('@88@__dt__7cCameraFv').endswith('MI adjustor thunk]'), \
    'the output MUST carry the suffix -- that is what stops it binding to the plain dtor or the ??_G'

txt = open(MAP, 'rb').read().decode('latin-1', 'replace')
ROW = re.compile(r'^\s+([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\w+)\s+(.*?)\t\((.*?)\)\s*$')

for comp in sys.argv[1:]:
    funcs = []
    for ln in txt.splitlines():
        m = ROW.match(ln)
        if not m:
            continue
        addr, size, sect, name, owner = m.groups()
        if owner.strip() != comp or sect != '.text':
            continue
        funcs.append((addr, int(size, 16), name.strip()))
    print('\n===== %s : %d .text entries in the PS2 SIZE TABLE' % (comp, len(funcs)))
    if comp in PS2_ONLY_COMPILANDS:
        print('  ##### PS2-ONLY COMPILAND -- NOT PC WORK. Any unrowed count below is EXCLUDED, not open.')
        print('  ##### %s' % PS2_ONLY_COMPILANDS[comp])
    missing = []
    for addr, size, name in funcs:
        # t538 -- try the adjustor-thunk demangler FIRST, and join on the FULL ledger name. This is
        # deliberately ahead of the bare join: bare-normalising the ledger's thunk spelling collides
        # with the plain destructor and the ??_G, so the bare path could never resolve these safely.
        _dm = demangle_dtor_thunk(name)
        if _dm and _dm in by_fullname:
            print('  THUNK-DEMANGLED %-51s -> %s' % (name[:51], by_fullname[_dm][0][0]))
            continue
        # t550 -- the same treatment for SHAPE B. Tried before the bare join for the same reason, and
        # falling through when it misses, which is what lets the 14 RAW-spelled rows still resolve by
        # bare name.
        _dmb = demangle_method_thunk(name)
        if _dmb and _dmb in by_fullname:
            print('  THUNK-DEMANGLED %-51s -> %s' % (name[:51], by_fullname[_dmb][0][0]))
            continue
        # t512 -- \s+ NOT \s*, matching the ledger-side normaliser above; see the comment there.
        bare = re.sub(r'\s+\[.*$', '', name.split('(')[0].strip())
        bare = ALIASES.get(bare, bare)
        hits = by_bare.get(bare, [])
        # t770: BOTH suppression tables are keyed by name, and 48 of their keys were written WITH the
        # full signature -- deliberately, to pin one overload. Because this lookup only ever tried
        # `bare` (which splits on the paren), every one of those 48 entries was DEAD: the suppression
        # never fired and the symbol kept being reported unrowed. Try the FULL name first, then fall
        # back to bare. Fixing it here rather than by stripping the parens from the keys is the whole
        # point -- `Vector::Vector(const Vector&)` must not suppress the other Vector constructors.
        full = re.sub(r'\s+\[.*$', '', name).strip()
        if not hits and full in KNOWN_NON_WORK:
            hub, why = KNOWN_NON_WORK[full]
            print('  NO-PC-BODY     %-52s -> %s  (%s)' % (name[:52], hub, why))
            continue
        if not hits and full in CODEGEN_FOLDED_THUNK:
            tgt, why = CODEGEN_FOLDED_THUNK[full]
            print('  FOLDED-THUNK   %-52s -> %s  (%s)' % (name[:52], tgt, why))
            continue
        if not hits and bare in KNOWN_NON_WORK:
            hub, why = KNOWN_NON_WORK[bare]
            print('  NO-PC-BODY     %-52s -> %s  (%s)' % (name[:52], hub, why))
            continue
        if not hits and bare in CODEGEN_FOLDED_THUNK:
            tgt, why = CODEGEN_FOLDED_THUNK[bare]
            print('  FOLDED-THUNK   %-52s -> %s  (%s)' % (name[:52], tgt, why))
            continue
        if not hits:
            missing.append((addr, size, name))
            print('  ** UNROWED **  %-52s ps2 %s size 0x%x' % (name[:52], addr, size))
        else:
            # ⚠⚠ t426: this join is on the BARE Class::Method, so OVERLOADS COLLIDE -- ONE rowed
            # overload used to mark EVERY same-named oracle entry "rowed". (Found on
            # `scAABBtree AABBox Intersection.cpp`, which carries THREE scAABBtree::Intersect
            # overloads and was reporting 4 unrowed when the true figure is 7: the t425 row for the
            # RAY overload, PS2 0x370030, lives in a DIFFERENT compiland and was covering all three.)
            # The PS2 ADDRESS is the ground truth. If every hit carries a real hex ps2_addr and none
            # of them is THIS entry's address, the entry is covered by a DIFFERENT function's row.
            # ⚠ When NO hit carries a parseable address the check cannot run and the name match
            # stands, exactly as before -- 402 entries measured in that state at t426, all benign
            # (a missing field, not a collision). ps2_addr is free text in older rows, so PROSE IS
            # NOT AN ADDRESS: parse it or ignore it.
            known = []
            for a, v in hits:
                try:
                    known.append(int((v.get('ps2_addr') or '').strip(), 16))
                except ValueError:
                    pass
            if known and int(addr, 16) not in known:
                # t1051 -- A HOLE THE t426 FIX OPENED. Once the bare name is rowed at a DIFFERENT
                # overload, control reaches here and the two exclusion tables are never consulted,
                # so a correctly-recorded verdict on THIS overload could not dispose of it. Found
                # on Vector::Vector(const Vector&): its sibling Vector::Vector(float,float,float)
                # was rowed at t1049 and the copy ctor became permanently un-excludable.
                # ⚠ ONLY THE FULL SIGNATURE MAY BE CONSULTED HERE. The bare key is known to be
                # ambiguous at this point -- that is the whole reason this branch exists - and
                # honouring it would let one entry silently excuse every overload of the name.
                if full in KNOWN_NON_WORK:
                    hub, why = KNOWN_NON_WORK[full]
                    print('  NO-PC-BODY     %-52s -> %s  (%s)' % (name[:52], hub, why))
                    continue
                if full in CODEGEN_FOLDED_THUNK:
                    tgt, why = CODEGEN_FOLDED_THUNK[full]
                    print('  FOLDED-THUNK   %-52s -> %s  (%s)' % (name[:52], tgt, why))
                    continue
                missing.append((addr, size, name))
                print('  ** UNROWED **  %-52s ps2 %s size 0x%x  [OVERLOAD COLLISION: the bare name '
                      'is rowed, but at %s]'
                      % (name[:52], addr, size,
                         ', '.join('0x%06X' % k for k in sorted(set(known))[:4])))
                continue
            for a, v in hits:
                print('  rowed %s %-13s %-44s' % (a, (v.get('state') or '')[:13],
                                                  (v.get('ps2_name') or '')[:44]))
    tag = ' (PS2-ONLY: EXCLUDED, NOT OPEN PC WORK)' if comp in PS2_ONLY_COMPILANDS else ''
    print('  --- ANSWER KEY: %d unrowed ---%s' % (len(missing), tag))
    for addr, size, name in missing:
        print('     %-52s ps2 %s size 0x%x' % (name, addr, size))
