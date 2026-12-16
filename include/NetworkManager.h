#ifndef LR2_NETWORKMANAGER_H
#define LR2_NETWORKMANAGER_H

// cNetworkManager -- the network manager (PS2 Network.cpp; PC src/network/Network.cpp). Named after the class,
// not the compiland: a "Network.h" is shadowed by the VC98 SDK's network.h for every src/ includer. One real polymorphic
// class since 2026-12-11: it replaces the owner model that carried a hand `void* vptr` field (Network.cpp)
// and the consumer vtable view cNetManager (NetworkControl.h), which were the same object -- the singleton
// NetworkManager @0x00654768 (vptr 0x00535be8 stored at 0x004b14cd), reached through gpNetworkManager.
//
// Field offsets are MEASURED from the retail bodies (see the notes on each); the helper view types are the
// [local view] records those bodies index. Their names are [local] proposals, never ps2_names.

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
    virtual void __stdcall pad64();
    virtual void __stdcall pad68();
    virtual void __stdcall pad6c();
    virtual void __stdcall pad70();
    virtual void __stdcall pad74();
    virtual void __stdcall pad78();
    virtual void __stdcall pad7c();
    virtual void __stdcall pad80();
    virtual void __stdcall pad84();
    virtual void __stdcall pad88();
    virtual void __stdcall pad8c();
    virtual int  __stdcall Slot90Local(int a, int b, int c);          // +0x90 [local]: CloseServer calls it with (0,0,0) (0x004b2370)
};

// [local view] player record: table at manager+0x0c, count at manager+0x14, stride 0x250 (measured
// scale in 0x004b26f0, packet s5.1). +0x04 = GameID: both oracle-named getters (0x004b27d0,
// 0x004b27f0) return *(rec+4) from a scan hit (packet s5.1).
struct cNetPlayerRecord {
    int  playerIndex;                  // +0x00 scan key of FUN_004b26f0 ([rec+0] == manager+0x24)
    int  gameId;                       // +0x04 the GameID
    char playerName[0x20];                  // +0x08..+0x27 name copied in by SetPlayerInfo (31 chars + NUL)
    int  activeState;                  // +0x28 active/host key (0x004b27f0 inlines a ==1 scan)
    char _gap2c[0x44 - 0x2c];
    struct cController* controller;   // +0x44 the controller RegisterController binds to this record
    char _tail[0x250 - 0x48];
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
    // --- 34 virtuals, PS2 __vt__15cNetworkManager order == PC vtable 0x00535be8 (every slot's PC row carries
    // the PS2 name; verified 2026-12-11). Signatures are the LR2.MAP manglings; return types from the PC bodies
    // and callers. Bodies without a reconstruction are declared-only.
    virtual void Initialise(struct sNetworkConfiguration &config, void (*handler)(void *, int, int));  // 0
    virtual void SetDeadPlayerCallback(void (*cb)(int, unsigned int));      // 1  0x004b14e0
    virtual void Shutdown();                                                // 2
    virtual void EnumerateDevices(int a);                                   // 3
    virtual void GetDevices(struct cNetworkDeviceDescription *out, int &count);     // 4
    virtual void GetServiceProviders(struct cNetworkProviderDescription *out, int &count);  // 5
    virtual void SelectServiceProvider(int a, int b, signed char **c);      // 6
    virtual void EnumerateSessions();                                       // 7
    virtual void CancelSessionEnumeration();                                // 8  0x004b1f80
    virtual void GetSessions(struct cNetworkSessionDescription *out, int &count);   // 9
    virtual int  CreateSession(unsigned char *name);                        // 10 0x004b2160
    virtual void ConnectToSession(int index);                               // 11 0x004b22c0
    virtual int  CloseSession();                                            // 12 0x004b2340
    virtual int  CloseClient();                                             // 13 0x004b23e0
    virtual int  CloseServer();                                             // 14 0x004b2370
    virtual void ServerIsReady(int ready);                                  // 15 0x004b14f0
    virtual int  IsServerReady();                                           // 16 0x004b1500
    virtual int  GetConnectionStatus();                                     // 17 0x004b1510
    virtual void TransmitMessage(unsigned char *msg, int len, int type, int dest, unsigned int &tracker);  // 18 0x004f3670
    virtual unsigned int GetMessageStatus(unsigned int msgId);              // 19 0x004f37d0
    virtual void FreeMessage(unsigned int msgId);                           // 20 0x004f37f0
    virtual void Update();                                                  // 21 0x004b2410
    virtual void SetPlayerInfo(unsigned char *info);                        // 22 0x004b2730
    virtual void GetStatistics(struct sNetworkStatistics &stats);           // 23 0x004b28e0
    virtual int  GetLocalPlayerGameID();                                    // 24 0x004b27d0
    virtual int  GetHostPlayerGameID();                                     // 25 0x004b27f0
    virtual void GetActiveGameIDs(int *ids, int &outCount);                 // 26 0x004b2830
    virtual void RegisterController(int index, struct cController *controller);  // 27 0x004b2870
    virtual void BroadcastControlData(struct cController *controller, struct cControlData &data, unsigned int frame);  // 28 0x004f4190
    virtual void RequestControlData(struct cController *controller, unsigned int frame);  // 29 0x004f4450
    virtual int  IsFrameAvailable(struct cController *controller, unsigned int frame);    // 30 0x004f46a0
    virtual void StopForData(struct cController *controller, unsigned int frame);         // 31 0x004f4710
    virtual int  AreWeBroadcastingControlData();                            // 32 0x004b1520
    virtual void SetBroadcastingControlData(int data);                      // 33 0x004b1530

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

    // helpers this batch CALLS but does not own (bodies are other IDENTIFIED ledger rows):
    cNetPlayerRecord* GetLocalPlayerRecord();       // [local] FUN_004b26f0, thiscall 0 args (s5.1/s7)
    void* FUN_004f3010(void* a, int b, int c, int d); // NO ledger row (packet s8.1) -- address-tagged placeholder
};

#endif // LR2_NETWORKMANAGER_H
