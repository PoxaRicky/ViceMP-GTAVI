// ViceMP_Server.exe v3.0 PRO - Servidor Autoritativo UDP + Painel Web HTTP (estilo txAdmin) para GTA VI.
// Recursos:
//  - Painel Web em tempo real: http://localhost:8080 (jogadores, logs, configurações, dinheiro, kick/ban, plugins)
//  - Persistência automática: server.ini, accounts.ini (salva dinheiro/cargo por nick!), bans.txt e pasta plugins\
//  - Spawn Global sincronizado (traz jogadores para o ponto oficial do servidor ao entrar)
//  - Salário RP automático (Paycheck), Chat Global, Anúncios, Horário Global, NetID de veículos sem duplicar!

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
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "vicemp_proto.h"

namespace {
using namespace vicemp;

struct ServerConfig {
    std::string name       = "Servidor ViceMP Brasil";
    std::string welcome    = "Seja bem-vindo ao servidor!";
    std::string gameMode   = "RP Livre";
    uint16_t    port       = kDefaultPort;
    uint16_t    webPort    = kWebPort;
    int         maxPlayers = 8;
    std::string adminPass  = "admin123";
    bool        pvpAllowed = false;
    bool        forceSpawn = true;
    int         startHour  = 12;
    int64_t     startMoney = 5000;
    int32_t     paycheck   = 1500;
    float       spawnX     = -2332.0f;
    float       spawnY     = -5546.0f;
    float       spawnZ     = 3.0f;
};

struct AccountData {
    int64_t money = 5000;
    uint8_t role  = ROLE_PLAYER;
};

struct ClientSlot {
    bool active = false;
    uint8_t id = 0;
    uint8_t role = ROLE_PLAYER;
    sockaddr_in addr{};
    char name[24] = {};
    int64_t money = 5000;
    double lastHeard = 0.0;
    PktPlayerState state{};
    bool hasState = false;
};

std::mutex g_mtx;
ServerConfig g_cfg;
ClientSlot g_clients[kMaxPlayers];
std::map<std::string, AccountData> g_accounts;
std::set<std::string> g_bannedIps;
std::deque<std::string> g_logs;
uint8_t g_clockHour = 12;
uint8_t g_clockMin = 0;
uint16_t g_seq = 0;
uint32_t g_nextVehNetId = 100;
SOCKET g_gameSock = INVALID_SOCKET;

double nowSec() {
    static const auto t0 = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

std::string ipOnly(const sockaddr_in& a) {
    char ip[64] = {};
    inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
    return ip;
}

bool sameAddr(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

uint8_t countOnlineLocked() {
    uint8_t n = 0;
    for (int i = 0; i < kMaxPlayers; ++i) if (g_clients[i].active) ++n;
    return n;
}

void addLogLocked(const char* fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char line[600];
    snprintf(line, sizeof(line), "[%02d:%02d:%02d] %s", st.wHour, st.wMinute, st.wSecond, msg);
    printf("%s\n", line);
    g_logs.push_back(line);
    while (g_logs.size() > 80) g_logs.pop_front();
}

void saveConfigLocked() {
    std::ofstream out("server.ini");
    out << "# Configuracoes do Servidor ViceMP v3.0 PRO (GTA VI Online / RP)\n"
        << "nome=" << g_cfg.name << "\n"
        << "boas_vindas=" << g_cfg.welcome << "\n"
        << "modo=" << g_cfg.gameMode << "\n"
        << "porta=" << g_cfg.port << "\n"
        << "porta_web=" << g_cfg.webPort << "\n"
        << "max_jogadores=" << g_cfg.maxPlayers << "\n"
        << "senha_admin=" << g_cfg.adminPass << "\n"
        << "pvp_fogo_amigo=" << (g_cfg.pvpAllowed ? 1 : 0) << "\n"
        << "forcar_spawn_global=" << (g_cfg.forceSpawn ? 1 : 0) << "\n"
        << "hora_inicial=" << g_cfg.startHour << "\n"
        << "dinheiro_inicial=" << g_cfg.startMoney << "\n"
        << "salario_rp=" << g_cfg.paycheck << "\n"
        << "spawn_x=" << g_cfg.spawnX << "\n"
        << "spawn_y=" << g_cfg.spawnY << "\n"
        << "spawn_z=" << g_cfg.spawnZ << "\n";
}

void loadConfigLocked() {
    std::ifstream in("server.ini");
    if (!in.good()) { saveConfigLocked(); return; }
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
        if (k == "nome" && !v.empty()) g_cfg.name = v;
        else if (k == "boas_vindas" && !v.empty()) g_cfg.welcome = v;
        else if (k == "modo" && !v.empty()) g_cfg.gameMode = v;
        else if (k == "porta") g_cfg.port = static_cast<uint16_t>(std::max(1024, std::min(65535, atoi(v.c_str()))));
        else if (k == "porta_web") g_cfg.webPort = static_cast<uint16_t>(std::max(1024, std::min(65535, atoi(v.c_str()))));
        else if (k == "max_jogadores") g_cfg.maxPlayers = std::max(2, std::min(kMaxPlayers, atoi(v.c_str())));
        else if (k == "senha_admin") g_cfg.adminPass = v;
        else if (k == "pvp_fogo_amigo") g_cfg.pvpAllowed = (atoi(v.c_str()) != 0);
        else if (k == "forcar_spawn_global") g_cfg.forceSpawn = (atoi(v.c_str()) != 0);
        else if (k == "hora_inicial") g_cfg.startHour = std::max(0, std::min(23, atoi(v.c_str())));
        else if (k == "dinheiro_inicial") g_cfg.startMoney = std::max<int64_t>(0, atoll(v.c_str()));
        else if (k == "salario_rp") g_cfg.paycheck = std::max(0, atoi(v.c_str()));
        else if (k == "spawn_x") g_cfg.spawnX = float(atof(v.c_str()));
        else if (k == "spawn_y") g_cfg.spawnY = float(atof(v.c_str()));
        else if (k == "spawn_z") g_cfg.spawnZ = float(atof(v.c_str()));
    }
    g_clockHour = static_cast<uint8_t>(g_cfg.startHour);
}

void saveAccountsLocked() {
    std::ofstream out("accounts.ini");
    out << "# Contas salvas do Servidor ViceMP (nick=dinheiro,cargo)\n";
    for (const auto& kv : g_accounts)
        out << kv.first << "=" << kv.second.money << "," << int(kv.second.role) << "\n";
}

void loadAccountsLocked() {
    std::ifstream in("accounts.ini");
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto eq = line.find('=');
        auto cm = line.find(',', eq == std::string::npos ? 0 : eq);
        if (eq == std::string::npos || cm == std::string::npos) continue;
        std::string nick = line.substr(0, eq);
        AccountData acc{};
        acc.money = atoll(line.substr(eq + 1, cm - eq - 1).c_str());
        acc.role = static_cast<uint8_t>(atoi(line.substr(cm + 1).c_str()));
        g_accounts[nick] = acc;
    }
}

void saveBansLocked() {
    std::ofstream out("bans.txt");
    for (const auto& ip : g_bannedIps) out << ip << "\n";
}

void loadBansLocked() {
    std::ifstream in("bans.txt");
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && line[0] != '#') g_bannedIps.insert(line);
    }
}

