// ViceMP_Server.exe v2.0 - Servidor Autoritativo UDP Multiplayer/Co-op para GTA VI.
// Recursos: até 16 jogadores, descoberta LAN estilo Minecraft, NetID de veículos sem duplicar,
// Ping/Pong em tempo real, Painel de Administração completo (dinheiro, cura, teleporte, kick, anúncios, horário, PvP).

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#include "vicemp_proto.h"

namespace {
using namespace vicemp;

struct ServerConfig {
    std::string name = "Servidor ViceMP Brasil";
    uint16_t port = kDefaultPort;
    int maxPlayers = 8;
    std::string adminPass = "admin123";
    bool pvpAllowed = false;
    int startHour = 12;
    int64_t startMoney = 5000;
};

struct ClientSlot {
    bool active = false;
    uint8_t id = 0;
    bool isAdmin = false;
    sockaddr_in addr{};
    char name[24] = {};
    int64_t money = 5000;
    double lastHeard = 0.0;
    PktPlayerState state{};
    bool hasState = false;
};

ServerConfig g_cfg;
ClientSlot g_clients[kMaxPlayers];
uint8_t g_clockHour = 12;
uint8_t g_clockMin = 0;
uint16_t g_seq = 0;
uint32_t g_nextVehNetId = 100;

double nowSec() {
    static const auto t0 = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

bool sameAddr(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

std::string addrStr(const sockaddr_in& a) {
    char ip[64] = {};
    inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
    char out[96] = {};
    snprintf(out, sizeof(out), "%s:%u", ip, ntohs(a.sin_port));
    return out;
}

uint8_t countOnline() {
    uint8_t n = 0;
    for (int i = 0; i < kMaxPlayers; ++i)
        if (g_clients[i].active) ++n;
    return n;
}

void loadOrCreateConfig() {
    std::ifstream in("server.ini");
    if (!in.good()) {
        std::ofstream out("server.ini");
        out << "# Configuracoes do Servidor ViceMP v2.0 (GTA VI Online / Co-op)\n"
            << "nome=Servidor ViceMP Brasil\n"
            << "porta=27777\n"
            << "max_jogadores=8\n"
            << "senha_admin=admin123\n"
            << "pvp_fogo_amigo=0\n"
            << "hora_inicial=12\n"
            << "dinheiro_inicial=5000\n";
        out.close();
        return;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
        if (k == "nome" && !v.empty()) g_cfg.name = v;
        else if (k == "porta") g_cfg.port = static_cast<uint16_t>(std::max(1024, std::min(65535, atoi(v.c_str()))));
        else if (k == "max_jogadores") g_cfg.maxPlayers = std::max(2, std::min(kMaxPlayers, atoi(v.c_str())));
        else if (k == "senha_admin") g_cfg.adminPass = v;
        else if (k == "pvp_fogo_amigo") g_cfg.pvpAllowed = (atoi(v.c_str()) != 0);
        else if (k == "hora_inicial") g_cfg.startHour = std::max(0, std::min(23, atoi(v.c_str())));
        else if (k == "dinheiro_inicial") g_cfg.startMoney = std::max<int64_t>(0, atoll(v.c_str()));
    }
    g_clockHour = static_cast<uint8_t>(g_cfg.startHour);
}

void sendTo(SOCKET sock, const sockaddr_in& to, const void* data, int len) {
    sendto(sock, reinterpret_cast<const char*>(data), len, 0,
           reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

void broadcastAll(SOCKET sock, const void* data, int len, int exceptId = -1) {
    for (int i = 0; i < kMaxPlayers; ++i) {
        if (!g_clients[i].active || i == exceptId) continue;
        sendTo(sock, g_clients[i].addr, data, len);
    }
}

void dropClient(SOCKET sock, int idx, const char* reason) {
    if (idx < 0 || idx >= kMaxPlayers || !g_clients[idx].active) return;
    printf("[SAIDA] ID #%d '%s' (%s) saiu (%s). Online: %u/%d\n",
           idx, g_clients[idx].name, addrStr(g_clients[idx].addr).c_str(), reason,
           countOnline() - 1, g_cfg.maxPlayers);
    g_clients[idx].active = false;
    g_clients[idx].hasState = false;

    PktPlayerLeft left{};
    left.h = {kProtoMagic, MSG_PLAYER_LEFT, uint8_t(idx), ++g_seq};
    left.remoteId = static_cast<uint8_t>(idx);
    left.onlineCount = countOnline();
    broadcastAll(sock, &left, sizeof(left));
}

void printLocalIps(uint16_t port) {
    char host[256] = {};
    if (gethostname(host, sizeof(host)) != 0) return;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* res = nullptr;
    if (getaddrinfo(host, nullptr, &hints, &res) == 0) {
        printf("Enderecos IP locais para conectar:\n");
        for (addrinfo* p = res; p; p = p->ai_next) {
            auto* sin = reinterpret_cast<sockaddr_in*>(p->ai_addr);
            char ip[64] = {};
            inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip));
            printf("  -> %s:%u\n", ip, port);
        }
        freeaddrinfo(res);
    }
}

}  // namespace

int main() {
    SetConsoleOutputCP(CP_UTF8);
    loadOrCreateConfig();

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "[ERRO] Falha ao iniciar Winsock2.\n");
        return 1;
    }

