// Network Control.cpp — cNetworkControl clean (non-I/O) methods (PC reconstruction).
// PS2 oracle: Network Control.cpp. See include/NetworkControl.h. Backend: base.

#include "Random.h"   // cRandomWrapper::GetRandomWrapper() @0x004b99b0 -- the canonical static getter
#include "NetworkControl.h"
#include "PlayerName.h"   // sPlayerName — the 20-byte payload BroadcastMyName sends

// cNetworkControl::GetObjectSize()  (OG 0x00493680, 6B) — sizeof cNetworkControl (vtable slot). PS2 twin
// cNetworkControl::GetObjectSize @0x305df0. `mov eax,imm; ret` is opt/backend-invariant.
int cNetworkControl::GetObjectSize() { return sizeof(cNetworkControl); }   // 0x2b0c
#include <string.h>
#include "GameData.h"   // gpGameData @0x0053e3bc + gpRaceData @0x0053e3c0 (both oracle-attested)
extern "C" void MyPrintf(const char *fmt, ...);   // 0x004ab3b0 (DebugHandling.cpp)
// The lap-count trace is a pooled literal, homed in src/data/StringConstants.cpp. Ours carried a
// TRAILING NEWLINE the image does not have: "Server thinks there are %d laps\n" occurs 0 times,
// "Server thinks there are %d laps" exactly once at 0x005491d0 (pushed at 0x00494c07).
extern char g_lapsCountFmt5491d0[];   // 0x005491d0

// cNetworkControl::GetMyDataFromGameManager()  (OG 0x00494b20, 0x1a4; PS2
// GetMyDataFromGameManager__15cNetworkControlFv 0x305980) -- body-confirmed.
// Find this station's own player record (the 0x334-stride table at +0xe50, matched on the local player
// id), then refill it from the race data: four scalars at +0xe80, the 0x2f4-byte appearance block at
// +0xe90, and five dwords lifted out of the game data at +0xe54. When this station is the SERVER
// (+0x5c == 1) it also republishes the race settings, and for game mode 2 copies three parallel
// per-entry arrays out of the race data. Finally the record is stamped ready (+0xe70 = 7).
void cNetworkControl::GetMyDataFromGameManager()
{
    int   myId = g_netManager->GetLocalPlayerId();
    sRaceData *rd = gpRaceData;

    // Linear search of the 8 player records; -1 when this station is not in the table.
    int  idx = 0;
    sNetPlayer *rec = m_players;
    do {
        if (rec->m_id == myId)
            goto found;
        idx++;
        rec++;
    } while (idx < 8);
    idx = -1;
found:;
    sNetPlayer *me = &m_players[idx];

    me->m_raceInfo[0] = rd->m_players[0].m_character.head;
    me->m_raceInfo[1] = rd->m_players[0].m_character.face;
    me->m_raceInfo[2] = rd->m_players[0].m_character.torso;
    me->m_raceInfo[3] = rd->m_players[0].m_character.legs;
    memcpy(me->m_appearance, &rd->m_players[0].m_carData, 0x2f4);

    int *dst = (int *)&me->m_name;
    int *src = (int *)gpGameData;
    for (int n = 5; n != 0; n--) {
        src++;
        *dst++ = *src;
    }

    if (m_netMode == 1) {
        m_gameMode = rd->m_gameMode;
        m_raceSetting27f8 = rd->m_track;
        m_raceSetting27f4 = rd->m_world;
        int laps = ((int *)gpGameData)[(rd->m_world + 2) * 5 + rd->m_track];
        m_laps = laps;
        MyPrintf(g_lapsCountFmt5491d0, laps);
        if (m_gameMode == 2) {
            m_numEntries = rd->m_numLeagueRaces;
            for (int i = 0; i < m_numEntries; i++) {
                m_entryC[i] = rd->m_leagueLaps[i];
                m_entryA[i] = rd->m_leagueKind[i];
                m_entryB[i] = rd->m_leagueTrack[i];
            }
            m_laps = rd->m_leagueLaps[0];
        }
    }
    me->m_dataFlags = 7;
}

