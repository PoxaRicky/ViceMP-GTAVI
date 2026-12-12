// ViceMP.asi v4.0 STANDALONE PRO - Cliente Multiplayer Online / RP / LAN 100% Independente para GTA VI (1.0.2.1).
// NÃO depende do Kerosene! Roda diretamente sobre ViceHook (evita que jogadores usem spawners/cheats no servidor).
//
// Controles In-Game:
//   F9  -> Abre/Fecha o Painel ViceMP (Conexão, Jogadores Online, Admin, Visual)
//   T   -> Abre o Chat RP para digitar (bloqueia movimento do personagem enquanto digita; suporta /comandos)
//   L   -> Abre/Fecha o Histórico Completo do Chat RP (incluindo entradas/saídas e mensagens antigas)
//   F6  -> Teleporte rápido até o 1º amigo online

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "coop_engine.h"
#include "vicemp_proto.h"

namespace {
using namespace coop_eng;
using namespace vicemp;

// ---- Helpers de Cor RGBA (0xRRGGBBAA) -------------------------------------------------------------
inline uint32_t withAlpha(uint32_t rgb00, float a01) {
    uint32_t a = static_cast<uint32_t>(std::max(0.0f, std::min(1.0f, a01)) * 255.0f);
    return (rgb00 & 0xFFFFFF00u) | (a & 0xFFu);
}

inline uint32_t mulAlpha(uint32_t rgba, float factor) {
    uint32_t a = rgba & 0xFFu;
    uint32_t na = static_cast<uint32_t>(std::max(0.0f, std::min(255.0f, float(a) * factor)));
    return (rgba & 0xFFFFFF00u) | (na & 0xFFu);
}

inline void drawTextShadow(const char* txt, float x, float y, float sz, uint32_t col, int align) {
    uint32_t sh = mulAlpha(0x000000CCu, float(col & 0xFFu) / 255.0f);
    drawText(txt, x + 0.0009f, y + 0.0014f, sz, sh, align);
    drawText(txt, x, y, sz, col, align);
}

// ---- Spawner de Veículos + Cash Async + Blips GTA VI 1.0.2.1 --------------------------------------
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

inline bool giveCashAsync(const Ped& p, int amount) {
    if (!p.valid() || amount <= 0 || getGameVersion() != vspawn::kBuild || !vspawn::imageRange()) return false;
    uint64_t prog = vspawn::currentProgram();
    if (!prog) return false;
    uint32_t token = vspawn::tokenFor(prog, kVehTask);
    if (!token) return false;
    uint64_t c3 = uint64_t(uint32_t(amount)) | (0xFFFFFFFFull << 32);
    uint64_t c4 = 0xE4DF46D5ull << 32;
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

// ---- Worker Fiber Próprio (Substitui Kerosene post_job!) ------------------------------------------
struct WorkerJob {
    void (*fn)(void*);
    void* arg;
};
std::mutex g_jobMtx;
std::deque<WorkerJob> g_jobQueue;

bool postJob(void (*fn)(void*), void* arg) {
    std::lock_guard<std::mutex> lk(g_jobMtx);
    if (g_jobQueue.size() > 32) return false;
    g_jobQueue.push_back({fn, arg});
    return true;
}

void workerMain() {
    for (;;) {
        WorkerJob job{nullptr, nullptr};
        {
            std::lock_guard<std::mutex> lk(g_jobMtx);
            if (!g_jobQueue.empty()) {
                job = g_jobQueue.front();
                g_jobQueue.pop_front();
            }
        }
        if (job.fn) job.fn(job.arg);
        WAIT(0);
    }
}

// ---- Região & Cargos ------------------------------------------------------------------------------
const char* estimateZone(Vector3 p) {
    if (p.y < -2800.0f) return "Leonida Keys";
    if (p.x > 1600.0f && p.y < 1400.0f) return "Vice Beach";
    if (p.x > -400.0f && p.y > -2800.0f && p.y < 1800.0f) return "Vice City";
    if (p.x < -1600.0f && p.y < 1200.0f) return "Port Gellhorn";
    if (p.y >= 1800.0f && p.x > 500.0f) return "Ambrosia";
    if (p.y >= 2600.0f) return "Mount Kalaga";
    if (p.x <= -400.0f && p.y >= -1500.0f && p.y < 1800.0f) return "Grassrivers";
    return "Leonida";
}

const char* roleTag(uint8_t r) {
    if (r == ROLE_ADMIN) return "ADMIN";
    if (r == ROLE_VIP)   return "VIP";
    return "PLAYER";
}

uint32_t roleColor(uint8_t r) {
    if (r == ROLE_ADMIN) return 0xFFD24CFFu;
    if (r == ROLE_VIP)   return 0xE066FFFFu;
    return 0x00E5FFFFu;
}

// ---- Estruturas de Rede & Chat --------------------------------------------------------------------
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

struct ChatEntry {
    char timeStr[8] = "";
    char text[120] = "";
    double createdAt = 0.0;
    uint32_t color = 0xF2F6FFFFu;
};

// ---- Estado Global --------------------------------------------------------------------------------
HMODULE g_hMod = nullptr;
std::string g_iniPath;

bool g_wantConnected = false;
bool g_connected = false;
bool g_autoConnect = false;
uint8_t g_myRole = ROLE_PLAYER;
bool g_pvpAllowed = false;
bool g_syncClock = true;
bool g_syncSpawnOnJoin = true;
bool g_showHud = true;
bool g_showBlips = true;
bool g_showSelfNick = true;
bool g_hideNickInCar = true;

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
char g_gameMode[24]   = "RP Livre";
char g_myZone[24]     = "Leonida";

char g_playerName[24] = "Henrique";
char g_serverIp[64]   = "127.0.0.1";
int  g_serverPort     = kDefaultPort;
char g_adminPass[24]  = "admin123";

// Banners animados (Boas-Vindas + Anúncio Global)
char g_welcomeTitle[80] = "";
char g_welcomeSub[112]  = "";
double g_welcomeStart = -100.0;
double g_welcomeDur   = 7.5;

char g_announceText[96] = "";
double g_announceStart = -100.0;
double g_announceDur   = 6.5;

// Chat RP Profissional (Histórico 32 linhas + Digitação com T + Histórico com L)
std::deque<ChatEntry> g_chatHistory;
bool g_chatTyping = false;
bool g_chatHistoryOpen = false;
std::string g_chatInput;

// Menu Standalone (F9)
bool g_menuOpen = false;
int g_menuTab = 0;      // 0=Conexao, 1=Jogadores, 2=Admin, 3=Visual
int g_menuSel[4] = {0, 0, 0, 0};
bool g_menuEditing = false;
int g_menuEditField = 0; // 1=Nick, 2=IP, 3=AdminPass, 4=Announce
std::string g_menuEditBuf;

// Fila de teclas recebidas do KeyboardHandler
struct KeyEvt {
    DWORD vk;
    BYTE scan;
    bool shift;
};
std::mutex g_keyMtx;
std::deque<KeyEvt> g_keyEvents;

// Descoberta LAN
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

RemotePeer g_peers[kMaxPlayers];

// ---- Persistência ViceMP_Client.ini ---------------------------------------------------------------
void initIniPath(HMODULE hm) {
    char path[MAX_PATH] = {};
    if (GetModuleFileNameA(hm, path, MAX_PATH)) {
        std::string s(path);
        size_t sl = s.find_last_of("\\/");
        if (sl != std::string::npos) s = s.substr(0, sl + 1);
        g_iniPath = s + "ViceMP_Client.ini";
    } else {
        g_iniPath = "ViceMP_Client.ini";
    }
}

void saveClientIni() {
    if (g_iniPath.empty()) return;
    std::ofstream out(g_iniPath);
    if (!out.good()) return;
    out << "# ViceMP v4.0 STANDALONE PRO - Configuracao do Cliente\n"
        << "nick=" << g_playerName << "\n"
        << "ip=" << g_serverIp << "\n"
        << "port=" << g_serverPort << "\n"
        << "adminPass=" << g_adminPass << "\n"
        << "autoConnect=" << (g_autoConnect ? 1 : 0) << "\n"
        << "showBlips=" << (g_showBlips ? 1 : 0) << "\n"
        << "showHud=" << (g_showHud ? 1 : 0) << "\n"
        << "showSelfNick=" << (g_showSelfNick ? 1 : 0) << "\n"
        << "hideNickInCar=" << (g_hideNickInCar ? 1 : 0) << "\n"
        << "syncClock=" << (g_syncClock ? 1 : 0) << "\n"
        << "syncSpawn=" << (g_syncSpawnOnJoin ? 1 : 0) << "\n";
}

void loadClientIni() {
    std::ifstream in(g_iniPath);
    if (!in.good()) { saveClientIni(); return; }
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == '\n')) v.pop_back();
        if (k == "nick" && !v.empty()) snprintf(g_playerName, sizeof(g_playerName), "%s", v.c_str());
        else if (k == "ip" && !v.empty()) snprintf(g_serverIp, sizeof(g_serverIp), "%s", v.c_str());
        else if (k == "port") g_serverPort = std::max(1024, std::min(65535, atoi(v.c_str())));
        else if (k == "adminPass") snprintf(g_adminPass, sizeof(g_adminPass), "%s", v.c_str());
        else if (k == "autoConnect") g_autoConnect = (v == "1");
        else if (k == "showBlips") g_showBlips = (v != "0");
        else if (k == "showHud") g_showHud = (v != "0");
        else if (k == "showSelfNick") g_showSelfNick = (v != "0");
        else if (k == "hideNickInCar") g_hideNickInCar = (v != "0");
        else if (k == "syncClock") g_syncClock = (v != "0");
        else if (k == "syncSpawn") g_syncSpawnOnJoin = (v != "0");
    }
}

