// ViceMP.asi v3.0 PRO - Plugin Cliente Multiplayer Online / RP / LAN para GTA VI (1.0.2.1).
// Recursos v3.0:
// - Protocolo VMP3 sincronizado com ViceMP_Server.exe v3.0 PRO + Painel Web txAdmin (http://localhost:8080)
// - Banner de Boas-Vindas ao conectar ("SEJA BEM-VINDO AO SERVIDOR [NOME]" + Modo + Mensagem)
// - Sincronização de Spawn Oficial ao entrar (traz todos para o ponto do servidor)
// - Detector de Região de Leonida em tempo real (Vice City, Vice Beach, Leonida Keys, Port Gellhorn, etc.)
// - Chat RP Global na tela + envio pelo menu
// - Sistema de Cargos ([ADMIN] dourado, [VIP] roxo neon, [PLAYER] ciano) + contas persistentes
// - Reparo Global de Veículos, Paycheck automático, Auto-Reconexão, Blips no Mapa e NetID de Veículos
// - Painel de Administração completo + Lista de Jogadores Online em tempo real

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>

#include "kerosene_addon.h"
#include "coop_engine.h"
#include "vicemp_proto.h"

namespace {
using namespace coop_eng;
using namespace vicemp;

// ---- Spawner de Veículos + Cash Async + Blips de Mapa GTA VI 1.0.2.1 ------------------------------
namespace vmp_veh {
constexpr uint64_t kVehTask = 0xB160382E3F59FF92ull;
constexpr uint64_t kCreateVeh = 0xE964952958DEF7B3ull;

inline bool createVehicleSafe(uint64_t key, Vector3 pos, float headRad, Vehicle* out) {
    *out = Vehicle{};
    if (getGameVersion() != vspawn::kBuild || !vspawn::imageRange()) return false;
    uint64_t prog = vspawn::currentProgram();
    if (!prog) return false;
    uint32_t token = vspawn::tokenFor(prog, kVehTask);
    if (!token) return false;
    uint64_t cells[14] = {key, 0, 0, 0xFFFFFFFF00000000ull};
    memcpy(&cells[4], &pos, 12);
    memcpy(&cells[6], &headRad, 4);
    cells[7] = 0x10100;
    cells[10] = 0xBF80000000000000ull;
    cells[13] = token;
    nativeInit(kCreateVeh);
    for (uint64_t c : cells) nativePush64(c);
    uint64_t task = nativeCall()[0];
    if (!readable(task, 0x40)) return false;
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(vspawn::g_imgLo + vspawn::kPinRva)(holder, reinterpret_cast<void*>(task));
    uint32_t handle = uint32_t(holder[0]);
    if (!handle) return false;
    for (int frame = 0; frame < 240; ++frame) {
        uint64_t at = vspawn::resolveStrong(handle);
        if (at && readable(at, 0x40)) {
            const uint64_t* q = reinterpret_cast<const uint64_t*>(at);
            if (((q[2] >> 16) & 0xFF) == 5) {
                uint64_t err = q[4], a = q[5], b = q[6];
                reinterpret_cast<void (*)(void*, void*)>(vspawn::g_imgLo + vspawn::kUnpinRva)(holder, nullptr);
                if (err) return false;
                out->a = a; out->b = b;
                ENTITY::SET_ENTITY_VISIBLE(*out, TRUE);
                return out->valid() && exists(*out);
            }
        }
        WAIT(0);
    }
    return false;
}

inline void deleteVehicleSafe(Vehicle& v) {
    if (!exists(v)) { v = Vehicle{}; return; }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);
    Entity ref = v;
    VEHICLE::DELETE_VEHICLE(reinterpret_cast<Any>(&ref));
    if (ENTITY::DOES_ENTITY_EXIST(v)) { ref = v; ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref)); }
    v = Vehicle{};
}

// Credita dinheiro real no inventário do personagem (worker fiber apenas!)
inline bool giveCashAsync(const Ped& p, int amount) {
    if (!p.valid() || amount <= 0 || getGameVersion() != vspawn::kBuild || !vspawn::imageRange()) return false;
    uint64_t prog = vspawn::currentProgram();
    if (!prog) return false;
    uint32_t token = vspawn::tokenFor(prog, kVehTask);
    if (!token) return false;
    uint64_t c3 = uint64_t(uint32_t(amount)) | (0xFFFFFFFFull << 32);
    uint64_t c4 = 0xE4DF46D5ull << 32;  // joaat("default")
    uint64_t b[6] = {0, 0, kCashItemHash, c3, c4, 1};
    nativeInit(0xF6B90B9A3B4F8493ull);
    nativePush64(p.a); nativePush64(p.b);
    for (uint64_t c : b) nativePush64(c);
    nativePush64(0); nativePush64(token);
    uint64_t task = nativeCall()[0];
    if (!readable(task, 0x40)) return false;
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(vspawn::g_imgLo + vspawn::kPinRva)(holder, reinterpret_cast<void*>(task));
    if (!uint32_t(holder[0])) return true;
    for (int f = 0; f < 45; ++f) {
        uint64_t at = vspawn::resolveStrong(uint32_t(holder[0]));
        if (at && readable(at, 0x40) && (((reinterpret_cast<const uint64_t*>(at)[2] >> 16) & 0xFF) >= 5)) {
            reinterpret_cast<void (*)(void*, void*)>(vspawn::g_imgLo + vspawn::kUnpinRva)(holder, nullptr);
            return true;
        }
        WAIT(0);
    }
    return true;
}
}  // namespace vmp_veh

namespace vmp_blip {
constexpr uint32_t kBlipStyleDefault = 0x6C44D695u;
inline int addAt(Vector3 pos) {
    if (!nativeExists(0x09692FFDAAB262ACull)) return 0;
    int b = MAP::BLIP_ADD_FOR_COORDS(kBlipStyleDefault, pos);
    if (b && nativeExists(0xF812ADA38B08B2CDull)) HUD::SET_BLIP_SCALE(b, 0.9f);
    return b;
}
inline void moveTo(int blip, Vector3 pos) {
    if (blip && HUD::DOES_BLIP_EXIST(blip)) HUD::SET_BLIP_COORDS(blip, pos);
}
inline void remove(int& blip) {
    if (!blip) return;
    if (HUD::DOES_BLIP_EXIST(blip)) {
        alignas(16) uint64_t cell[2] = {uint64_t(uint32_t(blip)), 0};
        HUD::REMOVE_BLIP(Any(reinterpret_cast<uintptr_t>(cell)));
    }
    blip = 0;
}
}  // namespace vmp_blip

// Estimador de Região de Leonida pelas coordenadas do mapa
const char* estimateZone(Vector3 p) {
    if (p.y < -2800.0f) return "Leonida Keys";
    if (p.x > 1600.0f && p.y < 1400.0f) return "Vice Beach";
    if (p.x > -400.0f && p.y > -2800.0f && p.y < 1800.0f) return "Vice City";
    if (p.x < -1600.0f && p.y < 1200.0f) return "Port Gellhorn";
    if (p.y >= 1800.0f && p.x > 500.0f) return "Ambrosia";
    if (p.y >= 2600.0f) return "Mount Kalaga";
    if (p.x <= -400.0f && p.y >= -1500.0f && p.y < 1800.0f) return "Grassrivers";
    return "Estado de Leonida";
}

const char* roleTag(uint8_t r) {
    if (r == ROLE_ADMIN) return "ADMIN";
    if (r == ROLE_VIP)   return "VIP";
    return "PLAYER";
}

uint32_t roleColor(uint8_t r) {
    if (r == ROLE_ADMIN) return 0xFFD24CFF;  // Dourado
    if (r == ROLE_VIP)   return 0xE066FFFF;  // Roxo Neon
    return 0x00E5FFFF;                       // Ciano
}

// ---- Estado de Cada Jogador Remoto ----------------------------------------------------------------
struct RemotePeer {
    bool active = false;
    uint8_t id = 0;
    double lastSeen = 0.0;
    PktWorldSync pkt{};

    Ped ped{};
    uint64_t pedModel = 0;
    uint32_t wepHash = 0;
    bool spawningPed = false;
    bool wasMoving = false;
    double lastWalkAt = 0.0;
    double lastShotAt = 0.0;

    Vehicle veh{};
    uint32_t vehNetId = 0;
    uint64_t vehModel = 0;
    bool spawningVeh = false;
    Vector3 interpVehPos{};
    bool interpVehInit = false;

    int blip = 0;
};

struct ChatLine {
    char text[112] = "";
    double until = 0.0;
    uint32_t color = 0xFFFFFFFF;
};

// ---- Estado Global --------------------------------------------------------------------------------
const KeroseneApiV1* g_api = nullptr;
KeroItem g_connectToggle = 0;
KeroItem g_ipItem = 0;
KeroItem g_portItem = 0;

