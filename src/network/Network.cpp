// Network.cpp -- PS2 oracle: Network.cpp (the network MANAGER compiland -- NOT Network Control.cpp,
// whose cNetworkControl lives in src/network/NetworkControl.cpp). Backend: base.
//
// WHICH CLASS. LR2.MAP gives Network.cpp exactly 34 .text symbols and the vtable at 0x00535be8 holds
// exactly 34 consecutive .text entries -- a flush 34-to-34 tiling (t1222). The singleton at 0x00654768
// receives its vptr from `mov dword [0x00654768],0x00535be8` at 0x004b14cd, and every consumer
// dispatches through `mov ecx,[0x00549fbc] / mov eax,[ecx] / call [eax+N]` -- 49 indirect calls that an
// e8 sweep cannot see. src/network/NetworkControl.cpp models that object as the TU-local VIEW
// `cNetManager` (include/NetworkControl.h); the two accessors below are the manager's OWN bodies, so
// this TU is their canonical home and the ledger names them cNetworkManager.
//
// NO VIRTUALS ARE DECLARED HERE ON PURPOSE. Declaring one would make MSVC emit a 34-slot vtable for
// this class inside this obj (with unresolved externals for the 32 entries this TU does not define);
// the table itself is already modelled where it is consumed. The two setters below are plain
// __thiscall bodies and need nothing from the vtable.
//
// Field offsets are MEASURED from the retail bodies, never inferred: +0x2c is the store displacement of
// 0x004b14e0, +0xd8 is the store displacement of 0x004b14f0 AND the load displacement of its getter
// twin 0x004b1500 (`mov eax,[ecx+0xd8] / ret`).
// TU-local VIEW types added 2026-10-18 (queue impl-tier1-network-7rows-218b). Evidence:
// docs/evidence/_audit/network-helper-identification-nethelp1-2026-10-18.md sections 5/6 + a fresh
// Ghidra disassembly of the 7 row bodies. The four callees this TU declares but does NOT define
// (0x004b26f0 / 0x004f3a90 / 0x004f3d00 / 0x004f3d60) have ledger rows (IDENTIFIED, unnamed); their
// names are UNRECOVERABLE (closed map + PS2 jr-ra stubs, packet s3/s4) -- every name below is a
// [local] proposal ONLY, never to be promoted into a ps2_name.
// CORRECTION to packet s6.1, measured at 0x004b1f93/0x004b2352/0x004b23eb/0x004b2405: no add-esp
// follows ANY call through the object at +0x04 -- the callee pops, so the interface virtuals are
// __stdcall (the packet inferred __cdecl from the pushed-object form, which both conventions share).

// [local view] the object at cNetworkManager+0x04; __stdcall virtuals, slot numbers = measured call
// displacements. No instance is ever created here, so MSVC emits no vtable for this view.
struct cNetSessionView {
    virtual void __stdcall pad00();
    virtual void __stdcall pad04();
    virtual void __stdcall pad08();
    virtual int  __stdcall RegisterCallback(int a, void* cb, int c);  // +0x0c: call at 0x004b2405
    virtual void __stdcall pad10();
    virtual void __stdcall CancelEnumeration(int handle, int reason); // +0x14: call at 0x004b1f93
    virtual void __stdcall pad18();
    virtual void __stdcall pad1c();
    virtual void __stdcall pad20();
    virtual void __stdcall pad24();
    virtual void __stdcall pad28();
    virtual void __stdcall pad2c();
    virtual void __stdcall pad30();
    virtual void __stdcall pad34();
    virtual void __stdcall pad38();
    virtual void __stdcall pad3c();
    virtual void __stdcall pad40();
    virtual void __stdcall pad44();
    virtual void __stdcall pad48();
    virtual void __stdcall pad4c();
    virtual void __stdcall pad50();
    virtual void __stdcall pad54();
    virtual void __stdcall pad58();
    virtual void __stdcall pad5c();
    virtual int  __stdcall EndSession(int);                           // +0x60: calls 0x004b2352/0x004b23eb
};

// [local view] player record: table at manager+0x0c, count at manager+0x14, stride 0x250 (measured
// scale in 0x004b26f0, packet s5.1). +0x04 = GameID: both oracle-named getters (0x004b27d0,
// 0x004b27f0) return *(rec+4) from a scan hit (packet s5.1).
struct cNetPlayerRecord {
    int  playerIndex;                  // +0x00 scan key of FUN_004b26f0 ([rec+0] == manager+0x24)
    int  gameId;                       // +0x04 the GameID
    char _mid[0x28 - 0x08];
    int  activeState;                  // +0x28 active/host key (0x004b27f0 inlines a ==1 scan)
    char _tail[0x250 - 0x2c];
};

