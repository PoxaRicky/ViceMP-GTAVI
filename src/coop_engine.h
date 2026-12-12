#pragma once
#define NOMINMAX
#include <windows.h>
#include <xinput.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "natives.h"

namespace coop_eng {

// ---- Hashes (GTA VI 1.0.2.1: 32-bit joaat + 64-bit MurmurHash3_x64_128 seed 0) --------------------
inline uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
        h += static_cast<uint8_t>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

inline uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
inline uint64_t fmix64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return k;
}

inline uint64_t modelKey(const char* rawName) {
    std::string s(rawName ? rawName : "");
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    const uint8_t* data = reinterpret_cast<const uint8_t*>(s.data());
    const size_t len = s.size();
    const size_t nblocks = len / 16;
    uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ULL, c2 = 0x4cf5ad432745937fULL;
    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1, k2;
        memcpy(&k1, data + i * 16, 8);
        memcpy(&k2, data + i * 16 + 8, 8);
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5;
    }
    const uint8_t* tail = data + nblocks * 16;
    uint64_t k1 = 0, k2 = 0;
    switch (len & 15) {
    case 15: k2 ^= uint64_t(tail[14]) << 48; [[fallthrough]];
    case 14: k2 ^= uint64_t(tail[13]) << 40; [[fallthrough]];
    case 13: k2 ^= uint64_t(tail[12]) << 32; [[fallthrough]];
    case 12: k2 ^= uint64_t(tail[11]) << 24; [[fallthrough]];
    case 11: k2 ^= uint64_t(tail[10]) << 16; [[fallthrough]];
    case 10: k2 ^= uint64_t(tail[9]) << 8; [[fallthrough]];
    case 9:  k2 ^= uint64_t(tail[8]);
             k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; [[fallthrough]];
    case 8:  k1 ^= uint64_t(tail[7]) << 56; [[fallthrough]];
    case 7:  k1 ^= uint64_t(tail[6]) << 48; [[fallthrough]];
    case 6:  k1 ^= uint64_t(tail[5]) << 40; [[fallthrough]];
    case 5:  k1 ^= uint64_t(tail[4]) << 32; [[fallthrough]];
    case 4:  k1 ^= uint64_t(tail[3]) << 24; [[fallthrough]];
    case 3:  k1 ^= uint64_t(tail[2]) << 16; [[fallthrough]];
    case 2:  k1 ^= uint64_t(tail[1]) << 8; [[fallthrough]];
    case 1:  k1 ^= uint64_t(tail[0]);
             k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; break;
    default: break;
    }
    h1 ^= len; h2 ^= len;
    h1 += h2; h2 += h1;
    h1 = fmix64(h1); h2 = fmix64(h2);
    h1 += h2;
    return h1;
}

// ---- Memory helpers & TLS-slot auto-detecting Ped Spawner (ReVIctory + LARP compatible) -----------
inline bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000) {
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    }
    return true;
}
inline uint64_t rd64(uint64_t p) { return readable(p, 8) ? *reinterpret_cast<uint64_t*>(p) : 0; }
inline uint32_t rd32(uint64_t p) { return readable(p, 4) ? *reinterpret_cast<uint32_t*>(p) : 0; }

