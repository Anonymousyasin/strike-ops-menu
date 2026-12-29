//
// Strike Ops Ultimate - applies FPS mods (offline game, field writes + field-based aimbot)
// Aimbot writes SmoothMouseLook.rotationX/rotationY (the fields Update() applies each
// frame), so the lock persists instead of being overwritten by mouse-look.
//

#include "Features.hpp"
#include "Entities.hpp"
#include "Vars.h"
#include "Includes/Logger.h"
#include "Includes/obfuscate.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace {

using Unity = UnityResolve::UnityType;

template <typename T>
T Rd(void* obj, uintptr_t off) {
    return *reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(obj) + off);
}
template <typename T>
void Wr(void* obj, uintptr_t off, T v) {
    *reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(obj) + off) = v;
}
void* Ptr(void* obj, uintptr_t off) {
    if (!obj) return nullptr;
    return Rd<void*>(obj, off);
}
bool IsInstanceOfAddr(void* obj, void* klassAddr) {
    if (!obj || !klassAddr) return false;
    void* cls = UnityResolve::Invoke<void*>("il2cpp_object_get_class", obj);
    for (int d = 0; cls && d < 32; ++d) {
        if (cls == klassAddr) return true;
        cls = UnityResolve::Invoke<void*>("il2cpp_class_get_parent", cls);
    }
    return false;
}

struct SOrigFov {
    float value = 0.f;
    bool captured = false;
};

std::unordered_map<uintptr_t, float> g_origF;
SOrigFov g_origFov;
std::unordered_map<uintptr_t, int32_t> g_origI;

float OrigF(uintptr_t addr) {
    auto it = g_origF.find(addr);
    if (it != g_origF.end()) return it->second;
    float cur = *reinterpret_cast<float*>(addr);
    g_origF[addr] = cur;
    return cur;
}
void ApplyMulF(uintptr_t addr, float mul) {
    *reinterpret_cast<float*>(addr) = OrigF(addr) * mul;
}
void RestoreF(uintptr_t addr) {
    auto it = g_origF.find(addr);
    if (it != g_origF.end()) *reinterpret_cast<float*>(addr) = it->second;
}
int32_t OrigI(uintptr_t addr) {
    auto it = g_origI.find(addr);
    if (it != g_origI.end()) return it->second;
    int32_t cur = *reinterpret_cast<int32_t*>(addr);
    g_origI[addr] = cur;
    return cur;
}
void ApplyMulI(uintptr_t addr, float mul) {
    *reinterpret_cast<int32_t*>(addr) = static_cast<int32_t>(std::round(OrigI(addr) * mul));
}
void RestoreI(uintptr_t addr) {
    auto it = g_origI.find(addr);
    if (it != g_origI.end()) *reinterpret_cast<int32_t*>(addr) = it->second;
}

uintptr_t AddrOf(void* obj, uintptr_t off) {
    return reinterpret_cast<uintptr_t>(obj) + off;
}

float Wrap180(float a) {
    while (a > 180.f) a -= 360.f;
    while (a < -180.f) a += 360.f;
    return a;
}

} // namespace

