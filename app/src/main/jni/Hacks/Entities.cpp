//
// Strike Ops Ultimate - entity resolution + cache
// Offsets verified against the IL2CPP dump (dump.cs):
//   GameBase: m_Player static 0x8, gameController static 0x18,
//             enemyList 0x88 (Hashtable), sceneSpawnedEnemy 0xC0 (List<Enemy>),
//             allBossOilDrums 0xC8 (List<BossOilDrum>)
//   Enemy:    enemyTransform 0x30, hp 0xAC, name 0xB8, MaxHp 0x298
//   AI:       factionNum 0xEC, CharacterDamageComponent 0x70, myTransform 0xF8
//   CharacterDamage: hitPoints 0x40, initialHitPoints 0x44
//   FPSPlayer: NPCRegistryComponent 0x98, CameraControlComponent 0x90
//   NPCRegistry: Npcs 0x28 (List<AI>)
//   CameraControl: mainCamera 0x130
//   Hashtable: _buckets 0x10
//

#include "Entities.hpp"
#include "Vars.h"
#include "Includes/Logger.h"
#include "Includes/obfuscate.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

extern std::atomic<bool> g_UnityReady;

namespace Ent {
namespace {

struct Bucket {
    void* key;
    void* val;
    int32_t hash_coll;
    int32_t pad;
};

// IL2CPP array header: klass 0x0, monitor 0x8, bounds 0x10, max_length 0x18, data 0x20
struct RawArray {
    void* klass;
    void* monitor;
    void* bounds;
    uintptr_t max_length;
    void* data[1];
};
// IL2CPP List<T>: klass 0x0, monitor 0x8, _items 0x10, _size 0x18, _version 0x20
struct RawList {
    void* klass;
    void* monitor;
    RawArray* items;
    int32_t size;
    int32_t version;
};

std::atomic<bool> g_resolved{false};
std::unordered_map<std::string, UnityResolve::Class*> g_classCache;
std::unordered_map<std::string, uintptr_t> g_fieldCache;

std::vector<void*> g_enemies;
std::vector<void*> g_ai;
std::vector<void*> g_players; // PlayerData (PvP remote players)
std::unordered_set<uintptr_t> g_teamGood; // GameObject addrs
std::unordered_set<uintptr_t> g_teamBad;
std::unordered_set<uintptr_t> g_team1Data; // PlayerData addrs (team1Info)
std::unordered_set<uintptr_t> g_team2Data; // PlayerData addrs (team2Info)
std::vector<std::pair<void*, std::string>> g_loot;
std::vector<Snapshot> g_snapshot;

void* g_player = nullptr;
void* g_gameController = nullptr;
int g_debugFlags = 0;

UnityResolve::Method* g_getPosInjected = nullptr;
UnityResolve::Method* g_getPosPlain = nullptr;
UnityResolve::Method* g_getTransform = nullptr;
UnityResolve::Method* g_goGetTransform = nullptr; // GameObject.get_transform
UnityResolve::Method* g_enemyBone = nullptr;
UnityResolve::Method* g_w2s1 = nullptr;
UnityResolve::Method* g_w2s2 = nullptr;

UnityResolve::Field* g_staticPlayer = nullptr;
UnityResolve::Field* g_staticController = nullptr;

bool ObjectAlive(void* o) {
    if (!o) return false;
    void* k = UnityResolve::Invoke<void*>("il2cpp_object_get_class", o);
    return k != nullptr;
}

float Dist3(const Unity::Vector3& a, const Unity::Vector3& b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

void ReadListItems(void* listObj, std::vector<void*>& out) {
    if (!listObj) return;
    auto* list = reinterpret_cast<RawList*>(listObj);
    if (!list->items || list->size <= 0 || list->size > 8192) return;
    RawArray* arr = list->items;
    uintptr_t maxLen = arr->max_length;
    if (!maxLen || maxLen > 8192) return;
    int n = list->size < static_cast<int32_t>(maxLen) ? list->size : static_cast<int32_t>(maxLen);
    for (int i = 0; i < n; ++i) {
        void* p = arr->data[i];
        if (p) out.push_back(p);
    }
}

void ReadStringField(void* obj, uintptr_t off, std::string& out) {
    if (!obj || !off) return;
    void* str = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(obj) + off);
    if (!str) return;
    int32_t len = *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(str) + 0x10);
    if (len <= 0 || len > 96) return;
    auto* chars = reinterpret_cast<const uint16_t*>(reinterpret_cast<uintptr_t>(str) + 0x14);
    out.clear();
    out.reserve(static_cast<size_t>(len));
    for (int32_t i = 0; i < len; ++i) {
        uint16_t c = chars[i];
        out.push_back((c >= 32 && c < 127) ? static_cast<char>(c) : '?');
    }
}

UnityResolve::Class* CoreClass(const char* name) {
    if (auto* core = UnityResolve::Get("UnityEngine.CoreModule.dll")) {
        if (auto* c = core->Get(name)) return c;
    }
    return UnityResolve::FindClass(name);
}

UnityResolve::Method* PickMethod(UnityResolve::Class* c, const char* name, size_t argc) {
    if (!c) return nullptr;
    for (auto* m : c->methods) {
        if (m && m->name == name && m->args.size() == argc && m->function) return m;
    }
    return nullptr;
}

} // namespace

