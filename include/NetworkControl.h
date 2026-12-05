#ifndef LR2_NETWORKCONTROL_H
#define LR2_NETWORKCONTROL_H

// Network Control.cpp — cNetworkControl: LAN player-record table + race-flow state. PS2 oracle:
// Network Control.cpp (0x303a40-0x305e00). PC cluster 0x004935b0-0x00495ff0 (vtable 0x5342bc).
// LAYOUT VERIFIED to match PS2: player records stride 0x334 (name @+0xe54, active-flag @+0xe70 bit0,
// finished @+0xe6c); player count @+0x2800; net-state @+0x5c.
//
// Only the CLEAN (non-DirectPlay-I/O) methods are reconstructed here.

// The network manager singleton pointer (@0x549fbc); its vtable slot 0x48 is the message-send method.
struct cNetManager {
    virtual void n00();
    virtual void n01(int a);                      // slot 1,  vtable +0x04  (Update/pump, arg 0)
    virtual void n02(); virtual void n03();
    virtual void n04(); virtual void n05(); virtual void n06();
    virtual void n07();                           // slot 7,  vtable +0x1c  (client connect)
    virtual void n08();                           // slot 8,  vtable +0x20  (disconnect)
    virtual void EnumServers(void* a, void* b);   // slot 9, vtable +0x24
    virtual int  HostSession(void* name);         // slot 10, vtable +0x28  (create a server session, ret ok)
    virtual void n11(int a);                      // slot 11, vtable +0x2c  (connect-to-session, arg = idx)
    virtual void n12();
    virtual void n13();                           // slot 13, vtable +0x34  (close client)
    virtual void n14();                           // slot 14, vtable +0x38  (close server)
    virtual void n15(int a);                      // slot 15, vtable +0x3c  (shutdown provider, arg 0)
    virtual void n16(); virtual void n17();
    virtual void Send(void* msg, int len, int type, int flag, int dest);  // slot 18, vtable +0x48
    virtual void n19(); virtual void n20(); virtual void n21();
    virtual void SetPlayerName(const char* name); // slot 22, vtable +0x58  (set the local player/server name)
    virtual void n23();
    virtual int  GetLocalPlayerId();              // slot 24, vtable +0x60
    virtual void n25(); virtual void n26(); virtual void n27();
    virtual void BroadcastControlData(struct cController *, struct cControlData &, unsigned int frame); // +0x70
    virtual void n29();
    virtual int IsFrameAvailable(struct cController *, unsigned int frame); // +0x78
    virtual void StopForData(struct cController *, unsigned int frame); // +0x7c
    virtual int AreWeBroadcastingControlData(); // +0x80
    virtual void SetBroadcastingControlData(int); // slot 33 (+0x84), PAL vtable entry 0x0039f4ac
};
extern cNetManager* g_netManager;   // 0x00549fbc

// cChatHandler (embedded @cNetworkControl+0xb74) and cPacketTracker (@+0x2804): the REAL sub-object types
// (include/NetworkHelper.h, promoted 27.11.2026). Replaces the former cChatHandlerCtl / cNetSession /
// sB74View / cNetCtlMemberDC0 views (four extra names for two classes).
#include "NetworkHelper.h"

#include "String24.h"                // String24 name buffer (value type; ctor 0x004a2130)
// The server-name prefix bytes at +4/+6/+8 are read out of the game-data object, i.e. gpGameData.
// This header used to declare its own `char *g_serverNamePrefix` for 0x0053e3bc -- a second symbol on the
// same pointer. Collapsed 2026-07-30; StartServer now indexes ((char *)gpGameData).
#include "GameData.h"   // sGameData + gpGameData @0x0053e3bc (ORACLE-ATTESTED name; LR2.MAP .sdata)
extern const char g_serverNameSeed[];// 0x005491c4 (String24 ctor source for the default server name)
extern const char g_serverTestName[];// 0x005491b8 ("TESTNAME")
extern void ServerMessageHandler();  // 0x00493740 (net-message callback registered on the server)

// The control interface singleton (@0x0054a330); DeadPlayerCallback reads the current network tick at
// +0x1c (PS2 +0x18 -- the expected layout shift) and stamps the dead player's time with it.
struct cNCTickSource { char _pad[0x1c]; int tick; };
// 0x0054a330 is ONE object; this TU's `cNCTickSource` view is kept (it models only the slots/fields this
// consumer uses) but now reaches the canonical global by cast -- a cast-only view adds no symbol.
struct cControlInterface;
extern cControlInterface *g_controlInterface;   // 0x0054a330

// The global random-number wrapper singleton (lazy Meyers init); LoadingComplete seeds its two
// state words @+0x40/+0x44 (cRandomWrapper::m_netSeed) with the current network frame counter.
#include "Random.h"   // cRandomWrapper::GetRandomWrapper() @0x004b99b0 -- the canonical static getter