// ---- Notificações & Chat --------------------------------------------------------------------------
void notifyPt(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    showNotification(buf);
}

void pushChat(const char* txt, uint32_t col = 0xF2F6FFFFu) {
    if (!txt || !txt[0]) return;
    ChatEntry e{};
    std::time_t tt = std::time(nullptr);
    std::tm tmBuf{};
    localtime_s(&tmBuf, &tt);
    snprintf(e.timeStr, sizeof(e.timeStr), "%02d:%02d", tmBuf.tm_hour, tmBuf.tm_min);
    snprintf(e.text, sizeof(e.text), "%s", txt);
    e.createdAt = g_now;
    e.color = col;
    g_chatHistory.push_back(e);
    if (g_chatHistory.size() > 32) g_chatHistory.pop_front();
}

// ---- Rede UDP -------------------------------------------------------------------------------------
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
    if (notifyUser) {
        notifyPt("ViceMP: Desconectado do servidor.");
        pushChat("[SERVIDOR] Você desconectou do servidor.", 0xFF6B81FFu);
    }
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
            notifyPt("ViceMP: IP inválido (%s)", g_serverIp);
            return false;
        }
    }
    g_wantConnected = true;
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

void sendAdminCmd(uint8_t cmd, uint8_t targetId = 0, uint8_t a1 = 0, uint8_t a2 = 0, int32_t amount = 0,
                  Vector3 pos = {}, const char* text = nullptr) {
    if (!g_connected || g_myRole != ROLE_ADMIN || g_sock == INVALID_SOCKET) {
        notifyPt("Apenas Administradores conectados podem usar este comando.");
        return;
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
    notifyPt("ViceMP: Procurando servidores na LAN...");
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
            snprintf(g_lanFoundName, sizeof(g_lanFoundName), "%s (%u/%u)",
                     info->serverName, info->onlineCount, info->maxPlayers);
            g_lanHasResult = true;
            snprintf(g_serverIp, sizeof(g_serverIp), "%s", g_lanFoundIp);
            g_serverPort = g_lanFoundPort;
            saveClientIni();
            notifyPt("Servidor LAN encontrado: %s [%s:%u]!", g_lanFoundName, g_lanFoundIp, g_lanFoundPort);
            closesocket(g_lanSock);
            g_lanSock = INVALID_SOCKET;
            return;
        }
    }
    if (g_now > g_lanScanUntil) {
        closesocket(g_lanSock);
        g_lanSock = INVALID_SOCKET;
        if (!g_lanHasResult) notifyPt("Nenhum servidor ViceMP encontrado na LAN.");
    }
}

// ---- Worker Jobs ----------------------------------------------------------------------------------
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

// ---- Teleportes -----------------------------------------------------------------------------------
void teleportToPeerId(const Ped& me, int id) {
    if (!exists(me) || !g_connected) { notifyPt("Conecte-se a um servidor primeiro (F9)."); return; }
    if (id < 0 || id >= kMaxPlayers || !g_peers[id].active) { notifyPt("Jogador #%d não está online.", id); return; }
    Entity mover = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (!exists(mover)) mover = me;
    teleport(mover, vec(g_peers[id].pkt.posX + 2.2f, g_peers[id].pkt.posY + 1.5f, g_peers[id].pkt.posZ + 0.5f));
    notifyPt("Teleportado até %s (%s)!", g_peers[id].pkt.name, g_peers[id].pkt.zoneName);
}

void teleportToFirstPeer(const Ped& me) {
    if (!exists(me) || !g_connected) { notifyPt("Conecte-se a um servidor primeiro (F9)."); return; }
    for (int i = 0; i < kMaxPlayers; ++i) {
        if (g_peers[i].active) { teleportToPeerId(me, i); return; }
    }
    notifyPt("Nenhum outro jogador online no momento.");
}

void teleportToServerSpawn(const Ped& me) {
    if (!exists(me) || !g_connected) { notifyPt("Conecte-se primeiro."); return; }
    if (!g_hasServerSpawn) { notifyPt("Spawn oficial ainda não definido pelo Admin."); return; }
    Entity mover = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (!exists(mover)) mover = me;
    teleport(mover, vec(g_serverSpawn.x, g_serverSpawn.y, g_serverSpawn.z + 0.6f));
    pushChat("[SERVIDOR] Teleportado para o Spawn Oficial!", 0x38D9FFFFu);
}

