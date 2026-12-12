#pragma once
#include <cstdint>

namespace vicemp {

constexpr uint32_t kProtoMagic   = 0x564D5033u;  // "VMP3"
constexpr uint16_t kDefaultPort  = 27777;
constexpr uint16_t kLanDiscPort  = 27778;
constexpr uint16_t kWebPort      = 8080;
constexpr int      kMaxPlayers   = 16;
constexpr uint32_t kUnarmedHash  = 0x5595784Fu;
constexpr uint32_t kCashItemHash = 0x7C407083u;  // joaat("currency_cash")

enum MsgType : uint8_t {
    MSG_HELLO        = 1,
    MSG_WELCOME      = 2,
    MSG_PLAYER_STATE = 3,
    MSG_WORLD_SYNC   = 4,
    MSG_PLAYER_LEFT  = 5,
    MSG_BYE          = 6,
    MSG_ADMIN_CMD    = 7,
    MSG_SERVER_EVENT = 8,
    MSG_LAN_DISCOVER = 9,
    MSG_LAN_INFO     = 10,
    MSG_PING         = 11,
    MSG_PONG         = 12,
    MSG_CHAT         = 13
};

enum PlayerRole : uint8_t {
    ROLE_PLAYER = 0,
    ROLE_VIP    = 1,
    ROLE_ADMIN  = 2
};

enum PlayerFlags : uint8_t {
    PFLAG_IN_VEH    = 1 << 0,
    PFLAG_IS_DRIVER = 1 << 1,
    PFLAG_SHOOTING  = 1 << 2,
    PFLAG_AIMING    = 1 << 3,
    PFLAG_DEAD      = 1 << 4,
    PFLAG_IS_ADMIN  = 1 << 5,
    PFLAG_IS_VIP    = 1 << 6
};

enum AdminCmdId : uint8_t {
    ACMD_BRING_ALL         = 1,
    ACMD_SET_TIME          = 2,
    ACMD_TOGGLE_PVP        = 3,
    ACMD_HEAL_ALL          = 4,
    ACMD_GIVE_MONEY_ALL    = 5,
    ACMD_ANNOUNCE          = 6,
    ACMD_BRING_PLAYER      = 7,
    ACMD_HEAL_PLAYER       = 8,
    ACMD_GIVE_MONEY_PLAYER = 9,
    ACMD_KICK_PLAYER       = 10,
    ACMD_BAN_PLAYER        = 11,
    ACMD_SET_SPAWN         = 12,
    ACMD_REPAIR_ALL_VEH    = 13,
    ACMD_SET_ROLE          = 14,
    ACMD_CHAT_BROADCAST    = 15,
    ACMD_PAYCHECK          = 16,
    ACMD_SYNC_SERVER_INFO  = 17
};

#pragma pack(push, 1)

struct MsgHeader {
    uint32_t magic;
    uint8_t  type;
    uint8_t  playerId;
    uint16_t seq;
};

struct PktHello {
    MsgHeader h;
    char name[24];
    char adminPass[24];
};

struct PktWelcome {
    MsgHeader h;
    uint8_t  assignedId;
    uint8_t  role;         // PlayerRole
    uint8_t  pvpAllowed;
    uint8_t  maxPlayers;
    uint8_t  clockHour;
    uint8_t  clockMin;
    uint8_t  onlineCount;
    uint8_t  forceSpawn;   // 1 = teleporta jogador para spawnX/Y/Z ao conectar
    int64_t  money;
    float    spawnX, spawnY, spawnZ;
    char     serverName[40];
    char     welcomeMsg[64];
    char     gameMode[24];
};

struct PktPing {
    MsgHeader h;
    uint32_t  clientMs;
};

struct PktChat {
    MsgHeader h;
    char      text[80];
};

struct PktPlayerState {
    MsgHeader h;
    uint8_t  flags;
    int8_t   vehSeat;
    uint8_t  clockHour;
    uint8_t  clockMin;

    float posX, posY, posZ;
    float heading;
    float speed;

    uint64_t pedModel;
    uint32_t weaponHash;
    int32_t  health;
    int32_t  maxHealth;

    float aimX, aimY, aimZ;

    uint32_t vehNetId;
    uint64_t vehModel;
    float vehX, vehY, vehZ;
    float vehHeading;
    float vehSpeed;
    char  zoneName[24];
};

struct PktWorldSync {
    MsgHeader h;
    uint8_t  remoteId;
    uint8_t  flags;
    int8_t   vehSeat;
    uint8_t  onlineCount;
    uint8_t  clockHour;
    uint8_t  clockMin;
    uint8_t  pvpAllowed;
    uint8_t  role;

    char     name[24];
    char     zoneName[24];
    float posX, posY, posZ;
    float heading;
    float speed;

    uint64_t pedModel;
    uint32_t weaponHash;
    int32_t  health;
    int32_t  maxHealth;

    float aimX, aimY, aimZ;

    uint32_t vehNetId;
    uint64_t vehModel;
    float vehX, vehY, vehZ;
    float vehHeading;
    float vehSpeed;
};

struct PktPlayerLeft {
    MsgHeader h;
    uint8_t remoteId;
    uint8_t onlineCount;
    uint8_t pad[2];
    char    name[24];
};

struct PktAdminCmd {
    MsgHeader h;
    uint8_t cmd;
    uint8_t targetId;
    uint8_t arg1;
    uint8_t arg2;
    int32_t amount;
    float   x, y, z;
    char    text[80];
};

struct PktServerEvent {
    MsgHeader h;
    uint8_t cmd;
    uint8_t arg1;
    uint8_t arg2;
    uint8_t pad;
    int32_t amount;
    float   x, y, z;
    char    text[96];
};

struct PktLanDiscover {
    MsgHeader h;
};

struct PktLanInfo {
    MsgHeader h;
    uint16_t gamePort;
    uint8_t  onlineCount;
    uint8_t  maxPlayers;
    char     serverName[40];
    char     gameMode[24];
};

#pragma pack(pop)

}  // namespace vicemp