// [local view] sent-message status table embedded at manager+0xc0 (packet s6): +0x00 hand-rolled
// test-and-set guard (s6.2), +0x04 items, +0x08 capacity, +0x0c used; 16 B records, u16 id at +0,
// u32 status at +8. Both helpers have ledger rows (IDENTIFIED, names unrecoverable).
struct cNetMsgStatusTable {
    int guard;
    int items;
    int capacity;
    int used;
    unsigned int GetStatus(unsigned short msgId);  // [local] FUN_004f3d00
    void FreeEntry(unsigned short msgId);          // [local] FUN_004f3d60
};

// [local view] pending-message table embedded at manager+0x70 (packet s6): +0x00 guard (same
// idiom), +0x08 record base (stride 12 B), +0x0c count.
struct cNetPendingTable {
    int   guard;
    int   pad04;
    void* base;
    int   count;
    void ReleasePendingMessage(unsigned short msgId, int flag); // [local] FUN_004f3a90, 2nd arg unread (s5.4)
};

// Field offsets beyond +0x2c/+0xd8 are cited inline; all measured from the 2026-10-18 row bodies.
struct cNetworkManager {
    void* vptr;                                     // +0x00 the 34-slot table at 0x00535be8 (t1222)
    cNetSessionView* netIface;                      // +0x04  pushed as arg0 by every virtual call
    int   pad08;                                    // +0x08
    cNetPlayerRecord* playerTable;                  // +0x0c  packet s5.1
    int   pad10;                                    // +0x10
    int   playerCount;                              // +0x14  packet s5.1
    int   pad18[2];                                 // +0x18..+0x1f
    int   sessionState20;                           // +0x20 cleared by CloseSession store at 0x004b2348
    int   localPlayerIndex;                         // +0x24  packet s5.1
    int   pad28;                                    // +0x28
    void (*deadPlayerCallback)(int, unsigned int);   // +0x2c  the cNetworkControl dead-player hook
    int   pad30[6];                                 // +0x30..+0x47
    int   enumHandle48;                             // +0x48 enumeration handle, cleared at 0x004b1f96
    int   pad4c[9];                                 // +0x4c..+0x6f
    cNetPendingTable pendingTable;                  // +0x70
    int   pad80[16];                                // +0x80..+0xbf
    cNetMsgStatusTable msgTable;                    // +0xc0
    int   padd0[2];                                 // +0xd0..+0xd7
    int   serverIsReady;                            // +0xd8  set by StartServer, cleared by StopServer
    int   bcDataDC;                                 // +0xdc  store displacement of 0x004b153e
    int   padE0[2];                                 // +0xe0..+0xe7
    int   bcFlagE8;                                 // +0xe8  zeroed at 0x004b1534; TODO name/semantics

    void SetDeadPlayerCallback(void (*cb)(int, unsigned int));  // 0x004b14e0
    void ServerIsReady(int ready);                              // 0x004b14f0
    int  IsServerReady();                                   // 0x004b1500
    int  GetConnectionStatus();                             // 0x004b1510
    int  AreWeBroadcastingControlData();                    // 0x004b1520

    // helpers this batch CALLS but does not own (bodies are other IDENTIFIED ledger rows):
    cNetPlayerRecord* GetLocalPlayerRecord();       // [local] FUN_004b26f0, thiscall 0 args (s5.1/s7)
    void* FUN_004f3010(void* a, int b, int c, int d); // NO ledger row (packet s8.1) -- address-tagged placeholder

    void SetBroadcastingControlData(int data);          // 0x004b1530
    void CancelSessionEnumeration();                    // 0x004b1f80
    int  CloseSession();                                // 0x004b2340
    int  CloseClient();                                 // 0x004b23e0
    int  GetLocalPlayerGameID();                        // 0x004b27d0
    int  GetHostPlayerGameID();                             // 0x004b27f0
    void GetActiveGameIDs(int* ids, int& outCount);         // 0x004b2830
    unsigned int GetMessageStatus(unsigned int msgId);  // 0x004f37d0
    void FreeMessage(unsigned int msgId);               // 0x004f37f0
};

// 0x004f2fd0 -- the static __stdcall adapter CloseClient registers through interface slot +0x0c.
// NO ledger row, no name possible (thunk class + closed map, packet s5.5); modelled TU-local per
// the queue work order so CloseClient's push lands as a relocation. OG bytes at 0x004f2fd0 repack
// the 3 callback args, mov ecx,0x00654768 (the singleton; vptr store at 0x004b14cd) and call the
// rowless member 0x004f3010 with a constant 4th arg 0.
static void __stdcall CloseClientCallback_004f2fd0(void* a, int b, int c)
{
    ((cNetworkManager*)0x00654768)->FUN_004f3010(a, b, c, 0);
}