UnityResolve::Class* ClassOf(const char* name) {
    auto it = g_classCache.find(name);
    if (it != g_classCache.end() && it->second) return it->second;
    // Lazy resolution: populate only the requested class (no full
    // enumeration). Do not cache nulls - a class may appear later.
    UnityResolve::Class* found = UnityResolve::FindClass(name);
    if (found) g_classCache[name] = found;
    return found;
}

uintptr_t Off(const char* cls, const char* field, uintptr_t fallback) {
    std::string key = std::string(cls) + "." + field;
    auto it = g_fieldCache.find(key);
    if (it != g_fieldCache.end()) return it->second;
    uintptr_t off = fallback;
    if (auto* c = ClassOf(cls)) {
        if (auto* f = c->Get<UnityResolve::Field>(field)) {
            if (f->offset > 0) off = static_cast<uintptr_t>(f->offset);
        }
    }
    g_fieldCache[key] = off;
    return off;
}

UnityResolve::Method* MethodOf(const char* cls, const char* method) {
    return MethodOf(cls, method, {});
}

UnityResolve::Method* MethodOf(const char* cls, const char* method, const std::vector<std::string>& args) {
    std::string key = std::string(cls) + "." + method + "/" + std::to_string(args.size());
    auto it = g_fieldCache.find(key);
    UnityResolve::Method* m = nullptr;
    if (auto* c = ClassOf(cls)) m = c->Get<UnityResolve::Method>(method, args);
    if (!m) {
        if (auto* c = UnityResolve::FindClass(cls)) m = c->Get<UnityResolve::Method>(method, args);
    }
    return m && m->function ? m : nullptr;
}

bool Ready() { return g_UnityReady.load(std::memory_order_acquire); }

void InitResolve() {
    if (!Ready()) return;
    if (g_resolved.load(std::memory_order_acquire)) return;

    int flags = 0;
    auto* asm_ = UnityResolve::Get("Assembly-CSharp.dll");
    if (asm_) flags |= 1;
    auto* gb = ClassOf("GameBase");
    if (gb) {
        flags |= 2;
        g_staticPlayer = gb->Get<UnityResolve::Field>("m_Player");
        g_staticController = gb->Get<UnityResolve::Field>("gameController");
    }
    if (ClassOf("Enemy")) flags |= 4;
    if (ClassOf("AI")) flags |= 8;

    if (auto* tr = CoreClass("Transform")) {
        g_getPosInjected = PickMethod(tr, "get_position_Injected", 1);
        if (!g_getPosInjected) g_getPosPlain = PickMethod(tr, "get_position", 0);
    }
    if (auto* comp = CoreClass("Component")) {
        g_getTransform = PickMethod(comp, "get_transform", 0);
    }
    if (auto* go = CoreClass("GameObject")) {
        g_goGetTransform = PickMethod(go, "get_transform", 0);
    }
    if (auto* enemy = ClassOf("Enemy")) {
        g_enemyBone = PickMethod(enemy, "GetBoneTransform", 1);
    }
    if (auto* cam = CoreClass("Camera")) {
        // Prefer the 1-arg legacy overload (returns Vector3 directly).
        g_w2s1 = PickMethod(cam, "WorldToScreenPoint", 1);
        if (!g_w2s1) g_w2s2 = PickMethod(cam, "WorldToScreenPoint", 2);
    }
    if (CoreClass("Camera")) flags |= 16;

    g_debugFlags = flags;
    SPLOGI("[init] flags=0x%X playerField=%p ctrlField=%p getPos=%p getTr=%p bone=%p w2s1=%p w2s2=%p",
           flags, (void*)g_staticPlayer, (void*)g_staticController,
           (void*)g_getPosInjected, (void*)g_getTransform, (void*)g_enemyBone,
           (void*)g_w2s1, (void*)g_w2s2);
    // Mark resolved only if the essential pieces exist. If GameBase or
    // Assembly-CSharp failed to resolve we keep Ready() false instead of
    // crashing on null classes.
    if (asm_ && gb) {
        g_resolved.store(true, std::memory_order_release);
    }
}