bool g_wantConnected = false;
bool g_connected = false;
uint8_t g_myRole = ROLE_PLAYER;
bool g_pvpAllowed = false;
bool g_syncClock = true;
bool g_syncSpawnOnJoin = true;
bool g_showHud = true;
bool g_showBlips = true;
bool g_showSelfNick = true;

uint8_t g_myId = 0;
uint8_t g_onlineCount = 0;
uint8_t g_maxPlayers = 16;
int64_t g_myMoney = 0;
int g_pingMs = 0;
int g_adminTargetId = 1;
Vector3 g_serverSpawn = {0.0f, 0.0f, 0.0f};
bool g_hasServerSpawn = false;
char g_serverName[40] = "Nenhum";
char g_welcomeMsg[64] = "";
char g_gameMode[24]   = "RP + Historia";
char g_myZone[24]     = "Leonida";

char g_playerName[24] = "Henrique";
char g_serverIp[64]   = "127.0.0.1";
int  g_serverPort     = kDefaultPort;
char g_adminPass[24]  = "admin123";

// Banners na tela (Boas-Vindas + Anúncio Global)
char g_welcomeBannerTitle[80] = "";
char g_welcomeBannerSub[96]   = "";
double g_welcomeUntil = 0.0;

char g_announceText[96] = "";
double g_announceUntil = 0.0;

// Chat RP (últimas 5 mensagens)
constexpr int kMaxChatLines = 5;
ChatLine g_chatLines[kMaxChatLines];

// Descoberta LAN (estilo Minecraft)
char g_lanFoundIp[64] = "";
char g_lanFoundName[64] = "";
uint16_t g_lanFoundPort = kDefaultPort;
bool g_lanHasResult = false;
SOCKET g_lanSock = INVALID_SOCKET;
double g_lanScanUntil = 0.0;

SOCKET g_sock = INVALID_SOCKET;
sockaddr_in g_srvAddr{};
bool g_wsaInit = false;
uint16_t g_seq = 0;
double g_now = 0.0;
double g_lastHelloAt = 0.0;
double g_lastPingAt = 0.0;
double g_lastPongAt = 0.0;
double g_lastClockApply = 0.0;
bool g_prevF6 = false;

RemotePeer g_peers[kMaxPlayers];

void pushChatLine(const char* txt, uint32_t col = 0xFFFFFFFF) {
    if (!txt || !txt[0]) return;
    for (int i = 0; i < kMaxChatLines - 1; ++i) g_chatLines[i] = g_chatLines[i + 1];
    snprintf(g_chatLines[kMaxChatLines - 1].text, sizeof(g_chatLines[0].text), "%s", txt);
    g_chatLines[kMaxChatLines - 1].until = g_now + 14.0;
    g_chatLines[kMaxChatLines - 1].color = col;
}

void notifyPt(const char* fmt, ...) {
    if (!g_api) return;
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    g_api->notify(g_api->context, buf);
}

void ensureWsa() {
    if (g_wsaInit) return;
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) g_wsaInit = true;
}

void cleanupPeer(int idx) {
    if (idx < 0 || idx >= kMaxPlayers) return;
    RemotePeer& rp = g_peers[idx];
    if (exists(rp.ped)) deletePedSafe(rp.ped);
    if (exists(rp.veh)) vmp_veh::deleteVehicleSafe(rp.veh);
    vmp_blip::remove(rp.blip);
    rp = RemotePeer{};
}

void cleanupAllPeers() {
    for (int i = 0; i < kMaxPlayers; ++i) cleanupPeer(i);
}

void disconnectServer(bool notifyUser) {
    if (g_sock != INVALID_SOCKET) {
        if (g_connected) {
            MsgHeader bye{kProtoMagic, MSG_BYE, g_myId, ++g_seq};
            sendto(g_sock, reinterpret_cast<const char*>(&bye), sizeof(bye), 0,
                   reinterpret_cast<sockaddr*>(&g_srvAddr), sizeof(g_srvAddr));
        }
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
    }
    cleanupAllPeers();
    g_connected = false;
    g_myRole = ROLE_PLAYER;
    g_onlineCount = 0;
    g_pingMs = 0;
    if (notifyUser) notifyPt("ViceMP: Desconectado do servidor.");
}

bool startConnecting() {
    ensureWsa();
    disconnectServer(false);

    g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_sock == INVALID_SOCKET) return false;
    u_long nb = 1;
    ioctlsocket(g_sock, FIONBIO, &nb);

    memset(&g_srvAddr, 0, sizeof(g_srvAddr));
    g_srvAddr.sin_family = AF_INET;
    g_srvAddr.sin_port = htons(static_cast<uint16_t>(g_serverPort));
    if (inet_pton(AF_INET, g_serverIp, &g_srvAddr.sin_addr) != 1) {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        addrinfo* res = nullptr;
        if (getaddrinfo(g_serverIp, nullptr, &hints, &res) == 0 && res) {
            g_srvAddr.sin_addr = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
            freeaddrinfo(res);
        } else {
            closesocket(g_sock);
            g_sock = INVALID_SOCKET;
            notifyPt("ViceMP: Endereço IP inválido (%s)", g_serverIp);
            return false;
        }
    }
    g_lastHelloAt = -10.0;
    g_lastPongAt = g_now;
    notifyPt("ViceMP: Conectando em %s:%d...", g_serverIp, g_serverPort);
    return true;
}

void sendHello() {
    if (g_sock == INVALID_SOCKET) return;
    PktHello h{};
    h.h = {kProtoMagic, MSG_HELLO, 0, ++g_seq};
    snprintf(h.name, sizeof(h.name), "%s", g_playerName);
    snprintf(h.adminPass, sizeof(h.adminPass), "%s", g_adminPass);
    sendto(g_sock, reinterpret_cast<const char*>(&h), sizeof(h), 0,
           reinterpret_cast<sockaddr*>(&g_srvAddr), sizeof(g_srvAddr));
}

void sendPing() {
    if (g_sock == INVALID_SOCKET || !g_connected) return;
    PktPing p{};
    p.h = {kProtoMagic, MSG_PING, g_myId, ++g_seq};
    p.clientMs = GetTickCount();
    sendto(g_sock, reinterpret_cast<const char*>(&p), sizeof(p), 0,
           reinterpret_cast<sockaddr*>(&g_srvAddr), sizeof(g_srvAddr));
}

void sendChatMsg(const char* text) {
    if (!g_connected || g_sock == INVALID_SOCKET || !text || !text[0]) return;
    PktChat c{};
    c.h = {kProtoMagic, MSG_CHAT, g_myId, ++g_seq};
    snprintf(c.text, sizeof(c.text), "%s", text);
    sendto(g_sock, reinterpret_cast<const char*>(&c), sizeof(c), 0,
           reinterpret_cast<sockaddr*>(&g_srvAddr), sizeof(g_srvAddr));
}

void startLanScan() {
    ensureWsa();
    if (g_lanSock != INVALID_SOCKET) { closesocket(g_lanSock); g_lanSock = INVALID_SOCKET; }
    g_lanSock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_lanSock == INVALID_SOCKET) return;
    BOOL bc = TRUE;
    setsockopt(g_lanSock, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bc), sizeof(bc));
    u_long nb = 1;
    ioctlsocket(g_lanSock, FIONBIO, &nb);

    PktLanDiscover disc{};
    disc.h = {kProtoMagic, MSG_LAN_DISCOVER, 0, ++g_seq};
    for (const char* dst : {"255.255.255.255", "127.0.0.1"}) {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(kLanDiscPort);
        inet_pton(AF_INET, dst, &to.sin_addr);
        sendto(g_lanSock, reinterpret_cast<const char*>(&disc), sizeof(disc), 0,
               reinterpret_cast<sockaddr*>(&to), sizeof(to));
    }
    g_lanHasResult = false;
    g_lanScanUntil = g_now + 3.0;
    notifyPt("ViceMP: Procurando servidores na rede local (LAN)...");
}