// ---- Envio & Recebimento de Pacotes ---------------------------------------------------------------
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
            g_pingMs = std::min(999, int(GetTickCount() - pg->clientMs));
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
                snprintf(g_welcomeTitle, sizeof(g_welcomeTitle), "SEJA BEM-VINDO AO SERVIDOR %s", g_serverName);
                snprintf(g_welcomeSub, sizeof(g_welcomeSub), "%s  •  Modo: %s  •  Cargo: [%s]",
                         g_welcomeMsg[0] ? g_welcomeMsg : "Conectado com sucesso!", g_gameMode, roleTag(g_myRole));
                g_welcomeStart = g_now;
                char jmsg[112];
                snprintf(jmsg, sizeof(jmsg), "[SERVIDOR] Conectado a %s (%u/%u Online) como [%s]",
                         g_serverName, g_onlineCount, g_maxPlayers, roleTag(g_myRole));
                pushChat(jmsg, 0x38E58DFFu);

                if (w->forceSpawn && g_syncSpawnOnJoin && g_hasServerSpawn && exists(me)) {
                    if (dist(coords(me), g_serverSpawn) > 35.0f) {
                        Entity mover = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
                        if (!exists(mover)) mover = me;
                        teleport(mover, vec(g_serverSpawn.x, g_serverSpawn.y, g_serverSpawn.z + 0.6f));
                        pushChat("[SERVIDOR] Você foi sincronizado ao Spawn Oficial do servidor.", 0x38D9FFFFu);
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
                rp.active = true;
                rp.id = ws->remoteId;
                rp.lastSeen = g_now;
                rp.pkt = *ws;
            }
        } else if (hdr->type == MSG_PLAYER_LEFT && n >= int(sizeof(PktPlayerLeft))) {
            const auto* pl = reinterpret_cast<const PktPlayerLeft*>(buf);
            g_onlineCount = pl->onlineCount;
            if (pl->name[0]) {
                char leftTxt[96];
                snprintf(leftTxt, sizeof(leftTxt), "[SERVIDOR] %s saiu do servidor.", pl->name);
                pushChat(leftTxt, 0xFF6B81FFu);
            }
            if (pl->remoteId < kMaxPlayers) cleanupPeer(pl->remoteId);
        } else if (hdr->type == MSG_SERVER_EVENT && n >= int(sizeof(PktServerEvent))) {
            const auto* ev = reinterpret_cast<const PktServerEvent*>(buf);
            if (ev->cmd == ACMD_CHAT_BROADCAST) {
                uint32_t col = 0xF2F6FFFFu;
                if (strncmp(ev->text, "[SERVIDOR]", 10) == 0) col = 0x38E58DFFu;
                else if (strncmp(ev->text, "[ADMIN]", 7) == 0) col = 0xFFD24CFFu;
                else if (strncmp(ev->text, "[VIP]", 5) == 0) col = 0xE066FFFFu;
                pushChat(ev->text, col);
                continue;
            }
            if (ev->cmd == ACMD_SYNC_SERVER_INFO) {
                if (ev->text[0]) snprintf(g_serverName, sizeof(g_serverName), "%s", ev->text);
                g_pvpAllowed = ev->arg1 != 0;
                char infoTxt[96];
                snprintf(infoTxt, sizeof(infoTxt), "[SERVIDOR] Configs atualizadas: %s", g_serverName);
                pushChat(infoTxt, 0x38D9FFFFu);
                continue;
            }
            if (ev->text[0]) pushChat(ev->text, 0xFFD24CFFu);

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
                if (ev->amount > 0)
                    postJob(giveCashWorker, reinterpret_cast<void*>(intptr_t(std::min(20000, ev->amount))));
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
                g_announceStart = g_now;
            } else if (ev->cmd == ACMD_KICK_PLAYER) {
                g_wantConnected = false;
                disconnectServer(false);
                if (ev->text[0]) notifyPt("%s", ev->text);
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
            if (!postJob(spawnPeerPedJob, reinterpret_cast<void*>(intptr_t(i)))) rp.spawningPed = false;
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
                    if (!postJob(spawnPeerVehJob, reinterpret_cast<void*>(intptr_t(i)))) rp.spawningVeh = false;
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

// ---- Processador de Comandos de Chat (`/`) --------------------------------------------------------
void handleChatSubmit(const Ped& me, const std::string& raw) {
    if (raw.empty()) return;
    if (raw[0] == '/') {
        if (raw == "/ajuda" || raw == "/help") {
            pushChat("[AJUDA] /spawn | /tp <id> | /limpar | (Admin: /curar, /reparar, /anuncio <txt>)", 0x38D9FFFFu);
        } else if (raw == "/spawn") {
            teleportToServerSpawn(me);
        } else if (raw == "/limpar") {
            g_chatHistory.clear();
            pushChat("[SISTEMA] Histórico do chat limpo.", 0x38D9FFFFu);
        } else if (raw.rfind("/tp ", 0) == 0) {
            int tid = atoi(raw.c_str() + 4);
            teleportToPeerId(me, tid);
        } else if (raw == "/curar") {
            sendAdminCmd(ACMD_HEAL_ALL);
        } else if (raw == "/reparar") {
            sendAdminCmd(ACMD_REPAIR_ALL_VEH);
        } else if (raw.rfind("/anuncio ", 0) == 0) {
            sendAdminCmd(ACMD_ANNOUNCE, 0, 0, 0, 0, {}, raw.c_str() + 9);
        } else {
            pushChat("[SISTEMA] Comando desconhecido. Digite /ajuda", 0xFF6B81FFu);
        }
        return;
    }
    if (!g_connected) {
        pushChat("[REDE] Conecte-se a um servidor (F9) para enviar mensagens.", 0xFFB020FFu);
        return;
    }
    sendChatMsg(raw.c_str());
}

// ---- Teclado (ViceHook KeyboardHandler -> Fila segura) --------------------------------------------
void onKeyEvent(DWORD key, WORD, BYTE scanCode, BOOL, BOOL, BOOL, BOOL isUpNow) {
    if (isUpNow) return;
    std::lock_guard<std::mutex> lk(g_keyMtx);
    if (g_keyEvents.size() < 32) {
        bool sh = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        g_keyEvents.push_back({key, scanCode, sh});
    }
}

bool vkToAsciiChar(const KeyEvt& ev, char* outCh) {
    BYTE kbd[256] = {};
    if (ev.shift) kbd[VK_SHIFT] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1) kbd[VK_CAPITAL] = 0x01;
    wchar_t wbuf[4] = {};
    int r = ToUnicode(ev.vk, ev.scan, kbd, wbuf, 4, 0);
    if (r == 1 && wbuf[0] >= 32 && wbuf[0] < 127) {
        *outCh = static_cast<char>(wbuf[0]);
        return true;
    }
    return false;
}

// ---- Definição dos Itens do Menu Standalone (F9) --------------------------------------------------
int menuItemCount(int tab) {
    if (tab == 0) return 7;   // Conexao
    if (tab == 1) return 10;  // Jogadores (4 acoes + 6 slots)
    if (tab == 2) return 15;  // Admin
    return 6;                 // Visual
}