namespace vspawn {
constexpr uint32_t kBuild = 1794606036u;
constexpr uint64_t kPinRva = 0x381A110, kUnpinRva = 0x205D410;
constexpr uint64_t kPedTask = 0x50C400F33D4A0D55ull;
constexpr uint64_t kCreatePed = 0x84FAC91ED5FE7B56ull;
constexpr int kMaxFrames = 300;

static uint64_t g_imgLo = 0, g_imgHi = 0;
static int g_slot = -1;

inline bool imageRange() {
    if (g_imgHi) return true;
    uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    if (!readable(base, 0x400)) return false;
    uint32_t pe = rd32(base + 0x3C);
    uint32_t size = rd32(base + pe + 0x18 + 0x38);
    if (!size) return false;
    g_imgLo = base;
    g_imgHi = base + size;
    return true;
}
inline bool inImage(uint64_t p) { return p >= g_imgLo && p < g_imgHi; }
inline uint64_t blockAt(int slot) { return rd64(__readgsqword(0x58) + uint64_t(slot) * 8); }

inline uint64_t programVia(int slot) {
    uint64_t blk = blockAt(slot);
    uint64_t ctx = blk ? rd64(blk + 0x1478) : 0;
    uint64_t vt = ctx && readable(ctx, 8) ? rd64(ctx) : 0;
    uint64_t f4 = vt && inImage(vt) ? rd64(vt + 0x20) : 0;
    if (!f4 || !inImage(f4)) return 0;
    uint64_t prog = reinterpret_cast<uint64_t (*)(uint64_t)>(f4)(ctx);
    uint32_t count = prog ? rd32(prog + 0x144) : 0;
    return (count > 0 && count <= 64 && readable(rd64(prog + 0x148), 24)) ? prog : 0;
}

inline uint64_t currentProgram() {
    if (!imageRange()) return 0;
    if (g_slot >= 0) {
        if (uint64_t p = programVia(g_slot)) return p;
    }
    for (int k = 0; k < 128; ++k) {
        if (uint64_t p = programVia(k)) {
            g_slot = k;
            return p;
        }
    }
    return 0;
}

inline uint32_t tokenFor(uint64_t prog, uint64_t typeHash) {
    static uint64_t cProg = 0, cHash = 0;
    static uint32_t cTok = 0;
    if (prog == cProg && typeHash == cHash) return cTok;
    uint64_t tab = rd64(prog + 0x148);
    uint32_t count = rd32(prog + 0x144);
    for (uint32_t i = 0; i < count && i < 64; ++i) {
        uint64_t e = tab + i * 24ull;
        if (!readable(e, 24)) break;
        uint64_t recs = rd64(rd64(e) + 0x30);
        uint32_t base = rd32(e + 0x10), end = rd32(e + 0x14);
        if (!recs || end <= base || end - base > 200000) continue;
        for (uint32_t first = base; first < end; first += 1024) {
            uint32_t n = std::min<uint32_t>(1024, end - first);
            uint64_t blk = recs + uint64_t(first - base) * 136;
            if (!readable(blk, size_t(n) * 136)) break;
            for (uint32_t t = 0; t < n; ++t) {
                if (*reinterpret_cast<uint64_t*>(blk + uint64_t(t) * 136 + 0x10) == typeHash) {
                    cProg = prog; cHash = typeHash; cTok = first + t;
                    return cTok;
                }
            }
        }
    }
    return 0;
}

inline uint64_t resolveStrong(uint32_t handle) {
    uint64_t blk = blockAt(g_slot);
    uint64_t heap = blk ? rd64(blk + 0x1470) : 0;
    if (!heap) return 0;
    uint64_t slots = rd64(heap + 0x1610);
    uint32_t stride = rd32(heap + 0x161C);
    if (!slots || !stride) return 0;
    return rd64(slots + uint64_t((handle >> 4) & 0xFFFFFF) * stride) & 0x00FFFFFFFFFFFFFFull;
}

// ONLY call from worker fiber (post_job), never from UI onTick!
inline bool ped(uint64_t key, Vector3 pos, float heading, Ped* out) {
    *out = Ped{};
    if (getGameVersion() != kBuild || !imageRange()) return false;
    uint64_t prog = currentProgram();
    if (!prog) return false;
    uint32_t token = tokenFor(prog, kPedTask);
    if (!token) return false;
    uint64_t cells[14] = {key, 0, 0, 0, 1, 0, 1, 0, 0, static_cast<uint32_t>(-15793149), 1, 0, 0, token};
    memcpy(&cells[1], &pos, 16);
    memcpy(&cells[3], &heading, 4);
    nativeInit(kCreatePed);
    for (uint64_t c : cells) nativePush64(c);
    uint64_t task = nativeCall()[0];
    if (!readable(task, 0x40)) return false;
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kPinRva)(holder, reinterpret_cast<void*>(task));
    uint32_t handle = uint32_t(holder[0]);
    if (!handle) return false;
    for (int frame = 0; frame < kMaxFrames; ++frame) {
        uint64_t at = resolveStrong(handle);
        if (at && readable(at, 0x40)) {
            const uint64_t* q = reinterpret_cast<const uint64_t*>(at);
            if (((q[2] >> 16) & 0xFF) == 5) {
                uint64_t err = q[4], a = q[5], b = q[6];
                reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kUnpinRva)(holder, nullptr);
                if (err) return false;
                out->a = a;
                out->b = b;
                return out->valid();
            }
        }
        WAIT(0);
    }
    return false;
}

