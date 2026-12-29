//
// Strike Ops ESP - line + box drawing
// Dump offsets (Dump0/dump.cs):
//   GameBase.get_EnemyList() -> Hashtable (values are Enemy instances)
//   Enemy.enemyTransform = 0x30, Enemy.hp = 0xAC
//   Hashtable._buckets = 0x10 (bucket: key 0x0, val 0x8, hash_coll 0x10)
//

#include "Visuals.hpp"
#include <atomic>
#include <cmath>
#include <cstdint>

extern std::atomic<bool> g_UnityReady;

namespace {

using Unity = UnityResolve::UnityType;

constexpr uintptr_t OFF_ENEMY_TRANSFORM = 0x30;
constexpr uintptr_t OFF_ENEMY_HP        = 0xAC;
constexpr uintptr_t OFF_HASHTABLE_BUCKETS = 0x10;
constexpr size_t    BUCKET_SIZE         = 0x18;
constexpr int       MAX_ENEMIES_DRAW    = 256;

struct Bucket {
    void*   key;
    void*   val;
    int32_t hash_coll;
};

Unity::Color ColorForIndex(int idx) {
    switch (idx) {
        case 1: return Unity::Color(60, 255, 90, 255);
        case 2: return Unity::Color(0, 255, 255, 255);
        case 3: return Unity::Color(255, 235, 60, 255);
        case 4: return Unity::Color(255, 255, 255, 255);
        default: return Unity::Color(255, 60, 60, 255);
    }
}

UnityResolve::Class* ResolveEnemyClass(UnityResolve::Assembly* asm_) {
    if (!asm_) return nullptr;
    return asm_->Get("Enemy");
}

bool IsEnemyInstance(void* obj, void* enemyClassAddr) {
    if (!obj || !enemyClassAddr) return false;
    void* cls = UnityResolve::Invoke<void*>("il2cpp_object_get_class", obj);
    for (int depth = 0; cls && depth < 32; ++depth) {
        if (cls == enemyClassAddr) return true;
        cls = UnityResolve::Invoke<void*>("il2cpp_class_get_parent", cls);
    }
    return false;
}

} // namespace

void Visuals::Update(Draw draw, int screenWidth, int screenHeight) {
    if (!g_UnityReady.load(std::memory_order_acquire)) return;
    if (Vars::PlayerData.espBox || Vars::PlayerData.espLine) {
        DrawEspEntities(draw, screenWidth, screenHeight);
    }
}

void Visuals::DrawEspEntities(Draw draw, int screenWidth, int screenHeight) {
    static bool methodsTried = false;
    static bool posTried = false;
    static UnityResolve::Method* getGameController = nullptr;
    static UnityResolve::Method* getEnemyList = nullptr;
    static UnityResolve::Method* getPosition = nullptr;
    static UnityResolve::Class* enemyClass = nullptr;

    if (screenWidth <= 0 || screenHeight <= 0) return;

    if (!methodsTried) {
        methodsTried = true;
        UnityResolve::Assembly* asm_ = UnityResolve::Get("Assembly-CSharp.dll");
        if (asm_) {
            UnityResolve::Class* gameBase = asm_->Get("GameBase");
            if (gameBase) {
                getGameController = gameBase->Get<UnityResolve::Method>("get_GameController");
                getEnemyList = gameBase->Get<UnityResolve::Method>("get_EnemyList");
            }
            enemyClass = ResolveEnemyClass(asm_);
        }
    }
    if (!posTried) {
        posTried = true;
        UnityResolve::Assembly* core = UnityResolve::Get("UnityEngine.CoreModule.dll");
        if (core) {
            UnityResolve::Class* tr = core->Get("Transform");
            if (tr) getPosition = tr->Get<UnityResolve::Method>("get_position_Injected");
        }
    }
    if (!getGameController || !getEnemyList || !getPosition || !enemyClass) return;

    void* gameBaseObj = getGameController->Invoke<void*>();
    if (!gameBaseObj) return;

    void* enemyTable = getEnemyList->Invoke<void*>(gameBaseObj);
    if (!enemyTable) return;

    uintptr_t bucketArrayPtr = *reinterpret_cast<uintptr_t*>(
            reinterpret_cast<uintptr_t>(enemyTable) + OFF_HASHTABLE_BUCKETS);
    if (!bucketArrayPtr) return;

    auto* buckets = reinterpret_cast<Unity::Array<Bucket>*>(bucketArrayPtr);
    if (!buckets->max_length || buckets->max_length > 8192) return;

    Unity::Camera* camera = Unity::Camera::GetMain();
    if (!camera) return;

    const Unity::Color color = ColorForIndex(Vars::PlayerData.espColor);
    const float widthF = static_cast<float>(screenWidth);
    const float heightF = static_cast<float>(screenHeight);

    auto worldToScreen = [&](const Unity::Vector3& world, Unity::Vector2& out) -> bool {
        Unity::Vector3 sp = camera->WorldToScreenPoint(world);
        if (sp.z <= 1.0f) return false;
        if (!std::isfinite(sp.x) || !std::isfinite(sp.y)) return false;
        out = Unity::Vector2(sp.x, heightF - sp.y);
        return true;
    };

    int drawn = 0;
    for (uintptr_t i = 0; i < buckets->max_length && drawn < MAX_ENEMIES_DRAW; ++i) {
        Bucket& bucket = buckets->At(static_cast<unsigned int>(i));
        if (!bucket.key || !bucket.val || bucket.hash_coll < 0) continue;
        if (!IsEnemyInstance(bucket.val, enemyClass->address)) continue;

        uintptr_t enemyAddr = reinterpret_cast<uintptr_t>(bucket.val);
        float hp = *reinterpret_cast<float*>(enemyAddr + OFF_ENEMY_HP);
        if (!std::isfinite(hp) || hp <= 0.01f) continue;

        void* transform = *reinterpret_cast<void**>(enemyAddr + OFF_ENEMY_TRANSFORM);
        if (!transform) continue;

        Unity::Vector3 feetWorld{};
        getPosition->Invoke<void>(transform, &feetWorld);
        if (!std::isfinite(feetWorld.x) || !std::isfinite(feetWorld.y) ||
            !std::isfinite(feetWorld.z)) {
            continue;
        }

        Unity::Vector3 headWorld(feetWorld.x, feetWorld.y + 1.85f, feetWorld.z);
        Unity::Vector2 feetScreen{};
        Unity::Vector2 headScreen{};
        if (!worldToScreen(feetWorld, feetScreen) || !worldToScreen(headWorld, headScreen)) {
            continue;
        }

        if (Vars::PlayerData.espLine) {
            draw.DrawLine(color, 2.0f,
                          Unity::Vector2(widthF * 0.5f, heightF),
                          Unity::Vector2(feetScreen.x, feetScreen.y));
        }

        if (Vars::PlayerData.espBox) {
            float top = std::fmin(headScreen.y, feetScreen.y);
            float bottom = std::fmax(headScreen.y, feetScreen.y);
            float boxH = bottom - top;
            if (boxH < 6.0f) boxH = 6.0f;
            float boxW = boxH * 0.55f;
            float left = feetScreen.x - boxW * 0.5f;
            top = bottom - boxH;

            if (bottom < 0.0f || top > heightF ||
                left + boxW < 0.0f || left > widthF) {
                continue;
            }
            draw.DrawBox(color, 2.0f, Unity::Rect(left, top, boxW, boxH));
        }
        ++drawn;
    }
}