void* GameControllerObj() {
    if (!g_resolved.load(std::memory_order_acquire)) return nullptr;
    // NOTE: do not gate on Field::static_field. UnityResolve sets it from
    // il2cpp_field_get_offset<=0, but this Unity returns real static-storage
    // offsets (>0), so the gate silently disabled both static reads
    // (flags bit 32 clear / Player()==null in-match in user screenshots).
    if (g_staticController) {
        void* out = nullptr;
        UnityResolve::Invoke<void>("il2cpp_field_static_get_value", g_staticController->address, &out);
        if (out) g_gameController = out;
    }
    return g_gameController;
}

void* Player() {
    if (!g_resolved.load(std::memory_order_acquire)) return nullptr;
    if (g_staticPlayer) { // see GameControllerObj note on static_field gate
        void* out = nullptr;
        UnityResolve::Invoke<void>("il2cpp_field_static_get_value", g_staticPlayer->address, &out);
        if (out) g_player = out;
    }
    return g_player;
}

void* MainCameraPtr() {
    void* p = Player();
    if (!p) return nullptr;
    uintptr_t camCtrlOff = Off("FPSPlayer", "CameraControlComponent", 0x90);
    void* ctrl = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(p) + camCtrlOff);
    if (!ctrl) return nullptr;
    uintptr_t camOff = Off("CameraControl", "mainCamera", 0x130);
    return *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(ctrl) + camOff);
}

Unity::Vector3 TransformPos(void* tr) {
    Unity::Vector3 v{};
    if (!ObjectAlive(tr)) return v;
    if (g_getPosInjected && g_getPosInjected->function) {
        g_getPosInjected->Invoke<void>(tr, &v);
        return v;
    }
    if (g_getPosPlain && g_getPosPlain->function) {
        return g_getPosPlain->Invoke<Unity::Vector3>(tr);
    }
    return v;
}

void* GetTransformOf(void* obj) {
    if (!ObjectAlive(obj) || !g_getTransform || !g_getTransform->function) return nullptr;
    return g_getTransform->Invoke<void*>(obj);
}

void* GoTransformOf(void* go) {
    if (!ObjectAlive(go) || !g_goGetTransform || !g_goGetTransform->function) return nullptr;
    return g_goGetTransform->Invoke<void*>(go);
}

Unity::Vector3 CameraPos() {
    return TransformPos(GetTransformOf(MainCameraPtr()));
}

bool ProjectRaw(void* cam, const Unity::Vector3& w, Unity::Vector3& sp) {
    if (!cam) return false;
    if (g_w2s1 && g_w2s1->function) {
        sp = g_w2s1->Invoke<Unity::Vector3>(cam, w);
    } else if (g_w2s2 && g_w2s2->function) {
        sp = g_w2s2->Invoke<Unity::Vector3>(cam, w, 0);
    } else {
        return false;
    }
    return std::isfinite(sp.x) && std::isfinite(sp.y) && std::isfinite(sp.z);
}