// Dá um item/arma real ao inventário do ped (worker fiber apenas: chama WAIT).
// Necessário em GTA VI 1.0.2.1 para personagens de história/modelos com inventário persistente!
inline bool giveWeaponItem(const Ped& p, uint32_t weaponHash) {
    if (!p.valid() || !weaponHash || getGameVersion() != kBuild || !imageRange()) return false;
    uint64_t prog = currentProgram();
    if (!prog) return false;
    constexpr uint64_t kVehTask = 0xB160382E3F59FF92ull;
    uint32_t token = tokenFor(prog, kVehTask);
    if (!token) return false;
    constexpr uint64_t kCount1 = 1ull | (0xFFFFFFFFull << 32);
    constexpr uint64_t kReason = 0xE4DF46D5ull << 32;  // joaat("default")
    constexpr uint64_t kFitSwapRemove = 1ull | (2ull << 32);
    uint64_t b[6] = {0, 0, weaponHash, kCount1, kReason, kFitSwapRemove};
    nativeInit(0xF6B90B9A3B4F8493ull);  // VI_GIVE_ITEM_TO_PED_ASYNC
    nativePush64(p.a);
    nativePush64(p.b);
    for (uint64_t c : b) nativePush64(c);
    nativePush64(0);
    nativePush64(token);
    uint64_t task = nativeCall()[0];
    if (!readable(task, 0x40)) return false;
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kPinRva)(holder, reinterpret_cast<void*>(task));
    if (!uint32_t(holder[0])) return true;
    for (int frame = 0; frame < 60; ++frame) {
        uint64_t at = resolveStrong(uint32_t(holder[0]));
        uint32_t st = at && readable(at, 0x40) ? uint32_t((reinterpret_cast<const uint64_t*>(at)[2] >> 16) & 0xFF) : 0;
        if (st >= 5) {
            reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kUnpinRva)(holder, nullptr);
            return st == 5;
        }
        WAIT(0);
    }
    return true;
}
}  // namespace vspawn

// ---- 64-bit Model & Entity Helpers ----------------------------------------------------------------
namespace id {
constexpr uint64_t GET_ENTITY_MODEL              = 0x6DEF2C9A2589560Cull;
constexpr uint64_t IS_MODEL_A_PED                = 0x292E82253C0F6216ull;
constexpr uint64_t REQUEST_MODEL                 = 0x9DB903CF05D701C5ull;
constexpr uint64_t HAS_MODEL_LOADED              = 0x622A2E49ED7C4747ull;
constexpr uint64_t SET_MODEL_AS_NO_LONGER_NEEDED = 0xD742B065B5269106ull;
constexpr uint64_t GET_PED_NEARBY_PEDS           = 0x8173B594DC070A03ull;
constexpr uint64_t GET_PED_NEARBY_VEHICLES       = 0x05DEF27D30079634ull;
constexpr uint64_t GET_SCREEN_COORD_FROM_WORLD   = 0x3374F13934AF2850ull;
}  // namespace id