// cNetworkManager::SetDeadPlayerCallback(void (*)(int, unsigned))  (OG 0x004b14e0, 0xa bytes) --
// vtable slot 1. cNetworkControl::StartServer registers its DeadPlayerCallback here; StartServer and
// StopClient call the same slot with a pushed 0 to clear it. `ret 4` = one stack argument, which is
// what LR2.MAP gives this symbol.
void cNetworkManager::SetDeadPlayerCallback(void (*cb)(int, unsigned int))
{
    deadPlayerCallback = cb;
}

// cNetworkManager::ServerIsReady(int)  (OG 0x004b14f0, 0xd bytes) -- vtable slot 15, the SETTER of the
// +0xd8 flag whose getter is slot 16 (0x004b1500, `mov eax,[ecx+0xd8] / ret`). cNetworkControl::
// StartServer, ::StopServer and ::ProcessServer all dispatch here; a flag set by StartServer, cleared
// by StopServer and consulted by ProcessServer IS ServerIsReady(int). Return type is not recoverable
// from the PC body (a bare store + ret 4) and LR2.MAP gives only the argument bytes -- TODO: PS2
// inlines this symbol, so the return type stays unattested; void is the choice the bytes support.
void cNetworkManager::ServerIsReady(int ready)
{
    serverIsReady = ready;
}

// cNetworkManager::SetBroadcastingControlData(int)  (OG 0x004b1530, 0x17 bytes, ret 4) --
// mov eax,[esp+4] / mov [ecx+0xe8],0 / mov [ecx+0xdc],eax / ret 4 (measured at 0x004b1530..0x004b1546).
// The +0xe8 zeroing is unconditional and precedes the data store; statement order mirrors that.
void cNetworkManager::SetBroadcastingControlData(int data)
{
    bcFlagE8 = 0;
    bcDataDC = data;
}

// cNetworkManager::CancelSessionEnumeration()  (OG 0x004b1f80, 0x1f bytes, ret 0) --
// if the +0x48 handle is live, call interface slot +0x14 with (handle, 2) and clear the handle
// (call at 0x004b1f93; the store at 0x004b1f96 is INSIDE the taken branch -- 0x004b1f88 jz skips it).
void cNetworkManager::CancelSessionEnumeration()
{
    if (enumHandle48 != 0) {
        netIface->CancelEnumeration(enumHandle48, 2);
        enumHandle48 = 0;
    }
}

// cNetworkManager::CloseSession()  (OG 0x004b2340, 0x2e bytes, ret 0) --
// clear +0x20, call interface slot +0x60 with 0 (0x004b2352); a NONZERO result returns 0
// (xor eax,eax at 0x004b2359); only on result 0 is the +0xd8 ServerIsReady flag cleared (0x004b235d)
// and 1 returned.
int cNetworkManager::CloseSession()
{
    sessionState20 = 0;
    if (netIface->EndSession(0) != 0) {
        return 0;
    }
    serverIsReady = 0;
    return 1;
}

// cNetworkManager::CloseClient()  (OG 0x004b23e0, 0x2f bytes, ret 0) --
// same slot +0x60 gate first (0x004b23eb; nonzero -> return 0), then register the static adapter
// thunk through slot +0x0c with (0, &CloseClientCallback_004f2fd0, 0) (pushes at 0x004b23f9..0x004b2404,
// call at 0x004b2405) and normalise the result with the neg/sbb/inc idiom: returns 1 iff the call
// returned 0.
int cNetworkManager::CloseClient()
{
    if (netIface->EndSession(0) != 0) {
        return 0;
    }
    return netIface->RegisterCallback(0, CloseClientCallback_004f2fd0, 0) == 0;
}

// cNetworkManager::GetLocalPlayerGameID()  (OG 0x004b27d0, 0x10 bytes, ret 0) --
// call FUN_004b26f0 [local] (this unchanged, 0 stack args); a hit returns the record's +0x04 GameID,
// a miss 0. The +0x04-is-GameID witness is the packet s5.1 family scan (both oracle getters do it).
int cNetworkManager::GetLocalPlayerGameID()
{
    cNetPlayerRecord* rec = this->GetLocalPlayerRecord();
    if (rec != 0) {
        return rec->gameId;
    }
    return 0;
}

