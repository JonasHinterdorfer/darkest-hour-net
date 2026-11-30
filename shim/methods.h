/* Vtable layouts (method index, name, argument count excluding `this`).
 * Every DirectPlay 4 / Lobby 3 method on x86 is __stdcall and takes only
 * 32-bit arguments, so wrappers can be generated from the argument count.
 * Order verified against mingw-w64 dplay.h / dplobby.h. Slots 0-2 (IUnknown)
 * are handled by hand. */

/* IDirectPlay2 -> IDirectPlay3 -> IDirectPlay4 (A and W share the layout). */
#define DP_METHODS(M) \
    M(3,  AddPlayerToGroup, 2)          \
    M(4,  Close, 0)                     \
    M(5,  CreateGroup, 5)               \
    M(6,  CreatePlayer, 6)              \
    M(7,  DeletePlayerFromGroup, 2)     \
    M(8,  DestroyGroup, 1)              \
    M(9,  DestroyPlayer, 1)             \
    M(10, EnumGroupPlayers, 5)          \
    M(11, EnumGroups, 4)                \
    M(12, EnumPlayers, 4)               \
    M(13, EnumSessions, 5)              \
    M(14, GetCaps, 2)                   \
    M(15, GetGroupData, 4)              \
    M(16, GetGroupName, 3)              \
    M(17, GetMessageCount, 2)           \
    M(18, GetPlayerAddress, 3)          \
    M(19, GetPlayerCaps, 3)             \
    M(20, GetPlayerData, 4)             \
    M(21, GetPlayerName, 3)             \
    M(22, GetSessionDesc, 2)            \
    M(23, Initialize, 1)                \
    M(24, Open, 2)                      \
    M(25, Receive, 5)                   \
    M(26, Send, 5)                      \
    M(27, SetGroupData, 4)              \
    M(28, SetGroupName, 3)              \
    M(29, SetPlayerData, 4)             \
    M(30, SetPlayerName, 3)             \
    M(31, SetSessionDesc, 2)            \
    M(32, AddGroupToGroup, 2)           \
    M(33, CreateGroupInGroup, 6)        \
    M(34, DeleteGroupFromGroup, 2)      \
    M(35, EnumConnections, 4)           \
    M(36, EnumGroupsInGroup, 5)         \
    M(37, GetGroupConnectionSettings, 4)\
    M(38, InitializeConnection, 2)      \
    M(39, SecureOpen, 4)                \
    M(40, SendChatMessage, 4)           \
    M(41, SetGroupConnectionSettings, 3)\
    M(42, StartSession, 2)              \
    M(43, GetGroupFlags, 2)             \
    M(44, GetGroupParent, 2)            \
    M(45, GetPlayerAccount, 4)          \
    M(46, GetPlayerFlags, 2)            \
    M(47, GetGroupOwner, 2)             \
    M(48, SetGroupOwner, 2)             \
    M(49, SendEx, 9)                    \
    M(50, GetMessageQueue, 5)           \
    M(51, CancelMessage, 2)             \
    M(52, CancelPriority, 3)
#define DP_NSLOTS 53

/* IDirectPlayLobby -> 2 -> 3 */
#define LOBBY_METHODS(M) \
    M(3,  Connect, 3)                   \
    M(4,  CreateAddress, 6)             \
    M(5,  EnumAddress, 4)               \
    M(6,  EnumAddressTypes, 4)          \
    M(7,  EnumLocalApplications, 3)     \
    M(8,  GetConnectionSettings, 3)     \
    M(9,  ReceiveLobbyMessage, 5)       \
    M(10, RunApplication, 4)            \
    M(11, SendLobbyMessage, 4)          \
    M(12, SetConnectionSettings, 3)     \
    M(13, SetLobbyMessageEvent, 3)      \
    M(14, CreateCompoundAddress, 4)     \
    M(15, ConnectEx, 4)                 \
    M(16, RegisterApplication, 2)       \
    M(17, UnregisterApplication, 2)     \
    M(18, WaitForConnectionSettings, 1)
#define LOBBY_NSLOTS 19

/* Parameter-list helpers by arity: P = params, T = types, A = call args, L = initializer list. */
#define P0
#define P1 , DWORD a1
#define P2 P1, DWORD a2
#define P3 P2, DWORD a3
#define P4 P3, DWORD a4
#define P5 P4, DWORD a5
#define P6 P5, DWORD a6
#define P7 P6, DWORD a7
#define P8 P7, DWORD a8
#define P9 P8, DWORD a9
#define T0
#define T1 , DWORD
#define T2 T1, DWORD
#define T3 T2, DWORD
#define T4 T3, DWORD
#define T5 T4, DWORD
#define T6 T5, DWORD
#define T7 T6, DWORD
#define T8 T7, DWORD
#define T9 T8, DWORD
#define A0
#define A1 , a1
#define A2 A1, a2
#define A3 A2, a3
#define A4 A3, a4
#define A5 A4, a5
#define A6 A5, a6
#define A7 A6, a7
#define A8 A7, a8
#define A9 A8, a9
#define L0 0
#define L1 a1
#define L2 L1, a2
#define L3 L2, a3
#define L4 L3, a4
#define L5 L4, a5
#define L6 L5, a6
#define L7 L6, a7
#define L8 L7, a8
#define L9 L8, a9

