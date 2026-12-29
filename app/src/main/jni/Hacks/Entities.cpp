//
// Strike Ops Ultimate - entity resolution + cache
//

#include "Entities.hpp"
#include "Vars.h"
#include "Includes/Logger.h"
#include "Includes/obfuscate.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

extern std::atomic<bool> g_UnityReady;

namespace Ent {
namespace {

struct Bucket {
    void* key;
    void* val;
    int32_t hash_coll;
};

std::unordered_map<std::string, UnityResolve::Class*> g_classCache;
std::unordered_map<std::string, UnityResolve::Method*> g_methodCache;
std::unordered_map<std::string, uintptr_t> g_fieldCache;

std::vector<void*> g_enemies;
std::vector<void*> g_ai;
std::vector<std::pair<void*, std::string>> g_loot;
std::vector<Snapshot> g_snapshot;

void* g_player = nullptr;
int g_debugFlags = 0;
std::chrono::steady_clock::time_point g_lastRefresh{};

UnityResolve::Method* g_getGameController = nullptr;
UnityResolve::Method* g_getPlayer = nullptr;
UnityResolve::Method* g_getTransformPos = nullptr;
UnityResolve::Method* g_getTransformPosPlain = nullptr;
UnityResolve::Method* g_componentGetTransform = nullptr;
UnityResolve::Method* g_enemyGetBone = nullptr;
uintptr_t g_hashtableBucketsOff = 0x10;

bool IsInstanceOf(void* obj, void* klassAddr) {
    if (!obj || !klassAddr) return false;
    void* cls = UnityResolve::Invoke<void*>("il2cpp_object_get_class", obj);
    for (int d = 0; cls && d < 32; ++d) {
        if (cls == klassAddr) return true;
        cls = UnityResolve::Invoke<void*>("il2cpp_class_get_parent", cls);
    }
    return false;
}

float Dist3(const Unity::Vector3& a, const Unity::Vector3& b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

struct LootDef { const char* cls; const char* label; };
const LootDef kLoot[] = {
    {"AmmoPickup", "Ammo"},
    {"HealthPickup", "Health"},
    {"WeaponPickup", "Weapon"},
    {"DrinkPickup", "Drink"},
    {"FoodPickup", "Food"},
    {"DropCandy", "Candy"},
    {"SurvivalAirdropPickup", "Airdrop"},
    {"WeaponSpawn", "Weapon Spawn"},
};

void AddListItems(void* listObj, uintptr_t fieldOff, void* klassAddr,
                  std::unordered_set<uintptr_t>& seen, std::vector<void*>& out) {
    if (!listObj || !fieldOff) return;
    void* listPtr = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(listObj) + fieldOff);
    if (!listPtr) return;
    void* items = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(listPtr) + 0x10);
    int32_t size = *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(listPtr) + 0x18);
    if (!items || size <= 0 || size > 8192) return;
    auto* arr = reinterpret_cast<Unity::Array<void*>*>(items);
    if (!arr->max_length || arr->max_length > 8192) return;
    int n = size < static_cast<int32_t>(arr->max_length) ? size : static_cast<int32_t>(arr->max_length);
    for (int i = 0; i < n; ++i) {
        void* p = arr->At(static_cast<unsigned int>(i));
        if (!p || seen.count(reinterpret_cast<uintptr_t>(p))) continue;
        if (klassAddr && !IsInstanceOf(p, klassAddr)) continue;
        seen.insert(reinterpret_cast<uintptr_t>(p));
        out.push_back(p);
    }
}

} // namespace