void sendToLocked(const sockaddr_in& to, const void* data, int len) {
    if (g_gameSock == INVALID_SOCKET) return;
    sendto(g_gameSock, reinterpret_cast<const char*>(data), len, 0,
           reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

void broadcastAllLocked(const void* data, int len, int exceptId = -1) {
    for (int i = 0; i < kMaxPlayers; ++i) {
        if (!g_clients[i].active || i == exceptId) continue;
        sendToLocked(g_clients[i].addr, data, len);
    }
}

void dropClientLocked(int idx, const char* reason) {
    if (idx < 0 || idx >= kMaxPlayers || !g_clients[idx].active) return;
    g_accounts[g_clients[idx].name] = {g_clients[idx].money, g_clients[idx].role};
    saveAccountsLocked();

    addLogLocked("[SAIDA] #%d '%s' (%s) saiu (%s). Online: %u/%d",
                 idx, g_clients[idx].name, ipOnly(g_clients[idx].addr).c_str(), reason,
                 countOnlineLocked() - 1, g_cfg.maxPlayers);
    char leftName[24] = {};
    snprintf(leftName, sizeof(leftName), "%s", g_clients[idx].name);
    g_clients[idx].active = false;
    g_clients[idx].hasState = false;

    PktPlayerLeft left{};
    left.h = {kProtoMagic, MSG_PLAYER_LEFT, uint8_t(idx), ++g_seq};
    left.remoteId = static_cast<uint8_t>(idx);
    left.onlineCount = countOnlineLocked();
    snprintf(left.name, sizeof(left.name), "%s", leftName);
    broadcastAllLocked(&left, sizeof(left));
}

// ---- Executa Comandos Administrativos (usado pelo Painel Web E pelo Menu In-Game!) ----------------
std::string executeAdminActionLocked(const char* actor, uint8_t cmd, int targetId, uint8_t a1, uint8_t a2,
                                     int32_t amount, float x, float y, float z, const char* text) {
    PktServerEvent ev{};
    ev.h = {kProtoMagic, MSG_SERVER_EVENT, 0, ++g_seq};
    ev.cmd = cmd; ev.arg1 = a1; ev.arg2 = a2; ev.amount = amount;
    ev.x = x; ev.y = y; ev.z = z;

    switch (cmd) {
    case ACMD_BRING_ALL:
        snprintf(ev.text, sizeof(ev.text), "Admin %s puxou todos os jogadores!", actor);
        addLogLocked("[ADMIN] %s puxou todos para (%.1f, %.1f, %.1f)", actor, x, y, z);
        broadcastAllLocked(&ev, sizeof(ev), targetId);
        return "Todos os jogadores foram puxados!";
    case ACMD_HEAL_ALL:
        snprintf(ev.text, sizeof(ev.text), "Admin %s curou 100%% da vida de todos!", actor);
        addLogLocked("[ADMIN] %s curou todos os jogadores.", actor);
        broadcastAllLocked(&ev, sizeof(ev));
        return "Todos os jogadores foram curados!";
    case ACMD_GIVE_MONEY_ALL:
        for (int i = 0; i < kMaxPlayers; ++i) {
            if (!g_clients[i].active) continue;
            g_clients[i].money += amount;
            g_accounts[g_clients[i].name] = {g_clients[i].money, g_clients[i].role};
        }
        saveAccountsLocked();
        snprintf(ev.text, sizeof(ev.text), "Admin %s enviou +$%d para todos!", actor, amount);
        addLogLocked("[ADMIN] %s deu +$%d para todos.", actor, amount);
        broadcastAllLocked(&ev, sizeof(ev));
        return "Dinheiro enviado para todos!";
    case ACMD_REPAIR_ALL_VEH:
        snprintf(ev.text, sizeof(ev.text), "Admin %s reparou todos os veículos!", actor);
        addLogLocked("[ADMIN] %s reparou todos os veículos.", actor);
        broadcastAllLocked(&ev, sizeof(ev));
        return "Veículos reparados!";
    case ACMD_SET_TIME:
        g_clockHour = a1 % 24;
        g_clockMin = a2 % 60;
        snprintf(ev.text, sizeof(ev.text), "Admin %s definiu o horário para %02u:%02u", actor, g_clockHour, g_clockMin);
        addLogLocked("[ADMIN] %s mudou horário para %02u:%02u.", actor, g_clockHour, g_clockMin);
        broadcastAllLocked(&ev, sizeof(ev));
        return "Horário global atualizado!";
    case ACMD_TOGGLE_PVP:
        g_cfg.pvpAllowed = !g_cfg.pvpAllowed;
        saveConfigLocked();
        ev.arg1 = g_cfg.pvpAllowed ? 1 : 0;
        snprintf(ev.text, sizeof(ev.text), "Admin %s: PvP / Fogo Amigo %s", actor, g_cfg.pvpAllowed ? "LIGADO" : "DESLIGADO");
        addLogLocked("[ADMIN] %s alterou PvP -> %s.", actor, g_cfg.pvpAllowed ? "ON" : "OFF");
        broadcastAllLocked(&ev, sizeof(ev));
        return g_cfg.pvpAllowed ? "PvP LIGADO!" : "PvP DESLIGADO!";
    case ACMD_ANNOUNCE:
        snprintf(ev.text, sizeof(ev.text), "%s: %s", actor, text ? text : "");
        addLogLocked("[ANUNCIO] %s", ev.text);
        broadcastAllLocked(&ev, sizeof(ev));
        return "Anúncio enviado na tela de todos!";
    case ACMD_SET_SPAWN:
        g_cfg.spawnX = x; g_cfg.spawnY = y; g_cfg.spawnZ = z;
        saveConfigLocked();
        snprintf(ev.text, sizeof(ev.text), "Admin %s definiu novo Spawn Oficial do servidor!", actor);
        addLogLocked("[ADMIN] %s definiu Spawn Oficial em (%.1f, %.1f, %.1f).", actor, x, y, z);
        broadcastAllLocked(&ev, sizeof(ev));
        return "Spawn oficial salvo!";
    case ACMD_BRING_PLAYER:
    case ACMD_HEAL_PLAYER:
    case ACMD_GIVE_MONEY_PLAYER:
    case ACMD_SET_ROLE:
    case ACMD_KICK_PLAYER:
    case ACMD_BAN_PLAYER: {
        if (targetId < 0 || targetId >= kMaxPlayers || !g_clients[targetId].active)
            return "Jogador não encontrado nesse ID.";
        ClientSlot& t = g_clients[targetId];
        if (cmd == ACMD_BRING_PLAYER) {
            snprintf(ev.text, sizeof(ev.text), "Admin %s puxou você!", actor);
            sendToLocked(t.addr, &ev, sizeof(ev));
            addLogLocked("[ADMIN] %s puxou #%d '%s'.", actor, targetId, t.name);
            return "Jogador puxado!";
        }
        if (cmd == ACMD_HEAL_PLAYER) {
            snprintf(ev.text, sizeof(ev.text), "Admin %s curou sua vida!", actor);
            sendToLocked(t.addr, &ev, sizeof(ev));
            addLogLocked("[ADMIN] %s curou #%d '%s'.", actor, targetId, t.name);
            return "Jogador curado!";
        }
        if (cmd == ACMD_GIVE_MONEY_PLAYER) {
            t.money += amount;
            g_accounts[t.name] = {t.money, t.role};
            saveAccountsLocked();
            snprintf(ev.text, sizeof(ev.text), "Admin %s deu +$%d para você!", actor, amount);
            sendToLocked(t.addr, &ev, sizeof(ev));
            addLogLocked("[ADMIN] %s deu +$%d para #%d '%s'.", actor, amount, targetId, t.name);
            return "Dinheiro enviado!";
        }
        if (cmd == ACMD_SET_ROLE) {
            t.role = (t.role + 1) % 3;
            g_accounts[t.name] = {t.money, t.role};
            saveAccountsLocked();
            ev.arg1 = t.role;
            const char* rn = t.role == ROLE_ADMIN ? "ADMIN" : (t.role == ROLE_VIP ? "VIP" : "PLAYER");
            snprintf(ev.text, sizeof(ev.text), "Seu cargo foi alterado para [%s]!", rn);
            sendToLocked(t.addr, &ev, sizeof(ev));
            addLogLocked("[ADMIN] %s alterou cargo de '%s' para %s.", actor, t.name, rn);
            return std::string("Cargo alterado para ") + rn;
        }
        if (cmd == ACMD_KICK_PLAYER || cmd == ACMD_BAN_PLAYER) {
            if (cmd == ACMD_BAN_PLAYER) {
                g_bannedIps.insert(ipOnly(t.addr));
                saveBansLocked();
            }
            ev.cmd = ACMD_KICK_PLAYER;
            snprintf(ev.text, sizeof(ev.text), cmd == ACMD_BAN_PLAYER ? "Você foi BANIDO pelo Admin %s." : "Você foi expulso pelo Admin %s.", actor);
            sendToLocked(t.addr, &ev, sizeof(ev));
            dropClientLocked(targetId, cmd == ACMD_BAN_PLAYER ? "banido" : "expulso");
            return cmd == ACMD_BAN_PLAYER ? "Jogador banido por IP!" : "Jogador expulso!";
        }
        break;
    }
    default: break;
    }
    return "OK";
}

// ---- Servidor Web HTTP Embutido (http://localhost:8080 - Painel txAdmin) --------------------------
std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') {}
        else if (c < 0x20) out += ' ';
        else out += char(c);
    }
    return out;
}