void executeMenuAction(const Ped& me, int tab, int sel, int dir) {
    // dir: 0 = Enter, -1 = Left, +1 = Right
    if (tab == 0) {
        if (sel == 0 && dir == 0) {
            if (g_wantConnected) { g_wantConnected = false; disconnectServer(true); }
            else startConnecting();
        } else if (sel == 1 && dir == 0) {
            startLanScan();
        } else if (sel == 2 && dir == 0) {
            g_menuEditing = true; g_menuEditField = 1; g_menuEditBuf = g_playerName;
        } else if (sel == 3 && dir == 0) {
            g_menuEditing = true; g_menuEditField = 2; g_menuEditBuf = g_serverIp;
        } else if (sel == 4 && dir != 0) {
            g_serverPort = std::max(1024, std::min(65535, g_serverPort + dir));
            saveClientIni();
        } else if (sel == 5 && dir == 0) {
            g_menuEditing = true; g_menuEditField = 3; g_menuEditBuf = g_adminPass;
        } else if (sel == 6) {
            g_autoConnect = !g_autoConnect; saveClientIni();
        }
    } else if (tab == 1) {
        if (sel == 0 && dir == 0) teleportToFirstPeer(me);
        else if (sel == 1 && dir == 0) teleportToServerSpawn(me);
        else if (sel == 2 && dir != 0) g_adminTargetId = (g_adminTargetId + dir + kMaxPlayers) % kMaxPlayers;
        else if (sel == 3 && dir == 0) teleportToPeerId(me, g_adminTargetId);
        else if (sel >= 4 && dir == 0) {
            int slot = sel - 4;
            if (slot != g_myId && g_peers[slot].active) teleportToPeerId(me, slot);
        }
    } else if (tab == 2) {
        if (sel == 0 && dir == 0) { if (exists(me)) sendAdminCmd(ACMD_BRING_ALL, 0, 0, 0, 0, coords(me)); }
        else if (sel == 1 && dir == 0) sendAdminCmd(ACMD_HEAL_ALL);
        else if (sel == 2 && dir == 0) sendAdminCmd(ACMD_GIVE_MONEY_ALL, 0, 0, 0, 10000);
        else if (sel == 3 && dir == 0) sendAdminCmd(ACMD_GIVE_MONEY_ALL, 0, 0, 0, 100000);
        else if (sel == 4 && dir == 0) sendAdminCmd(ACMD_REPAIR_ALL_VEH);
        else if (sel == 5 && dir == 0) { if (exists(me)) sendAdminCmd(ACMD_SET_SPAWN, 0, 0, 0, 0, coords(me)); }
        else if (sel == 6 && dir == 0) { g_menuEditing = true; g_menuEditField = 4; g_menuEditBuf.clear(); }
        else if (sel == 7 && dir == 0) sendAdminCmd(ACMD_TOGGLE_PVP);
        else if (sel == 8 && dir != 0) {
            static const uint8_t hrs[4] = {6, 12, 18, 0};
            static int hi = 1;
            hi = (hi + (dir > 0 ? 1 : 3)) % 4;
            sendAdminCmd(ACMD_SET_TIME, 0, hrs[hi], 0);
        } else if (sel == 9 && dir != 0) g_adminTargetId = (g_adminTargetId + dir + kMaxPlayers) % kMaxPlayers;
        else if (sel == 10 && dir == 0) { if (exists(me)) sendAdminCmd(ACMD_BRING_PLAYER, uint8_t(g_adminTargetId), 0, 0, 0, coords(me)); }
        else if (sel == 11 && dir == 0) sendAdminCmd(ACMD_HEAL_PLAYER, uint8_t(g_adminTargetId));
        else if (sel == 12 && dir == 0) sendAdminCmd(ACMD_GIVE_MONEY_PLAYER, uint8_t(g_adminTargetId), 0, 0, 50000);
        else if (sel == 13 && dir == 0) sendAdminCmd(ACMD_SET_ROLE, uint8_t(g_adminTargetId));
        else if (sel == 14 && dir == 0) sendAdminCmd(ACMD_KICK_PLAYER, uint8_t(g_adminTargetId));
    } else if (tab == 3) {
        if (sel == 0) { g_hideNickInCar = !g_hideNickInCar; saveClientIni(); }
        else if (sel == 1) { g_showSelfNick = !g_showSelfNick; saveClientIni(); }
        else if (sel == 2) { g_showBlips = !g_showBlips; saveClientIni(); }
        else if (sel == 3) { g_syncSpawnOnJoin = !g_syncSpawnOnJoin; saveClientIni(); }
        else if (sel == 4) { g_syncClock = !g_syncClock; saveClientIni(); }
        else if (sel == 5) { g_showHud = !g_showHud; saveClientIni(); }
    }
}

void processKeyQueue(const Ped& me) {
    std::deque<KeyEvt> evs;
    {
        std::lock_guard<std::mutex> lk(g_keyMtx);
        evs.swap(g_keyEvents);
    }
    for (const auto& ev : evs) {
        // 1. Modo Digitação de Chat (T)
        if (g_chatTyping) {
            if (ev.vk == VK_ESCAPE) {
                g_chatTyping = false;
                g_chatInput.clear();
            } else if (ev.vk == VK_RETURN) {
                std::string msg = g_chatInput;
                g_chatTyping = false;
                g_chatInput.clear();
                handleChatSubmit(me, msg);
            } else if (ev.vk == VK_BACK) {
                if (!g_chatInput.empty()) g_chatInput.pop_back();
            } else {
                char ch = 0;
                if (vkToAsciiChar(ev, &ch) && g_chatInput.size() < 76) g_chatInput.push_back(ch);
            }
            continue;
        }

        // 2. Modo Edição de Texto dentro do Menu F9
        if (g_menuOpen && g_menuEditing) {
            if (ev.vk == VK_ESCAPE) {
                g_menuEditing = false;
            } else if (ev.vk == VK_RETURN) {
                g_menuEditing = false;
                if (g_menuEditField == 1 && !g_menuEditBuf.empty()) {
                    snprintf(g_playerName, sizeof(g_playerName), "%s", g_menuEditBuf.c_str()); saveClientIni();
                } else if (g_menuEditField == 2 && !g_menuEditBuf.empty()) {
                    snprintf(g_serverIp, sizeof(g_serverIp), "%s", g_menuEditBuf.c_str()); saveClientIni();
                } else if (g_menuEditField == 3) {
                    snprintf(g_adminPass, sizeof(g_adminPass), "%s", g_menuEditBuf.c_str()); saveClientIni();
                } else if (g_menuEditField == 4 && !g_menuEditBuf.empty()) {
                    sendAdminCmd(ACMD_ANNOUNCE, 0, 0, 0, 0, {}, g_menuEditBuf.c_str());
                }
            } else if (ev.vk == VK_BACK) {
                if (!g_menuEditBuf.empty()) g_menuEditBuf.pop_back();
            } else {
                char ch = 0;
                if (vkToAsciiChar(ev, &ch) && g_menuEditBuf.size() < 60) g_menuEditBuf.push_back(ch);
            }
            continue;
        }

        // 3. Tecla F9 -> Abre/Fecha Menu Standalone ViceMP
        if (ev.vk == VK_F9) {
            g_menuOpen = !g_menuOpen;
            g_menuEditing = false;
            continue;
        }

        // 4. Navegação do Menu F9
        if (g_menuOpen) {
            int cnt = menuItemCount(g_menuTab);
            if (ev.vk == VK_ESCAPE || ev.vk == VK_BACK) {
                g_menuOpen = false;
            } else if (ev.vk == VK_UP) {
                g_menuSel[g_menuTab] = (g_menuSel[g_menuTab] - 1 + cnt) % cnt;
            } else if (ev.vk == VK_DOWN) {
                g_menuSel[g_menuTab] = (g_menuSel[g_menuTab] + 1) % cnt;
            } else if (ev.vk == 'Q') {
                g_menuTab = (g_menuTab + 3) % 4;
            } else if (ev.vk == 'E') {
                g_menuTab = (g_menuTab + 1) % 4;
            } else if (ev.vk == VK_LEFT) {
                int s = g_menuSel[g_menuTab];
                bool hasValueStep = (g_menuTab == 0 && s == 4) || (g_menuTab == 1 && s == 2) ||
                                    (g_menuTab == 2 && (s == 8 || s == 9));
                if (hasValueStep) executeMenuAction(me, g_menuTab, s, -1);
                else g_menuTab = (g_menuTab + 3) % 4;
            } else if (ev.vk == VK_RIGHT) {
                int s = g_menuSel[g_menuTab];
                bool hasValueStep = (g_menuTab == 0 && s == 4) || (g_menuTab == 1 && s == 2) ||
                                    (g_menuTab == 2 && (s == 8 || s == 9));
                if (hasValueStep) executeMenuAction(me, g_menuTab, s, +1);
                else g_menuTab = (g_menuTab + 1) % 4;
            } else if (ev.vk == VK_RETURN) {
                executeMenuAction(me, g_menuTab, g_menuSel[g_menuTab], 0);
            }
            continue;
        }

        // 5. Atalhos Globais In-Game (sem menu aberto)
        if (ev.vk == 'T') {
            g_chatTyping = true;
            g_chatInput.clear();
        } else if (ev.vk == 'L') {
            g_chatHistoryOpen = !g_chatHistoryOpen;
        } else if (ev.vk == VK_F6 && g_connected) {
            teleportToFirstPeer(me);
        }
    }
}