inline bool bool8(uint64_t cell) { return (cell & 0xFF) != 0; }
inline Vector3 vec(float x, float y, float z) { return Vector3{x, y, z, 0.f}; }
inline bool exists(const Entity& e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e) != FALSE; }
inline bool isPed(const Entity& e) { return exists(e) && ENTITY::IS_ENTITY_A_PED(e) != FALSE; }
inline Vector3 coords(const Entity& e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
inline float heading(const Entity& e) { return ENTITY::GET_ENTITY_HEADING(e); }
inline Vector3 offset(const Entity& e, float x, float y, float z) {
    return ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(e, vec(x, y, z));
}
inline float dist(Vector3 a, Vector3 b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
inline float dist2d(Vector3 a, Vector3 b) {
    float dx = a.x - b.x, dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}
inline float headingTo(Vector3 from, Vector3 to) {
    return std::atan2(-(to.x - from.x), to.y - from.y);
}
inline void teleport(const Entity& e, Vector3 p) {
    ENTITY::SET_ENTITY_COORDS(e, p, FALSE, FALSE, FALSE, FALSE, -1.0f);
}

// Safe down check: NEVER call IS_PED_DEAD_OR_DYING per tick in GTA VI 1.0.2.1!
inline bool isDown(const Ped& p) {
    if (!exists(p) || ENTITY::IS_ENTITY_DEAD(p)) return true;
    int hp = ENTITY::GET_ENTITY_HEALTH(p);
    if (hp <= 20) return true;
    return hp <= 100 && PED::IS_PED_RAGDOLL(p) != FALSE;
}

inline uint64_t modelOf(const Entity& e) { return e.valid() ? vh::invoke<uint64_t>(id::GET_ENTITY_MODEL, e) : 0; }
inline bool modelIsPed(uint64_t k) { return k && bool8(vh::invoke<uint64_t>(id::IS_MODEL_A_PED, k)); }

// Worker fiber only (calls WAIT)
inline bool loadModel(uint64_t k, int timeoutMs = 5000) {
    if (!k) return false;
    vh::invoke<void>(id::REQUEST_MODEL, k, FALSE);
    for (int waited = 0; waited < timeoutMs; waited += 50) {
        if (bool8(vh::invoke<uint64_t>(id::HAS_MODEL_LOADED, k))) return true;
        WAIT(50);
        vh::invoke<void>(id::REQUEST_MODEL, k, FALSE);
    }
    return bool8(vh::invoke<uint64_t>(id::HAS_MODEL_LOADED, k));
}
inline void releaseModel(uint64_t k) {
    if (k) vh::invoke<void>(id::SET_MODEL_AS_NO_LONGER_NEEDED, k);
}

// Worker fiber only (calls WAIT)
inline bool createPedSafe(uint64_t key, Vector3 pos, float headRad, Ped* out) {
    if (!vspawn::ped(key, pos, headRad, out)) {
        if (!spawnPed(key, pos, headRad, out) || !out->valid()) return false;
    }
    ENTITY::SET_ENTITY_VISIBLE(*out, TRUE);
    return exists(*out);
}

inline bool deletePedSafe(Ped& e) {
    if (!exists(e)) { e = Ped{}; return true; }
    if (e == PLAYER::PLAYER_PED_ID()) return false;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    Entity ref = e;
    PED::DELETE_PED(reinterpret_cast<Any>(&ref));
    if (ENTITY::DOES_ENTITY_EXIST(e)) {
        ref = e;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref));
    }
    bool gone = !ENTITY::DOES_ENTITY_EXIST(e);
    if (gone) e = Ped{};
    return gone;
}

inline bool groundZ(Vector3 at, float* z) {
    alignas(16) float found[4] = {};
    alignas(16) float normal[4] = {};
    at.z = 1000.f;
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(at, reinterpret_cast<Any>(found), reinterpret_cast<Any>(normal)))
        return false;
    *z = found[0];
    return std::isfinite(*z);
}

template <typename Fill, typename Accept>
inline bool scanManaged(Fill fill, Accept accept) {
    alignas(16) uint64_t buf[8] = {};
    fill(reinterpret_cast<Any>(buf));
    uint64_t arr = buf[0];
    if (!readable(arr, 0x30)) return false;
    const uint64_t* q = reinterpret_cast<const uint64_t*>(arr);
    uint64_t count = q[2];
    if (count > 512) return false;
    if (count == 0) return true;
    if (!readable(arr + 0x28, size_t(count) * 16)) return false;
    for (uint64_t i = 0; i < count; ++i) {
        Entity e;
        e.a = q[5 + i * 2];
        e.b = q[6 + i * 2];
        if (e.valid()) accept(e);
    }
    return true;
}

inline std::vector<Ped> pedsNear(const Ped& center, float radius, int maxCount = 32) {
    std::vector<Ped> out;
    if (!exists(center)) return out;
    const Ped p1 = PLAYER::PLAYER_PED_ID();
    const Vector3 c = coords(center);
    auto accept = [&](const Entity& e) {
        if ((int)out.size() >= maxCount || e == center || e == p1) return false;
        for (const Ped& o : out) if (o == e) return false;
        if (!ENTITY::DOES_ENTITY_EXIST(e) || !ENTITY::IS_ENTITY_A_PED(e) || PED::IS_PED_A_PLAYER(e)) return false;
        if (dist(coords(e), c) > radius) return false;
        out.push_back(e);
        return true;
    };
    if (nativeExists(id::GET_PED_NEARBY_PEDS))
        scanManaged([&](Any buf) { PED::GET_PED_NEARBY_PEDS(center, buf, -1); }, accept);
    if (p1.valid() && p1 != center && nativeExists(id::GET_PED_NEARBY_PEDS))
        scanManaged([&](Any buf) { PED::GET_PED_NEARBY_PEDS(p1, buf, -1); }, accept);
    std::sort(out.begin(), out.end(), [&](const Ped& a, const Ped& b) { return dist(coords(a), c) < dist(coords(b), c); });
    return out;
}