void pollLanScan() {
    if (g_lanSock == INVALID_SOCKET) return;
    char buf[256];
    sockaddr_in from{};
    int flen = sizeof(from);
    int n = recvfrom(g_lanSock, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &flen);
    if (n >= int(sizeof(PktLanInfo))) {
        const auto* info = reinterpret_cast<const PktLanInfo*>(buf);
        if (info->h.magic == kProtoMagic && info->h.type == MSG_LAN_INFO) {
            inet_ntop(AF_INET, &from.sin_addr, g_lanFoundIp, sizeof(g_lanFoundIp));
            g_lanFoundPort = info->gamePort;
            snprintf(g_lanFoundName, sizeof(g_lanFoundName), "%s [%s] (%u/%u)",
                     info->serverName, info->gameMode, info->onlineCount, info->maxPlayers);
            g_lanHasResult = true;
            snprintf(g_serverIp, sizeof(g_serverIp), "%s", g_lanFoundIp);
            g_serverPort = g_lanFoundPort;
            if (g_api && g_ipItem) g_api->item_set_text(g_api->context, g_ipItem, g_serverIp);
            if (g_api && g_portItem) g_api->item_set_int(g_api->context, g_portItem, g_serverPort);
            notifyPt("Servidor LAN encontrado: %s (%s:%u)!", g_lanFoundName, g_lanFoundIp, g_lanFoundPort);
            closesocket(g_lanSock);
            g_lanSock = INVALID_SOCKET;
            return;
        }
    }
    if (g_now > g_lanScanUntil) {
        closesocket(g_lanSock);
        g_lanSock = INVALID_SOCKET;
        if (!g_lanHasResult) notifyPt("Nenhum servidor ViceMP v3.0 encontrado na LAN.");
    }
}

void giveCashWorker(void* user) {
    int amount = static_cast<int>(reinterpret_cast<intptr_t>(user));
    Ped me = PLAYER::PLAYER_PED_ID();
    if (exists(me) && amount > 0) vmp_veh::giveCashAsync(me, amount);
}

void spawnPeerPedJob(void* user) {
    int idx = static_cast<int>(reinterpret_cast<intptr_t>(user));
    if (idx < 0 || idx >= kMaxPlayers) return;
    RemotePeer& rp = g_peers[idx];
    if (!rp.active) { rp.spawningPed = false; return; }

    uint64_t wantKey = rp.pkt.pedModel;
    Vector3 pos = vec(rp.pkt.posX, rp.pkt.posY, rp.pkt.posZ);
    float head = rp.pkt.heading;
    if (exists(rp.ped)) deletePedSafe(rp.ped);

    Ped created{};
    if (wantKey && modelIsPed(wantKey)) {
        loadModel(wantKey, 4000);
        createPedSafe(wantKey, pos, head, &created);
        releaseModel(wantKey);
    }
    if (!exists(created)) {
        uint64_t fb = modelKey("cs_the_hitman");
        loadModel(fb, 4000);
        createPedSafe(fb, pos, head, &created);
        releaseModel(fb);
    }

    if (exists(created)) {
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(created, TRUE, TRUE);
        ENTITY::SET_ENTITY_VISIBLE(created, TRUE);
        ENTITY::SET_ENTITY_INVINCIBLE(created, g_pvpAllowed ? FALSE : TRUE);
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(created, TRUE);
        PED::SET_PED_KEEP_TASK(created, TRUE);
        PED::SET_PED_CAN_RAGDOLL(created, FALSE);
        LAW::_SET_PED_LAW_BEHAVIOUR(created, 0);
        Hash p1Side = PED::GET_PED_RELATIONSHIP_GROUP_HASH(PLAYER::PLAYER_PED_ID());
        if (p1Side && !g_pvpAllowed) {
            PED::SET_PED_RELATIONSHIP_GROUP_HASH(created, p1Side);
            ENTITY::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(created, FALSE, p1Side);
        }
        rp.ped = created;
        rp.pedModel = wantKey;
        rp.wepHash = 0;
    }
    rp.spawningPed = false;
}

void spawnPeerVehJob(void* user) {
    int idx = static_cast<int>(reinterpret_cast<intptr_t>(user));
    if (idx < 0 || idx >= kMaxPlayers) return;
    RemotePeer& rp = g_peers[idx];
    if (!rp.active) { rp.spawningVeh = false; return; }

    uint64_t wantKey = rp.pkt.vehModel;
    Vector3 vpos = vec(rp.pkt.vehX, rp.pkt.vehY, rp.pkt.vehZ);
    float vhead = rp.pkt.vehHeading;
    if (exists(rp.veh)) vmp_veh::deleteVehicleSafe(rp.veh);

    Vehicle created{};
    if (wantKey) {
        loadModel(wantKey, 4000);
        vmp_veh::createVehicleSafe(wantKey, vpos, vhead, &created);
        releaseModel(wantKey);
    }
    if (exists(created)) {
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(created, TRUE, TRUE);
        ENTITY::SET_ENTITY_INVINCIBLE(created, TRUE);
        VEHICLE::SET_VEHICLE_ENGINE_ON(created, TRUE, TRUE, FALSE);
        rp.veh = created;
        rp.vehModel = wantKey;
        rp.vehNetId = rp.pkt.vehNetId;
        rp.interpVehPos = vpos;
        rp.interpVehInit = true;
    }
    rp.spawningVeh = false;
}

void sendLocalPlayerState(const Ped& me) {
    if (g_sock == INVALID_SOCKET || !g_connected || !exists(me)) return;
    PktPlayerState st{};
    st.h = {kProtoMagic, MSG_PLAYER_STATE, g_myId, ++g_seq};

    Vector3 p = coords(me);
    st.posX = p.x; st.posY = p.y; st.posZ = p.z;
    st.heading = heading(me);
    st.speed = ENTITY::GET_ENTITY_SPEED(me);
    st.pedModel = modelOf(me);
    st.health = ENTITY::GET_ENTITY_HEALTH(me);
    st.maxHealth = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE);
    st.clockHour = static_cast<uint8_t>(CLOCK::GET_CLOCK_HOURS());
    st.clockMin = static_cast<uint8_t>(CLOCK::GET_CLOCK_MINUTES());

    snprintf(g_myZone, sizeof(g_myZone), "%s", estimateZone(p));
    snprintf(st.zoneName, sizeof(st.zoneName), "%s", g_myZone);

    Hash curWep = WEAPON::GET_BEST_PED_WEAPON(me, FALSE, FALSE);
    alignas(16) uint32_t outWep[4] = {};
    if (WEAPON::GET_CURRENT_PED_WEAPON(me, reinterpret_cast<Any>(outWep), 0, FALSE) && outWep[0])
        curWep = outWep[0];
    st.weaponHash = curWep;

    if (PED::IS_PED_SHOOTING(me)) st.flags |= PFLAG_SHOOTING;
    if (PLAYER::IS_PLAYER_FREE_AIMING(PLAYER::GET_PLAYER_INDEX())) st.flags |= PFLAG_AIMING;
    if (ENTITY::IS_ENTITY_DEAD(me)) st.flags |= PFLAG_DEAD;

    Vector3 camPos = CAM::GET_FINAL_RENDERED_CAM_COORD();
    Vector3 camRot = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    Vector3 camDir = cam::dirFrom(camRot, cam::isDegrees());
    st.aimX = camPos.x + camDir.x * 35.0f;
    st.aimY = camPos.y + camDir.y * 35.0f;
    st.aimZ = camPos.z + camDir.z * 35.0f;

    Vehicle v = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (exists(v)) {
        st.flags |= PFLAG_IN_VEH;
        st.vehModel = modelOf(v);
        Vector3 vp = coords(v);
        st.vehX = vp.x; st.vehY = vp.y; st.vehZ = vp.z;
        st.vehHeading = heading(v);
        st.vehSpeed = ENTITY::GET_ENTITY_SPEED(v);
        st.vehSeat = -1;
        for (int s = -1; s < 6; ++s) {
            if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, s) == me) {
                st.vehSeat = static_cast<int8_t>(s);
                if (s == -1) st.flags |= PFLAG_IS_DRIVER;
                break;
            }
        }
    }

    sendto(g_sock, reinterpret_cast<const char*>(&st), sizeof(st), 0,
           reinterpret_cast<sockaddr*>(&g_srvAddr), sizeof(g_srvAddr));
}

void sendAdminCmd(uint8_t cmd, uint8_t targetId = 0, uint8_t a1 = 0, uint8_t a2 = 0, int32_t amount = 0,
                  Vector3 pos = {}, const char* text = nullptr) {
    if (!g_connected || g_myRole != ROLE_ADMIN || g_sock == INVALID_SOCKET) {
        return notifyPt("Apenas Administradores conectados podem usar este comando.");
    }
    PktAdminCmd ac{};
    ac.h = {kProtoMagic, MSG_ADMIN_CMD, g_myId, ++g_seq};
    ac.cmd = cmd; ac.targetId = targetId; ac.arg1 = a1; ac.arg2 = a2;
    ac.amount = amount;
    ac.x = pos.x; ac.y = pos.y; ac.z = pos.z;
    if (text) snprintf(ac.text, sizeof(ac.text), "%s", text);
    sendto(g_sock, reinterpret_cast<const char*>(&ac), sizeof(ac), 0,
           reinterpret_cast<sockaddr*>(&g_srvAddr), sizeof(g_srvAddr));
}