// cNetworkControl::GetPlayerName(int)  (OG 0x00494cd0, 0x34 bytes)
// Return a pointer to player idx's name if the record is active and in range, else 0.
int cNetworkControl::GetPlayerName(int idx)
{
    if ((m_players[idx].m_dataFlags & 1) && idx < m_numPlayers)
        return (int)&m_players[idx].m_name;
    return 0;
}

// cNetworkControl::NeitherServerNorClient()  (OG 0x00493970, 0x16 bytes)
void cNetworkControl::NeitherServerNorClient()
{
    m_netMode = 3;
    g_secondaryManager->m_messageBox->ShutDown();
}

// This TU used to declare a uniquely-named view (`struct cTextStringFree { void Free(); };`) to reach
// cTextString::Free 0x004b3920 "without redefining cTextString". Including the spine header never was a
// redefinition, and the view was not free: it minted a SECOND mangled name for that one function
// (?Free@cTextStringFree@@... alongside ?Free@cTextString@@...). Collapsed 2026-07-30 -- one of 6 such
// duplicate method symbols found by tools/method_alias_sweep.py.
#include "Overlay.h"   // cTextString (spine owner) -- Free 0x004b3920

// 0x00423a00 MOVED OUT 2026-09-02 (tick 197). It was defined here as `cStringThing::FreeStrings` and was
// byte-DONE and gate-green -- but `cStringThing` appears NOWHERE IN LR2.MAP, so the class was invented,
// and this was never its TU. It is a cMessageBox teardown method (it Free()s the two cTextString slots
// that the byte-matched cMessageBox ctor nulls) and now lives in src/messagebox/MessageBox.cpp.
// NeitherServerNorClient above still calls it, through the cMessageBox view in NetworkControl.h.
//
// WORTH KEEPING AS A LESSON: a green golden validates CODEGEN, never NAMING, so no byte gate could have
// found this. What found it was a bank-script pre-flight assertion firing on prose in an unrelated tick.

// cNetworkControl::UpdateServerList()  (OG 0x00493990, 0x22 bytes)
void cNetworkControl::UpdateServerList()
{
    m_numServers = 5;
    g_netManager->EnumServers(m_serverList, &m_numServers);
}

// cNetworkControl::ClearNetPlayerData()  (OG 0x004936d0, 0x6e bytes) — reset all 8 player records.
// REIMPLEMENTED FLOOR (CF 66.7%, all backends): memset-lowering form. The OG inlines the clear as MSVC6's
// GENERAL memset template (byte-replicate the 0 fill via `and ecx,0ffh; shl/or x3`, then
// `shr ecx,2; jecxz; rep stosd; and ecx,3; jz; rep stosb`) with the record pointer spilled to [ebp-4] and
// held in ESI across the clear. Ours is STRICTLY better-optimised: 0x334==205*4 exactly, so our memset folds
// to `mov ecx,205; xor eax,eax; rep stosd` (no branches, no spill). Functionally exact; the OG's branchy
// runtime-size template is not steerable from source (MSVC6 constant-folds our size). Not blessed.
void cNetworkControl::ClearNetPlayerData()
{
    sNetPlayer* rec = m_players;
    int k = 8;
    do {
        memset(rec, 0, sizeof(sNetPlayer));
        rec->m_id = -1;
        rec->m_finished = 0;
        rec->m_deathTime = -1;
        rec++;
        k--;
    } while (k != 0);
}

// cNetworkControl::StartClient()  (OG 0x004938f0, 0x3a bytes) — LAN session state machine: kick the net
// manager's client-connect slot, set state=1 + the retry timer (5.0f), refresh the server list, then pump
// the manager once. Transport-independent (the net-manager vcalls reach the dormant DirectPlay backend).
int cNetworkControl::StartClient()
{
    g_netManager->n07();
    m_clientState = 1;
    m_timer = 5.0f;
    UpdateServerList();
    g_netManager->n01(0);
    return 1;
}

// cNetworkControl::StopServer()  (OG 0x004938b0, 0x38 bytes) — close the server, pump once, wipe the player
// table, clear state, then shut down the service provider.
void cNetworkControl::StopServer()
{
    g_netManager->n14();
    g_netManager->n01(0);
    ClearNetPlayerData();
    m_serverState = 0;
    g_netManager->n15(0);
}