// cNetworkManager::GetMessageStatus(unsigned int)  (OG 0x004f37d0, 0x13 bytes, ret 4) --
// mov eax,[esp+4] / add ecx,0xc0 / push eax / call FUN_004f3d00 [local] / ret 4. The plain dword
// load of the argument proves the row's unsigned-int parameter (a short parameter would movzx).
unsigned int cNetworkManager::GetMessageStatus(unsigned int msgId)
{
    return msgTable.GetStatus(msgId);
}

// cNetworkManager::FreeMessage(unsigned int)  (OG 0x004f37f0, 0x24 bytes, ret 4) --
// FreeEntry(id) on the +0xc0 status table (call at 0x004f37ff), then ReleasePendingMessage(id, 0)
// on the +0x70 pending table (call at 0x004f380a; the 2nd arg is unread by the callee, packet s5.4).
void cNetworkManager::FreeMessage(unsigned int msgId)
{
    msgTable.FreeEntry(msgId);
    pendingTable.ReleasePendingMessage(msgId, 0);
}

// cNetworkManager::IsServerReady()  (OG 0x004b1500, 0x7 bytes, ret 0) --
// mov eax,[ecx+0D8h] / ret: the GETTER of the +0xd8 flag whose SETTER is slot 15 (0x004b14f0). t1224
// corrected this row off CloseServer onto IsServerReady on exactly this reading -- the body is a bare
// load of the field StartServer sets and StopServer clears. LR2.MAP gives 0 argument bytes and the
// terminator rule measures ret 0: AGREE. Return TYPE is not attested by the PC body (a bare dword
// load) and the PS2 twin is inlined: int is the choice the bytes support, TODO stays open.
int cNetworkManager::IsServerReady()
{
    return serverIsReady;
}

// cNetworkManager::GetConnectionStatus()  (OG 0x004b1510, 0x4 bytes, ret 0) --
// mov eax,[ecx+20h] / ret: returns the dword at +0x20, the same field CloseSession clears at
// 0x004b2348. LR2.MAP gives 0 argument bytes, the body measures ret 0: AGREE. cNetworkControl::
// ProcessClient is the rowed caller that dispatches to this slot.
// TODO: the ORACLE names the ACCESSOR GetConnectionStatus; the field keeps its measured name
// sessionState20 because nothing attests a field-level name, only the accessor's name is oracle.
int cNetworkManager::GetConnectionStatus()
{
    return sessionState20;
}

// cNetworkManager::AreWeBroadcastingControlData()  (OG 0x004b1520, 0x7 bytes, ret 0) --
// mov eax,[ecx+0DCh] / ret: the GETTER of the +0xdc field that SetBroadcastingControlData (0x004b1530)
// stores its argument into. LR2.MAP gives 0 argument bytes, ret 0 measured: AGREE. Return type int for
// the same reason and with the same TODO as IsServerReady.
int cNetworkManager::AreWeBroadcastingControlData()
{
    return bcDataDC;
}

// cNetworkManager::GetHostPlayerGameID()  (OG 0x004b27f0, 0x33 bytes, ret 0) --
// scans the +0x0c player table for the record whose +0x28 activeState == 1 and returns that record's
// +0x04 GameID; no hit, or a non-positive +0x14 count, returns 0. Arity per the row's evidence:
// LR2.MAP gives 0 argument bytes and the LAST-ret walk measures ret 0 at 0x004b2822 (t1223's first-ret
// walk reported the garbage ret 61564 from an instruction interior). cNetworkControl::
// MaintainPlayerData(float) dispatches to this slot.
int cNetworkManager::GetHostPlayerGameID()
{
    for (int i = 0; i < playerCount; i++) {
        if (playerTable[i].activeState == 1) {
            return playerTable[i].gameId;
        }
    }
    return 0;
}

// cNetworkManager::GetActiveGameIDs(int*,int&)  (OG 0x004b2830, 0x39 bytes, ret 8) --
// writes the +0x14 count through the reference argument FIRST, then copies every record's +0x04
// GameID into the array argument in table order. The count is RE-LOADED from [ecx+14h] inside the loop
// (0x004b285d) -- the toolchain does that when a caller-visible pointer may alias the object, so the
// loop bound is re-read here on purpose rather than hoisted into a local. LR2.MAP gives 8 argument
// bytes, ret 8 measured: AGREE. cNetworkControl::ServerStartingRace dispatches to this slot.
// TODO: return type not attested by the PC body (eax is left holding the loop cursor at 0x004b2865);
// void is the choice the bytes support.
void cNetworkManager::GetActiveGameIDs(int* ids, int& outCount)
{
    outCount = playerCount;
    for (int i = 0; i < playerCount; i++) {
        ids[i] = playerTable[i].gameId;
    }
}