void pollServerPackets(const Ped& me) {
    if (g_sock == INVALID_SOCKET) return;
    char buf[1024];
    for (int burst = 0; burst < 32; ++burst) {
        int n = recvfrom(g_sock, buf, sizeof(buf), 0, nullptr, nullptr);
        if (n < int(sizeof(MsgHeader))) break;
        const auto* hdr = reinterpret_cast<const MsgHeader*>(buf);
        if (hdr->magic != kProtoMagic) continue;

        if (hdr->type == MSG_PONG && n >= int(sizeof(PktPing))) {
            const auto* pg = reinterpret_cast<const PktPing*>(buf);
            DWORD diff = GetTickCount() - pg->clientMs;
            g_pingMs = std::min(999, int(diff));
            g_lastPongAt = g_now;
        } else if (hdr->type == MSG_WELCOME && n >= int(sizeof(PktWelcome))) {
            const auto* w = reinterpret_cast<const PktWelcome*>(buf);
            const bool firstJoin = !g_connected;
            g_connected = true;
            g_lastPongAt = g_now;
            g_myId = w->assignedId;
            g_myRole = w->role;
            g_pvpAllowed = w->pvpAllowed != 0;
            g_onlineCount = w->onlineCount;
            g_maxPlayers = w->maxPlayers;
            g_myMoney = w->money;
            snprintf(g_serverName, sizeof(g_serverName), "%s", w->serverName);
            snprintf(g_welcomeMsg, sizeof(g_welcomeMsg), "%s", w->welcomeMsg);
            snprintf(g_gameMode, sizeof(g_gameMode), "%s", w->gameMode);
            g_serverSpawn = vec(w->spawnX, w->spawnY, w->spawnZ);
            g_hasServerSpawn = (std::fabs(w->spawnX) > 0.1f || std::fabs(w->spawnY) > 0.1f);

            if (g_syncClock) CLOCK::SET_CLOCK_TIME(w->clockHour, w->clockMin, 0, FALSE);
            sendPing();

            if (firstJoin) {
                snprintf(g_welcomeBannerTitle, sizeof(g_welcomeBannerTitle), "SEJA BEM-VINDO AO SERVIDOR %s", g_serverName);
                snprintf(g_welcomeBannerSub, sizeof(g_welcomeBannerSub), "%s  |  Modo: %s  |  Cargo: [%s]",
                         g_welcomeMsg[0] ? g_welcomeMsg : "Conectado com sucesso!", g_gameMode, roleTag(g_myRole));
                g_welcomeUntil = g_now + 7.5;
                pushChatLine(g_welcomeBannerTitle, 0x38E54DFF);
                notifyPt("CONECTADO a '%s' (%u/%u) | Cargo: [%s]", g_serverName, g_onlineCount, g_maxPlayers, roleTag(g_myRole));

                // Sincronização automática ao Spawn Oficial do servidor (se configurado)
                if (w->forceSpawn && g_syncSpawnOnJoin && g_hasServerSpawn && exists(me)) {
                    if (dist(coords(me), g_serverSpawn) > 35.0f) {
                        Entity mover = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
                        if (!exists(mover)) mover = me;
                        teleport(mover, vec(g_serverSpawn.x, g_serverSpawn.y, g_serverSpawn.z + 0.6f));
                        pushChatLine("[SISTEMA] Você foi sincronizado ao Spawn Oficial do servidor.", 0x00E5FFFF);
                    }
                }
            }
        } else if (hdr->type == MSG_WORLD_SYNC && n >= int(sizeof(PktWorldSync))) {
            const auto* ws = reinterpret_cast<const PktWorldSync*>(buf);
            g_onlineCount = ws->onlineCount;
            g_pvpAllowed = ws->pvpAllowed != 0;
            g_lastPongAt = g_now;
            if (g_syncClock && g_now - g_lastClockApply >= 3.0) {
                g_lastClockApply = g_now;
                CLOCK::SET_CLOCK_TIME(ws->clockHour, ws->clockMin, 0, FALSE);
            }
            if (ws->remoteId < kMaxPlayers && ws->remoteId != g_myId) {
                RemotePeer& rp = g_peers[ws->remoteId];
                const bool wasActive = rp.active;
                rp.active = true;
                rp.id = ws->remoteId;
                rp.lastSeen = g_now;
                rp.pkt = *ws;
                if (!wasActive && ws->name[0]) {
                    char joinTxt[96];
                    snprintf(joinTxt, sizeof(joinTxt), "[+] %s entrou no servidor (%s)", ws->name, ws->zoneName[0] ? ws->zoneName : "Leonida");
                    pushChatLine(joinTxt, 0x38E54DFF);
                }
            }
        } else if (hdr->type == MSG_PLAYER_LEFT && n >= int(sizeof(PktPlayerLeft))) {
            const auto* pl = reinterpret_cast<const PktPlayerLeft*>(buf);
            g_onlineCount = pl->onlineCount;
            if (pl->name[0]) {
                char leftTxt[96];
                snprintf(leftTxt, sizeof(leftTxt), "[-] %s saiu do servidor.", pl->name);
                pushChatLine(leftTxt, 0xFF7777FF);
            }
            if (pl->remoteId < kMaxPlayers) cleanupPeer(pl->remoteId);
        } else if (hdr->type == MSG_SERVER_EVENT && n >= int(sizeof(PktServerEvent))) {
            const auto* ev = reinterpret_cast<const PktServerEvent*>(buf);
            if (ev->cmd == ACMD_CHAT_BROADCAST) {
                pushChatLine(ev->text, 0xE8F1FFFF);
                continue;
            }
            if (ev->cmd == ACMD_SYNC_SERVER_INFO) {
                if (ev->text[0]) snprintf(g_serverName, sizeof(g_serverName), "%s", ev->text);
                g_pvpAllowed = ev->arg1 != 0;
                char infoTxt[96];
                snprintf(infoTxt, sizeof(infoTxt), "[SERVIDOR] Configurações atualizadas: %s", g_serverName);
                pushChatLine(infoTxt, 0x00E5FFFF);
                continue;
            }
            if (ev->text[0]) {
                notifyPt("%s", ev->text);
                pushChatLine(ev->text, 0xFFD24CFF);
            }
            if ((ev->cmd == ACMD_BRING_ALL || ev->cmd == ACMD_BRING_PLAYER) && exists(me)) {
                Entity mover = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
                if (!exists(mover)) mover = me;
                teleport(mover, vec(ev->x + 2.0f, ev->y + 1.5f, ev->z + 0.5f));
            } else if ((ev->cmd == ACMD_HEAL_ALL || ev->cmd == ACMD_HEAL_PLAYER) && exists(me)) {
                int maxHp = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE);
                ENTITY::SET_ENTITY_HEALTH(me, maxHp > 0 ? maxHp : 200, Entity{}, FALSE, FALSE);
                PED::CLEAR_PED_BLOOD_DAMAGE(me);
            } else if (ev->cmd == ACMD_GIVE_MONEY_ALL || ev->cmd == ACMD_GIVE_MONEY_PLAYER || ev->cmd == ACMD_PAYCHECK) {
                g_myMoney += ev->amount;
                if (g_api && ev->amount > 0)
                    g_api->post_job(g_api->context, "ViceMP Cash", giveCashWorker, reinterpret_cast<void*>(intptr_t(std::min(20000, ev->amount))));
            } else if (ev->cmd == ACMD_REPAIR_ALL_VEH && exists(me)) {
                Vehicle v = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
                if (exists(v)) {
                    VEHICLE::SET_VEHICLE_FIXED(v);
                    VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
                }
            } else if (ev->cmd == ACMD_SET_SPAWN) {
                g_serverSpawn = vec(ev->x, ev->y, ev->z);
                g_hasServerSpawn = true;
            } else if (ev->cmd == ACMD_SET_ROLE) {
                g_myRole = ev->arg1;
            } else if (ev->cmd == ACMD_SET_TIME) {
                CLOCK::SET_CLOCK_TIME(ev->arg1, ev->arg2, 0, FALSE);
            } else if (ev->cmd == ACMD_TOGGLE_PVP) {
                g_pvpAllowed = ev->arg1 != 0;
            } else if (ev->cmd == ACMD_ANNOUNCE) {
                snprintf(g_announceText, sizeof(g_announceText), "%s", ev->text);
                g_announceUntil = g_now + 6.5;
            } else if (ev->cmd == ACMD_KICK_PLAYER) {
                g_wantConnected = false;
                if (g_api && g_connectToggle) g_api->item_set_toggle(g_api->context, g_connectToggle, 0);
                disconnectServer(false);
            }
        }
    }
}