// A normalised 2D screen point; the "connecting" message box is opened via a cMessageBox reached through
// (char *)g_secondaryManager +0x8c.  cMessageBox::Begin(mode, centre, scale).
#include "Point.h"   // sPoint (spine value type)
// TU-LOCAL VIEW. The canonical class now lives in include/MessageBox.h (opened 2026-09-02, tick 196);
// this view is kept only so NetworkControl.cpp does not have to take on that header's includes, and it
// declares no data, so it cannot disagree about layout. TODO: collapse this into MessageBox.h once the
// NetworkControl.h closure is worth re-gating -- it reaches Point.h and GameData.h, so it is not a leaf.
struct cMessageBox {
    void Begin(int mode, const sPoint& centre, float scale);   // 0x00423a30 [UNROWED]
    void ShutDown();   // 0x00423a00  Free() both owned text strings
    void End();        // 0x00423a00  PS2 cMessageBox::End (PAL 0x336900); same body as ShutDown on PC (ICF fold)
};
// WAS `struct cStringThing { void FreeStrings(); };` ON 0x00423a00 UNTIL 2026-09-02 (tick 197), AND THAT
// NAME WAS INVENTED -- `cStringThing` appears nowhere in LR2.MAP. It sat one line below a cMessageBox
// view that already documented the SAME object at the SAME g_secondaryManager+0x8c slot: two names for
// one class, side by side in one header, for weeks. 0x00423a00 Free()s the two cTextString slots that
// the byte-matched cMessageBox ctor at 0x004239f0 nulls, so it is a cMessageBox teardown method; the
// ledger row records it as an ICF fold hub because the oracle has three teardown symbols for this class
// and the PC image has exactly one such body. The definition now lives in src/messagebox/MessageBox.cpp.
#include "Secondaries.h"   // cSecondaryManager + g_secondaryManager @0x00554470

#include "PlayerName.h"    // sPlayerName (20-byte name buffer, record +0x04)
#include "CharacterInfo.h" // sCharacterInfo (record +0x30)
#include "Object.h"        // cObject grand-base (vptr @+0, size 0x58) -- consumed, NOT edited

// One LAN player record (0x334 bytes; 8 of them @cNetworkControl+0xe50). Offsets from the PC bodies, layout
// cross-checked against the PS2 ctor 0x303a40 (sPlayerName ctor on rec+4, zeroes rec+0x30..+0x3c) and
// ClearNetPlayerData (id=-1 @+0, finished=0 @+0x1c, deathTime=-1 @+0x2c). Field names are [inferred]
// from their uses (no PS2 debug field names exist).
struct sNetPlayer {
    int         m_id;             // +0x00  network player id (-1 = empty slot)
    sPlayerName m_name;           // +0x04  (cNetworkControl+0xe54)
    int         m_unk18;          // +0x18
    int         m_finished;       // +0x1c  (cNetworkControl+0xe6c) race-finished / present flag
    int         m_dataFlags;      // +0x20  (cNetworkControl+0xe70) bit0 = record active; 7 = all data ready
    float       m_timer;          // +0x24  (cNetworkControl+0xe74) per-record timer (aged by ProcessServer)
    int         m_timerArmed;     // +0x28  (cNetworkControl+0xe78)
    int         m_deathTime;      // +0x2c  (cNetworkControl+0xe7c) network tick of death (-1 = alive)
    sCharacterInfo m_character;   // +0x30  (cNetworkControl+0xe80) the player's minifig; the PS2 ctor 0x303a40
                                  //        zeroes +0x30..+0x3c = sCharacterInfo's inline zeroing ctor
    char        m_appearance[0x2f4]; // +0x40 (cNetworkControl+0xe90) car/minifig block, memcpy'd wholesale
                                     //        (TODO: interior sub-objects, PS2 ctor loops 0x14-byte entries)
};
typedef char lr2_assert_sNetPlayer_size[sizeof(sNetPlayer) == 0x334 ? 1 : -1];