std::string urlDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') out += ' ';
        else if (s[i] == '%' && i + 2 < s.size()) {
            char hex[3] = {s[i + 1], s[i + 2], 0};
            out += char(strtol(hex, nullptr, 16));
            i += 2;
        } else out += s[i];
    }
    return out;
}

std::string queryParam(const std::string& qs, const std::string& key) {
    size_t pos = 0;
    while (pos < qs.size()) {
        size_t amp = qs.find('&', pos);
        std::string pair = qs.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        size_t eq = pair.find('=');
        if (eq != std::string::npos && pair.substr(0, eq) == key)
            return urlDecode(pair.substr(eq + 1));
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return "";
}

std::string buildStatusJson() {
    std::lock_guard<std::mutex> lk(g_mtx);
    std::ostringstream ss;
    char clk[16];
    snprintf(clk, sizeof(clk), "%02u:%02u", g_clockHour, g_clockMin);
    ss << "{"
       << "\"name\":\"" << jsonEscape(g_cfg.name) << "\","
       << "\"welcome\":\"" << jsonEscape(g_cfg.welcome) << "\","
       << "\"mode\":\"" << jsonEscape(g_cfg.gameMode) << "\","
       << "\"port\":" << g_cfg.port << ","
       << "\"online\":" << int(countOnlineLocked()) << ","
       << "\"maxPlayers\":" << g_cfg.maxPlayers << ","
       << "\"clock\":\"" << clk << "\","
       << "\"pvp\":" << (g_cfg.pvpAllowed ? "true" : "false") << ","
       << "\"forceSpawn\":" << (g_cfg.forceSpawn ? "true" : "false") << ","
       << "\"paycheck\":" << g_cfg.paycheck << ","
       << "\"adminPass\":\"" << jsonEscape(g_cfg.adminPass) << "\","
       << "\"uptimeMin\":" << int(nowSec() / 60.0) << ","
       << "\"players\":[";
    bool first = true;
    for (int i = 0; i < kMaxPlayers; ++i) {
        const ClientSlot& c = g_clients[i];
        if (!c.active) continue;
        if (!first) ss << ",";
        first = false;
        ss << "{"
           << "\"id\":" << int(c.id) << ","
           << "\"name\":\"" << jsonEscape(c.name) << "\","
           << "\"role\":" << int(c.role) << ","
           << "\"hp\":" << c.state.health << ","
           << "\"maxHp\":" << (c.state.maxHealth > 0 ? c.state.maxHealth : 200) << ","
           << "\"money\":" << c.money << ","
           << "\"ip\":\"" << ipOnly(c.addr) << "\","
           << "\"inVeh\":" << ((c.state.flags & PFLAG_IN_VEH) ? "true" : "false") << ","
           << "\"zone\":\"" << jsonEscape(c.state.zoneName[0] ? c.state.zoneName : "Leonida") << "\""
           << "}";
    }
    ss << "],\"logs\":[";
    for (size_t i = 0; i < g_logs.size(); ++i) {
        if (i) ss << ",";
        ss << "\"" << jsonEscape(g_logs[i]) << "\"";
    }
    ss << "],\"plugins\":[";
    WIN32_FIND_DATAA fd{};
    HANDLE hf = FindFirstFileA("plugins\\*", &fd);
    bool pf = true;
    if (hf != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                if (!pf) ss << ",";
                pf = false;
                ss << "\"" << jsonEscape(fd.cFileName) << "\"";
            }
        } while (FindNextFileA(hf, &fd));
        FindClose(hf);
    }
    ss << "]}";
    return ss.str();
}