// cNetworkControl::StopClient()  (OG 0x00493930, 0x3c bytes) — if connected (state==1) disconnect, pump once,
// close the client, wipe the player table, clear state.
void cNetworkControl::StopClient()
{
    if (m_clientState == 1)
        g_netManager->n08();
    g_netManager->n01(0);
    g_netManager->n13();
    ClearNetPlayerData();
    m_clientState = 0;
}

// cNetworkControl::ConnectToServer(int)  (OG 0x004939c0, 0x7a bytes) — join the selected LAN server if the
// index is in range: connect the session, set state=2, pop a centred "connecting" message box (scale 0.8),
// arm the connect timeout (10000.0f). Transport-independent apart from the two net-manager vcalls.
int cNetworkControl::ConnectToServer(int idx)
{
    if (idx >= m_numServers)
        return 0;
    g_netManager->n08();
    g_netManager->n11(idx);
    m_clientState = 2;
    sPoint pt;
    pt.x = 0.5f;
    pt.y = 0.5f;
    g_secondaryManager->m_messageBox->Begin(0x10e, pt, 0.8f);
    m_connectTimeout = 10000.0f;
    return 1;
}

// cNetworkControl::NetworkRacerFinished(int)  (OG 0x00494d10, 0x69 bytes)
void cNetworkControl::NetworkRacerFinished(int id)
{
    int i = 0;
    sNetPlayer* rec = m_players;
    do {
        if (rec->m_id == id)
            goto found;
        i++;
        rec++;
    } while (i < 8);
    i = -1;
found:
    if (m_netMode == 2)
        m_players[i].m_finished = 1;
    if (id == g_netManager->GetLocalPlayerId()) {
        if (m_netMode == 1) {
            m_serverState = 8;
            return;
        }
        m_clientState = 10;
    }
}

// cNetworkControl::CanEndRace()  (OG 0x00494d80, 0x52 bytes)
// True once all-but-one players have finished (or a force flag is set); then clears the finished flags.
int cNetworkControl::CanEndRace()
{
    int finished = 0;
    int i;
    for (i = 0; i < 8; i++) {
        if (m_players[i].m_finished != 0)
            finished++;
    }
    if (finished != m_numPlayers - 1 && m_forceEndRace == 0)
        return 0;
    for (i = 0; i < 8; i++)
        m_players[i].m_finished = 0;
    return 1;
}

// cNetworkControl::BroadcastSyncPulse()  (OG 0x00494ae0, 0x3f bytes)
void cNetworkControl::BroadcastSyncPulse()
{
    int msg[2];
    msg[0] = 0x17;
    msg[1] = 0;
    cNetManager* m = g_netManager;
    int dest = m_tracker.GetTracker();
    m->Send(&msg, 8, 0x4b, 0, dest);
}

// cNetworkControl::ThatsItManGameOverManGameOver()  (OG 0x00494de0, 0x40 bytes)
void cNetworkControl::ThatsItManGameOverManGameOver()
{
    int msg[2];
    msg[0] = 0x1b;
    msg[1] = 0;
    cNetManager* m = g_netManager;
    int dest = m_tracker.GetTracker();
    m->Send(&msg, 8, 0xb, 0, dest);
}

// cNetworkControl::LetsGoNextRaceDriverTypePeople()  (OG 0x00494e20, 0x40 bytes)
void cNetworkControl::LetsGoNextRaceDriverTypePeople()
{
    int msg[2];
    msg[0] = 0x1c;
    msg[1] = 0;
    cNetManager* m = g_netManager;
    int dest = m_tracker.GetTracker();
    m->Send(&msg, 8, 0xb, 1, dest);
}

// cNetworkControl::IQuiteEnjoyedThatSoLetsDoItAgain()  (OG 0x00494e60, 0x40 bytes)
void cNetworkControl::IQuiteEnjoyedThatSoLetsDoItAgain()
{
    int msg[2];
    msg[0] = 0x1e;
    msg[1] = 0;
    cNetManager* m = g_netManager;
    int dest = m_tracker.GetTracker();
    m->Send(&msg, 8, 0xb, 1, dest);
}