bool WorldToScreen(const Unity::Vector3& w, int sw, int sh, Unity::Vector2& out) {
    void* cam = MainCameraPtr();
    if (!cam || sw <= 0 || sh <= 0) return false;
    Unity::Vector3 sp{};
    if (!ProjectRaw(cam, w, sp)) return false;
    if (sp.z <= 0.05f) return false;
    out.x = sp.x;
    out.y = static_cast<float>(sh) - sp.y;
    return true;
}

void* EnemyBoneTransform(void* enemy, int bone) {
    if (!enemy || !g_enemyBone || !g_enemyBone->function) return nullptr;
    return g_enemyBone->Invoke<void*>(enemy, bone);
}

std::string ClassNameOf(void* obj) {
    if (!obj) return "";
    void* cls = UnityResolve::Invoke<void*>("il2cpp_object_get_class", obj);
    if (!cls) return "";
    const char* n = UnityResolve::Invoke<const char*>("il2cpp_class_get_name", cls);
    return n ? n : "";
}

std::string EnemyName(void* enemy) {
    std::string out;
    if (!enemy) return out;
    ReadStringField(enemy, Off("Enemy", "name", 0xB8), out);
    return out;
}

void RefreshCache() {
    if (!Ready()) return;
    InitResolve();
    static std::chrono::steady_clock::time_point last{};
    auto now = std::chrono::steady_clock::now();
    if (last.time_since_epoch().count() && now - last < std::chrono::milliseconds(50)) return;
    last = now;

    g_enemies.clear();
    g_ai.clear();
    g_players.clear();
    g_teamGood.clear();
    g_teamBad.clear();
    g_team1Data.clear();
    g_team2Data.clear();
    g_loot.clear();

    void* gb = GameControllerObj();
    if (gb) {
        // Enemy list (List<Enemy>) at 0xC0
        void* sceneList = *reinterpret_cast<void**>(
                reinterpret_cast<uintptr_t>(gb) + Off("GameBase", "sceneSpawnedEnemy", 0xC0));
        std::unordered_set<uintptr_t> seen;
        if (sceneList) {
            std::vector<void*> raw;
            ReadListItems(sceneList, raw);
            for (void* p : raw) {
                if (!p || seen.count(reinterpret_cast<uintptr_t>(p))) continue;
                seen.insert(reinterpret_cast<uintptr_t>(p));
                g_enemies.push_back(p);
            }
        }
        // Enemy hashtable at 0x88
        void* table = *reinterpret_cast<void**>(
                reinterpret_cast<uintptr_t>(gb) + Off("GameBase", "enemyList", 0x88));
        if (table) {
            void* bucketsPtr = *reinterpret_cast<void**>(
                    reinterpret_cast<uintptr_t>(table) + 0x10);
            if (bucketsPtr) {
                auto* arr = reinterpret_cast<RawArray*>(bucketsPtr);
                uintptr_t maxLen = arr->max_length;
                if (maxLen && maxLen <= 4096) {
                    auto* buckets = reinterpret_cast<Bucket*>(arr->data);
                    for (uintptr_t i = 0; i < maxLen; ++i) {
                        void* v = buckets[i].val;
                        if (!v) continue;
                        if (seen.count(reinterpret_cast<uintptr_t>(v))) continue;
                        // Only accept values whose first word looks like a klass pointer.
                        void* klass = *reinterpret_cast<void**>(v);
                        if (!klass) continue;
                        seen.insert(reinterpret_cast<uintptr_t>(v));
                        g_enemies.push_back(v);
                    }
                }
            }
        }
        // PvP remote players: GameController.all_players List<PlayerData> 0xF8
        // (+ teamGoodList/teamBadList GameObject lists for team filtering)
        {
            void* allPlayers = *reinterpret_cast<void**>(
                    reinterpret_cast<uintptr_t>(gb) + Off("GameController", "all_players", 0xF8));
            ReadListItems(allPlayers, g_players);
            void* good = *reinterpret_cast<void**>(
                    reinterpret_cast<uintptr_t>(gb) + Off("GameController", "teamGoodList", 0x130));
            std::vector<void*> goodRaw;
            ReadListItems(good, goodRaw);
            for (void* p : goodRaw) if (p) g_teamGood.insert(reinterpret_cast<uintptr_t>(p));
            void* bad = *reinterpret_cast<void**>(
                    reinterpret_cast<uintptr_t>(gb) + Off("GameController", "teamBadList", 0x138));
            std::vector<void*> badRaw;
            ReadListItems(bad, badRaw);
            for (void* p : badRaw) if (p) g_teamBad.insert(reinterpret_cast<uintptr_t>(p));
            void* t1 = *reinterpret_cast<void**>(
                    reinterpret_cast<uintptr_t>(gb) + Off("GameController", "team1Info", 0x198));
            std::vector<void*> t1Raw;
            ReadListItems(t1, t1Raw);
            for (void* p : t1Raw) if (p) g_team1Data.insert(reinterpret_cast<uintptr_t>(p));
            void* t2 = *reinterpret_cast<void**>(
                    reinterpret_cast<uintptr_t>(gb) + Off("GameController", "team2Info", 0x1A0));
            std::vector<void*> t2Raw;
            ReadListItems(t2, t2Raw);
            for (void* p : t2Raw) if (p) g_team2Data.insert(reinterpret_cast<uintptr_t>(p));
        }
        // Boss oil drums (List<BossOilDrum>) at 0xC8
        void* drums = *reinterpret_cast<void**>(
                reinterpret_cast<uintptr_t>(gb) + Off("GameBase", "allBossOilDrums", 0xC8));
        if (drums) {
            std::vector<void*> raw;
            ReadListItems(drums, raw);
            std::unordered_set<uintptr_t> lseen;
            for (void* p : raw) {
                if (!p || lseen.count(reinterpret_cast<uintptr_t>(p))) continue;
                lseen.insert(reinterpret_cast<uintptr_t>(p));
                g_loot.emplace_back(p, "Barrel");
            }
        }
    }

    void* player = Player();
    if (player) {
        uintptr_t regOff = Off("FPSPlayer", "NPCRegistryComponent", 0x98);
        void* reg = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(player) + regOff);
        if (reg) {
            uintptr_t npcsOff = Off("NPCRegistry", "Npcs", 0x28);
            void* npcs = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(reg) + npcsOff);
            std::vector<void*> aiRaw;
            ReadListItems(npcs, aiRaw);
            uintptr_t factionOff = Off("AI", "factionNum", 0xEC);
            std::unordered_set<uintptr_t> aiSeen;
            for (void* p : aiRaw) {
                if (!p || aiSeen.count(reinterpret_cast<uintptr_t>(p))) continue;
                int32_t faction = *reinterpret_cast<int32_t*>(
                        reinterpret_cast<uintptr_t>(p) + factionOff);
                if (faction == 1) continue;
                aiSeen.insert(reinterpret_cast<uintptr_t>(p));
                g_ai.push_back(p);
            }
        }
    }
    if (MainCameraPtr()) g_debugFlags |= 16;
    if (player) g_debugFlags |= 32;
}