void Features_Apply(int screenW, int screenH) {
    if (!Ent::Ready()) return;
    Ent::InitResolve();
    auto& v = Vars::PlayerData;
    void* player = Ent::Player();

    static bool pGod = false, pRegen = false, pSpeed = false, pJump = false;
    static bool pDmg = false, pRapid = false, pRecoil = false, pNoReload = false;
    static bool pEnemyDmg = false, pEnemySpeed = false, pFreeze = false;
    static bool pTimeScale = false;
    static int pMaxHealth = 0;
    static float pFovApplied = -1.f;
    static std::unordered_set<uintptr_t> s_frozen;
    static std::unordered_set<uintptr_t> s_enemyDmgAddrs;
    static std::unordered_set<uintptr_t> s_enemySpeedAddrs;
    static std::vector<void*> s_weaponObjs;
    static int s_frame = 0;
    ++s_frame;

    // ---------------- Player ----------------
    if (player) {
        uintptr_t oGod = Ent::Off("FPSPlayer", "isGodMode", 0x149);
        uintptr_t oInv = Ent::Off("FPSPlayer", "invulnerable", 0x15E);
        if (v.godMode) { Wr<bool>(player, oGod, true); Wr<bool>(player, oInv, true); }
        else if (pGod) { Wr<bool>(player, oGod, false); Wr<bool>(player, oInv, false); }
        pGod = v.godMode;

        uintptr_t oHp = Ent::Off("FPSPlayer", "hitPoints", 0x14C);
        uintptr_t oMaxHp = Ent::Off("FPSPlayer", "maximumHitPoints", 0x150);
        uintptr_t oSh = Ent::Off("FPSPlayer", "ShieldsPoints", 0x154);
        uintptr_t oMaxSh = Ent::Off("FPSPlayer", "MaxshieldsPoints", 0x158);
        if (v.healLock || v.healPulse) {
            Wr<float>(player, oHp, Rd<float>(player, oMaxHp));
            Wr<float>(player, oSh, Rd<float>(player, oMaxSh));
        }
        if (v.healPulse) v.healPulse = false;

        uintptr_t maxHpAddr = AddrOf(player, oMaxHp);
        if (v.maxHealth > 0) {
            OrigF(maxHpAddr);
            Wr<float>(player, oMaxHp, static_cast<float>(v.maxHealth));
        } else if (pMaxHealth > 0) {
            RestoreF(maxHpAddr);
        }
        pMaxHealth = v.maxHealth;

        uintptr_t oRegen = Ent::Off("FPSPlayer", "regenerateHealth", 0x15F);
        uintptr_t oRegenRate = Ent::Off("FPSPlayer", "healthRegenRate", 0x168);
        uintptr_t oRegenDelay = Ent::Off("FPSPlayer", "healthRegenDelay", 0x164);
        uintptr_t oRegenSh = Ent::Off("FPSPlayer", "regenerateShields", 0x16C);
        uintptr_t oRegenShRate = Ent::Off("FPSPlayer", "shieldRegenRate", 0x174);
        uintptr_t oRegenShDelay = Ent::Off("FPSPlayer", "shieldRegenDelay", 0x170);
        if (v.regenBoost) {
            OrigF(AddrOf(player, oRegenRate)); OrigF(AddrOf(player, oRegenDelay));
            OrigF(AddrOf(player, oRegenShRate)); OrigF(AddrOf(player, oRegenShDelay));
            Wr<bool>(player, oRegen, true); Wr<bool>(player, oRegenSh, true);
            Wr<float>(player, oRegenRate, 500.f); Wr<float>(player, oRegenDelay, 0.f);
            Wr<float>(player, oRegenShRate, 500.f); Wr<float>(player, oRegenShDelay, 0.f);
        } else if (pRegen) {
            RestoreF(AddrOf(player, oRegenRate)); RestoreF(AddrOf(player, oRegenDelay));
            RestoreF(AddrOf(player, oRegenShRate)); RestoreF(AddrOf(player, oRegenShDelay));
            Wr<bool>(player, oRegen, false); Wr<bool>(player, oRegenSh, false);
        }
        pRegen = v.regenBoost;

        if (v.noHunger) {
            Wr<bool>(player, Ent::Off("FPSPlayer", "usePlayerHunger", 0x17D), false);
            Wr<bool>(player, Ent::Off("FPSPlayer", "usePlayerThirst", 0x19C), false);
            Wr<float>(player, Ent::Off("FPSPlayer", "hungerPoints", 0x188),
                      Rd<float>(player, Ent::Off("FPSPlayer", "maxHungerPoints", 0x180)));
        }
        if (v.bulletTimeOn) {
            Wr<bool>(player, Ent::Off("FPSPlayer", "allowBulletTime", 0x1BC), true);
            Wr<bool>(player, Ent::Off("FPSPlayer", "bulletTimeActive", 0x1F4), true);
        } else {
            Wr<bool>(player, Ent::Off("FPSPlayer", "bulletTimeActive", 0x1F4), false);
        }

        void* walker = Ptr(player, Ent::Off("FPSPlayer", "FPSWalkerComponent", 0x58));
        if (walker) {
            uintptr_t oWalk = Ent::Off("FPSRigidBodyWalker", "walkSpeed", 0xD4);
            uintptr_t oSprint = Ent::Off("FPSRigidBodyWalker", "sprintSpeed", 0xD8);
            uintptr_t oSwim = Ent::Off("FPSRigidBodyWalker", "swimSpeed", 0xDC);
            uintptr_t oClimb = Ent::Off("FPSRigidBodyWalker", "climbSpeed", 0xE8);
            if (v.speedOn) {
                ApplyMulF(AddrOf(walker, oWalk), v.speedMul);
                ApplyMulF(AddrOf(walker, oSprint), v.speedMul);
                ApplyMulF(AddrOf(walker, oSwim), v.speedMul);
                ApplyMulF(AddrOf(walker, oClimb), v.speedMul);
            } else if (pSpeed) {
                RestoreF(AddrOf(walker, oWalk)); RestoreF(AddrOf(walker, oSprint));
                RestoreF(AddrOf(walker, oSwim)); RestoreF(AddrOf(walker, oClimb));
            }
            pSpeed = v.speedOn;

            uintptr_t oJump = Ent::Off("FPSRigidBodyWalker", "jumpSpeed", 0xE4);
            if (v.jumpOn) ApplyMulF(AddrOf(walker, oJump), v.jumpMul);
            else if (pJump) RestoreF(AddrOf(walker, oJump));
            pJump = v.jumpOn;

            if (v.infStamina) {
                Wr<bool>(walker, Ent::Off("FPSRigidBodyWalker", "limitedSprint", 0x134), false);
                Wr<float>(walker, Ent::Off("FPSRigidBodyWalker", "staminaForSprintAmt", 0x144), 9999.f);
            }
        }

        void* camCtrl = Ptr(player, Ent::Off("FPSPlayer", "CameraControlComponent", 0x90));
        if (camCtrl) {
            Wr<bool>(camCtrl, Ent::Off("CameraControl", "allowThirdPerson", 0x104), true);
            Wr<bool>(camCtrl, Ent::Off("CameraControl", "thirdPersonActive", 0x106), v.thirdPerson);
        }

        // ---------------- Weapon (current) ----------------
        void* pweap = Ptr(player, Ent::Off("FPSPlayer", "PlayerWeaponsComponent", 0x60));
        void* curWB = pweap ? Ptr(pweap, Ent::Off("PlayerWeapons", "CurrentWeaponBehaviorComponent", 0x60)) : nullptr;
        if (!curWB) curWB = Ptr(player, Ent::Off("FPSPlayer", "WeaponBehaviorComponent", 0x70));
        if (curWB) {
            uintptr_t oDmg = Ent::Off("WeaponBehavior", "damage", 0x124);
            if (v.dmgMulOn) ApplyMulI(AddrOf(curWB, oDmg), v.dmgMul);
            else if (pDmg) RestoreI(AddrOf(curWB, oDmg));
            pDmg = v.dmgMulOn;

            uintptr_t oRate = Ent::Off("WeaponBehavior", "fireRate", 0x138);
            uintptr_t oSemi = Ent::Off("WeaponBehavior", "semiAuto", 0x1D6);
            uintptr_t oBurst = Ent::Off("WeaponBehavior", "burstFire", 0x1D8);
            if (v.rapidFireOn) {
                float div = std::max(1.0f, v.rapidDiv);
                *reinterpret_cast<float*>(AddrOf(curWB, oRate)) = OrigF(AddrOf(curWB, oRate)) / div;
                Wr<bool>(curWB, oSemi, false);
                Wr<bool>(curWB, oBurst, false);
            } else if (pRapid) {
                RestoreF(AddrOf(curWB, oRate));
            }
            pRapid = v.rapidFireOn;

            uintptr_t oKickUp = Ent::Off("WeaponBehavior", "kickUp", 0x600);
            uintptr_t oKickSide = Ent::Off("WeaponBehavior", "kickSide", 0x604);
            uintptr_t oKickRoll = Ent::Off("WeaponBehavior", "kickRoll", 0x608);
            uintptr_t oSway1 = Ent::Off("WeaponBehavior", "swayAmountUnzoomed", 0x328);
            uintptr_t oSway2 = Ent::Off("WeaponBehavior", "swayAmountZoomed", 0x32C);
            uintptr_t oSway3 = Ent::Off("WeaponBehavior", "idleSwayAmt", 0x330);
            if (v.noRecoil) {
                Wr<bool>(curWB, Ent::Off("WeaponBehavior", "useWeaponKick", 0x1A8), false);
                Wr<float>(curWB, oKickUp, 0.f);
                Wr<float>(curWB, oKickSide, 0.f);
                Wr<float>(curWB, oKickRoll, 0.f);
                Wr<float>(curWB, oSway1, 0.f);
                Wr<float>(curWB, oSway2, 0.f);
                Wr<float>(curWB, oSway3, 0.f);
            } else if (pRecoil) {
                RestoreF(AddrOf(curWB, oKickUp)); RestoreF(AddrOf(curWB, oKickSide));
                RestoreF(AddrOf(curWB, oKickRoll)); RestoreF(AddrOf(curWB, oSway1));
                RestoreF(AddrOf(curWB, oSway2)); RestoreF(AddrOf(curWB, oSway3));
            }
            pRecoil = v.noRecoil;

            if (v.unlimAmmo) {
                Wr<int32_t>(curWB, Ent::Off("WeaponBehavior", "bulletsLeft", 0x114), 9999);
                Wr<int32_t>(curWB, Ent::Off("WeaponBehavior", "ammo", 0x110), 9999);
            }
            uintptr_t oDoReload = Ent::Off("WeaponBehavior", "doReload", 0x1EE);
            uintptr_t oReloadTime = Ent::Off("WeaponBehavior", "reloadTime", 0x3B4);
            if (v.noReload) {
                Wr<bool>(curWB, oDoReload, false);
                Wr<float>(curWB, oReloadTime, 0.f);
            } else if (pNoReload) {
                RestoreF(AddrOf(curWB, oReloadTime));
            }
            pNoReload = v.noReload;
        }

        // Custom Weapon class damage (secondary weapon system)
        if (v.dmgMulOn || pDmg) {
            if ((s_frame % 240) == 0 || s_weaponObjs.empty()) {
                if (auto* wc = Ent::ClassOf("Weapon")) s_weaponObjs = wc->FindObjectsByType<void*>();
            }
            uintptr_t oWDmg = Ent::Off("Weapon", "Damage", 0xD4);
            for (void* w : s_weaponObjs) {
                if (!w) continue;
                if (v.dmgMulOn) ApplyMulF(AddrOf(w, oWDmg), v.dmgMul);
                else RestoreF(AddrOf(w, oWDmg));
            }
        }
    }

    // ---------------- FOV ----------------
    {
        Unity::Camera* cam = Ent::MainCamera();
        if (cam && v.fovOn) {
            auto* setFov = Ent::MethodOf("Camera", "set_fieldOfView", {"*"});
            auto* getFov = Ent::MethodOf("Camera", "get_fieldOfView");
            if (setFov) {
                if (!g_origFov.captured && getFov) {
                    g_origFov.value = getFov->Invoke<float>(cam);
                    g_origFov.captured = true;
                }
                if (std::fabs(v.fovVal - pFovApplied) > 0.5f) {
                    setFov->Invoke<void>(cam, v.fovVal);
                    pFovApplied = v.fovVal;
                }
            }
        } else if (g_origFov.captured) {
            auto* setFov = Ent::MethodOf("Camera", "set_fieldOfView", {"*"});
            auto* getFov = Ent::MethodOf("Camera", "get_fieldOfView");
            if (cam && setFov && getFov) setFov->Invoke<void>(cam, getFov->Invoke<float>(cam));
            g_origFov = {0.f, false};
            pFovApplied = -1.f;
        }
    }

    // ---------------- World ----------------
    {
        auto* setTs = Ent::MethodOf("Time", "set_timeScale", {"*"});
        static float s_lastTs = -1.f;
        if (v.timeScaleOn && setTs) {
            if (std::fabs(v.timeScale - s_lastTs) > 0.001f) {
                setTs->Invoke<void>(v.timeScale);
                s_lastTs = v.timeScale;
            }
        } else if (pTimeScale && setTs) {
            setTs->Invoke<void>(1.0f);
            s_lastTs = 1.0f;
        }
        pTimeScale = v.timeScaleOn;
    }

    // ---------------- Enemies ----------------
    {
        uintptr_t eHpOff = Ent::Off("Enemy", "hp", 0xAC);
        uintptr_t eAtkOff = Ent::Off("Enemy", "attackDamage", 0xDC);
        uintptr_t eWalkOff = Ent::Off("Enemy", "walkSpeed", 0x1E0);
        uintptr_t aiCdOff = Ent::Off("AI", "CharacterDamageComponent", 0x70);
        uintptr_t cdHpOff = Ent::Off("CharacterDamage", "hitPoints", 0x40);
        void* enemyAddr = nullptr;
        if (auto* ec = Ent::ClassOf("Enemy")) enemyAddr = ec->address;
        auto* freezeM = Ent::MethodOf("Enemy", "Freeze");
        auto* resumeM = Ent::MethodOf("Enemy", "Resume");

        if (v.enemyDmgOn && !pEnemyDmg) s_enemyDmgAddrs.clear();
        if (v.enemySpeedOn && !pEnemySpeed) s_enemySpeedAddrs.clear();

        for (const auto& e : Ent::List()) {
            if (e.kind == 2 || !e.obj) continue;
            uintptr_t addr = reinterpret_cast<uintptr_t>(e.obj);
            if (e.kind == 0) {
                if (v.oneHit || v.killAllPulse) Wr<float>(e.obj, eHpOff, 0.f);
                if (v.enemyDmgOn) {
                    ApplyMulF(addr + eAtkOff, v.enemyDmgMul);
                    s_enemyDmgAddrs.insert(addr + eAtkOff);
                }
                if (v.enemySpeedOn) {
                    ApplyMulF(addr + eWalkOff, v.enemySpeedMul);
                    s_enemySpeedAddrs.insert(addr + eWalkOff);
                }
                if (v.freezeEnemies && freezeM && !s_frozen.count(addr)) {
                    freezeM->Invoke<void>(e.obj);
                    s_frozen.insert(addr);
                }
            } else if (e.kind == 1) {
                void* cd = Ptr(e.obj, aiCdOff);
                if (cd && (v.oneHit || v.killAllPulse)) Wr<float>(cd, cdHpOff, 0.f);
            }
        }
        if (v.killAllPulse) v.killAllPulse = false;

        if (!v.enemyDmgOn && pEnemyDmg) {
            for (uintptr_t a : s_enemyDmgAddrs) RestoreF(a);
            s_enemyDmgAddrs.clear();
        }
        if (!v.enemySpeedOn && pEnemySpeed) {
            for (uintptr_t a : s_enemySpeedAddrs) RestoreF(a);
            s_enemySpeedAddrs.clear();
        }
        pEnemyDmg = v.enemyDmgOn;
        pEnemySpeed = v.enemySpeedOn;

        if (!v.freezeEnemies && pFreeze) {
            if (resumeM) {
                for (uintptr_t a : s_frozen) {
                    void* o = reinterpret_cast<void*>(a);
                    if (IsInstanceOfAddr(o, enemyAddr)) resumeM->Invoke<void>(o);
                }
            }
            s_frozen.clear();
        }
        pFreeze = v.freezeEnemies;
    }

    // ---------------- Aimbot ----------------
    if (v.aimOn && player && screenW > 0 && screenH > 0) {
        void* mouse = Ptr(player, Ent::Off("FPSPlayer", "MouseLookComponent", 0x78));
        Unity::Camera* cam = Ent::MainCamera();
        if (mouse && cam) {
            Unity::Vector3 camPos = Ent::CameraPos();
            float cx = screenW * 0.5f, cy = screenH * 0.5f;
            float bestDist = v.aimFov;
            Unity::Vector3 bestPos{};
            bool found = false;
            for (const auto& e : Ent::List()) {
                if (e.kind == 2 || !e.obj) continue;
                float h = (v.aimBone == 0) ? 1.72f : (v.aimBone == 1) ? 1.30f : 0.25f;
                aim = Unity::Vector3(e.feet.x, e.feet.y + h, e.feet.z);
                if (e.kind == 0 && v.aimBone == 0) {
                    void* bt = Ent::EnemyBoneTransform(e.obj, 10); // Head
                    if (bt) aim = Ent::TransformPos(bt);
                }
                Unity::Vector2 sp{};
                if (!Ent::WorldToScreen(aim, screenW, screenH, sp)) continue;
                float dx = sp.x - cx, dy = sp.y - cy;
                float d = std::sqrt(dx * dx + dy * dy);
                if (d < bestDist) { bestDist = d; bestPos = aim; found = true; }
            }
            Unity::Vector3 aim;
if (found) {
                aim = Unity::Vector3(e.feet.x, e.feet.y + h, e.feet.z);
                if (e.kind == 0 && v.aimBone == 0) {
                    void* bt = Ent::EnemyBoneTransform(e.obj, 10); // Head
                    if (bt) aim = Ent::TransformPos(bt);
                }
                if (e.kind == 0 && v.aimBone == 1) {
                    void* bt = Ent::EnemyBoneTransform(e.obj, 9); // Chest
                    if (bt) aim = Ent::TransformPos(bt);
                }
                if (e.kind == 0 && v.aimBone == 2) {
                    void* bt = Ent::EnemyBoneTransform(e.obj, 2); // Feet
                    if (bt) aim = Ent::TransformPos(bt);
                }
                float dx = aim.x - camPos.x;
                float dy = aim.y - camPos.y;
                float dz = aim.z - camPos.z;
                float len = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (len > 0.05f) {
                    float desiredYaw = Wrap180(std::atan2(dx, dz) * 57.2957795f);
                    float desiredPitch = -std::asin(std::max(-1.f, std::min(1.f, dy / len))) * 57.2957795f;
                    if (v.aimInvertY) desiredPitch = -desiredPitch;
                    uintptr_t oRotX = Ent::Off("SmoothMouseLook", "rotationX", 0x58);
                    uintptr_t oRotY = Ent::Off("SmoothMouseLook", "rotationY", 0x5C);
                    Wr<float>(mouse, Ent::Off("SmoothMouseLook", "minimumX", 0x48), -360.f);
                    Wr<float>(mouse, Ent::Off("SmoothMouseLook", "maximumX", 0x4C), 360.f);
                    Wr<float>(mouse, Ent::Off("SmoothMouseLook", "minimumY", 0x50), -89.f);
                    Wr<float>(mouse, Ent::Off("SmoothMouseLook", "maximumY", 0x54), 89.f);
                    float curYaw = Rd<float>(mouse, oRotY);
                    float curPitch = Rd<float>(mouse, oRotX);
                    float t = std::max(0.02f, std::min(1.0f, v.aimSmooth / 100.0f));
                    float newYaw = curYaw + Wrap180(desiredYaw - curYaw) * t;
                    float newPitch = curPitch + (desiredPitch - curPitch) * t;
                    Wr<float>(mouse, oRotY, newYaw);
                    Wr<float>(mouse, oRotX, newPitch);
                }
            }
        }
    }
}