// cNetworkControl::LoadingComplete()  (OG 0x00494a50, 0x83 bytes; PS2 0x00305890) — announce loading-done to
// the network: seed the random-wrapper's two state words @+0x40/+0x44 with the current frame counter
// (@this+0x2b08), broadcast a 2-dword {0xc,0} "loading complete" message (type 0x13) to the local dest, then
// enter the post-load wait state (6 if we're the server @+0x5c==1, else 8) and set the timeout @+0xe4c (5.0f).
void cNetworkControl::LoadingComplete()
{
    int msg[2];
    msg[0] = 0xc;
    msg[1] = 0;
    cRandomWrapper *rw = cRandomWrapper::GetRandomWrapper();
    int frame = m_frameCounter;
    rw->m_netSeed[0] = frame;
    rw->m_netSeed[1] = frame;
    g_netManager->Send(msg, 8, 0x13, 0, m_tracker.GetTracker());
    if (m_netMode == 1)
        m_serverState = 6;
    else
        m_clientState = 8;
    m_timer = 5.0f;
}

// ProcessServer's pre-race-wait state calls m_chat.Update() (cChatHandler::Update 0x004952b0) on the
// embedded chat handler @+0xb74 (the former sB74View is retired: the real type is in NetworkHelper.h).
extern float g_zero52f2f0;             // 0x0052f2f0 (0.0f, shared pool const)

// cNetworkControl::ProcessServer(float)  (OG 0x00493c40, 361B; PS2 0x00304430) — the per-frame server state
// machine. When active (+0x60>=0) pump the network (Fn494670); age every armed player timer (table @+0xe74,
// stride 0x334: if the +4 flag is set, add dt to the +0 timer). Then dispatch on the server state (+0x60):
//   1 = waiting for our own id to appear -> refill our record, shut the provider's listen down (n15), advance
//       to pre-race-wait (2), remember our id @+0xdb4;
//   2 = pre-race wait -> tick the chat/handler sub-object @+0xb74;
//   3 = loading -> when Fn4949a0 says everyone's ready, announce it (LoadingComplete) and advance to 4;
//   4/6 = race-start / sync countdown -> once all present players (table @+0xe6c) match the expected count
//       (+0x2800), run down the +0xe4c timer; when it expires, either broadcast a sync pulse (6) or start the
//       race (4), and clear the 8 presence flags.
//
// REIMPLEMENTED (not blessed): operationally exact, 98.2% skel / 96.8% CF under the pack back-end (which
// reproduces the OG's non-rotated find loop; base rotates it, dropping to 87%). The sole residual is one
// instruction: the `+0xe4c < 0` float test. base emits the OG's ordered form (`test ah,1; jz`); pack emits the
// NaN-aware `test ah,5; jp`. The OG needs pack's loop codegen AND base's ordered-compare model together, a
// backend combination none of {base,sp5,pack,pack5,rtm,sp5fe-pack} produces -- a backend-cohort floor.
void cNetworkControl::ProcessServer(float dt)
{
    if (m_serverState >= 0)
        Fn494670(dt);

    sNetPlayer *rec = m_players;
    int n = 8;
    do {
        if (rec->m_timerArmed != 0)
            rec->m_timer = dt + rec->m_timer;
        rec++;
        n--;
    } while (n != 0);

    switch (m_serverState) {
    case 1: {
        int localId = g_netManager->GetLocalPlayerId();
        int idx = 0;
        sNetPlayer *id = m_players;
        do {
            if (id->m_id == localId)
                goto found;
            idx++;
            id++;
        } while (idx < 8);
        return;
    found:
        if (idx != -1) {
            GetMyDataFromGameManager();
            g_netManager->n15(1);
            m_serverState = 2;
            m_chat.m_myPlayerId = g_netManager->GetLocalPlayerId();
        }
        break;
    }
    case 2:
        m_chat.Update();
        break;
    case 3:
        if (Fn4949a0(dt) != 0) {
            LoadingComplete();
            m_serverState = 4;
            m_timer = 0;
        }
        break;
    case 4:
    case 6: {
        int cnt = 0;
        int i;
        for (i = 0; i < 8; i++) {
            if (m_players[i].m_finished != 0)
                cnt++;
        }
        if (cnt == m_numPlayers)
            m_timer = m_timer - dt;
        if (m_timer < 0.0f) {
            if (m_serverState == 6)
                BroadcastSyncPulse();
            else
                ServerStartingRace();
            for (i = 0; i < 8; i++)
                m_players[i].m_finished = 0;
        }
        break;
    }
    }
}