UnityResolve::Class* ClassOf(const char* name) {
    auto it = g_classCache.find(name);
    if (it != g_classCache.end()) return it->second;
    UnityResolve::Class* found = nullptr;
    if (auto* asm_ = UnityResolve::Get("Assembly-CSharp.dll")) found = asm_->Get(name);
    if (!found) {
        for (auto* a : UnityResolve::assembly) {
            if (!a) continue;
            found = a->Get(name);
            if (found) break;
        }
    }
    g_classCache[name] = found;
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
    if (off == fallback) {
        // Fallback: try UnityEngine.CoreModule.dll for classes not in Assembly-CSharp.dll
        if (auto* core = UnityResolve::Get("UnityEngine.CoreModule.dll")) {
            if (auto* f = core->Get<UnityResolve::Field>(cls, field)) {
                if (f->offset > 0) off = static_cast<uintptr_t>(f->offset);
            }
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
    auto it = g_methodCache.find(key);
    if (it != g_methodCache.end()) return it->second;
    UnityResolve::Method* m = nullptr;
    if (auto* c = ClassOf(cls)) m = c->Get<UnityResolve::Method>(method, args);
    if (!m) {
        // Fallback: try UnityEngine.CoreModule.dll for classes not in Assembly-CSharp.dll
        if (auto* core = UnityResolve::Get("UnityEngine.CoreModule.dll")) {
            if (auto* c = core->Get(cls)) m = c->Get<UnityResolve::Method>(method, args);
        }
    }
    g_methodCache[key] = m;
    return m;
}

bool Ready() { return g_UnityReady.load(std::memory_order_acquire); }

void InitResolve() {
    if (!Ready()) return;
    static bool tried = false;
    if (tried && g_getGameController && g_componentGetTransform) return;
    tried = true;

    int flags = 0;
    UnityResolve::Assembly* asm_ = UnityResolve::Get("Assembly-CSharp.dll");
    if (asm_) flags |= 1;

    UnityResolve::Class* gameBase = ClassOf("GameBase");
    if (gameBase) {
        flags |= 2;
        g_getGameController = gameBase->Get<UnityResolve::Method>("get_GameController");
        g_getPlayer = gameBase->Get<UnityResolve::Method>("get_M_Player");
    }
    if (ClassOf("Enemy")) flags |= 4;
    if (ClassOf("AI")) flags |= 8;

    UnityResolve::Class* transformCls = nullptr;
    if (auto* core = UnityResolve::Get("UnityEngine.CoreModule.dll")) {
        transformCls = core->Get("Transform");
        if (auto* comp = core->Get("Component")) {
            g_componentGetTransform = comp->Get<UnityResolve::Method>("get_transform");
        }
    }
    if (transformCls) {
        g_getTransformPos = transformCls->Get<UnityResolve::Method>("get_position_Injected");
        g_getTransformPosPlain = transformCls->Get<UnityResolve::Method>("get_position");
    }
    if (auto* enemy = ClassOf("Enemy")) {
        g_enemyGetBone = enemy->Get<UnityResolve::Method>("GetBoneTransform", {"*"});
    }
    if (auto* ht = UnityResolve::Get("mscorlib.dll")) {
        if (auto* htc = ht->Get("Hashtable")) {
            if (auto* f = htc->Get<UnityResolve::Field>("_buckets")) {
                if (f->offset > 0) g_hashtableBucketsOff = static_cast<uintptr_t>(f->offset);
            }
        }
    }
    g_debugFlags = flags;
}

void* GameControllerObj() {
    InitResolve();
    if (g_getGameController) {
        if (void* p = g_getGameController->Invoke<void*>()) return p;
    }
    return nullptr;
}

void* Player() {
    InitResolve();
    if (g_getPlayer) {
        if (void* p = g_getPlayer->Invoke<void*>()) { g_player = p; return p; }
    }
    return g_player;
}

Unity::Camera* MainCamera() {
    if (!Ready()) return nullptr;
    return Unity::Camera::GetMain();
}

void* GetTransformOf(void* obj) {
    if (!obj) return nullptr;
    InitResolve();
    if (g_componentGetTransform) return g_componentGetTransform->Invoke<void*>(obj);
    return nullptr;
}

Unity::Vector3 TransformPos(void* tr) {
    Unity::Vector3 out{};
    if (!tr) return out;
    InitResolve();
    if (g_getTransformPos) {
        g_getTransformPos->Invoke<void>(tr, &out);
        return out;
    }
    if (g_getTransformPosPlain) {
        return g_getTransformPosPlain->Invoke<Unity::Vector3>(tr);
    }
    return out;
}

Unity::Vector3 CameraPos() {
    Unity::Camera* cam = MainCamera();
    if (!cam) return {};
    void* tr = GetTransformOf(cam);
    if (!tr) return {};
    return TransformPos(tr);
}

bool WorldToScreen(const Unity::Vector3& w, int sw, int sh, Unity::Vector2& out) {
    Unity::Camera* cam = MainCamera();
    if (!cam || sw <= 0 || sh <= 0) return false;
    Unity::Vector3 sp = cam->WorldToScreenPoint(w);
    if (!std::isfinite(sp.x) || !std::isfinite(sp.y) || !std::isfinite(sp.z)) return false;
    if (sp.z <= 1.0f) return false;
    out = Unity::Vector2(sp.x, static_cast<float>(sh) - sp.y);
    return true;
}

void* EnemyBoneTransform(void* enemy, int bone) {
    if (!enemy) return nullptr;
    InitResolve();
    if (!g_enemyGetBone) return nullptr;
    return g_enemyGetBone->Invoke<void*>(enemy, bone);
}

std::string ClassNameOf(void* obj) {
    if (!obj) return "";
    void* cls = UnityResolve::Invoke<void*>("il2cpp_object_get_class", obj);
    if (!cls) return "";
    const char* n = UnityResolve::Invoke<const char*>("il2cpp_class_get_name", cls);
    return n ? n : "";
}

std::string EnemyName(void* enemy) {
    if (!enemy) return "";
    uintptr_t off = Off("Enemy", "name", 0xB8);
    void* str = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(enemy) + off);
    if (!str) return "";
    int32_t len = *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(str) + 0x10);
    if (len <= 0 || len > 64) return "";
    auto* chars = reinterpret_cast<const uint16_t*>(reinterpret_cast<uintptr_t>(str) + 0x18);
    std::string out;
    for (int32_t i = 0; i < len; ++i) {
        uint16_t c = chars[i];
        out.push_back(c < 128 ? static_cast<char>(c) : '?');
    }
    return out;
}