inline std::vector<Vehicle> vehiclesNear(const Ped& center, float radius, int maxCount = 16) {
    std::vector<Vehicle> out;
    if (!exists(center)) return out;
    const Vector3 c = coords(center);
    auto accept = [&](const Entity& e) {
        if ((int)out.size() >= maxCount) return false;
        for (const Vehicle& o : out) if (o == e) return false;
        if (!ENTITY::DOES_ENTITY_EXIST(e) || !ENTITY::IS_ENTITY_A_VEHICLE(e)) return false;
        if (dist(coords(e), c) > radius) return false;
        out.push_back(e);
        return true;
    };
    if (nativeExists(id::GET_PED_NEARBY_VEHICLES))
        scanManaged([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(center, buf); }, accept);
    const Ped p1 = PLAYER::PLAYER_PED_ID();
    if (p1.valid() && p1 != center && nativeExists(id::GET_PED_NEARBY_VEHICLES))
        scanManaged([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(p1, buf); }, accept);
    std::sort(out.begin(), out.end(), [&](const Vehicle& a, const Vehicle& b) { return dist(coords(a), c) < dist(coords(b), c); });
    return out;
}

// ---- Camera Units & 3D -> 2D Screen Projection ----------------------------------------------------
namespace cam {
static int g_units = 2;  // ReVIctory 1.0.2.1 confirmed radians; auto-learns if degrees
static int g_degVotes = 0, g_radVotes = 0;
static bool g_learned = false;

inline Vector3 dirFrom(Vector3 rot, bool deg) {
    const float k = deg ? 0.01745329252f : 1.0f;
    float px = rot.x * k, yz = rot.z * k;
    return vec(-std::sin(yz) * std::cos(px), std::cos(yz) * std::cos(px), std::sin(px));
}
inline float dot(Vector3 a, Vector3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline void learn() {
    if (g_learned || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return;
    Ped p = PLAYER::PLAYER_PED_ID();
    if (!p.valid()) return;
    Vector3 c = CAM::GET_GAMEPLAY_CAM_COORD();
    Vector3 r = CAM::GET_GAMEPLAY_CAM_ROT(2);
    Vector3 t = coords(p); t.z += 0.4f;
    Vector3 d = vec(t.x - c.x, t.y - c.y, t.z - c.z);
    float l = std::sqrt(dot(d, d));
    if (l < 1e-4f) return;
    d = vec(d.x / l, d.y / l, d.z / l);
    float dd = dot(dirFrom(r, true), d), dr = dot(dirFrom(r, false), d);
    if (std::fabs(dd - dr) < 0.4f) return;
    if (dd > 0.8f && dd > dr) ++g_degVotes;
    if (dr > 0.8f && dr > dd) ++g_radVotes;
    if (g_degVotes >= 10 && g_degVotes > g_radVotes * 3) { g_units = 1; g_learned = true; }
    if (g_radVotes >= 10 && g_radVotes > g_degVotes * 3) { g_units = 2; g_learned = true; }
}

inline bool isDegrees() { return g_units == 1; }
inline float yawRad() {
    learn();
    Vector3 r = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    return isDegrees() ? r.z * 0.01745329252f : r.z;
}
inline float pitchRad() {
    learn();
    Vector3 r = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    return isDegrees() ? r.x * 0.01745329252f : r.x;
}
inline float aspect() {
    HWND hw = GetForegroundWindow();
    RECT rc{};
    if (hw && GetClientRect(hw, &rc) && rc.bottom > 100 && rc.right > 100)
        return float(rc.right) / float(rc.bottom);
    return 16.f / 9.f;
}

inline bool worldToScreen(Vector3 w, float* sx, float* sy, float* outDepth = nullptr) {
    learn();
    Vector3 c = CAM::GET_FINAL_RENDERED_CAM_COORD();
    Vector3 r = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    float fov = CAM::GET_FINAL_RENDERED_CAM_FOV();
    if (!(fov > 1.f && fov < 170.f)) fov = 50.f;
    const float k = isDegrees() ? 0.01745329252f : 1.0f;
    float yaw = r.z * k, pitch = r.x * k;
    Vector3 fwd = vec(-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch));
    Vector3 right = vec(std::cos(yaw), std::sin(yaw), 0.f);
    Vector3 up = vec(right.y * fwd.z - right.z * fwd.y, right.z * fwd.x - right.x * fwd.z, right.x * fwd.y - right.y * fwd.x);
    Vector3 d = vec(w.x - c.x, w.y - c.y, w.z - c.z);
    float zf = dot(d, fwd);
    if (outDepth) *outDepth = zf;
    if (zf < 0.2f) {
        // Compute clamped edge direction for off-screen indicator
        float rx = dot(d, right), uy = dot(d, up);
        *sx = 0.5f + (rx >= 0.f ? 0.45f : -0.45f);
        *sy = 0.5f - std::max(-0.42f, std::min(0.42f, uy * 0.05f));
        return false;
    }
    float th = std::tan(fov * 0.5f * 0.01745329252f);
    float asp = aspect();
    float nx = dot(d, right) / (zf * th * asp);
    float ny = dot(d, up) / (zf * th);
    *sx = 0.5f + nx * 0.5f;
    *sy = 0.5f - ny * 0.5f;
    return *sx >= 0.02f && *sx <= 0.98f && *sy >= 0.02f && *sy <= 0.98f;
}
}  // namespace cam

// ---- XInput Direct Reader + Reversible Host PE IAT Separator (1-Controller Co-op!) ----------------
namespace xinput_sep {

using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using VhGetPadStateFn  = BOOL(*)(VhPad*);

struct PatchedSlot {
    void** slot;
    void* original;
};

static HMODULE g_xinputMod = nullptr;
static XInputGetStateFn g_realGetState = nullptr;
static XInputGetStateFn g_realGetStateEx = nullptr;
static VhGetPadStateFn g_vhGetPad = nullptr;
static PatchedSlot g_patched[16] = {};
static int g_patchedCount = 0;
static bool g_hookInstalled = false;
static std::atomic<bool> g_muteHostPad0{false};

inline void ensureLoaded() {
    if (g_realGetState) return;
    for (const wchar_t* dll : {L"XInput1_4.dll", L"XInput1_3.dll", L"XInput9_1_0.dll"}) {
        g_xinputMod = GetModuleHandleW(dll);
        if (!g_xinputMod) g_xinputMod = LoadLibraryW(dll);
        if (g_xinputMod) {
            g_realGetState = reinterpret_cast<XInputGetStateFn>(GetProcAddress(g_xinputMod, "XInputGetState"));
            g_realGetStateEx = reinterpret_cast<XInputGetStateFn>(GetProcAddress(g_xinputMod, reinterpret_cast<LPCSTR>(100)));
            if (g_realGetState) break;
        }
    }
    if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll"))
        g_vhGetPad = reinterpret_cast<VhGetPadStateFn>(GetProcAddress(vh, "getPadState"));
}

inline DWORD WINAPI hookedGetState(DWORD dwUserIndex, XINPUT_STATE* pState) {
    if (!g_realGetState) return ERROR_DEVICE_NOT_CONNECTED;
    DWORD rc = g_realGetState(dwUserIndex, pState);
    if (rc == ERROR_SUCCESS && dwUserIndex == 0 && pState && g_muteHostPad0.load(std::memory_order_relaxed)) {
        memset(&pState->Gamepad, 0, sizeof(XINPUT_GAMEPAD));
    }
    return rc;
}

// XInputGetStateEx (ordinal 100) has an extra DWORD wButtons padding/guide field after XINPUT_GAMEPAD (20 bytes total)
struct XInputStateExCompat {
    DWORD dwPacketNumber;
    XINPUT_GAMEPAD Gamepad;
    DWORD dwReserved;
};

inline DWORD WINAPI hookedGetStateEx(DWORD dwUserIndex, XINPUT_STATE* pState) {
    XInputGetStateFn fn = g_realGetStateEx ? g_realGetStateEx : g_realGetState;
    if (!fn) return ERROR_DEVICE_NOT_CONNECTED;
    DWORD rc = fn(dwUserIndex, pState);
    if (rc == ERROR_SUCCESS && dwUserIndex == 0 && pState && g_muteHostPad0.load(std::memory_order_relaxed)) {
        memset(&pState->Gamepad, 0, sizeof(XINPUT_GAMEPAD));
    }
    return rc;
}

inline bool startsWithXInput(const char* s) {
    if (!s) return false;
    const char* p = "xinput";
    for (int i = 0; i < 6; ++i) {
        char c = s[i];
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
        if (c != p[i]) return false;
    }
    return true;
}

inline bool installHostIatHook() {
    if (g_hookInstalled) return g_patchedCount > 0;
    g_hookInstalled = true;
    ensureLoaded();
    if (!g_realGetState) return false;

    HMODULE host = GetModuleHandleW(nullptr);
    if (!host) return false;
    const uint8_t* base = reinterpret_cast<const uint8_t*>(host);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) return false;