// ---- Renderização UI / UX v4.0 PRO (Glassmorphism + Vice Neon) ------------------------------------
void drawNameplateClean(Vector3 worldHead, const char* label, uint8_t role, float hpFrac, float distMeters) {
    if (distMeters > 72.0f) return;
    float sx = 0.5f, sy = 0.5f;
    if (!cam::worldToScreen(worldHead, &sx, &sy)) return;

    // Fade suave por distância (de 35m até 72m)
    float fade = 1.0f;
    if (distMeters > 35.0f) fade = std::max(0.0f, 1.0f - (distMeters - 35.0f) / 37.0f);
    if (fade < 0.08f) return;

    const float pw = 0.086f;
    const uint32_t accent = withAlpha(roleColor(role), 0.85f * fade);
    // Pílula super translúcida (não polui a visão!)
    drawRect(sx - pw * 0.5f, sy - 0.026f, pw, 0.022f, withAlpha(0x06091200u, 0.38f * fade));
    drawRect(sx - pw * 0.5f, sy - 0.026f, 0.0020f, 0.022f, accent);

    uint32_t txtCol = withAlpha(role == ROLE_PLAYER ? 0xF5F8FF00u : roleColor(role), 0.92f * fade);
    drawTextShadow(label, sx, sy - 0.024f, 0.0130f, txtCol, 1);

    // Barra de vida ultrafina (2.5px)
    const float bw = pw - 0.012f;
    drawRect(sx - bw * 0.5f, sy - 0.0065f, bw, 0.0028f, withAlpha(0x00000000u, 0.45f * fade));
    uint32_t hpCol = hpFrac > 0.35f ? 0x2DF27800u : 0xFF4E6B00u;
    drawRect(sx - bw * 0.5f, sy - 0.0065f, bw * hpFrac, 0.0028f, withAlpha(hpCol, 0.85f * fade));
}

void drawStatusPill() {
    if (!g_showHud) return;
    const float pulse = 0.55f + 0.45f * std::sin(float(g_now) * 4.5f);

    if (!g_wantConnected) {
        // Pill discreta no canto superior direito indicando desconectado + tecla F9
        const float x = 0.785f, y = 0.012f, w = 0.203f, h = 0.028f;
        drawRect(x, y, w, h, 0x070B14B8u);
        drawRect(x, y, 0.003f, h, 0xFF4E6BFFu);
        drawTextShadow("● DESCONECTADO   |   [F9] ViceMP", x + w * 0.5f, y + 0.006f, 0.0125f, 0xDCE6F5E0u, 1);
        return;
    }

    const float w = 0.48f, x = 0.50f - w * 0.5f, y = 0.010f, h = 0.044f;
    drawRect(x, y, w, h, 0x070B14CCu);
    // Faixa neon dupla no topo (Vice Pink -> Cyan)
    drawRect(x, y, w * 0.5f, 0.0024f, 0xFF3DA6DDu);
    drawRect(x + w * 0.5f, y, w * 0.5f, 0.0024f, 0x00E5FFDDu);

    uint32_t dotCol = g_connected ? withAlpha(0x2DF27800u, pulse) : withAlpha(0xFFC23300u, pulse);
    drawRect(x + 0.008f, y + 0.010f, 0.0055f, 0.0095f, dotCol);

    char line1[160], line2[160];
    if (g_connected) {
        snprintf(line1, sizeof(line1), "CONECTADO  •  %s  •  %u/%u Online  •  %dms",
                 g_serverName, g_onlineCount, g_maxPlayers, g_pingMs);
        snprintf(line2, sizeof(line2), "[%s] %s #%u   |   $%lld   |   %s   |   [T] Chat  [L] Hist.  [F9] Menu",
                 roleTag(g_myRole), g_playerName, g_myId, static_cast<long long>(g_myMoney), g_myZone);
    } else {
        snprintf(line1, sizeof(line1), "CONECTANDO...  •  %s:%d", g_serverIp, g_serverPort);
        snprintf(line2, sizeof(line2), "Aguardando resposta do ViceMP_Server...   |   [F9] Configurar");
    }
    drawTextShadow(line1, x + 0.019f, y + 0.006f, 0.0135f, g_connected ? 0xFFFFFFFFu : 0xFFC233FFu, 0);
    drawTextShadow(line2, x + 0.019f, y + 0.024f, 0.0115f, 0xB8C7E0E6u, 0);
}

void drawWelcomeAndAnnounce() {
    // 1. Banner Cinematográfico de Boas-Vindas (com Fade-In / Fade-Out suave!)
    double wt = g_now - g_welcomeStart;
    if (wt >= 0.0 && wt <= g_welcomeDur && g_welcomeTitle[0]) {
        float alpha = 1.0f;
        if (wt < 0.55) alpha = float(wt / 0.55);
        else if (wt > g_welcomeDur - 1.1) alpha = float((g_welcomeDur - wt) / 1.1);
        alpha = std::max(0.0f, std::min(1.0f, alpha));

        const float w = 0.48f, x = 0.50f - w * 0.5f, y = 0.072f, h = 0.106f;
        drawRect(x, y, w, h, withAlpha(0x070C1800u, 0.86f * alpha));
        // Faixa gradiente topo (Vice Pink + Cyan)
        drawRect(x, y, w * 0.5f, 0.0038f, withAlpha(0xFF3DA600u, 0.95f * alpha));
        drawRect(x + w * 0.5f, y, w * 0.5f, 0.0038f, withAlpha(0x00E5FF00u, 0.95f * alpha));
        // Borda inferior sutil
        drawRect(x, y + h - 0.002f, w, 0.002f, withAlpha(0x00E5FF00u, 0.35f * alpha));

        drawTextShadow("BEM-VINDO A LEONIDA  •  VICEMP ONLINE", 0.50f, y + 0.010f, 0.0115f, withAlpha(0x00E5FF00u, alpha), 1);
        drawTextShadow(g_welcomeTitle, 0.50f, y + 0.028f, 0.0190f, withAlpha(0xFFD24C00u, alpha), 1);
        drawRect(x + 0.06f, y + 0.056f, w - 0.12f, 0.0014f, withAlpha(0xFFFFFF00u, 0.18f * alpha));
        drawTextShadow(g_welcomeSub, 0.50f, y + 0.063f, 0.0135f, withAlpha(0xF0F6FF00u, alpha), 1);
        drawTextShadow("[T] Chat RP   •   [L] Histórico   •   [F9] Painel ViceMP   •   [F6] Ir até Amigo",
                       0.50f, y + 0.084f, 0.0112f, withAlpha(0x9FB3D100u, 0.92f * alpha), 1);
        return;
    }

    // 2. Anúncio Global do Admin
    double at = g_now - g_announceStart;
    if (at >= 0.0 && at <= g_announceDur && g_announceText[0]) {
        float alpha = 1.0f;
        if (at < 0.35) alpha = float(at / 0.35);
        else if (at > g_announceDur - 0.9) alpha = float((g_announceDur - at) / 0.9);
        alpha = std::max(0.0f, std::min(1.0f, alpha));

        const float w = 0.46f, x = 0.50f - w * 0.5f, y = 0.068f, h = 0.056f;
        drawRect(x, y, w, h, withAlpha(0x16100400u, 0.88f * alpha));
        drawRect(x, y, w, 0.0032f, withAlpha(0xFFD24C00u, alpha));
        drawTextShadow("ANÚNCIO GLOBAL DO SERVIDOR", 0.50f, y + 0.008f, 0.0118f, withAlpha(0xFFD24C00u, alpha), 1);
        drawTextShadow(g_announceText, 0.50f, y + 0.027f, 0.0165f, withAlpha(0xFFFFFF00u, alpha), 1);
    }
}