void updateAllPeers(const Ped& me, float dt) {
    Vector3 myPos = coords(me);
    Vehicle myVeh = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);

    for (int i = 0; i < kMaxPlayers; ++i) {
        RemotePeer& rp = g_peers[i];
        if (!rp.active) continue;
        if (g_now - rp.lastSeen > 8.0) { cleanupPeer(i); continue; }

        Vector3 peerPos = vec(rp.pkt.posX, rp.pkt.posY, rp.pkt.posZ);

        if (g_showBlips) {
            if (!rp.blip || !HUD::DOES_BLIP_EXIST(rp.blip)) rp.blip = vmp_blip::addAt(peerPos);
            else vmp_blip::moveTo(rp.blip, peerPos);
        } else if (rp.blip) {
            vmp_blip::remove(rp.blip);
        }

        if (dist(myPos, peerPos) > 240.0f) continue;

        if (!rp.spawningPed && (!exists(rp.ped) || (rp.pkt.pedModel && rp.pkt.pedModel != rp.pedModel))) {
            rp.spawningPed = true;
            if (g_api->post_job(g_api->context, "ViceMP Ped", spawnPeerPedJob, reinterpret_cast<void*>(intptr_t(i))) != KEROSENE_OK)
                rp.spawningPed = false;
            continue;
        }
        if (!exists(rp.ped)) continue;

        const bool inVeh = (rp.pkt.flags & PFLAG_IN_VEH) != 0;
        const bool shooting = (rp.pkt.flags & PFLAG_SHOOTING) != 0;

        if (inVeh && rp.pkt.vehModel) {
            bool ridingInMyCar = exists(myVeh) && modelOf(myVeh) == rp.pkt.vehModel &&
                                 dist(coords(myVeh), vec(rp.pkt.vehX, rp.pkt.vehY, rp.pkt.vehZ)) < 6.0f;
            if (ridingInMyCar) {
                if (exists(rp.veh)) vmp_veh::deleteVehicleSafe(rp.veh);
                int seat = (rp.pkt.vehSeat >= 0) ? rp.pkt.vehSeat : 0;
                if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(myVeh, seat) != rp.ped)
                    PED::SET_PED_INTO_VEHICLE(rp.ped, myVeh, seat);
            } else {
                if (!rp.spawningVeh && (!exists(rp.veh) || rp.pkt.vehNetId != rp.vehNetId || rp.pkt.vehModel != rp.vehModel)) {
                    rp.spawningVeh = true;
                    if (g_api->post_job(g_api->context, "ViceMP Veh", spawnPeerVehJob, reinterpret_cast<void*>(intptr_t(i))) != KEROSENE_OK)
                        rp.spawningVeh = false;
                }
                if (exists(rp.veh)) {
                    Vector3 tv = vec(rp.pkt.vehX, rp.pkt.vehY, rp.pkt.vehZ);
                    if (!rp.interpVehInit || dist(rp.interpVehPos, tv) > 12.0f) {
                        rp.interpVehPos = tv; rp.interpVehInit = true;
                    } else {
                        float a = std::min(1.0f, dt * 16.0f);
                        rp.interpVehPos.x += (tv.x - rp.interpVehPos.x) * a;
                        rp.interpVehPos.y += (tv.y - rp.interpVehPos.y) * a;
                        rp.interpVehPos.z += (tv.z - rp.interpVehPos.z) * a;
                    }
                    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rp.veh, rp.interpVehPos, FALSE, FALSE, FALSE, -1.0f);
                    ENTITY::SET_ENTITY_HEADING(rp.veh, rp.pkt.vehHeading);
                    if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(rp.veh, rp.pkt.vehSeat) != rp.ped)
                        PED::SET_PED_INTO_VEHICLE(rp.ped, rp.veh, rp.pkt.vehSeat);
                }
            }
        } else {
            if (exists(rp.veh)) vmp_veh::deleteVehicleSafe(rp.veh);
            if (PED::IS_PED_IN_ANY_VEHICLE(rp.ped, FALSE, FALSE, FALSE))
                TASK::CLEAR_PED_TASKS_IMMEDIATELY(rp.ped, FALSE, FALSE);

            Vector3 cur = coords(rp.ped);
            float drift = dist(cur, peerPos);
            if (drift > 2.8f) {
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rp.ped, peerPos, FALSE, FALSE, FALSE, -1.0f);
                ENTITY::SET_ENTITY_HEADING(rp.ped, rp.pkt.heading);
            } else if (rp.pkt.speed > 0.35f || drift > 0.45f) {
                if (g_now - rp.lastWalkAt >= 0.16) {
                    rp.lastWalkAt = g_now;
                    Vector3 lead = vec(peerPos.x - std::sin(rp.pkt.heading) * 1.2f,
                                       peerPos.y + std::cos(rp.pkt.heading) * 1.2f, peerPos.z);
                    float blend = rp.pkt.speed > 5.0f ? 3.0f : (rp.pkt.speed > 2.0f ? 2.1f : 1.3f);
                    TASK::TASK_GO_TO_COORD_ANY_MEANS(rp.ped, lead, blend, Entity{}, FALSE, 0, -1.0f);
                    TASK::SET_PED_DESIRED_MOVE_BLEND_RATIO(rp.ped, blend);
                }
                rp.wasMoving = true;
            } else {
                if (rp.wasMoving) {
                    TASK::CLEAR_PED_TASKS(rp.ped, FALSE, FALSE);
                    TASK::TASK_STAND_STILL(rp.ped, -1);
                    rp.wasMoving = false;
                }
                ENTITY::SET_ENTITY_HEADING(rp.ped, rp.pkt.heading);
            }
        }

        if (rp.pkt.weaponHash && rp.pkt.weaponHash != rp.wepHash) {
            rp.wepHash = rp.pkt.weaponHash;
            WEAPON::SET_CURRENT_PED_WEAPON(rp.ped, rp.wepHash, TRUE, 0, FALSE, FALSE, 0);
            WEAPON::SET_PED_CURRENT_WEAPON_VISIBLE(rp.ped, TRUE, TRUE, TRUE);
        }
        if (shooting && rp.pkt.weaponHash && rp.pkt.weaponHash != kUnarmedHash && g_now - rp.lastShotAt >= 0.11) {
            rp.lastShotAt = g_now;
            Vector3 aimTgt = vec(rp.pkt.aimX, rp.pkt.aimY, rp.pkt.aimZ);
            Vector3 ppos = coords(rp.ped);
            Vector3 dir = vec(aimTgt.x - ppos.x, aimTgt.y - ppos.y, aimTgt.z - (ppos.z + 0.55f));
            float dl = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
            if (dl > 1e-3f) { dir.x /= dl; dir.y /= dl; dir.z /= dl; }
            Vector3 muzzle = vec(ppos.x + dir.x * 0.75f, ppos.y + dir.y * 0.75f, ppos.z + 0.58f + dir.z * 0.4f);
            MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY(
                muzzle, aimTgt, 35, TRUE, rp.pkt.weaponHash, rp.ped, TRUE, 460.0f, FALSE, rp.ped, g_pvpAllowed ? Entity{} : me
            );
        }
    }
}

void drawPlayerNameplate(Vector3 worldHead, const char* label, uint8_t role, float hpFrac) {
    float sx = 0.5f, sy = 0.5f;
    if (!cam::worldToScreen(worldHead, &sx, &sy)) return;
    const float pw = 0.098f;
    const uint32_t accent = roleColor(role);
    drawRect(sx - pw * 0.5f, sy - 0.033f, pw, 0.030f, 0x0A0E18CC);
    drawRect(sx - pw * 0.5f, sy - 0.033f, 0.0028f, 0.030f, accent);
    drawText(label, sx, sy - 0.030f, 0.0145f, role == ROLE_PLAYER ? 0xFFFFFFFF : accent, 1);
    const float bw = pw - 0.010f;
    drawRect(sx - bw * 0.5f, sy - 0.008f, bw, 0.004f, 0x000000CC);
    drawRect(sx - bw * 0.5f, sy - 0.008f, bw * hpFrac, 0.004f, hpFrac > 0.35f ? 0x38E54DFF : 0xFF4444FF);
}