void webServerThread(uint16_t webPort) {
    SOCKET srv = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (srv == INVALID_SOCKET) return;
    BOOL reuse = TRUE;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(webPort);
    addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(srv, 16) != 0) {
        closesocket(srv);
        return;
    }

    char req[4096];
    for (;;) {
        SOCKET cli = accept(srv, nullptr, nullptr);
        if (cli == INVALID_SOCKET) { Sleep(10); continue; }
        int n = recv(cli, req, sizeof(req) - 1, 0);
        if (n <= 0) { closesocket(cli); continue; }
        req[n] = 0;

        std::string firstLine(req, strcspn(req, "\r\n"));
        size_t sp1 = firstLine.find(' '), sp2 = firstLine.find(' ', sp1 == std::string::npos ? 0 : sp1 + 1);
        std::string fullPath = (sp1 != std::string::npos && sp2 != std::string::npos) ? firstLine.substr(sp1 + 1, sp2 - sp1 - 1) : "/";
        size_t qm = fullPath.find('?');
        std::string path = (qm == std::string::npos) ? fullPath : fullPath.substr(0, qm);
        std::string qs   = (qm == std::string::npos) ? "" : fullPath.substr(qm + 1);

        std::string ctype = "text/plain; charset=utf-8";
        std::string body;

        if (path == "/" || path == "/index.html") {
            ctype = "text/html; charset=utf-8";
            std::ifstream f("web\\index.html", std::ios::binary);
            if (f.good()) {
                std::ostringstream os; os << f.rdbuf(); body = os.str();
            } else {
                body = "<h1>ViceMP Web Panel</h1><p>Arquivo web\\index.html nao encontrado.</p>";
            }
        } else if (path == "/api/status") {
            ctype = "application/json; charset=utf-8";
            body = buildStatusJson();
        } else if (path == "/api/action") {
            std::string cmd = queryParam(qs, "cmd");
            int id = atoi(queryParam(qs, "id").c_str());
            int amount = atoi(queryParam(qs, "amount").c_str());
            int h = atoi(queryParam(qs, "h").c_str());
            std::string txt = queryParam(qs, "text");
            std::lock_guard<std::mutex> lk(g_mtx);
            if (cmd == "heal_all")       body = executeAdminActionLocked("WebPanel", ACMD_HEAL_ALL, -1, 0, 0, 0, 0, 0, 0, nullptr);
            else if (cmd == "money_all") body = executeAdminActionLocked("WebPanel", ACMD_GIVE_MONEY_ALL, -1, 0, 0, amount > 0 ? amount : 10000, 0, 0, 0, nullptr);
            else if (cmd == "repair_all")body = executeAdminActionLocked("WebPanel", ACMD_REPAIR_ALL_VEH, -1, 0, 0, 0, 0, 0, 0, nullptr);
            else if (cmd == "toggle_pvp")body = executeAdminActionLocked("WebPanel", ACMD_TOGGLE_PVP, -1, 0, 0, 0, 0, 0, 0, nullptr);
            else if (cmd == "time")      body = executeAdminActionLocked("WebPanel", ACMD_SET_TIME, -1, uint8_t(h), 0, 0, 0, 0, 0, nullptr);
            else if (cmd == "announce")  body = executeAdminActionLocked("WebPanel", ACMD_ANNOUNCE, -1, 0, 0, 0, 0, 0, 0, txt.c_str());
            else if (cmd == "chat") {
                PktServerEvent cev{};
                cev.h = {kProtoMagic, MSG_SERVER_EVENT, 0, ++g_seq};
                cev.cmd = ACMD_CHAT_BROADCAST;
                snprintf(cev.text, sizeof(cev.text), "[SERVIDOR] %s", txt.c_str());
                addLogLocked("[CHAT] %s", cev.text);
                broadcastAllLocked(&cev, sizeof(cev));
                body = "Mensagem enviada no Chat RP!";
            }
            else if (cmd == "heal")      body = executeAdminActionLocked("WebPanel", ACMD_HEAL_PLAYER, id, 0, 0, 0, 0, 0, 0, nullptr);
            else if (cmd == "money")     body = executeAdminActionLocked("WebPanel", ACMD_GIVE_MONEY_PLAYER, id, 0, 0, amount > 0 ? amount : 50000, 0, 0, 0, nullptr);
            else if (cmd == "role")      body = executeAdminActionLocked("WebPanel", ACMD_SET_ROLE, id, 0, 0, 0, 0, 0, 0, nullptr);
            else if (cmd == "kick")      body = executeAdminActionLocked("WebPanel", ACMD_KICK_PLAYER, id, 0, 0, 0, 0, 0, 0, nullptr);
            else if (cmd == "ban")       body = executeAdminActionLocked("WebPanel", ACMD_BAN_PLAYER, id, 0, 0, 0, 0, 0, 0, nullptr);
            else body = "Comando desconhecido.";
        } else if (path == "/api/config") {
            std::lock_guard<std::mutex> lk(g_mtx);
            std::string nm = queryParam(qs, "name");
            std::string wl = queryParam(qs, "welcome");
            std::string md = queryParam(qs, "mode");
            std::string mx = queryParam(qs, "max");
            std::string fs = queryParam(qs, "force_spawn");
            std::string py = queryParam(qs, "paycheck");
            std::string ps = queryParam(qs, "pass");
            if (!nm.empty()) g_cfg.name = nm;
            if (!wl.empty()) g_cfg.welcome = wl;
            if (!md.empty()) g_cfg.gameMode = md;
            if (!mx.empty()) g_cfg.maxPlayers = std::max(2, std::min(kMaxPlayers, atoi(mx.c_str())));
            if (!fs.empty()) g_cfg.forceSpawn = (atoi(fs.c_str()) != 0);
            if (!py.empty()) g_cfg.paycheck = std::max(0, atoi(py.c_str()));
            if (!ps.empty()) g_cfg.adminPass = ps;
            saveConfigLocked();
            addLogLocked("[WEB] Configurações salvas: '%s' | Modo: %s", g_cfg.name.c_str(), g_cfg.gameMode.c_str());
            body = "Configurações salvas em server.ini!";
        } else {
            body = "404";
        }

        std::ostringstream resp;
        resp << "HTTP/1.1 200 OK\r\nContent-Type: " << ctype
             << "\r\nContent-Length: " << body.size()
             << "\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n" << body;
        std::string rstr = resp.str();
        send(cli, rstr.data(), int(rstr.size()), 0);
        closesocket(cli);
    }
}

}  // namespace