void drawChatOverlay() {
    const bool expanded = g_chatHistoryOpen || g_chatTyping;
    const int maxShow = expanded ? 14 : 6;
    std::vector<const ChatEntry*> toDraw;
    toDraw.reserve(maxShow);

    for (auto it = g_chatHistory.rbegin(); it != g_chatHistory.rend() && int(toDraw.size()) < maxShow; ++it) {
        double age = g_now - it->createdAt;
        if (!expanded && age > 10.5) continue;
        toDraw.push_back(&(*it));
    }
    std::reverse(toDraw.begin(), toDraw.end());

    if (toDraw.empty() && !expanded) return;

    const float x = 0.016f, w = 0.34f;
    const float lineH = 0.0195f;
    const float headerH = expanded ? 0.024f : 0.0f;
    const float inputH = g_chatTyping ? 0.028f : 0.0f;
    const float bodyH = std::max(expanded ? 0.045f : 0.0f, float(toDraw.size()) * lineH + 0.010f);
    const float totalH = headerH + bodyH + inputH;
    const float y = 0.725f - totalH;

    // Fundo Glassmorphism do Chat
    drawRect(x, y, w, totalH, expanded ? 0x070B14D8u : 0x070B148Au);
    drawRect(x, y, 0.0028f, totalH, g_chatTyping ? 0xFF3DA6EEu : 0x00E5FFCCu);

    float cy = y;
    if (expanded) {
        drawRect(x, cy, w, headerH, 0x0E1629DDu);
        drawTextShadow(g_chatTyping ? "CHAT RP  •  DIGITANDO  (ENTER Enviar | ESC Cancelar)"
                                    : "CHAT RP  •  HISTÓRICO COMPLETO  ([T] Digitar | [L] Fechar)",
                       x + 0.009f, cy + 0.005f, 0.0112f, 0x00E5FFFFu, 0);
        cy += headerH;
    }

    cy += 0.005f;
    if (toDraw.empty() && expanded) {
        drawTextShadow("Nenhuma mensagem no histórico ainda. Aperte [T] para falar!", x + 0.010f, cy + 0.008f, 0.0120f, 0x8B9BB8CCu, 0);
    } else {
        for (const ChatEntry* e : toDraw) {
            float fade = 1.0f;
            if (!expanded) {
                double age = g_now - e->createdAt;
                if (age > 8.5) fade = std::max(0.0f, float((10.5 - age) / 2.0));
            }
            char line[140];
            snprintf(line, sizeof(line), "[%s] %s", e->timeStr, e->text);
            drawTextShadow(line, x + 0.009f, cy, 0.0122f, mulAlpha(e->color, fade), 0);
            cy += lineH;
        }
    }

    if (g_chatTyping) {
        const float iy = y + headerH + bodyH;
        drawRect(x, iy, w, inputH, 0x10192CEEu);
        drawRect(x, iy, w, 0.0018f, 0xFF3DA6DDu);
        bool blink = (int(g_now * 2.2) % 2) == 0;
        char inp[112];
        snprintf(inp, sizeof(inp), "> %s%s", g_chatInput.c_str(), blink ? "|" : "");
        drawTextShadow(inp, x + 0.010f, iy + 0.006f, 0.0132f, 0xFFFFFFFFu, 0);
    }
}