void drawHud(const Ped& me) {
    if (!g_showHud || !g_api || !g_wantConnected) return;
    if (g_api->get_state(g_api->context) & KEROSENE_STATE_CLEAN_MODE) return;

    // 1. Barra Superior Profissional v3.0 estilo FiveM / ViceMP
    char top[220];
    if (g_connected) {
        snprintf(top, sizeof(top), "ONLINE | %s | %u/%u | %dms | ID #%u [%s] | $%lld | %s",
                 g_serverName, g_onlineCount, g_maxPlayers, g_pingMs, g_myId,
                 roleTag(g_myRole), static_cast<long long>(g_myMoney), g_myZone);
    } else {
        snprintf(top, sizeof(top), "CONECTANDO... | %s:%d (Aguardando ViceMP_Server v3.0)", g_serverIp, g_serverPort);
    }
    drawRect(0.16f, 0.009f, 0.68f, 0.030f, 0x090D16E6);
    drawRect(0.16f, 0.009f, 0.005f, 0.030f, g_connected ? 0x38E54DFF : 0xFFB020FF);
    drawRect(0.16f, 0.037f, 0.68f, 0.002f, g_connected ? 0x38E54D66 : 0xFFB02066);
    drawText(top, 0.50f, 0.014f, 0.0140f, 0xFFFFFFFF, 1);

    // 2. Banner de Boas-Vindas ao Conectar
    if (g_now < g_welcomeUntil && g_welcomeBannerTitle[0]) {
        drawRect(0.22f, 0.052f, 0.56f, 0.058f, 0x091324EB);
        drawRect(0.22f, 0.052f, 0.56f, 0.0035f, 0x00E5FFFF);
        drawRect(0.22f, 0.107f, 0.56f, 0.0025f, 0xFF3DA6CC);
        drawText(g_welcomeBannerTitle, 0.50f, 0.059f, 0.0175f, 0xFFD24CFF, 1);
        drawText(g_welcomeBannerSub, 0.50f, 0.083f, 0.0140f, 0xE6F4FFFF, 1);
    }
    // 3. Banner de Anúncio Global do Admin
    else if (g_now < g_announceUntil && g_announceText[0]) {
        drawRect(0.25f, 0.052f, 0.50f, 0.048f, 0x1A1305EB);
        drawRect(0.25f, 0.052f, 0.50f, 0.003f, 0xFFD24CFF);
        drawText("ANÚNCIO DO SERVIDOR", 0.50f, 0.056f, 0.0125f, 0xFFD24CFF, 1);
        drawText(g_announceText, 0.50f, 0.074f, 0.0165f, 0xFFFFFFFF, 1);
    }

    // 4. Feed de Chat RP Global (canto esquerdo, acima do minimapa)
    int visibleChat = 0;
    for (int i = 0; i < kMaxChatLines; ++i)
        if (g_chatLines[i].text[0] && g_now < g_chatLines[i].until) ++visibleChat;
    if (visibleChat > 0) {
        const float boxH = 0.012f + visibleChat * 0.020f;
        const float baseY = 0.72f - boxH;
        drawRect(0.012f, baseY, 0.31f, boxH, 0x090D16B8);
        drawRect(0.012f, baseY, 0.003f, boxH, 0x00E5FFCC);
        float y = baseY + 0.006f;
        for (int i = 0; i < kMaxChatLines; ++i) {
            if (!g_chatLines[i].text[0] || g_now >= g_chatLines[i].until) continue;
            drawText(g_chatLines[i].text, 0.019f, y, 0.0125f, g_chatLines[i].color, 0);
            y += 0.020f;
        }
    }

    // 5. Próprio Nick na Cabeça
    if (g_connected && g_showSelfNick && exists(me)) {
        Vector3 mh = coords(me); mh.z += 1.08f;
        int hp = ENTITY::GET_ENTITY_HEALTH(me);
        int mhp = std::max(100, ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE));
        float frac = std::max(0.0f, std::min(1.0f, float(hp) / float(mhp)));
        char myTag[64];
        if (g_myRole != ROLE_PLAYER)
            snprintf(myTag, sizeof(myTag), "[%s] %s", roleTag(g_myRole), g_playerName);
        else
            snprintf(myTag, sizeof(myTag), "%s #%u", g_playerName, g_myId);
        drawPlayerNameplate(mh, myTag, g_myRole, frac);
    }

    // 6. Nicks na Cabeça de Todos os Jogadores Remotos
    for (int i = 0; i < kMaxPlayers; ++i) {
        const RemotePeer& rp = g_peers[i];
        if (!rp.active || !exists(rp.ped)) continue;
        Vector3 head = coords(rp.ped); head.z += 1.08f;
        float frac = rp.pkt.maxHealth > 0 ? std::max(0.0f, std::min(1.0f, float(rp.pkt.health) / float(rp.pkt.maxHealth))) : 1.0f;
        const bool inCar = (rp.pkt.flags & PFLAG_IN_VEH) != 0;
        const bool isDead = (rp.pkt.flags & PFLAG_DEAD) != 0;
        char tag[64];
        if (rp.pkt.role != ROLE_PLAYER)
            snprintf(tag, sizeof(tag), "[%s] %s%s", roleTag(rp.pkt.role), rp.pkt.name, isDead ? " [X]" : (inCar ? " [Carro]" : ""));
        else
            snprintf(tag, sizeof(tag), "%s #%u%s", rp.pkt.name, rp.id, isDead ? " [X]" : (inCar ? " [Carro]" : ""));
        drawPlayerNameplate(head, tag, rp.pkt.role, frac);
    }
}

void teleportToPeerId(const Ped& me, int id) {
    if (!exists(me) || !g_connected) return notifyPt("Conecte-se a um servidor ViceMP primeiro.");
    if (id < 0 || id >= kMaxPlayers || !g_peers[id].active)
        return notifyPt("Jogador #%d não está online.", id);
    Entity mover = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (!exists(mover)) mover = me;
    teleport(mover, vec(g_peers[id].pkt.posX + 2.2f, g_peers[id].pkt.posY + 1.5f, g_peers[id].pkt.posZ + 0.5f));
    notifyPt("Teleportado até %s (%s)!", g_peers[id].pkt.name, g_peers[id].pkt.zoneName);
}

void teleportToFirstPeer(const Ped& me) {
    if (!exists(me) || !g_connected) return notifyPt("Conecte-se a um servidor ViceMP primeiro.");
    for (int i = 0; i < kMaxPlayers; ++i) {
        if (g_peers[i].active) { teleportToPeerId(me, i); return; }
    }
    notifyPt("Nenhum outro jogador online no momento.");
}

// ---- Callbacks do Menu Kerosene -------------------------------------------------------------------
void KEROSENE_CALL onToggleConnect(void*, int32_t v) {
    g_wantConnected = v != 0;
    if (g_wantConnected) startConnecting();
    else disconnectServer(true);
}
void KEROSENE_CALL onNameChanged(void*, const char* s) { snprintf(g_playerName, sizeof(g_playerName), "%s", s ? s : "Jogador"); }
void KEROSENE_CALL onIpChanged(void*, const char* s) { snprintf(g_serverIp, sizeof(g_serverIp), "%s", s ? s : "127.0.0.1"); }
void KEROSENE_CALL onPortChanged(void*, int32_t v) { g_serverPort = v; }
void KEROSENE_CALL onPassChanged(void*, const char* s) { snprintf(g_adminPass, sizeof(g_adminPass), "%s", s ? s : ""); }
void KEROSENE_CALL onLanScan(void*) { startLanScan(); }
void KEROSENE_CALL onSendChat(void*, const char* s) { if (s && s[0]) sendChatMsg(s); }
void KEROSENE_CALL onTpFriend(void*) { teleportToFirstPeer(PLAYER::PLAYER_PED_ID()); }
void KEROSENE_CALL onTpTarget(void*) { teleportToPeerId(PLAYER::PLAYER_PED_ID(), g_adminTargetId); }
void KEROSENE_CALL onTpSpawn(void*) {
    Ped me = PLAYER::PLAYER_PED_ID();
    if (!g_connected || !exists(me)) return notifyPt("Conecte-se primeiro.");
    if (!g_hasServerSpawn) return notifyPt("Spawn oficial ainda não definido pelo Admin.");
    Entity mover = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (!exists(mover)) mover = me;
    teleport(mover, vec(g_serverSpawn.x, g_serverSpawn.y, g_serverSpawn.z + 0.6f));
    notifyPt("Teleportado para o Spawn Oficial do servidor!");
}
void KEROSENE_CALL onToggleBlips(void*, int32_t v) { g_showBlips = v != 0; }
void KEROSENE_CALL onToggleClock(void*, int32_t v) { g_syncClock = v != 0; }
void KEROSENE_CALL onToggleSpawnJoin(void*, int32_t v) { g_syncSpawnOnJoin = v != 0; }
void KEROSENE_CALL onToggleHud(void*, int32_t v) { g_showHud = v != 0; }
void KEROSENE_CALL onToggleSelfNick(void*, int32_t v) { g_showSelfNick = v != 0; }
void KEROSENE_CALL onTargetIdChanged(void*, int32_t v) { g_adminTargetId = v; }