    SOCKET gameSock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    u_long nb = 1;
    ioctlsocket(gameSock, FIONBIO, &nb);
    sockaddr_in bindAddr{};
    bindAddr.sin_family = AF_INET;
    bindAddr.sin_port = htons(g_cfg.port);
    bindAddr.sin_addr.s_addr = INADDR_ANY;
    if (bind(gameSock, reinterpret_cast<sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR) {
        fprintf(stderr, "[ERRO] Nao foi possivel abrir a porta UDP %u (ja esta em uso?).\n", g_cfg.port);
        closesocket(gameSock);
        WSACleanup();
        return 1;
    }

    SOCKET lanSock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    BOOL reuse = TRUE;
    setsockopt(lanSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    ioctlsocket(lanSock, FIONBIO, &nb);
    sockaddr_in lanAddr{};
    lanAddr.sin_family = AF_INET;
    lanAddr.sin_port = htons(kLanDiscPort);
    lanAddr.sin_addr.s_addr = INADDR_ANY;
    bool lanOk = (bind(lanSock, reinterpret_cast<sockaddr*>(&lanAddr), sizeof(lanAddr)) == 0);

    printf("==================================================================\n");
    printf("   ViceMP Server v2.0 PRO - GTA VI Online / Co-op (Estilo FiveM)\n");
    printf("==================================================================\n");
    printf("Servidor         : %s\n", g_cfg.name.c_str());
    printf("Porta UDP        : %u | Max. Jogadores: %d\n", g_cfg.port, g_cfg.maxPlayers);
    printf("Descoberta LAN   : %s (Porta %u)\n", lanOk ? "ATIVA" : "OFF", kLanDiscPort);
    printf("PvP / Fogo Amigo : %s | Senha Admin: %s\n", g_cfg.pvpAllowed ? "LIGADO" : "DESLIGADO", g_cfg.adminPass.c_str());
    printLocalIps(g_cfg.port);
    printf("==================================================================\n");
    printf("Aguardando jogadores conectarem pelo plugin ViceMP.asi v2.0...\n\n");

    double lastClockTick = nowSec();
    char buf[1024];

    for (;;) {
        const double t = nowSec();
        if (t - lastClockTick >= 2.0) {
            lastClockTick = t;
            if (++g_clockMin >= 60) {
                g_clockMin = 0;
                g_clockHour = (g_clockHour + 1) % 24;
            }
        }

        // 1. Descoberta LAN
        if (lanOk) {
            sockaddr_in from{};
            int flen = sizeof(from);
            int n = recvfrom(lanSock, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &flen);
            if (n >= int(sizeof(MsgHeader))) {
                const auto* hdr = reinterpret_cast<const MsgHeader*>(buf);
                if (hdr->magic == kProtoMagic && hdr->type == MSG_LAN_DISCOVER) {
                    PktLanInfo info{};
                    info.h = {kProtoMagic, MSG_LAN_INFO, 0, ++g_seq};
                    info.gamePort = g_cfg.port;
                    info.onlineCount = countOnline();
                    info.maxPlayers = static_cast<uint8_t>(g_cfg.maxPlayers);
                    snprintf(info.serverName, sizeof(info.serverName), "%s", g_cfg.name.c_str());
                    sendTo(lanSock, from, &info, sizeof(info));
                }
            }
        }

        // 2. Pacotes dos clientes
        for (int burst = 0; burst < 64; ++burst) {
            sockaddr_in from{};
            int flen = sizeof(from);
            int n = recvfrom(gameSock, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &flen);
            if (n < int(sizeof(MsgHeader))) break;

            const auto* hdr = reinterpret_cast<const MsgHeader*>(buf);
            if (hdr->magic != kProtoMagic) continue;

            if (hdr->type == MSG_PING && n >= int(sizeof(PktPing))) {
                PktPing pong = *reinterpret_cast<const PktPing*>(buf);
                pong.h.type = MSG_PONG;
                sendTo(gameSock, from, &pong, sizeof(pong));
                continue;
            }

            if (hdr->type == MSG_HELLO && n >= int(sizeof(PktHello))) {
                const auto* hello = reinterpret_cast<const PktHello*>(buf);
                int slot = -1;
                for (int i = 0; i < g_cfg.maxPlayers; ++i)
                    if (g_clients[i].active && sameAddr(g_clients[i].addr, from)) { slot = i; break; }
                if (slot < 0) {
                    for (int i = 0; i < g_cfg.maxPlayers; ++i)
                        if (!g_clients[i].active) { slot = i; break; }
                }
                if (slot < 0) continue;

                bool firstPlayer = (countOnline() == 0);
                bool passOk = (!g_cfg.adminPass.empty() && strncmp(hello->adminPass, g_cfg.adminPass.c_str(), 23) == 0);

                ClientSlot& c = g_clients[slot];
                c.active = true;
                c.id = static_cast<uint8_t>(slot);
                c.addr = from;
                c.lastHeard = t;
                c.isAdmin = firstPlayer || passOk;
                c.money = g_cfg.startMoney;
                snprintf(c.name, sizeof(c.name), "%s", hello->name[0] ? hello->name : "Jogador");

                printf("[ENTRADA] ID #%d '%s' (%s) entrou [%s]. Online: %u/%d\n",
                       slot, c.name, addrStr(from).c_str(), c.isAdmin ? "ADMIN" : "PLAYER",
                       countOnline(), g_cfg.maxPlayers);

                PktWelcome w{};
                w.h = {kProtoMagic, MSG_WELCOME, uint8_t(slot), ++g_seq};
                w.assignedId = static_cast<uint8_t>(slot);
                w.isAdmin = c.isAdmin ? 1 : 0;
                w.pvpAllowed = g_cfg.pvpAllowed ? 1 : 0;
                w.maxPlayers = static_cast<uint8_t>(g_cfg.maxPlayers);
                w.clockHour = g_clockHour;
                w.clockMin = g_clockMin;
                w.onlineCount = countOnline();
                w.money = c.money;
                snprintf(w.serverName, sizeof(w.serverName), "%s", g_cfg.name.c_str());
                sendTo(gameSock, from, &w, sizeof(w));
            } else if (hdr->type == MSG_BYE) {
                for (int i = 0; i < kMaxPlayers; ++i)
                    if (g_clients[i].active && sameAddr(g_clients[i].addr, from))
                        dropClient(gameSock, i, "desconectou");
            } else if (hdr->type == MSG_PLAYER_STATE && n >= int(sizeof(PktPlayerState))) {
                int idx = -1;
                for (int i = 0; i < kMaxPlayers; ++i)
                    if (g_clients[i].active && sameAddr(g_clients[i].addr, from)) { idx = i; break; }
                if (idx < 0) continue;

                ClientSlot& c = g_clients[idx];
                c.lastHeard = t;
                PktPlayerState st = *reinterpret_cast<const PktPlayerState*>(buf);
                if (c.isAdmin) st.flags |= PFLAG_IS_ADMIN;
                else st.flags &= ~PFLAG_IS_ADMIN;

                if (st.flags & PFLAG_IN_VEH) {
                    uint32_t netId = c.hasState && (c.state.flags & PFLAG_IN_VEH) && c.state.vehModel == st.vehModel
                                     ? c.state.vehNetId : 0;
                    if (!netId) {
                        for (int j = 0; j < kMaxPlayers; ++j) {
                            if (j == idx || !g_clients[j].active || !g_clients[j].hasState) continue;
                            const auto& os = g_clients[j].state;
                            if ((os.flags & PFLAG_IN_VEH) && os.vehModel == st.vehModel && os.vehNetId) {
                                float dx = os.vehX - st.vehX, dy = os.vehY - st.vehY, dz = os.vehZ - st.vehZ;
                                if (dx * dx + dy * dy + dz * dz < 36.0f) { netId = os.vehNetId; break; }
                            }
                        }
                    }
                    if (!netId) netId = ++g_nextVehNetId;
                    st.vehNetId = netId;
                } else {
                    st.vehNetId = 0;
                }

                c.state = st;
                c.hasState = true;

                PktWorldSync sync{};
                sync.h = {kProtoMagic, MSG_WORLD_SYNC, uint8_t(idx), ++g_seq};
                sync.remoteId = static_cast<uint8_t>(idx);
                sync.flags = st.flags;
                sync.vehSeat = st.vehSeat;
                sync.onlineCount = countOnline();
                sync.clockHour = g_clockHour;
                sync.clockMin = g_clockMin;
                sync.pvpAllowed = g_cfg.pvpAllowed ? 1 : 0;
                snprintf(sync.name, sizeof(sync.name), "%s", c.name);
                sync.posX = st.posX; sync.posY = st.posY; sync.posZ = st.posZ;
                sync.heading = st.heading; sync.speed = st.speed;
                sync.pedModel = st.pedModel; sync.weaponHash = st.weaponHash;
                sync.health = st.health; sync.maxHealth = st.maxHealth;
                sync.aimX = st.aimX; sync.aimY = st.aimY; sync.aimZ = st.aimZ;
                sync.vehNetId = st.vehNetId; sync.vehModel = st.vehModel;
                sync.vehX = st.vehX; sync.vehY = st.vehY; sync.vehZ = st.vehZ;
                sync.vehHeading = st.vehHeading; sync.vehSpeed = st.vehSpeed;
                broadcastAll(gameSock, &sync, sizeof(sync), idx);
            } else if (hdr->type == MSG_ADMIN_CMD && n >= int(sizeof(PktAdminCmd))) {
                int idx = -1;
                for (int i = 0; i < kMaxPlayers; ++i)
                    if (g_clients[i].active && sameAddr(g_clients[i].addr, from)) { idx = i; break; }
                if (idx < 0 || !g_clients[idx].isAdmin) continue;

                const auto* ac = reinterpret_cast<const PktAdminCmd*>(buf);
                PktServerEvent ev{};
                ev.h = {kProtoMagic, MSG_SERVER_EVENT, uint8_t(idx), ++g_seq};
                ev.cmd = ac->cmd;
                ev.arg1 = ac->arg1;
                ev.arg2 = ac->arg2;
                ev.amount = ac->amount;
                ev.x = ac->x; ev.y = ac->y; ev.z = ac->z;

                const char* adm = g_clients[idx].name;
                switch (ac->cmd) {
                case ACMD_BRING_ALL:
                    snprintf(ev.text, sizeof(ev.text), "Admin %s puxou todos os jogadores!", adm);
                    printf("[ADMIN] %s puxou todos para (%.1f, %.1f, %.1f)\n", adm, ac->x, ac->y, ac->z);
                    broadcastAll(gameSock, &ev, sizeof(ev), idx);
                    break;
                case ACMD_HEAL_ALL:
                    snprintf(ev.text, sizeof(ev.text), "Admin %s curou 100%% da vida de todos!", adm);
                    printf("[ADMIN] %s curou todos os jogadores\n", adm);
                    broadcastAll(gameSock, &ev, sizeof(ev));
                    break;
                case ACMD_GIVE_MONEY_ALL:
                    for (int i = 0; i < kMaxPlayers; ++i) if (g_clients[i].active) g_clients[i].money += ac->amount;
                    snprintf(ev.text, sizeof(ev.text), "Admin %s enviou +$%d para todos!", adm, ac->amount);
                    printf("[ADMIN] %s deu +$%d para todos os jogadores\n", adm, ac->amount);
                    broadcastAll(gameSock, &ev, sizeof(ev));
                    break;
                case ACMD_SET_TIME:
                    g_clockHour = ac->arg1 % 24;
                    g_clockMin = ac->arg2 % 60;
                    snprintf(ev.text, sizeof(ev.text), "Admin %s definiu o horario para %02u:%02u", adm, g_clockHour, g_clockMin);
                    printf("[ADMIN] %s definiu horario %02u:%02u\n", adm, g_clockHour, g_clockMin);
                    broadcastAll(gameSock, &ev, sizeof(ev));
                    break;
                case ACMD_TOGGLE_PVP:
                    g_cfg.pvpAllowed = !g_cfg.pvpAllowed;
                    ev.arg1 = g_cfg.pvpAllowed ? 1 : 0;
                    snprintf(ev.text, sizeof(ev.text), "Admin %s: PvP / Fogo Amigo %s", adm, g_cfg.pvpAllowed ? "LIGADO" : "DESLIGADO");
                    printf("[ADMIN] %s alternou PvP -> %s\n", adm, g_cfg.pvpAllowed ? "ON" : "OFF");
                    broadcastAll(gameSock, &ev, sizeof(ev));
                    break;
                case ACMD_ANNOUNCE:
                    snprintf(ev.text, sizeof(ev.text), "%s: %s", adm, ac->text);
                    printf("[ANUNCIO] %s\n", ev.text);
                    broadcastAll(gameSock, &ev, sizeof(ev));
                    break;
                case ACMD_BRING_PLAYER:
                case ACMD_HEAL_PLAYER:
                case ACMD_GIVE_MONEY_PLAYER:
                case ACMD_KICK_PLAYER: {
                    int tid = ac->targetId;
                    if (tid < 0 || tid >= kMaxPlayers || !g_clients[tid].active) break;
                    if (ac->cmd == ACMD_BRING_PLAYER) {
                        snprintf(ev.text, sizeof(ev.text), "Admin %s puxou voce!", adm);
                        sendTo(gameSock, g_clients[tid].addr, &ev, sizeof(ev));
                        printf("[ADMIN] %s puxou ID #%d '%s'\n", adm, tid, g_clients[tid].name);
                    } else if (ac->cmd == ACMD_HEAL_PLAYER) {
                        snprintf(ev.text, sizeof(ev.text), "Admin %s curou sua vida!", adm);
                        sendTo(gameSock, g_clients[tid].addr, &ev, sizeof(ev));
                        printf("[ADMIN] %s curou ID #%d '%s'\n", adm, tid, g_clients[tid].name);
                    } else if (ac->cmd == ACMD_GIVE_MONEY_PLAYER) {
                        g_clients[tid].money += ac->amount;
                        snprintf(ev.text, sizeof(ev.text), "Admin %s deu +$%d para voce!", adm, ac->amount);
                        sendTo(gameSock, g_clients[tid].addr, &ev, sizeof(ev));
                        printf("[ADMIN] %s deu +$%d para ID #%d '%s'\n", adm, ac->amount, tid, g_clients[tid].name);
                    } else if (ac->cmd == ACMD_KICK_PLAYER && tid != idx) {
                        snprintf(ev.text, sizeof(ev.text), "Voce foi expulso pelo Admin %s.", adm);
                        sendTo(gameSock, g_clients[tid].addr, &ev, sizeof(ev));
                        dropClient(gameSock, tid, "expulso pelo admin");
                    }
                    break;
                }
                default:
                    break;
                }
            }
        }

        for (int i = 0; i < kMaxPlayers; ++i)
            if (g_clients[i].active && (t - g_clients[i].lastHeard) > 8.0)
                dropClient(gameSock, i, "timeout");

        Sleep(8);
    }

    closesocket(gameSock);
    if (lanOk) closesocket(lanSock);
    WSACleanup();
    return 0;
}