// cNetworkControl::ServerStartingPreRace()  (OG 0x004943b0, 0x6b bytes; PS2 0x00304dc0) — only while in the
// pre-race wait state (@+0x60==2): broadcast a {0x15,0} "starting pre-race" message (type 0xb) to the local
// dest, then reset every one of the 8 player records (base @+0xe74, stride 0x334) -- ready-flag @+0xe78=1,
// finished-flag @+0xe74=0.
void cNetworkControl::ServerStartingPreRace()
{
    if (m_serverState == 2) {
        int msg[2];
        msg[0] = 0x15;
        msg[1] = 0;
        g_netManager->Send(msg, 8, 0xb, 0, m_tracker.GetTracker());
        for (int i = 0; i < 8; i++) {
            m_players[i].m_timerArmed = 1;
            m_players[i].m_timer = 0;
        }
    }
}

// cNetworkControl::StartServer()  (OG 0x004937f0, 0xb5 bytes; PS2 0x00303d80) — shut down any existing
// provider, build the default server name (a String24 seed with a 3-byte prefix from the config global
// @0x53e3bc), then try to host a session. On success: enter server state (1), set the advertised name
// ("TESTNAME"), reset the chat handler (@+0xb74), and register the server message handler. Returns the
// host-session result.
int cNetworkControl::StartServer()
{
    g_netManager->n15(0);
    m_serverName = String24(g_serverNameSeed);
    m_serverName.d[0] = ((char *)gpGameData)[4];
    m_serverName.d[1] = ((char *)gpGameData)[6];
    m_serverName.d[2] = ((char *)gpGameData)[8];
    int r = g_netManager->HostSession(&m_serverName);
    if (r != 0) {
        m_serverState = 1;
        g_netManager->SetPlayerName(g_serverTestName);
        m_chat.ClearLines();
        m_chat.ClearEditLine();
        g_netManager->n01((int)&ServerMessageHandler);
    }
    return r;
}

// The cNetworkControl singleton pointer at 0x005544b0. THIS TU's own typed view: the passthrough below
// loads it straight into ecx as the receiver of cNetworkControl::DeadPlayerCallback, which is what pins
// the type. NOTE src/menu/Menu.cpp and src/loadworld/LoadWorld.cpp declare the SAME address as
// `char *g_menuStateObj` ("menu session/state object"); that name looks like a mis-inference, and the
// server flag both files read at +0x5c is the same field cNetworkControl::GetMyDataFromGameManager uses.
// Flagged, not silently reconciled -- renaming a global across three TUs is a spine change.
extern cNetworkControl *g_networkControl;   // 0x005544b0

// DeadPlayerCallbackPassthrough(int, unsigned int)  (OG 0x00493740, 0x1a bytes, ends 0x00493759 then six
// `90`; PS2 DeadPlayerCallbackPassthrough__FiUi 0x00303c90, 0x34) — the __cdecl C-callback shim the
// network manager is handed via cNetworkManager::SetDeadPlayerCallback(void (*)(int, unsigned int)):
// forward to the singleton's method, guarded on the singleton existing. A FREE function (no `::` in the
// PS2 mangling `__FiUi`), so it ends in a bare `ret` and needs no header declaration.
void DeadPlayerCallbackPassthrough(int player, unsigned int time)
{
    if (g_networkControl != 0)
        g_networkControl->DeadPlayerCallback(player, time);
}

// cNetworkControl::DeadPlayerCallback(int, unsigned int)  (OG 0x00493760, 0x8f bytes; PS2 0x00303cd0) —
// a player died: find their slot in the 8-entry player table (ids @+0xe50, stride 0x334; -1 when absent),
// stamp their death time @+0xe7c with the current network tick + `time`, then broadcast a 3-word
// {0x19, player, deathTime} packet. The tick+time expression is evaluated TWICE (once for the table
// store, once into the packet) — the OG does not cache it in a local. Body-confirmed vs PS2 0x303cd0
// (PS2 net-manager slot +0x50 == PC +0x48, the documented PS2 = PC + 8).
void cNetworkControl::DeadPlayerCallback(int player, unsigned int time)
{
    sNetPlayer *slot = m_players;
    int idx = 0;
    do {
        if (slot->m_id == player)
            goto found;
        idx++;
        slot++;
    } while (idx < 8);
    idx = -1;
found:
    m_players[idx].m_deathTime = ((cNCTickSource *)g_controlInterface)->tick + time;

    int msg[3];
    msg[0] = 0x19;
    msg[1] = player;
    msg[2] = ((cNCTickSource *)g_controlInterface)->tick + time;
    int dest = m_tracker.GetTracker();
    g_netManager->Send(&msg, 0xc, 0x4b, 0, dest);
}