// Callbacks Admin
void KEROSENE_CALL onAdminBringAll(void*) { Ped m = PLAYER::PLAYER_PED_ID(); if (exists(m)) sendAdminCmd(ACMD_BRING_ALL, 0, 0, 0, 0, coords(m)); }
void KEROSENE_CALL onAdminHealAll(void*) { sendAdminCmd(ACMD_HEAL_ALL); }
void KEROSENE_CALL onAdminMoney10k(void*) { sendAdminCmd(ACMD_GIVE_MONEY_ALL, 0, 0, 0, 10000); }
void KEROSENE_CALL onAdminMoney100k(void*) { sendAdminCmd(ACMD_GIVE_MONEY_ALL, 0, 0, 0, 100000); }
void KEROSENE_CALL onAdminRepairAll(void*) { sendAdminCmd(ACMD_REPAIR_ALL_VEH); }
void KEROSENE_CALL onAdminSetSpawn(void*) { Ped m = PLAYER::PLAYER_PED_ID(); if (exists(m)) sendAdminCmd(ACMD_SET_SPAWN, 0, 0, 0, 0, coords(m)); }
void KEROSENE_CALL onAdminAnnounce(void*, const char* msg) { if (msg && msg[0]) sendAdminCmd(ACMD_ANNOUNCE, 0, 0, 0, 0, {}, msg); }
void KEROSENE_CALL onAdminSyncTime(void*) { sendAdminCmd(ACMD_SET_TIME, 0, uint8_t(CLOCK::GET_CLOCK_HOURS()), uint8_t(CLOCK::GET_CLOCK_MINUTES())); }
void KEROSENE_CALL onAdminTime6(void*)  { sendAdminCmd(ACMD_SET_TIME, 0, 6, 0); }
void KEROSENE_CALL onAdminTime12(void*) { sendAdminCmd(ACMD_SET_TIME, 0, 12, 0); }
void KEROSENE_CALL onAdminTime18(void*) { sendAdminCmd(ACMD_SET_TIME, 0, 18, 0); }
void KEROSENE_CALL onAdminTime0(void*)  { sendAdminCmd(ACMD_SET_TIME, 0, 0, 0); }
void KEROSENE_CALL onAdminTogglePvp(void*) { sendAdminCmd(ACMD_TOGGLE_PVP); }

void KEROSENE_CALL onAdminGotoOne(void*)  { teleportToPeerId(PLAYER::PLAYER_PED_ID(), g_adminTargetId); }
void KEROSENE_CALL onAdminBringOne(void*) { Ped m = PLAYER::PLAYER_PED_ID(); if (exists(m)) sendAdminCmd(ACMD_BRING_PLAYER, uint8_t(g_adminTargetId), 0, 0, 0, coords(m)); }
void KEROSENE_CALL onAdminHealOne(void*)  { sendAdminCmd(ACMD_HEAL_PLAYER, uint8_t(g_adminTargetId)); }
void KEROSENE_CALL onAdminMoneyOne(void*) { sendAdminCmd(ACMD_GIVE_MONEY_PLAYER, uint8_t(g_adminTargetId), 0, 0, 50000); }
void KEROSENE_CALL onAdminRoleOne(void*)  { sendAdminCmd(ACMD_SET_ROLE, uint8_t(g_adminTargetId)); }
void KEROSENE_CALL onAdminKickOne(void*)  { sendAdminCmd(ACMD_KICK_PLAYER, uint8_t(g_adminTargetId)); }
void KEROSENE_CALL onAdminBanOne(void*)   { sendAdminCmd(ACMD_BAN_PLAYER, uint8_t(g_adminTargetId)); }

// Infos Dinâmicas
void KEROSENE_CALL onInfoStatus(void*, char* out, uint32_t cap) {
    if (!g_wantConnected) snprintf(out, cap, "DESCONECTADO");
    else if (!g_connected) snprintf(out, cap, "CONECTANDO (%s)...", g_serverIp);
    else snprintf(out, cap, "ONLINE | %s | %u/%u | %dms | [%s]", g_serverName, g_onlineCount, g_maxPlayers, g_pingMs, roleTag(g_myRole));
}
void KEROSENE_CALL onInfoLan(void*, char* out, uint32_t cap) {
    if (g_lanHasResult) snprintf(out, cap, "%s [%s:%u]", g_lanFoundName, g_lanFoundIp, g_lanFoundPort);
    else if (g_lanSock != INVALID_SOCKET) snprintf(out, cap, "Procurando...");
    else snprintf(out, cap, "Clique acima para buscar");
}
void KEROSENE_CALL onInfoMoney(void*, char* out, uint32_t cap) {
    snprintf(out, cap, "$%lld  |  %s", static_cast<long long>(g_myMoney), g_myZone);
}
void KEROSENE_CALL onInfoTarget(void*, char* out, uint32_t cap) {
    if (g_adminTargetId == g_myId && g_connected) {
        snprintf(out, cap, "%s [%s] (Você)", g_playerName, roleTag(g_myRole));
        return;
    }
    if (g_adminTargetId >= 0 && g_adminTargetId < kMaxPlayers && g_peers[g_adminTargetId].active) {
        const auto& p = g_peers[g_adminTargetId].pkt;
        Ped me = PLAYER::PLAYER_PED_ID();
        int dm = exists(me) ? int(dist(coords(me), vec(p.posX, p.posY, p.posZ))) : 0;
        snprintf(out, cap, "%s [%s] - %s (%dm)", p.name, roleTag(p.role), p.zoneName[0] ? p.zoneName : "Leonida", dm);
    } else {
        snprintf(out, cap, "Slot #%d vazio", g_adminTargetId);
    }
}
void KEROSENE_CALL onInfoSlot(void* user, char* out, uint32_t cap) {
    int slot = static_cast<int>(reinterpret_cast<intptr_t>(user));
    if (!g_connected) { snprintf(out, cap, "Offline"); return; }
    if (slot == g_myId) {
        snprintf(out, cap, "%s [%s] - %s (Você)", g_playerName, roleTag(g_myRole), g_myZone);
        return;
    }
    if (slot >= 0 && slot < kMaxPlayers && g_peers[slot].active) {
        const auto& p = g_peers[slot].pkt;
        Ped me = PLAYER::PLAYER_PED_ID();
        int dm = exists(me) ? int(dist(coords(me), vec(p.posX, p.posY, p.posZ))) : 0;
        snprintf(out, cap, "%s [%s] - %s (%dm)", p.name, roleTag(p.role), p.zoneName[0] ? p.zoneName : "Leonida", dm);
    } else {
        snprintf(out, cap, "---");
    }
}

void KEROSENE_CALL onTick(void*, double dt) {
    g_now += dt;
    pollLanScan();
    if (!g_wantConnected) return;

    Ped me = PLAYER::PLAYER_PED_ID();
    if (!exists(me)) return;

    // Auto-reconexão se o servidor parar de responder por > 12s
    if (g_connected && g_now - g_lastPongAt > 12.0) {
        g_connected = false;
        cleanupAllPeers();
        pushChatLine("[REDE] Conexão perdida. Reconectando automaticamente...", 0xFFB020FF);
    }

    if (!g_connected && g_now - g_lastHelloAt >= 1.5) {
        g_lastHelloAt = g_now;
        sendHello();
    }
    if (g_connected && g_now - g_lastPingAt >= 2.0) {
        g_lastPingAt = g_now;
        sendPing();
    }

    const bool menuOpen = (g_api && (g_api->get_state(g_api->context) & KEROSENE_STATE_MENU_OPEN));
    if (!menuOpen && g_connected) {
        bool f6 = (GetAsyncKeyState(VK_F6) & 0x8000) != 0;
        if (f6 && !g_prevF6) teleportToFirstPeer(me);
        g_prevF6 = f6;
    }

    sendLocalPlayerState(me);
    pollServerPackets(me);
    updateAllPeers(me, std::min(0.1f, std::max(0.001f, float(dt))));
    drawHud(me);
}

}  // namespace

