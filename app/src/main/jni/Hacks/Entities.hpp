//
// Strike Ops Ultimate - entity resolution + cache
// All offsets verified against IL2CppDumper dump.cs (Dec 2026 dump).
// No FindObjectsOfType / Camera.main calls: everything is read from the
// live GameBase/NPCRegistry object graphs so the render thread can never
// hit a main-thread-only Unity API while the game is still loading.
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
    int kind = 0; // 0 = Enemy, 1 = AI, 2 = loot/barrel
    float hp = 0.f;
    float maxHp = 0.f;
    Unity::Vector3 feet{};
    Unity::Vector3 head{};
    bool hasHead = false;
    bool hasBones = false;
    Unity::Vector3 bones[11]{};
    bool boneOk[11]{};
    float boneX[11]{};
    float boneY[11]{};
    float dist = 0.f;
    std::string label;
    std::string clsName;
    // screen space (computed each snapshot on the attached render thread)
    bool feetOn = false;
    bool headOn = false;
    float feetX = 0.f, feetY = 0.f;
    float headX = 0.f, headY = 0.f;
    bool rawOk = false;
    float rawX = 0.f, rawY = 0.f, rawZ = 0.f;
};

bool Ready();
void InitResolve();
void RefreshCache();          // gated to ~50ms, re-reads list containers
void BuildSnapshot(int sw, int sh); // live read; also fills screen coords
const std::vector<Snapshot>& List();

void* Player();
void* GameControllerObj();
UnityResolve::Class* ClassOf(const char* name);
UnityResolve::Method* MethodOf(const char* cls, const char* method);
UnityResolve::Method* MethodOf(const char* cls, const char* method, const std::vector<std::string>& args);
uintptr_t Off(const char* cls, const char* field, uintptr_t fallback);

Unity::Vector3 TransformPos(void* tr);
void* GetTransformOf(void* obj);
void* EnemyBoneTransform(void* enemy, int bone);
Unity::Vector3 CameraPos();
void* MainCameraPtr();
bool WorldToScreen(const Unity::Vector3& w, int sw, int sh, Unity::Vector2& out);

std::string EnemyName(void* enemy);
std::string ClassNameOf(void* obj);

int DebugFlags();
int CountEnemies();
int CountAI();
int CountLoot();
int CountPlayers();

} // namespace Ent