void drawStandaloneMenu(const Ped& me) {
    if (!g_menuOpen) return;

    const float x = 0.022f, y = 0.068f, w = 0.305f;
    const int cnt = menuItemCount(g_menuTab);
    const float rowH = 0.0275f;
    const float headerH = 0.056f;
    const float statusH = 0.050f;
    const float tabsH = 0.027f;
    const float footH = 0.026f;
    const float totalH = headerH + statusH + tabsH + cnt * rowH + 0.012f + footH;

    // Painel Glassmorphism Principal
    drawRect(x, y, w, totalH, 0x070B14E6u);
    drawRect(x, y, w * 0.5f, 0.0035f, 0xFF3DA6FFu);
    drawRect(x + w * 0.5f, y, w * 0.5f, 0.0035f, 0x00E5FFFFu);

    // 1. Cabeçalho
    drawTextShadow("VICEMP ONLINE", x + 0.012f, y + 0.010f, 0.0195f, 0xFFFFFFFFu, 0);
    drawTextShadow("v4.0 STANDALONE PRO  •  SEM KEROSENE", x + 0.012f, y + 0.034f, 0.0108f, 0x00E5FFEEu, 0);

    // 2. Cartão de Status de Conexão (Grande e Inconfundível!)
    const float sy = y + headerH;
    uint32_t stBg = g_connected ? 0x0D2E1DDDu : (g_wantConnected ? 0x2E2209DDu : 0x2B0D16DDu);
    uint32_t stBar = g_connected ? 0x2DF278FFu : (g_wantConnected ? 0xFFC233FFu : 0xFF4E6BFFu);
    drawRect(x + 0.008f, sy, w - 0.016f, statusH - 0.006f, stBg);
    drawRect(x + 0.008f, sy, 0.0035f, statusH - 0.006f, stBar);

    char st1[96], st2[96];
    if (g_connected) {
        snprintf(st1, sizeof(st1), "● CONECTADO  (%s)", g_serverName);
        snprintf(st2, sizeof(st2), "Online: %u/%u  |  Ping: %dms  |  Cargo: [%s]", g_onlineCount, g_maxPlayers, g_pingMs, roleTag(g_myRole));
    } else if (g_wantConnected) {
        snprintf(st1, sizeof(st1), "● CONECTANDO AO SERVIDOR...");
        snprintf(st2, sizeof(st2), "Destino: %s:%d  (Aguardando resposta)", g_serverIp, g_serverPort);
    } else {
        snprintf(st1, sizeof(st1), "● DESCONECTADO");
        snprintf(st2, sizeof(st2), "IP configurado: %s:%d  |  Aperte ENTER para conectar", g_serverIp, g_serverPort);
    }
    drawTextShadow(st1, x + 0.018f, sy + 0.006f, 0.0135f, stBar, 0);
    drawTextShadow(st2, x + 0.018f, sy + 0.025f, 0.0110f, 0xE2ECF8EEu, 0);

    // 3. Abas (CONEXAO | JOGADORES | ADMIN | VISUAL)
    const float ty = sy + statusH;
    static const char* kTabs[4] = {"CONEXÃO", "JOGADORES", "ADMIN", "VISUAL"};
    const float tw = w / 4.0f;
    for (int t = 0; t < 4; ++t) {
        bool act = (t == g_menuTab);
        drawRect(x + t * tw, ty, tw, tabsH, act ? 0x162442EEu : 0x0B101DCCu);
        if (act) drawRect(x + t * tw, ty + tabsH - 0.0025f, tw, 0.0025f, 0xFF3DA6FFu);
        drawTextShadow(kTabs[t], x + t * tw + tw * 0.5f, ty + 0.0065f, 0.0110f, act ? 0xFFFFFFFFu : 0x8B9BB8CCu, 1);
    }

    // 4. Itens da Aba Ativa
    float ry = ty + tabsH + 0.006f;
    for (int i = 0; i < cnt; ++i) {
        bool sel = (i == g_menuSel[g_menuTab]);
        if (sel) {
            drawRect(x + 0.006f, ry, w - 0.012f, rowH - 0.002f, 0x182A4DE6u);
            drawRect(x + 0.006f, ry, 0.0030f, rowH - 0.002f, 0x00E5FFFFu);
        }

        char left[64] = "", right[64] = "";
        bool editingThis = false;

        if (g_menuTab == 0) {
            if (i == 0) { snprintf(left, sizeof(left), g_wantConnected ? "Desconectar do Servidor" : "Conectar ao Servidor"); snprintf(right, sizeof(right), g_connected ? "[ONLINE]" : (g_wantConnected ? "[...]" : "[OFF]")); }
            else if (i == 1) { snprintf(left, sizeof(left), "Procurar Servidores LAN"); snprintf(right, sizeof(right), g_lanHasResult ? g_lanFoundIp : "[BUSCAR]"); }
            else if (i == 2) { snprintf(left, sizeof(left), "Seu Apelido (Nick)"); editingThis = (g_menuEditing && g_menuEditField == 1); snprintf(right, sizeof(right), "%s", editingThis ? g_menuEditBuf.c_str() : g_playerName); }
            else if (i == 3) { snprintf(left, sizeof(left), "IP do Servidor"); editingThis = (g_menuEditing && g_menuEditField == 2); snprintf(right, sizeof(right), "%s", editingThis ? g_menuEditBuf.c_str() : g_serverIp); }
            else if (i == 4) { snprintf(left, sizeof(left), "Porta UDP"); snprintf(right, sizeof(right), "< %d >", g_serverPort); }
            else if (i == 5) { snprintf(left, sizeof(left), "Senha de Admin"); editingThis = (g_menuEditing && g_menuEditField == 3); snprintf(right, sizeof(right), "%s", editingThis ? g_menuEditBuf.c_str() : "********"); }
            else if (i == 6) { snprintf(left, sizeof(left), "Auto-Conectar ao Abrir"); snprintf(right, sizeof(right), g_autoConnect ? "[ON]" : "[OFF]"); }
        } else if (g_menuTab == 1) {
            if (i == 0) { snprintf(left, sizeof(left), "Teleportar até Amigo (F6)"); snprintf(right, sizeof(right), "[IR]"); }
            else if (i == 1) { snprintf(left, sizeof(left), "Ir para Spawn Oficial"); snprintf(right, sizeof(right), g_hasServerSpawn ? "[IR]" : "[N/D]"); }
            else if (i == 2) { snprintf(left, sizeof(left), "ID do Jogador Alvo"); snprintf(right, sizeof(right), "< ID #%d >", g_adminTargetId); }
            else if (i == 3) { snprintf(left, sizeof(left), "Ir Até Jogador Alvo"); snprintf(right, sizeof(right), "[TP]"); }
            else {
                int s = i - 4;
                snprintf(left, sizeof(left), "Slot #%d", s);
                if (!g_connected) snprintf(right, sizeof(right), "Offline");
                else if (s == g_myId) snprintf(right, sizeof(right), "%s (Você)", g_playerName);
                else if (g_peers[s].active) {
                    int dm = exists(me) ? int(dist(coords(me), vec(g_peers[s].pkt.posX, g_peers[s].pkt.posY, g_peers[s].pkt.posZ))) : 0;
                    snprintf(right, sizeof(right), "%s (%dm)", g_peers[s].pkt.name, dm);
                } else snprintf(right, sizeof(right), "---");
            }
        } else if (g_menuTab == 2) {
            if (i == 0) { snprintf(left, sizeof(left), "Puxar Todos Até Mim"); snprintf(right, sizeof(right), "[GLOBAL]"); }
            else if (i == 1) { snprintf(left, sizeof(left), "Curar Todos (100%% PV)"); snprintf(right, sizeof(right), "[GLOBAL]"); }
            else if (i == 2) { snprintf(left, sizeof(left), "Dar +$10.000 para Todos"); snprintf(right, sizeof(right), "[+$10k]"); }
            else if (i == 3) { snprintf(left, sizeof(left), "Dar +$100.000 para Todos"); snprintf(right, sizeof(right), "[+$100k]"); }
            else if (i == 4) { snprintf(left, sizeof(left), "Reparar Todos os Carros"); snprintf(right, sizeof(right), "[GLOBAL]"); }
            else if (i == 5) { snprintf(left, sizeof(left), "Definir Spawn Oficial Aqui"); snprintf(right, sizeof(right), "[SALVAR]"); }
            else if (i == 6) { snprintf(left, sizeof(left), "Enviar Anúncio Global"); editingThis = (g_menuEditing && g_menuEditField == 4); snprintf(right, sizeof(right), "%s", editingThis ? g_menuEditBuf.c_str() : "[DIGITAR]"); }
            else if (i == 7) { snprintf(left, sizeof(left), "PvP / Fogo Amigo"); snprintf(right, sizeof(right), g_pvpAllowed ? "[ON]" : "[OFF]"); }
            else if (i == 8) { snprintf(left, sizeof(left), "Mudar Horário Global"); snprintf(right, sizeof(right), "< 06/12/18/00 >"); }
            else if (i == 9) { snprintf(left, sizeof(left), "Alvo Individual"); snprintf(right, sizeof(right), "< ID #%d >", g_adminTargetId); }
            else if (i == 10) { snprintf(left, sizeof(left), "Puxar Alvo Até Mim"); snprintf(right, sizeof(right), "[TP]"); }
            else if (i == 11) { snprintf(left, sizeof(left), "Curar Jogador Alvo"); snprintf(right, sizeof(right), "[HP]"); }
            else if (i == 12) { snprintf(left, sizeof(left), "Dar +$50.000 ao Alvo"); snprintf(right, sizeof(right), "[+$50k]"); }
            else if (i == 13) { snprintf(left, sizeof(left), "Alternar Cargo do Alvo"); snprintf(right, sizeof(right), "[ROLE]"); }
            else if (i == 14) { snprintf(left, sizeof(left), "Expulsar (Kick) Alvo"); snprintf(right, sizeof(right), "[KICK]"); }
        } else {
            if (i == 0) { snprintf(left, sizeof(left), "Ocultar Meu Nick no Carro"); snprintf(right, sizeof(right), g_hideNickInCar ? "[ON]" : "[OFF]"); }
            else if (i == 1) { snprintf(left, sizeof(left), "Mostrar Meu Próprio Nick"); snprintf(right, sizeof(right), g_showSelfNick ? "[ON]" : "[OFF]"); }
            else if (i == 2) { snprintf(left, sizeof(left), "Blips dos Amigos no Mapa"); snprintf(right, sizeof(right), g_showBlips ? "[ON]" : "[OFF]"); }
            else if (i == 3) { snprintf(left, sizeof(left), "Ir ao Spawn ao Conectar"); snprintf(right, sizeof(right), g_syncSpawnOnJoin ? "[ON]" : "[OFF]"); }
            else if (i == 4) { snprintf(left, sizeof(left), "Sincronizar Horário"); snprintf(right, sizeof(right), g_syncClock ? "[ON]" : "[OFF]"); }
            else if (i == 5) { snprintf(left, sizeof(left), "Mostrar Barra Superior"); snprintf(right, sizeof(right), g_showHud ? "[ON]" : "[OFF]"); }
        }

        if (editingThis) {
            bool blink = (int(g_now * 2.5) % 2) == 0;
            char eb[72];
            snprintf(eb, sizeof(eb), "%s%s", right, blink ? "|" : "");
            snprintf(right, sizeof(right), "%s", eb);
        }

        drawTextShadow(left, x + 0.015f, ry + 0.0055f, 0.0124f, sel ? 0xFFFFFFFFu : 0xCBD6E8DDu, 0);
        drawTextShadow(right, x + w - 0.014f, ry + 0.0055f, 0.0122f, editingThis ? 0xFFD24CFFu : (sel ? 0x00E5FFFFu : 0x8EA3C4CCu), 2);
        ry += rowH;
    }

    // 5. Rodapé
    const float fy = y + totalH - footH;
    drawRect(x, fy, w, footH, 0x0A101EE6u);
    drawTextShadow(g_menuEditing ? "DIGITE O TEXTO  •  ENTER Confirmar  •  ESC Cancelar"
                                 : "↑↓ Item  •  ←→ Abas/Valor  •  ENTER Selecionar  •  F9 Fechar",
                   x + w * 0.5f, fy + 0.006f, 0.0105f, 0x9FB3D1DDu, 1);
}