void BuildSnapshot(int sw, int sh) {
    g_snapshot.clear();
    if (!Ready()) return;
    InitResolve();
    if (!(g_debugFlags & 16)) g_debugFlags = (g_debugFlags & ~16);
    if (MainCameraPtr()) g_debugFlags |= 16; else return;

    void* camObj = MainCameraPtr();
    Unity::Vector3 camPos = TransformPos(GetTransformOf(camObj));

    uintptr_t eTrOff = Off("Enemy", "enemyTransform", 0x30);
    uintptr_t eHpOff = Off("Enemy", "hp", 0xAC);
    uintptr_t eMaxOff = Off("Enemy", "MaxHp", 0x298);
    uintptr_t eNameOff = Off("Enemy", "name", 0xB8);

    for (void* e : g_enemies) {
        if (!e) continue;
        uintptr_t addr = reinterpret_cast<uintptr_t>(e);
        float hp = *reinterpret_cast<float*>(addr + eHpOff);
        if (!std::isfinite(hp) || hp <= 0.01f) continue;
        void* tr = *reinterpret_cast<void**>(addr + eTrOff);
        if (!tr) tr = GetTransformOf(e);
        if (!tr) continue;
        Snapshot s;
        s.obj = e; s.kind = 0; s.hp = hp;
        float mx = *reinterpret_cast<float*>(addr + eMaxOff);
        s.maxHp = (std::isfinite(mx) && mx > 0.01f) ? mx : hp;
        s.feet = TransformPos(tr);
        if (!std::isfinite(s.feet.x) || !std::isfinite(s.feet.y) || !std::isfinite(s.feet.z)) continue;
        s.head = Unity::Vector3(s.feet.x, s.feet.y + 1.85f, s.feet.z);
        s.hasHead = true;
        s.dist = Dist3(s.feet, camPos);
        ReadStringField(e, eNameOff, s.label);
        s.clsName = "Enemy";
        if (s.label.empty()) s.label = "Enemy";
        // Screen projection
        Unity::Vector2 sp{};
        if (WorldToScreen(s.feet, sw, sh, sp)) { s.feetOn = true; s.feetX = sp.x; s.feetY = sp.y; }
        if (WorldToScreen(s.head, sw, sh, sp)) { s.headOn = true; s.headX = sp.x; s.headY = sp.y; }
        {
            Unity::Vector3 raw{};
            if (ProjectRaw(camObj, s.feet, raw)) {
                s.rawOk = true; s.rawX = raw.x; s.rawY = raw.y; s.rawZ = raw.z;
            }
        }
        if (Vars::PlayerData.espSkeleton) {
            bool any = false;
            for (int b = 0; b <= 10; ++b) {
                void* bt = EnemyBoneTransform(e, b);
                if (!bt) continue;
                Unity::Vector3 bp = TransformPos(GetTransformOf(bt));
                if (!std::isfinite(bp.x) || !std::isfinite(bp.y) || !std::isfinite(bp.z)) continue;
                Unity::Vector2 bs{};
                if (WorldToScreen(bp, sw, sh, bs)) {
                    s.bones[b] = bp; s.boneOk[b] = true;
                    s.boneX[b] = bs.x; s.boneY[b] = bs.y;
                    s.hasBones = true; any = true;
                }
                (void)any;
            }
        }
        g_snapshot.push_back(std::move(s));
    }

    uintptr_t aiTrOff = Off("AI", "myTransform", 0xF8);
    uintptr_t aiCdOff = Off("AI", "CharacterDamageComponent", 0x70);
    uintptr_t cdHpOff = Off("CharacterDamage", "hitPoints", 0x40);
    uintptr_t cdMaxOff = Off("CharacterDamage", "initialHitPoints", 0x44);
    for (void* a : g_ai) {
        if (!a) continue;
        uintptr_t addr = reinterpret_cast<uintptr_t>(a);
        void* tr = *reinterpret_cast<void**>(addr + aiTrOff);
        if (!tr) tr = GetTransformOf(a);
        if (!tr) continue;
        Snapshot s;
        s.obj = a; s.kind = 1;
        void* cd = *reinterpret_cast<void**>(addr + aiCdOff);
        if (cd) {
            s.hp = *reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(cd) + cdHpOff);
            float mx = *reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(cd) + cdMaxOff);
            s.maxHp = (std::isfinite(mx) && mx > 0.01f) ? mx : 100.f;
            if (!std::isfinite(s.hp) || s.hp <= 0.01f) continue;
        } else {
            s.hp = 100.f; s.maxHp = 100.f;
        }
        s.feet = TransformPos(tr);
        if (!std::isfinite(s.feet.x) || !std::isfinite(s.feet.y) || !std::isfinite(s.feet.z)) continue;
        s.head = Unity::Vector3(s.feet.x, s.feet.y + 1.85f, s.feet.z);
        s.hasHead = true;
        s.dist = Dist3(s.feet, camPos);
        s.label = "BOT";
        s.clsName = "AI";
        Unity::Vector2 sp{};
        if (WorldToScreen(s.feet, sw, sh, sp)) { s.feetOn = true; s.feetX = sp.x; s.feetY = sp.y; }
        if (WorldToScreen(s.head, sw, sh, sp)) { s.headOn = true; s.headX = sp.x; s.headY = sp.y; }
        g_snapshot.push_back(std::move(s));
    }

    // Remote PvP players (PlayerData.characterObj is a GameObject)
    {
        uintptr_t pdGoOff = Off("PlayerData", "characterObj", 0x30);
        uintptr_t pdNameOff = Off("PlayerData", "name", 0x18);
        void* localTr = GetTransformOf(Player());
        int selfTeam = 0; // 1 = team1/good, 2 = team2/bad
        if (localTr) {
            for (void* pd : g_players) {
                if (!pd) continue;
                void* go = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(pd) + pdGoOff);
                if (!go || GoTransformOf(go) != localTr) continue;
                uintptr_t goAddr = reinterpret_cast<uintptr_t>(go);
                uintptr_t pdAddr = reinterpret_cast<uintptr_t>(pd);
                if (g_teamGood.count(goAddr) || g_team1Data.count(pdAddr)) selfTeam = 1;
                else if (g_teamBad.count(goAddr) || g_team2Data.count(pdAddr)) selfTeam = 2;
                break;
            }
        }
        const bool showTeammates = Vars::PlayerData.teammates;
        for (void* pd : g_players) {
            if (!pd) continue;
            void* go = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(pd) + pdGoOff);
            if (!go) continue;
            uintptr_t goAddr = reinterpret_cast<uintptr_t>(go);
            uintptr_t pdAddr = reinterpret_cast<uintptr_t>(pd);
            if (!showTeammates && selfTeam != 0) {
                const bool sameTeam =
                        (selfTeam == 1 && (g_teamGood.count(goAddr) || g_team1Data.count(pdAddr))) ||
                        (selfTeam == 2 && (g_teamBad.count(goAddr) || g_team2Data.count(pdAddr)));
                if (sameTeam) continue;
            }
            void* tr = GoTransformOf(go);
            if (!tr) continue;
            if (localTr && tr == localTr) continue; // self
            Snapshot s;
            s.obj = pd; s.kind = 3;
            s.hp = 100.f; s.maxHp = 100.f;
            s.feet = TransformPos(tr);
            if (!std::isfinite(s.feet.x) || !std::isfinite(s.feet.y) || !std::isfinite(s.feet.z)) continue;
            s.head = Unity::Vector3(s.feet.x, s.feet.y + 1.85f, s.feet.z);
            s.hasHead = true;
            s.dist = Dist3(s.feet, camPos);
            ReadStringField(pd, pdNameOff, s.label);
            if (s.label.empty()) s.label = "Player";
            s.clsName = "PlayerData";
            Unity::Vector2 sp{};
            if (WorldToScreen(s.feet, sw, sh, sp)) { s.feetOn = true; s.feetX = sp.x; s.feetY = sp.y; }
            if (WorldToScreen(s.head, sw, sh, sp)) { s.headOn = true; s.headX = sp.x; s.headY = sp.y; }
            g_snapshot.push_back(std::move(s));
        }
    }

    uintptr_t trOff = Off("Transform", "m_LocalPosition", 0);
    (void)trOff;
    for (auto& pr : g_loot) {
        void* o = pr.first;
        if (!o) continue;
        void* tr = GetTransformOf(o);
        if (!tr) continue;
        Snapshot s;
        s.obj = o; s.kind = 2;
        s.feet = TransformPos(tr);
        if (!std::isfinite(s.feet.x) || !std::isfinite(s.feet.y) || !std::isfinite(s.feet.z)) continue;
        s.head = Unity::Vector3(s.feet.x, s.feet.y + 0.7f, s.feet.z);
        s.hasHead = true;
        s.dist = Dist3(s.feet, camPos);
        s.label = pr.second;
        s.clsName = "Loot";
        Unity::Vector2 sp{};
        if (WorldToScreen(s.feet, sw, sh, sp)) { s.feetOn = true; s.feetX = sp.x; s.feetY = sp.y; }
        if (WorldToScreen(s.head, sw, sh, sp)) { s.headOn = true; s.headX = sp.x; s.headY = sp.y; }
        g_snapshot.push_back(std::move(s));
    }
}

const std::vector<Snapshot>& List() { return g_snapshot; }
int DebugFlags() { return g_debugFlags; }
int CountEnemies() { return static_cast<int>(g_enemies.size()); }
int CountAI() { return static_cast<int>(g_ai.size()); }
int CountLoot() { return static_cast<int>(g_loot.size()); }
int CountPlayers() { return static_cast<int>(g_players.size()); }

} // namespace Ent
