//
// Strike Ops Ultimate - all feature variables
//

#pragma once
namespace Vars {
    struct PlayerData_t {
        // ESP
        bool  espBox      = true;
        bool  espLine     = true;
        bool  espSkeleton = false;
        bool  espHealth   = true;
        bool  espName     = true;
        bool  espDistance = true;
        bool  espArrows   = true;
        bool  boxCorner   = false;
        int   lineFrom    = 0; // 0 bottom, 1 top, 2 center
        int   espColor    = 0;
        float espRGB[3]   = {1.0f, 0.16f, 0.16f};
        float lineThick   = 2.0f;
        float boxThick    = 2.0f;
        float espMaxDist  = 500.0f;
        bool  teammates   = false; // also draw teammates (default: enemies only)
        bool  lootEsp     = true;
        float lootMaxDist = 120.0f;
        bool  debugInfo   = false;

        // Aimbot
        bool  aimOn      = false;
        float aimFov     = 220.0f;
        float aimSmooth  = 100.0f; // 100 = snap
        int   aimBone    = 0;      // 0 head, 1 chest, 2 feet
        bool  aimInvertY = false;

        // Player
        bool  godMode    = false;
        bool  healLock   = false;
        int   maxHealth  = 0; // 0 = off
        bool  regenBoost = false;
        bool  noHunger   = false;
        bool  bulletTimeOn = false;
        bool  speedOn    = false;
        float speedMul   = 1.5f;
        bool  jumpOn     = false;
        float jumpMul    = 1.5f;
        bool  infStamina = false;
        bool  fovOn      = false;
        float fovVal     = 90.0f;
        bool  thirdPerson = false;

        // Weapon
        bool  dmgMulOn   = false;
        float dmgMul     = 2.0f;
        bool  rapidFireOn = false;
        float rapidDiv   = 3.0f;
        bool  noRecoil   = false;
        bool  unlimAmmo  = false;
        bool  noReload   = false;

        // World / enemies
        bool  timeScaleOn = false;
        float timeScale   = 1.0f;
        bool  enemyDmgOn  = false;
        float enemyDmgMul = 0.0f;
        bool  enemySpeedOn = false;
        float enemySpeedMul = 0.5f;
        bool  freezeEnemies = false;
        bool  oneHit      = false;
        bool  killAllPulse = false;
        bool  healPulse    = false;

        // UI
        float accentRGB[3] = {0.35f, 0.62f, 1.0f};

        void Reset() {
            PlayerData_t d{};
            *this = d;
        }
    };

    inline PlayerData_t PlayerData;
}