void drawAllNameplates(const Ped& me) {
    if (!g_connected || !g_showHud || !exists(me)) return;
    Vector3 myPos = coords(me);
    bool meInCar = exists(PED::GET_VEHICLE_PED_IS_USING(me, FALSE));

    // Próprio nick (oculto automaticamente quando estiver dentro de um carro!)
    if (g_showSelfNick && !(g_hideNickInCar && meInCar)) {
        Vector3 mh = myPos; mh.z += 1.06f;
        int hp = ENTITY::GET_ENTITY_HEALTH(me);
        int mhp = std::max(100, ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE));
        float frac = std::max(0.0f, std::min(1.0f, float(hp) / float(mhp)));
        char myTag[64];
        if (g_myRole != ROLE_PLAYER)
            snprintf(myTag, sizeof(myTag), "[%s] %s", roleTag(g_myRole), g_playerName);
        else
            snprintf(myTag, sizeof(myTag), "%s #%u", g_playerName, g_myId);
        drawNameplateClean(mh, myTag, g_myRole, frac, 0.0f);
    }

    // Jogadores remotos (translúcidos + fade por distância)
    for (int i = 0; i < kMaxPlayers; ++i) {
        const RemotePeer& rp = g_peers[i];
        if (!rp.active || !exists(rp.ped)) continue;
        Vector3 head = coords(rp.ped);
        float d = dist(myPos, head);
        head.z += 1.06f;
        float frac = rp.pkt.maxHealth > 0 ? std::max(0.0f, std::min(1.0f, float(rp.pkt.health) / float(rp.pkt.maxHealth))) : 1.0f;
        const bool inCar = (rp.pkt.flags & PFLAG_IN_VEH) != 0;
        const bool isDead = (rp.pkt.flags & PFLAG_DEAD) != 0;
        char tag[64];
        if (rp.pkt.role != ROLE_PLAYER)
            snprintf(tag, sizeof(tag), "[%s] %s%s", roleTag(rp.pkt.role), rp.pkt.name, isDead ? " [X]" : (inCar ? " [Carro]" : ""));
        else
            snprintf(tag, sizeof(tag), "%s #%u%s", rp.pkt.name, rp.id, isDead ? " [X]" : (inCar ? " [Carro]" : ""));
        drawNameplateClean(head, tag, rp.pkt.role, frac, d);
    }
}

// ---- Loop Principal Standalone (60 FPS Fiber) -----------------------------------------------------
void uiMain() {
    DWORD lastTick = GetTickCount();
    bool autoConnDone = false;

    for (;;) {
        DWORD nowTick = GetTickCount();
        double dt = std::min(0.1, std::max(0.001, double(nowTick - lastTick) / 1000.0));
        lastTick = nowTick;
        g_now += dt;

        Ped me = PLAYER::PLAYER_PED_ID();
        if (exists(me)) {
            if (!autoConnDone) {
                autoConnDone = true;
                notifyPt("ViceMP v4.0 PRO carregado! Aperte F9 (Menu), T (Chat) ou L (Histórico).");
                if (g_autoConnect) startConnecting();
            }

            // Bloqueia o teclado do jogo enquanto digita no Chat (T) ou usa o Menu (F9)
            if (g_chatTyping || g_menuOpen) blockGameInput(VH_BLOCK_KEYBOARD);

            processKeyQueue(me);
            pollLanScan();

            if (g_wantConnected) {
                if (g_connected && g_now - g_lastPongAt > 12.0) {
                    g_connected = false;
                    cleanupAllPeers();
                    pushChat("[REDE] Conexão perdida. Reconectando automaticamente...", 0xFFC233FFu);
                }
                if (!g_connected && g_now - g_lastHelloAt >= 1.5) {
                    g_lastHelloAt = g_now;
                    sendHello();
                }
                if (g_connected && g_now - g_lastPingAt >= 2.0) {
                    g_lastPingAt = g_now;
                    sendPing();
                }

                sendLocalPlayerState(me);
                pollServerPackets(me);
                updateAllPeers(me, float(dt));
            }

            drawStatusPill();
            drawWelcomeAndAnnounce();
            drawAllNameplates(me);
            drawChatOverlay();
            drawStandaloneMenu(me);
        }

        WAIT(0);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_hMod = hModule;
        initIniPath(hModule);
        loadClientIni();
        scriptRegister(hModule, uiMain);
        scriptRegister(hModule, workerMain);
        keyboardHandlerRegister(onKeyEvent);
    } else if (reason == DLL_PROCESS_DETACH) {
        disconnectServer(false);
        if (g_lanSock != INVALID_SOCKET) { closesocket(g_lanSock); g_lanSock = INVALID_SOCKET; }
        if (g_wsaInit) { WSACleanup(); g_wsaInit = false; }
        keyboardHandlerUnregister(onKeyEvent);
        scriptUnregister(hModule);
    }
    return TRUE;
}