int main() {
    SetConsoleOutputCP(CP_UTF8);
    CreateDirectoryA("plugins", nullptr);
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        loadConfigLocked();
        loadAccountsLocked();
        loadBansLocked();
    }

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { fprintf(stderr, "[ERRO] Winsock2 falhou.\n"); return 1; }

    g_gameSock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    u_long nb = 1;
    ioctlsocket(g_gameSock, FIONBIO, &nb);
    sockaddr_in bindAddr{};
    bindAddr.sin_family = AF_INET;
    bindAddr.sin_port = htons(g_cfg.port);
    bindAddr.sin_addr.s_addr = INADDR_ANY;
    if (bind(g_gameSock, reinterpret_cast<sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR) {
        fprintf(stderr, "[ERRO] Porta UDP %u ja esta em uso!\n", g_cfg.port);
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

    std::thread(webServerThread, g_cfg.webPort).detach();

    printf("====================================================================\n");
    printf("   ViceMP Server v3.0 PRO - GTA VI Online / RP + Painel Web\n");
    printf("====================================================================\n");
    printf("  Servidor       : %s (%s)\n", g_cfg.name.c_str(), g_cfg.gameMode.c_str());
    printf("  Porta UDP      : %u | Max. Jogadores: %d | LAN: %s\n", g_cfg.port, g_cfg.maxPlayers, lanOk ? "ATIVA" : "OFF");
    printf("  PAINEL WEB     : http://localhost:%u\n", g_cfg.webPort);
    printf("====================================================================\n\n");
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        addLogLocked("Servidor ViceMP v3.0 PRO iniciado na porta UDP %u (Painel Web: http://localhost:%u)", g_cfg.port, g_cfg.webPort);
    }

    double lastClockTick = nowSec();
    double lastPaycheck  = nowSec();
    char buf[1024];

    for (;;) {
        const double t = nowSec();

        {
            std::lock_guard<std::mutex> lk(g_mtx);
            if (t - lastClockTick >= 2.0) {
                lastClockTick = t;
                if (++g_clockMin >= 60) { g_clockMin = 0; g_clockHour = (g_clockHour + 1) % 24; }
            }
            if (g_cfg.paycheck > 0 && t - lastPaycheck >= 300.0) {
                lastPaycheck = t;
                if (countOnlineLocked() > 0) {
                    executeAdminActionLocked("Salário RP", ACMD_GIVE_MONEY_ALL, -1, 0, 0, g_cfg.paycheck, 0, 0, 0, nullptr);
                }
            }
        }

        if (lanOk) {
            sockaddr_in from{};
            int flen = sizeof(from);
            int n = recvfrom(lanSock, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &flen);
            if (n >= int(sizeof(MsgHeader))) {
                const auto* hdr = reinterpret_cast<const MsgHeader*>(buf);
                if (hdr->magic == kProtoMagic && hdr->type == MSG_LAN_DISCOVER) {
                    std::lock_guard<std::mutex> lk(g_mtx);
                    PktLanInfo info{};
                    info.h = {kProtoMagic, MSG_LAN_INFO, 0, ++g_seq};
                    info.gamePort = g_cfg.port;
                    info.onlineCount = countOnlineLocked();
                    info.maxPlayers = static_cast<uint8_t>(g_cfg.maxPlayers);
                    snprintf(info.serverName, sizeof(info.serverName), "%s", g_cfg.name.c_str());
                    snprintf(info.gameMode, sizeof(info.gameMode), "%s", g_cfg.gameMode.c_str());
                    sendto(lanSock, reinterpret_cast<const char*>(&info), sizeof(info), 0, reinterpret_cast<sockaddr*>(&from), sizeof(from));
                }
            }
        }

        for (int burst = 0; burst < 64; ++burst) {
            sockaddr_in from{};
            int flen = sizeof(from);
            int n = recvfrom(g_gameSock, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &flen);
            if (n < int(sizeof(MsgHeader))) break;

            const auto* hdr = reinterpret_cast<const MsgHeader*>(buf);
            if (hdr->magic != kProtoMagic) continue;

            std::lock_guard<std::mutex> lk(g_mtx);

            if (hdr->type == MSG_PING && n >= int(sizeof(PktPing))) {
                PktPing pong = *reinterpret_cast<const PktPing*>(buf);
                pong.h.type = MSG_PONG;
                sendToLocked(from, &pong, sizeof(pong));
                continue;
            }

            if (hdr->type == MSG_HELLO && n >= int(sizeof(PktHello))) {
                std::string cip = ipOnly(from);
                if (g_bannedIps.count(cip)) {
                    addLogLocked("[BAN] Conexão bloqueada de IP banido: %s", cip.c_str());
                    continue;
                }
                const auto* hello = reinterpret_cast<const PktHello*>(buf);
                int slot = -1;
                for (int i = 0; i < g_cfg.maxPlayers; ++i)
                    if (g_clients[i].active && sameAddr(g_clients[i].addr, from)) { slot = i; break; }
                if (slot < 0) {
                    for (int i = 0; i < g_cfg.maxPlayers; ++i)
                        if (!g_clients[i].active) { slot = i; break; }
                }
                if (slot < 0) continue;

                bool firstPlayer = (countOnlineLocked() == 0);
                bool passOk = (!g_cfg.adminPass.empty() && strncmp(hello->adminPass, g_cfg.adminPass.c_str(), 23) == 0);

                ClientSlot& c = g_clients[slot];
                c.active = true;
                c.id = static_cast<uint8_t>(slot);
                c.addr = from;
                c.lastHeard = t;
                snprintf(c.name, sizeof(c.name), "%s", hello->name[0] ? hello->name : "Jogador");

                auto it = g_accounts.find(c.name);
                if (it != g_accounts.end()) {
                    c.money = it->second.money;
                    c.role = it->second.role;
                } else {
                    c.money = g_cfg.startMoney;
                    c.role = ROLE_PLAYER;
                }
                if (firstPlayer || passOk) c.role = ROLE_ADMIN;
                g_accounts[c.name] = {c.money, c.role};
                saveAccountsLocked();

                addLogLocked("[ENTRADA] #%d '%s' (%s) entrou [%s] ($%lld). Online: %u/%d",
                             slot, c.name, cip.c_str(), c.role == ROLE_ADMIN ? "ADMIN" : (c.role == ROLE_VIP ? "VIP" : "PLAYER"),
                             static_cast<long long>(c.money), countOnlineLocked(), g_cfg.maxPlayers);

                PktServerEvent joinEv{};
                joinEv.h = {kProtoMagic, MSG_SERVER_EVENT, uint8_t(slot), ++g_seq};
                joinEv.cmd = ACMD_CHAT_BROADCAST;
                snprintf(joinEv.text, sizeof(joinEv.text), "[SERVIDOR] %s entrou no servidor!", c.name);
                broadcastAllLocked(&joinEv, sizeof(joinEv), slot);

                PktWelcome w{};
                w.h = {kProtoMagic, MSG_WELCOME, uint8_t(slot), ++g_seq};
                w.assignedId = static_cast<uint8_t>(slot);
                w.role = c.role;
                w.pvpAllowed = g_cfg.pvpAllowed ? 1 : 0;
                w.maxPlayers = static_cast<uint8_t>(g_cfg.maxPlayers);
                w.clockHour = g_clockHour;
                w.clockMin = g_clockMin;
                w.onlineCount = countOnlineLocked();
                w.forceSpawn = g_cfg.forceSpawn ? 1 : 0;
                w.money = c.money;
                w.spawnX = g_cfg.spawnX; w.spawnY = g_cfg.spawnY; w.spawnZ = g_cfg.spawnZ;
                snprintf(w.serverName, sizeof(w.serverName), "%s", g_cfg.name.c_str());
                snprintf(w.welcomeMsg, sizeof(w.welcomeMsg), "%s", g_cfg.welcome.c_str());
                snprintf(w.gameMode, sizeof(w.gameMode), "%s", g_cfg.gameMode.c_str());
                sendToLocked(from, &w, sizeof(w));
            } else if (hdr->type == MSG_BYE) {
                for (int i = 0; i < kMaxPlayers; ++i)
                    if (g_clients[i].active && sameAddr(g_clients[i].addr, from))
                        dropClientLocked(i, "desconectou");
            } else if (hdr->type == MSG_CHAT && n >= int(sizeof(PktChat))) {
                int idx = -1;
                for (int i = 0; i < kMaxPlayers; ++i)
                    if (g_clients[i].active && sameAddr(g_clients[i].addr, from)) { idx = i; break; }
                if (idx < 0) continue;
                const auto* ch = reinterpret_cast<const PktChat*>(buf);
                PktServerEvent ev{};
                ev.h = {kProtoMagic, MSG_SERVER_EVENT, uint8_t(idx), ++g_seq};
                ev.cmd = ACMD_CHAT_BROADCAST;
                snprintf(ev.text, sizeof(ev.text), "[%s]: %s", g_clients[idx].name, ch->text);
                addLogLocked("[CHAT] %s", ev.text);
                broadcastAllLocked(&ev, sizeof(ev));
            } else if (hdr->type == MSG_PLAYER_STATE && n >= int(sizeof(PktPlayerState))) {
                int idx = -1;
                for (int i = 0; i < kMaxPlayers; ++i)
                    if (g_clients[i].active && sameAddr(g_clients[i].addr, from)) { idx = i; break; }
                if (idx < 0) continue;

                ClientSlot& c = g_clients[idx];
                c.lastHeard = t;
                PktPlayerState st = *reinterpret_cast<const PktPlayerState*>(buf);
                if (c.role == ROLE_ADMIN) st.flags |= PFLAG_IS_ADMIN;
                if (c.role == ROLE_VIP)   st.flags |= PFLAG_IS_VIP;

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
                sync.onlineCount = countOnlineLocked();
                sync.clockHour = g_clockHour;
                sync.clockMin = g_clockMin;
                sync.pvpAllowed = g_cfg.pvpAllowed ? 1 : 0;
                sync.role = c.role;
                snprintf(sync.name, sizeof(sync.name), "%s", c.name);
                snprintf(sync.zoneName, sizeof(sync.zoneName), "%s", st.zoneName);
                sync.posX = st.posX; sync.posY = st.posY; sync.posZ = st.posZ;
                sync.heading = st.heading; sync.speed = st.speed;
                sync.pedModel = st.pedModel; sync.weaponHash = st.weaponHash;
                sync.health = st.health; sync.maxHealth = st.maxHealth;
                sync.aimX = st.aimX; sync.aimY = st.aimY; sync.aimZ = st.aimZ;
                sync.vehNetId = st.vehNetId; sync.vehModel = st.vehModel;
                sync.vehX = st.vehX; sync.vehY = st.vehY; sync.vehZ = st.vehZ;
                sync.vehHeading = st.vehHeading; sync.vehSpeed = st.vehSpeed;
                broadcastAllLocked(&sync, sizeof(sync), idx);
            } else if (hdr->type == MSG_ADMIN_CMD && n >= int(sizeof(PktAdminCmd))) {
                int idx = -1;
                for (int i = 0; i < kMaxPlayers; ++i)
                    if (g_clients[i].active && sameAddr(g_clients[i].addr, from)) { idx = i; break; }
                if (idx < 0 || g_clients[idx].role != ROLE_ADMIN) continue;
                const auto* ac = reinterpret_cast<const PktAdminCmd*>(buf);
                int tid = (ac->cmd == ACMD_BRING_ALL) ? idx : int(ac->targetId);
                executeAdminActionLocked(g_clients[idx].name, ac->cmd, tid, ac->arg1, ac->arg2,
                                         ac->amount, ac->x, ac->y, ac->z, ac->text);
            }
        }

        {
            std::lock_guard<std::mutex> lk(g_mtx);
            for (int i = 0; i < kMaxPlayers; ++i)
                if (g_clients[i].active && (t - g_clients[i].lastHeard) > 8.0)
                    dropClientLocked(i, "timeout");
        }

        Sleep(8);
    }
    return 0;
}