// cNetworkControl (0x2b0c bytes == GetObjectSize). PS2 ctor 0x303a40 attests +0x58/+0x5c/+0x60/+0x64,
// the String24 @+0xb5c, cChatHandler @+0xb74, the 8 records @+0xe50, +0x27f0..+0x27f8 and +0x2a84.
class cNetworkControl : public cObject {
public:
    int            m_initialised;     // +0x58  PS2 ctor: 0, then 1 at the end
    int            m_netMode;         // +0x5c  1 = server, 2 = client, 3 = neither (ctor default 3)
    int            m_serverState;     // +0x60  server state machine (ctor 0xb)
    int            m_clientState;     // +0x64  client state machine (ctor 0xd)
    float          m_connectTimeout;  // +0x68
    char           m_pad6c[0x89c - 0x6c];  // +0x6c  not touched by any reconstructed method
    char           m_serverList[0x2bc];    // +0x89c EnumServers output buffer (PC/DirectPlay-specific;
                                           //        TODO element type)
    int            m_numServers;      // +0xb58
    String24       m_serverName;      // +0xb5c
    cChatHandler   m_chat;            // +0xb74 (..+0xe4c)
    float          m_timer;           // +0xe4c  shared retry/countdown timer
    sNetPlayer     m_players[8];      // +0xe50 (..+0x27f0)
    int            m_gameMode;        // +0x27f0 race settings republished by the server (ctor -1)
    int            m_raceSetting27f4; // +0x27f4 (ctor -1)
    int            m_raceSetting27f8; // +0x27f8 (ctor -1)
    int            m_laps;            // +0x27fc
    int            m_numPlayers;      // +0x2800
    cPacketTracker m_tracker;         // +0x2804 (..+0x2a84)
    int            m_unk2a84;         // +0x2a84 (ctor 0)
    int            m_forceEndRace;    // +0x2a88
    int            m_numEntries;      // +0x2a8c game-mode-2 per-entry tables (count, then 3 x 10)
    int            m_entryA[10];      // +0x2a90
    int            m_entryB[10];      // +0x2ab8
    int            m_entryC[10];      // +0x2ae0
    int            m_frameCounter;    // +0x2b08

    // The class's own destructor. Implicit body: restore the vptr, destroy m_chat (-> the empty
    // ~cKeyboardBuffer on +0xdc0), chain ~cObject 0x004a2ed0. Inline: the OG has no out-of-line copy, it is
    // expanded into the ??_G below.
    virtual ~cNetworkControl() {}

    int  GetObjectSize();              // 0x00493680
    int  FindPlayer(int id)
    {
        int i;
        sNetPlayer *p;
        for (i = 0, p = m_players; i < 8; i++, p++) {
            if (p->m_id == id)
                return i;
        }
        return -1;
    }
    int  GetPlayerName(int idx);       // 0x00494cd0
    void GetMyDataFromGameManager();   // 0x00494b20 (PS2 0x305980)
    void NeitherServerNorClient();     // 0x00493970
    void UpdateServerList();           // 0x00493990
    void ClearNetPlayerData();         // 0x004936d0
    void DeadPlayerCallback(int player, unsigned int time);   // 0x00493760 (PS2 0x00303cd0)
// Broadcast this station's player name. 0x1c-byte message: type 4, the 20-byte sPlayerName, and a flag
// that is set when a specific destination was given. First of three same-shape siblings
// (BroadcastMyCar 0x00494170, BroadcastMyMinifig 0x00494220).
void BroadcastMyName(int dest);                           // 0x004940c0 (PS2 0x00304a70)
    int  StartServer();                // 0x004937f0
    int  StartClient();                // 0x004938f0
    void StopServer();                 // 0x004938b0
    void StopClient();                 // 0x00493930
    int  ConnectToServer(int idx);     // 0x004939c0
    void NetworkRacerFinished(int id); // 0x00494d10
    int  CanEndRace();                 // 0x00494d80
    void ServerStartingPreRace();      // 0x004943b0
    void ProcessServer(float dt);      // 0x00493c40 (PS2 0x304430) -- per-frame server state machine
    void ServerStartingRace();         // 0x00494420 (declared-only here; RNG/shuffle body, PS2 0x304e50)
    void Fn494670(float dt);           // 0x00494670 [inferred: per-frame server timer/pump] (declared-only)
    int  Fn4949a0(float dt);           // 0x004949a0 [inferred: case-3 loading/ready progress check] (declared-only)
    void LoadingComplete();            // 0x00494a50
    void BroadcastSyncPulse();         // 0x00494ae0
    void ThatsItManGameOverManGameOver();      // 0x00494de0
    void LetsGoNextRaceDriverTypePeople();     // 0x00494e20
    void IQuiteEnjoyedThatSoLetsDoItAgain();   // 0x00494e60
    // 0x00493690 -- MSVC ??_G, VTABLE SLOT 0 of the class vtable 0x005342bc (the ONLY dword in the whole
    // image pointing here). The class's own ~cNetworkControl is INLINED into it: restore the vptr,
    // destroy the member @+0xdc0, then chain the cObject base dtor 0x004a2ed0.
    void *ScalarDeletingDtor(char flags);
};
typedef char lr2_assert_cNetworkControl_size[sizeof(cNetworkControl) == 0x2b0c ? 1 : -1];

#endif // LR2_NETWORKCONTROL_H
