//
// Strike Ops Ultimate - entity resolution + cache (multi-source)
// Sources: GameBase.sceneSpawnedEnemy list, GameBase.enemyList hashtable,
// FindObjectsOfType<Enemy>, FindObjectsOfType<AI> (hostile faction),
// loot pickups. Offsets resolved BY NAME from dump.cs with hardcoded fallback.
//

#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include "UnityResolve/UnityResolve.hpp"

namespace Ent {

using Unity = UnityResolve::UnityType;

struct Snapshot {
    void* obj = nullptr;
    int kind = 0; // 0 = Enemy, 1 = AI hostile, 2 = loot
    float hp = 0.f;
    float maxHp = 0.f;
    Unity::Vector3 feet{};
    float dist = 0.f;
    std::string label;
    std::string clsName;
};

bool Ready();
void InitResolve();
void RefreshCache();          // internally gated to ~400ms
void BuildSnapshot();         // per-frame live read from cached ptrs
const std::vector<Snapshot>& List();

void* Player();
void* GameControllerObj();
Unity::Camera* MainCamera();
Unity::Vector3 CameraPos();
Unity::Vector3 TransformPos(void* tr);
void* GetTransformOf(void* obj);
void* EnemyBoneTransform(void* enemy, int bone);
std::string EnemyName(void* enemy);
std::string ClassNameOf(void* obj);
bool WorldToScreen(const Unity::Vector3& w, int sw, int sh, Unity::Vector2& out);

UnityResolve::Class* ClassOf(const char* name);
uintptr_t Off(const char* cls, const char* field, uintptr_t fallback);
UnityResolve::Method* MethodOf(const char* cls, const char* method);
UnityResolve::Method* MethodOf(const char* cls, const char* method, const std::vector<std::string>& args);

int DebugFlags();
int CountEnemies();
int CountAI();
int CountLoot();

} // namespace Ent