    const auto* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; imp->Name && g_patchedCount < 16; ++imp) {
        const char* modName = reinterpret_cast<const char*>(base + imp->Name);
        if (!startsWithXInput(modName)) continue;
        if (!imp->FirstThunk || !imp->OriginalFirstThunk) continue;

        const auto* origThunk = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + imp->OriginalFirstThunk);
        auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA64*>(const_cast<uint8_t*>(base) + imp->FirstThunk);

        for (; origThunk->u1.AddressOfData && g_patchedCount < 16; ++origThunk, ++iatThunk) {
            void* replacement = nullptr;
            if (IMAGE_SNAP_BY_ORDINAL64(origThunk->u1.Ordinal)) {
                WORD ord = static_cast<WORD>(IMAGE_ORDINAL64(origThunk->u1.Ordinal));
                if (ord == 100) replacement = reinterpret_cast<void*>(&hookedGetStateEx);
                else if (ord == 2) replacement = reinterpret_cast<void*>(&hookedGetState);
            } else {
                const auto* byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
                if (strcmp(byName->Name, "XInputGetState") == 0)
                    replacement = reinterpret_cast<void*>(&hookedGetState);
                else if (strcmp(byName->Name, "XInputGetStateEx") == 0)
                    replacement = reinterpret_cast<void*>(&hookedGetStateEx);
            }
            if (!replacement) continue;

            void** slot = reinterpret_cast<void**>(&iatThunk->u1.Function);
            if (*slot == replacement) continue;
            DWORD oldProt = 0;
            if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProt)) {
                g_patched[g_patchedCount++] = {slot, *slot};
                *slot = replacement;
                DWORD dummy = 0;
                VirtualProtect(slot, sizeof(void*), oldProt, &dummy);
            }
        }
    }
    return g_patchedCount > 0;
}