void RefreshCache() {
    if (!Ready()) return;
    InitResolve();
    auto now = std::chrono::steady_clock::now();
    static std::chrono::steady_clock::time_point last{};
    if (now - last < std::chrono::milliseconds(400) && !g_enemies.empty()) return;
    last = now;

    UnityResolve::Class* enemyCls = ClassOf("Enemy");
    UnityResolve::Class* aiCls = ClassOf("AI");
    void* enemyAddr = enemyCls ? enemyCls->address : nullptr;

    std::unordered_set<uintptr_t> seen;
    std::vector<void*> enemies;

    void* gb = GameControllerObj();
    if (gb) {
        AddListItems(gb, Off("GameBase", "sceneSpawnedEnemy", 0xC0), enemyAddr, seen, enemies);

        void* table = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(gb) +
                        Off("GameBase", "enemyList", 0x88));
        if (table) {
            void* bucketsPtr = *reinterpret_cast<void**>(
                    reinterpret_cast<uintptr_t>(table) + g_hashtableBucketsOff);
            if (bucketsPtr) {
                auto* buckets = reinterpret_cast<Unity::Array<Bucket>*>(bucketsPtr);
                if (buckets->max_length && buckets->max_length <= 4096) {
                    for (uintptr_t i = 0; i < buckets->max_length; ++i) {
                        Bucket& b = buckets->At(static_cast<unsigned int>(i));
                        if (!b.key || !b.val) continue;
                        if (seen.count(reinterpret_cast<uintptr_t>(b.val))) continue;
                        if (enemyAddr && !IsInstanceOf(b.val, enemyAddr)) continue;
                        seen.insert(reinterpret_cast<uintptr_t>(b.val));
                        enemies.push_back(b.val);
                    }
                }
            }
        }
    }
    if (enemyCls) {
        for (void* p : enemyCls->FindObjectsByType<void*>()) {
            if (!p || seen.count(reinterpret_cast<uintptr_t>(p))) continue;
            seen.insert(reinterpret_cast<uintptr_t>(p));
            enemies.push_back(p);
        }
    }
    g_enemies = enemies;

    std::vector<void*> aiList;
    if (aiCls) {
        uintptr_t factionOff = Off("AI", "factionNum", 0xEC);
        std::unordered_set<uintptr_t> aiSeen;
        for (void* p : aiCls->FindObjectsByType<void*>()) {
            if (!p || aiSeen.count(reinterpret_cast<uintptr_t>(p))) continue;
            int32_t faction = *reinterpret_cast<int32_t*>(
                    reinterpret_cast<uintptr_t>(p) + factionOff);
            if (faction == 1) continue; // faction 1 = friendly to player
            aiSeen.insert(reinterpret_cast<uintptr_t>(p));
            aiList.push_back(p);
        }
    }
    g_ai = aiList;

    std::vector<std::pair<void*, std::string>> loot;
    std::unordered_set<uintptr_t> lootSeen;
    for (auto& def : kLoot) {
        UnityResolve::Class* lc = ClassOf(def.cls);
        if (!lc) continue;
        for (void* p : lc->FindObjectsByType<void*>()) {
            if (!p || lootSeen.count(reinterpret_cast<uintptr_t>(p))) continue;
            lootSeen.insert(reinterpret_cast<uintptr_t>(p));
            loot.emplace_back(p, def.label);
        }
    }
    if (gb) {
        std::vector<void*> drums;
        std::unordered_set<uintptr_t> drumSeen;
        AddListItems(gb, Off("GameBase", "allBossOilDrums", 0xC8), nullptr, drumSeen, drums);
        for (void* p : drums) {
            if (!p || lootSeen.count(reinterpret_cast<uintptr_t>(p))) continue;
            lootSeen.insert(reinterpret_cast<uintptr_t>(p));
            loot.emplace_back(p, "Barrel");
        }
    }
    g_loot = loot;

    if (void* pl = Player()) g_player = pl;
    if (!g_player) {
        if (auto* pc = ClassOf("FPSPlayer")) {
            auto v = pc->FindObjectsByType<void*>();
            if (!v.empty()) g_player = v[0];
        }
    }
    if (MainCamera()) g_debugFlags |= 16;
    if (g_player) g_debugFlags |= 32;
}