// The broadcast message layout: a type tag, the payload, and a "was a specific destination given" flag.
// Send() is called with &msg and a literal 0x1c, which is exactly 4 + sizeof(sPlayerName) + 4.
struct sBroadcastNameMsg {
    int         type;
    sPlayerName name;
    int         direct;
};

// cNetworkControl::BroadcastMyName(int)  (OG 0x004940c0, 0xa6 bytes; PS2 0x00304a70, 268B) -- send this
// station's player name to `dest` (-1 = broadcast to everyone). Find our own slot by scanning the 8 player
// records (id @+0xe50, stride 0x334) for the local player id, take that record's name (@+0xe54), and send.
// The message type is 3 when a specific destination was given and 0x4b when broadcasting -- the OG computes
// that BRANCHLESSLY as `(-(dest != -1) & 0xffffffb8) + 0x4b`, which is MSVC's own lowering of the ternary.
// A miss leaves the index at -1, so the copy reads the record BEFORE the table; that is what the OG does.
// Body-confirmed 1:1 against the twin, which names every callee (sPlayerName ctor, GetLocalPlayerId at
// vtable +0x60, cPacketTracker::GetTracker on this+0x2804, and Send at vtable +0x48).
void cNetworkControl::BroadcastMyName(int dest)
{
    sBroadcastNameMsg msg;
    msg.type = 4;
    int id = g_netManager->GetLocalPlayerId();
    // A `for` (test at the top), NOT a do-while: the do-while form lets MSVC ROTATE the loop and peel the
    // first `*p` load out above it, where the OG tests in place and uses a bottom `jl` back-edge.
    int i;
    sNetPlayer *p = m_players;
    for (i = 0; i < 8; i++) {
        if (p->m_id == id)
            goto found;
        p++;
    }
    i = -1;
found:
    msg.name = m_players[i].m_name;
    msg.direct = (dest != -1);
    int localDest = m_tracker.GetTracker();
    g_netManager->Send(&msg, 0x1c, dest != -1 ? 3 : 0x4b, dest, localDest);
}

// cNetworkControl::~cNetworkControl() [scalar deleting destructor]  (OG 0x00493690, 0x31 bytes) -- MSVC
// ??_G. ANCHORED BY THE .rdata VTABLE: it is slot 0 of 0x005342bc, and that vtable is provably
// cNetworkControl's (slot 6 = cNetworkControl::UpdateObject 0x00493a40). That entry is the ONLY dword in
// the entire image pointing at 0x00493690. Containment agrees: cNetworkControl::GetObjectSize 0x00493680
// and cNetworkControl::ClearNetPlayerData 0x004936d0 bracket it, both rows of this file.
//
// **THE CLASS'S OWN ~cNetworkControl IS INLINED INTO THE ??_G** -- there is no call to a separate
// out-of-line dtor, so the teardown is written out here in OG order: restore the vptr, destroy the member
// @+0xdc0, then chain the cObject base dtor 0x004a2ed0. The OG hoists the member's `lea ecx` above the
// vptr store, which is scheduling, not source order.
// 27.11.2026: the member @+0xdc0 is m_chat.m_keyboard (cChatHandler @+0xb74 + 0x24c); its empty
// out-of-line ~cKeyboardBuffer (PS2 0x305e00) is what folds onto the bare-`c3` hub 0x00479030. The
// teardown is now the class's REAL inline virtual destructor, invoked non-virtually (qualified call), so
// the vptr store references the compiler's own cNetworkControl vtable instead of a pinned placeholder.
void *cNetworkControl::ScalarDeletingDtor(char flags)
{
    this->cNetworkControl::~cNetworkControl();
    if (flags & 1) operator delete(this);
    return this;
}