inline void removeHostIatHook() {
    g_muteHostPad0.store(false, std::memory_order_relaxed);
    for (int i = 0; i < g_patchedCount; ++i) {
        void** slot = g_patched[i].slot;
        if (!slot || !readable(reinterpret_cast<uint64_t>(slot), sizeof(void*))) continue;
        DWORD oldProt = 0;
        if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProt)) {
            *slot = g_patched[i].original;
            DWORD dummy = 0;
            VirtualProtect(slot, sizeof(void*), oldProt, &dummy);
        }
    }
    g_patchedCount = 0;
    g_hookInstalled = false;
}

inline void setMuteHostPad0(bool mute) {
    g_muteHostPad0.store(mute, std::memory_order_relaxed);
}

inline bool isIatHooked() { return g_patchedCount > 0; }

// Reads raw XInput pad `slot` (0..3) directly, bypassing our host IAT mute!
// If slot == 0 and XInput reports disconnected (e.g. PlayStation pad via SDL3 on LARP), falls back to ViceHook's getPadState.
inline bool readPad(DWORD slot, XINPUT_GAMEPAD* out) {
    ensureLoaded();
    memset(out, 0, sizeof(XINPUT_GAMEPAD));
    if (g_realGetState) {
        XINPUT_STATE st{};
        if (g_realGetState(slot, &st) == ERROR_SUCCESS) {
            *out = st.Gamepad;
            return true;
        }
    }
    if (slot == 0 && g_vhGetPad) {
        VhPad vp{};
        if (g_vhGetPad(&vp)) {
            out->wButtons = vp.buttons;
            out->bLeftTrigger = vp.leftTrigger;
            out->bRightTrigger = vp.rightTrigger;
            out->sThumbLX = vp.thumbLX;
            out->sThumbLY = vp.thumbLY;
            out->sThumbRX = vp.thumbRX;
            out->sThumbRY = vp.thumbRY;
            return true;
        }
    }
    return false;
}

}  // namespace xinput_sep
}  // namespace coop_eng