extern "C" {

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 1;
    snprintf(out->id, sizeof(out->id), "br.kerosene.vicemp");
    snprintf(out->name, sizeof(out->name), "ViceMP Online v3.0 PRO");
    snprintf(out->version, sizeof(out->version), "3.0");
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (api->size < sizeof(KeroseneApiV1) || !KEROSENE_API_HAS(api, add_text_input))
        return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    void* c = api->context;
    api->register_tick(c, onTick, nullptr);

    const KeroMenu page        = api->menu_create(c, "ViceMP Online v3.0 PRO");
    const KeroMenu adminPage   = api->menu_create(c, "Painel de Administração");
    const KeroMenu playersPage = api->menu_create(c, "Jogadores Online, Mapa & HUD");

    // ---- Página Principal ----
    api->add_header(c, page, "Conexão com o Servidor");
    g_connectToggle = api->add_toggle(c, page, "Conectar ao Servidor ViceMP",
                                      "Conecta ou desconecta do servidor configurado abaixo.",
                                      0, onToggleConnect, nullptr);
    api->add_info(c, page, "Status", "Status ao vivo da conexão, servidor, jogadores online, ping e cargo.", onInfoStatus, nullptr);
    api->add_info(c, page, "Saldo & Região", "Saldo salvo na conta do servidor e sua região atual em Leonida.", onInfoMoney, nullptr);

    api->add_text_input(c, page, "Enviar Mensagem no Chat RP",
                        "Envia uma mensagem visível no chat global da tela de todos os jogadores.",
                        "Digite sua mensagem:", "", onSendChat, nullptr);

    api->add_header(c, page, "Submenus");
    api->add_link(c, page, "Painel de Administração (ADMIN)",
                  "Controlar servidor: dinheiro, cura, spawn oficial, reparar carros, cargos, anúncios, kick e ban.", adminPage);
    api->add_link(c, page, "Jogadores Online, Mapa & Visual",
                  "Ver quem está online, ir até jogadores, Spawn Oficial, blips no mapa, nick e HUD.", playersPage);

    api->add_header(c, page, "Rede Local (LAN) & IP Direto");
    api->add_action(c, page, "Procurar Servidores na Rede (LAN)",
                    "Escaneia automaticamente servidores ViceMP na rede local (estilo Minecraft!) e preenche o IP.",
                    onLanScan, nullptr);
    api->add_info(c, page, "Servidor LAN", "Último servidor descoberto automaticamente.", onInfoLan, nullptr);

    api->item_set_saved(c, api->add_text_input(c, page, "Seu Apelido (Nick)",
                        "Nome exibido acima da sua cabeça e usado para salvar seu dinheiro/cargo no servidor.",
                        "Digite seu nick:", g_playerName, onNameChanged, nullptr), 1);

    g_ipItem = api->add_text_input(c, page, "IP do Servidor",
                                   "IP do amigo (ex: 127.0.0.1, 192.168.1.19, IP do Radmin VPN ou endereço Playit.gg).",
                                   "Digite o IP do servidor:", g_serverIp, onIpChanged, nullptr);
    api->item_set_saved(c, g_ipItem, 1);

    g_portItem = api->add_int(c, page, "Porta UDP", "Porta UDP do servidor ViceMP (padrão: 27777).",
                              g_serverPort, 1024, 65535, 1, "%d", onPortChanged, nullptr);
    api->item_set_saved(c, g_portItem, 1);

    api->item_set_saved(c, api->add_text_input(c, page, "Senha de Admin",
                        "Digite a senha do server.ini (ou Painel Web) para virar ADMIN.",
                        "Digite a senha de Admin:", g_adminPass, onPassChanged, nullptr), 1);

    // ---- Submenu: Painel de Administração ----
    api->add_header(c, adminPage, "Ações Globais (Também no Painel Web :8080)");
    api->add_action(c, adminPage, "Puxar Todos os Jogadores Até Mim", "Teleporta toda a sala para sua posição.", onAdminBringAll, nullptr);
    api->add_action(c, adminPage, "Curar Todos os Jogadores (100% PV)", "Restaura vida completa de todos na sala.", onAdminHealAll, nullptr);
    api->add_action(c, adminPage, "Dar +$10.000 para Todos", "Credita $10.000 para todos os jogadores online.", onAdminMoney10k, nullptr);
    api->add_action(c, adminPage, "Dar +$100.000 para Todos", "Credita $100.000 para todos os jogadores online.", onAdminMoney100k, nullptr);
    api->add_action(c, adminPage, "Reparar Todos os Veículos", "Conserta instantaneamente os carros de todos os jogadores.", onAdminRepairAll, nullptr);
    api->add_action(c, adminPage, "Definir Minha Posição Como Spawn Oficial",
                    "Salva sua coordenada atual como ponto de entrada oficial para novos jogadores.", onAdminSetSpawn, nullptr);
    api->add_text_input(c, adminPage, "Enviar Anúncio Global na Tela",
                        "Exibe um banner dourado no topo da tela de todos os jogadores por 6 segundos.",
                        "Digite o anúncio:", "", onAdminAnnounce, nullptr);
    api->add_action(c, adminPage, "Alternar PvP / Fogo Amigo", "Liga ou desliga dano entre jogadores.", onAdminTogglePvp, nullptr);

    api->add_header(c, adminPage, "Controle de Horário Global");
    api->add_action(c, adminPage, "Sincronizar Meu Horário Atual", "Define o horário do seu jogo para todos.", onAdminSyncTime, nullptr);
    api->add_action(c, adminPage, "Definir: Amanhecer (06:00)", "Muda o horário do servidor para 06:00.", onAdminTime6, nullptr);
    api->add_action(c, adminPage, "Definir: Meio-Dia (12:00)", "Muda o horário do servidor para 12:00.", onAdminTime12, nullptr);
    api->add_action(c, adminPage, "Definir: Pôr do Sol (18:00)", "Muda o horário do servidor para 18:00.", onAdminTime18, nullptr);
    api->add_action(c, adminPage, "Definir: Meia-Noite (00:00)", "Muda o horário do servidor para 00:00.", onAdminTime0, nullptr);

    api->add_header(c, adminPage, "Gerenciar Jogador Específico");
    api->add_int(c, adminPage, "ID do Jogador Alvo", "Escolha o ID (#0..#15) do jogador para aplicar ações abaixo.",
                 g_adminTargetId, 0, kMaxPlayers - 1, 1, "ID #%d", onTargetIdChanged, nullptr);
    api->add_info(c, adminPage, "Jogador Selecionado", "Nome, cargo, região e distância do jogador nesse ID.", onInfoTarget, nullptr);
    api->add_action(c, adminPage, "Ir Até o Jogador Selecionado", "Teleporta você até a posição atual desse jogador.", onAdminGotoOne, nullptr);
    api->add_action(c, adminPage, "Puxar Jogador Selecionado", "Teleporta este jogador até você.", onAdminBringOne, nullptr);
    api->add_action(c, adminPage, "Curar Jogador Selecionado", "Restaura 100% da vida deste jogador.", onAdminHealOne, nullptr);
    api->add_action(c, adminPage, "Dar +$50.000 ao Jogador", "Envia $50.000 para a conta deste jogador.", onAdminMoneyOne, nullptr);
    api->add_action(c, adminPage, "Alternar Cargo (Player / VIP / Admin)", "Promove ou altera o cargo salvo deste jogador.", onAdminRoleOne, nullptr);
    api->add_action(c, adminPage, "Expulsar (Kick) Jogador", "Desconecta este jogador do servidor.", onAdminKickOne, nullptr);
    api->add_action(c, adminPage, "Banir Jogador (IP)", "Expulsa e adiciona o IP deste jogador em bans.txt.", onAdminBanOne, nullptr);

    // ---- Submenu: Jogadores Online, Mapa & Visual ----
    api->add_header(c, playersPage, "Teleporte & Spawn");
    api->add_action(c, playersPage, "Teleportar até Amigo Online (F6)", "Vai imediatamente para o lado do 1º amigo online.", onTpFriend, nullptr);
    api->add_action(c, playersPage, "Ir Até o Jogador Alvo (ID Selecionado)", "Vai até o ID escolhido no seletor de jogador.", onTpTarget, nullptr);
    api->add_action(c, playersPage, "Ir para o Spawn Oficial do Servidor", "Teleporta você para o ponto de encontro oficial do servidor.", onTpSpawn, nullptr);

    api->add_header(c, playersPage, "Jogadores Online Agora");
    for (int s = 0; s < 8; ++s) {
        char lbl[24];
        snprintf(lbl, sizeof(lbl), "Slot #%d", s);
        api->add_info(c, playersPage, lbl, "Jogador conectado neste slot, cargo, região e distância.",
                      onInfoSlot, reinterpret_cast<void*>(intptr_t(s)));
    }

    api->add_header(c, playersPage, "Opções Visuais & Sincronização");
    api->item_set_saved(c, api->add_toggle(c, playersPage, "Sincronizar ao Spawn Oficial ao Entrar",
                        "Ao conectar, leva você automaticamente ao ponto oficial do servidor.", 1, onToggleSpawnJoin, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, playersPage, "Mostrar Amigos no Mapa / Radar",
                        "Coloca Blip real no minimapa e mapa grande para cada jogador.", 1, onToggleBlips, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, playersPage, "Mostrar Meu Próprio Nick na Cabeça",
                        "Exibe sua própria tag ([ADMIN]/[VIP]/Nome + barra de vida) acima da cabeça.", 1, onToggleSelfNick, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, playersPage, "Sincronizar Horário do Servidor",
                        "Mantém o relógio sincronizado com o servidor.", 1, onToggleClock, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, playersPage, "Mostrar Barra Superior, Chat & Nicks",
                        "Exibe o painel de status ONLINE, chat RP e os nomes flutuantes.", 1, onToggleHud, nullptr), 1);

    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown() {
    disconnectServer(false);
    if (g_lanSock != INVALID_SOCKET) { closesocket(g_lanSock); g_lanSock = INVALID_SOCKET; }
    if (g_wsaInit) { WSACleanup(); g_wsaInit = false; }
    g_api = nullptr;
}

}  // extern "C"

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(hModule);
    else if (reason == DLL_PROCESS_DETACH) disconnectServer(false);
    return TRUE;
}