void BuildSnapshot() {
    g_snapshot.clear();
    if (!Ready()) return;
    Unity::Vector3 camPos = CameraPos();

    uintptr_t eTrOff = Off("Enemy", "enemyTransform", 0x30);
    uintptr_t eHpOff = Off("Enemy", "hp", 0xAC);
    uintptr_t eMaxOff = Off("Enemy", "MaxHp", 0x298);
    uintptr_t eStateOff = Off("Enemy", "state", 0xC0);

    for (void* e : g_enemies) {
        if (!e) continue;
        uintptr_t addr = reinterpret_cast<uintptr_t>(e);
        float hp = *reinterpret_cast<float*>(addr + eHpOff);
        if (!std::isfinite(hp) || hp <= 0.01f) continue;
        void* state = *reinterpret_cast<void**>(addr + eStateOff);
        if (state) {
            int32_t key = *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(state) + 0x10);
            if (key == 6) continue; // StateKey.DEAD_STATE
        }
        void* tr = *reinterpret_cast<void**>(addr + eTrOff);
        if (!tr) tr = GetTransformOf(e);
        if (!tr) continue;
        Snapshot s;
        s.obj = e; s.kind = 0; s.hp = hp;
        float mx = *reinterpret_cast<float*>(addr + eMaxOff);
        s.maxHp = (std::isfinite(mx) && mx > 0.01f) ? mx : hp;
        s.feet = TransformPos(tr);
        s.dist = Dist3(s.feet, camPos);
        s.label = EnemyName(e);
        s.clsName = ClassNameOf(e);
        if (s.label.empty()) s.label = s.clsName;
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
        s.dist = Dist3(s.feet, camPos);
        s.label = "BOT";
        s.clsName = "AI";
        g_snapshot.push_back(std::move(s));
    }

    for (auto& pr : g_loot) {
        void* o = pr.first;
        if (!o) continue;
        void* tr = GetTransformOf(o);
        if (!tr) continue;
        Snapshot s;
        s.obj = o; s.kind = 2;
        s.feet = TransformPos(tr);
        s.dist = Dist3(s.feet, camPos);
        s.label = pr.second;
        s.clsName = ClassNameOf(o);
        g_snapshot.push_back(std::move(s));
    }
}

const std::vector<Snapshot>& List() { return g_snapshot; }
int DebugFlags() { return g_debugFlags; }
int CountEnemies() { return static_cast<int>(g_enemies.size()); }
int CountAI() { return static_cast<int>(g_ai.size()); }
int CountLoot() { return static_cast<int>(g_loot.size()); }

} // namespace Ent
