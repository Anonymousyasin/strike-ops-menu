//
// Strike Ops Ultimate (simple template build) - Canvas ESP + full cheat set
// Renders from DrawView.onDraw (game UI thread) via template Draw helper.
// Snapshot/features rebuild at ~30Hz; drawing reuses the cached snapshot.
// No EGL/ImGui hook, no fullscreen touch window.
//

#include "FeatureModule.hpp"
#include "Hacks/Entities.hpp"
#include "Hacks/Features.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

using Unity = UnityResolve::UnityType;

Unity::Color EspColor() {
    static const float kPresets[5][3] = {
        {255.f, 30.f, 30.f},   // Red
        {30.f, 255.f, 80.f},   // Green
        {80.f, 220.f, 255.f},  // Cyan
        {255.f, 220.f, 40.f},  // Yellow
        {240.f, 240.f, 240.f}, // White
    };
    int idx = Vars::PlayerData.espColor;
    if (idx < 0 || idx > 4) idx = 0;
    return Unity::Color(kPresets[idx][0], kPresets[idx][1], kPresets[idx][2], 255.f);
}

void DrawCornerBox(Draw& draw, const Unity::Color& col, float x, float y, float w, float h) {
    const float len = std::min(w, h) * 0.28f < 4.f ? 4.f : std::min(w, h) * 0.28f;
    auto V = [](float a, float b) { return Unity::Vector2(a, b); };
    draw.DrawLine(col, 2.f, V(x, y), V(x + len, y));
    draw.DrawLine(col, 2.f, V(x, y), V(x, y + len));
    draw.DrawLine(col, 2.f, V(x + w - len, y), V(x + w, y));
    draw.DrawLine(col, 2.f, V(x + w, y), V(x + w, y + len));
    draw.DrawLine(col, 2.f, V(x, y + h - len), V(x, y + h));
    draw.DrawLine(col, 2.f, V(x + len, y + h), V(x, y + h));
    draw.DrawLine(col, 2.f, V(x + w, y + h - len), V(x + w, y + h));
    draw.DrawLine(col, 2.f, V(x + w - len, y + h), V(x + w, y + h));
}

const int kSkeleton[][2] = {
    {10, 3}, {3, 9}, {9, 6}, {3, 1}, {1, 2}, {9, 4}, {4, 5},
    {6, 0}, {0, 7}, {7, 8}, {9, 0},
};

} // namespace

void FeatureModule::OnDraw(JNIEnv *env, jclass clazz, jobject draw_view, jobject canvas) {
    (void)clazz;
    if (!env || !draw_view || !canvas) return;
    auto& v = Vars::PlayerData;

    Draw draw(env, draw_view, canvas);
    if (!draw.isValid()) return;
    const int w = draw.getWidth();
    const int h = draw.getHeight();
    if (w <= 0 || h <= 0) return;

    if (!Ent::Ready()) {
        draw.DrawText(Unity::Color(255.f, 255.f, 255.f, 255.f), "ESP loading...",
                      Unity::Vector2(w * 0.5f, 90.f), 14.f);
        if (env->ExceptionCheck()) env->ExceptionClear();
        return;
    }

    // ~30Hz rebuild (snapshot + feature writes); draw every frame from cache.
    static int s_frame = 0;
    const bool rebuild = (++s_frame % 2) == 0;
    if (rebuild) {
        Ent::InitResolve();
        Ent::RefreshCache();
        Ent::BuildSnapshot(w, h);
        // Features_Apply does ~100 field lookups + writes; running it at
        // 30Hz with everything off still cost frame time and touched
        // fields while Unity was loading (crash source). Run it only
        // while a cheat is on, plus one extra pass after the last one
        // turns off so restore-branches execute.
        const bool anyOn = v.godMode || v.healLock || v.maxHealth > 0 || v.regenBoost ||
            v.noHunger || v.bulletTimeOn || v.speedOn || v.jumpOn || v.infStamina ||
            v.fovOn || v.thirdPerson || v.dmgMulOn || v.rapidFireOn || v.noRecoil ||
            v.unlimAmmo || v.noReload || v.timeScaleOn || v.enemyDmgOn ||
            v.enemySpeedOn || v.freezeEnemies || v.oneHit || v.killAllPulse ||
            v.healPulse || v.aimOn;
        static bool s_featuresActive = false;
        if (anyOn || s_featuresActive) {
            Features_Apply(w, h);
            s_featuresActive = anyOn;
        }
    }

    const Unity::Color col = EspColor();
    const float cx = w * 0.5f;
    int drawn = 0;
    char buf[160];

    if (v.espBox || v.espLine || v.espSkeleton || v.espArrows || v.espName ||
        v.espHealth || v.espDistance || v.lootEsp) {
        for (const auto& e : Ent::List()) {
            if (e.kind == 2) { // loot / barrel
                if (!v.lootEsp || !e.feetOn || e.dist > v.lootMaxDist) continue;
                draw.DrawFilledCircle(col, Unity::Vector2(e.feetX, e.feetY), 4.f);
                if (v.espLine) {
                    draw.DrawLine(col, 1.5f, Unity::Vector2(e.headX, e.headY),
                                  Unity::Vector2(e.feetX, e.feetY));
                }
                if (v.espName && !e.label.empty()) {
                    draw.DrawText(col, e.label.c_str(),
                                  Unity::Vector2(e.feetX, e.feetY - 14.f), 12.f);
                }
                ++drawn;
                continue;
            }

            const bool isPlayer = (e.kind == 3);
            const float maxDist = isPlayer ? v.espMaxDist : v.espMaxDist;
            if (maxDist > 0.f && e.dist > maxDist && !v.espArrows) continue;

            if (!e.feetOn) {
                if (v.espArrows && e.rawOk) {
                    float sx = e.rawX;
                    float sy = static_cast<float>(h) - e.rawY;
                    if (e.rawZ <= 0.05f) sx = static_cast<float>(w) - sx; // behind: mirror
                    sx = std::max(36.f, std::min(static_cast<float>(w) - 36.f, sx));
                    sy = std::max(36.f, std::min(static_cast<float>(h) - 36.f, sy));
                    draw.DrawFilledCircle(
                        Unity::Color(255.f, 200.f, 40.f, 255.f),
                        Unity::Vector2(sx, sy), 9.f);
                    ++drawn;
                }
                continue;
            }
            if (maxDist > 0.f && e.dist > maxDist) continue;

            const float feetX = e.feetX, feetY = e.feetY;
            const float headX = e.headOn ? e.headX : feetX;
            const float headY = e.headOn ? e.headY : feetY - 40.f;
            const float top = std::min(headY, feetY);
            const float bottom = std::max(headY, feetY);
            const float boxH = bottom - top;
            if (boxH < 4.f) continue;
            const float boxW = boxH * 0.45f;
            const float boxX = headX - boxW * 0.5f;

            if (v.espLine) {
                Unity::Vector2 from =
                    v.lineFrom == 1 ? Unity::Vector2(cx, 0.f)
                    : v.lineFrom == 2 ? Unity::Vector2(cx, h * 0.5f)
                                      : Unity::Vector2(cx, static_cast<float>(h));
                draw.DrawLine(col, v.lineThick, from, Unity::Vector2(feetX, feetY));
            }
            if (v.espBox) {
                if (v.boxCorner) DrawCornerBox(draw, col, boxX, top, boxW, boxH);
                else draw.DrawBox(col, v.boxThick, Unity::Rect(boxX, top, boxW, boxH));
            }
            if (v.espSkeleton && e.kind == 0 && e.hasBones) {
                for (const auto& pair : kSkeleton) {
                    const int a = pair[0], b = pair[1];
                    if (e.boneOk[a] && e.boneOk[b]) {
                        draw.DrawLine(col, 1.5f,
                                      Unity::Vector2(e.boneX[a], e.boneY[a]),
                                      Unity::Vector2(e.boneX[b], e.boneY[b]));
                    }
                }
            }
            if (v.espHealth && !isPlayer && e.maxHp > 0.5f) {
                draw.DrawHorizontalHealthBar(Unity::Vector2(boxX, bottom),
                                             boxW, e.maxHp, e.hp);
            }
            if (v.espName && !e.label.empty()) {
                draw.DrawText(col, e.label.c_str(),
                              Unity::Vector2(headX, top - 8.f), 13.f);
            }
            if (v.espDistance) {
                std::snprintf(buf, sizeof(buf), "%.0fm", e.dist);
                draw.DrawText(col, buf, Unity::Vector2(headX, bottom + 18.f), 12.f);
            }
            ++drawn;
        }
    }

    if (drawn == 0) {
        std::snprintf(buf, sizeof(buf), "ESP enemies=%d ai=%d players=%d drawn=0 flags=0x%X",
                      Ent::CountEnemies(), Ent::CountAI(), Ent::CountPlayers(),
                      Ent::DebugFlags());
        draw.DrawText(Unity::Color(255.f, 255.f, 0.f, 255.f), buf,
                      Unity::Vector2(w * 0.5f, 90.f), 13.f);
    }

    static int s_logFrames = 0;
    if ((++s_logFrames % 600) == 0) {
        SPLOGI("[esp] frame=%d enemies=%d ai=%d players=%d drawn=%d flags=0x%X",
               s_logFrames, Ent::CountEnemies(), Ent::CountAI(), Ent::CountPlayers(),
               drawn, Ent::DebugFlags());
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
}

jstring FeatureModule::GetFeatureList(JNIEnv *env, jobject context) {
    RegisterFeatures();
    std::string json = Widget::ToJsonString();
    return env->NewStringUTF(json.c_str());
}

void FeatureModule::RegisterFeatures() {
    auto& v = Vars::PlayerData;

    Widget::Add(ITextView(OBFUSCATE("Strike Ops <font color=#00FF00>Ultimate</font>")));

    Widget::Add(ICategory(OBFUSCATE("ESP")));
    Widget::Add(ICollapse(OBFUSCATE("Enemy ESP"), {
            ICollapse::Child(ICheckBox(1, OBFUSCATE("ESP Box"), OBFUSCATE("Draw box around enemies"), v.espBox)),
            ICollapse::Child(ICheckBox(2, OBFUSCATE("ESP Line"), OBFUSCATE("Snap line to enemies"), v.espLine)),
            ICollapse::Child(ICheckBox(3, OBFUSCATE("Skeleton"), OBFUSCATE("Draw enemy skeleton"), v.espSkeleton)),
            ICollapse::Child(ICheckBox(4, OBFUSCATE("Health Bar"), OBFUSCATE("HP bar under box"), v.espHealth)),
            ICollapse::Child(ICheckBox(5, OBFUSCATE("Name"), OBFUSCATE("Show enemy name"), v.espName)),
            ICollapse::Child(ICheckBox(6, OBFUSCATE("Distance"), OBFUSCATE("Show distance in meters"), v.espDistance)),
            ICollapse::Child(ICheckBox(7, OBFUSCATE("Offscreen Arrows"), OBFUSCATE("Edge markers for off-screen enemies"), v.espArrows)),
            ICollapse::Child(ICheckBox(8, OBFUSCATE("Corner Box"), OBFUSCATE("Corner style instead of full box"), v.boxCorner)),
            ICollapse::Child(ICheckBox(9, OBFUSCATE("Teammate ESP"), OBFUSCATE("Also box teammates (off = enemies only)"), v.teammates)),
            ICollapse::Child(ICheckBox(10, OBFUSCATE("Loot ESP"), OBFUSCATE("Barrels / loot markers"), v.lootEsp)),
            ICollapse::Child(ISpinner(11, OBFUSCATE("ESP Color"), {OBFUSCATE("Red"), OBFUSCATE("Green"), OBFUSCATE("Cyan"), OBFUSCATE("Yellow"), OBFUSCATE("White")})),
            ICollapse::Child(ISlider(12, OBFUSCATE("ESP Max Distance (m)"), 30, 600)),
            ICollapse::Child(ISpinner(13, OBFUSCATE("Line From"), {OBFUSCATE("Bottom"), OBFUSCATE("Top"), OBFUSCATE("Crosshair")})),
    }));

    Widget::Add(ICategory(OBFUSCATE("Aimbot")));
    Widget::Add(ICollapse(OBFUSCATE("Aimbot"), {
            ICollapse::Child(ICheckBox(20, OBFUSCATE("Aimbot"), OBFUSCATE("Lock onto nearest enemy to crosshair"), v.aimOn)),
            ICollapse::Child(ISlider(21, OBFUSCATE("Aim FOV Radius (px)"), 40, 700)),
            ICollapse::Child(ISlider(22, OBFUSCATE("Aim Smoothness (100=snap)"), 1, 100)),
            ICollapse::Child(ISpinner(23, OBFUSCATE("Aim Bone"), {OBFUSCATE("Head"), OBFUSCATE("Chest"), OBFUSCATE("Feet")})),
            ICollapse::Child(ICheckBox(24, OBFUSCATE("Invert Y"), OBFUSCATE("Flip aim pitch"), v.aimInvertY)),
    }));

    Widget::Add(ICategory(OBFUSCATE("Player")));
    Widget::Add(ICollapse(OBFUSCATE("Player Mods"), {
            ICollapse::Child(ICheckBox(30, OBFUSCATE("God Mode"), OBFUSCATE("Invulnerable"), v.godMode)),
            ICollapse::Child(ICheckBox(31, OBFUSCATE("Health Lock"), OBFUSCATE("Keep HP/shield full"), v.healLock)),
            ICollapse::Child(ISlider(32, OBFUSCATE("Max Health (0=off)"), 0, 5000)),
            ICollapse::Child(ICheckBox(33, OBFUSCATE("Fast Regen"), OBFUSCATE("Instant health/shield regen"), v.regenBoost)),
            ICollapse::Child(ICheckBox(34, OBFUSCATE("No Hunger/Thirst"), OBFUSCATE("Disable hunger & thirst"), v.noHunger)),
            ICollapse::Child(ICheckBox(35, OBFUSCATE("Bullet Time"), OBFUSCATE("Permanent bullet time"), v.bulletTimeOn)),
            ICollapse::Child(ICheckBox(36, OBFUSCATE("Speed Hack"), OBFUSCATE("Movement speed multiplier"), v.speedOn)),
            ICollapse::Child(ISlider(37, OBFUSCATE("Speed x100"), 20, 500)),
            ICollapse::Child(ICheckBox(38, OBFUSCATE("Jump Hack"), OBFUSCATE("Jump power multiplier"), v.jumpOn)),
            ICollapse::Child(ISlider(39, OBFUSCATE("Jump x100"), 20, 500)),
            ICollapse::Child(ICheckBox(40, OBFUSCATE("Infinite Stamina"), OBFUSCATE("Unlimited sprint"), v.infStamina)),
            ICollapse::Child(ICheckBox(41, OBFUSCATE("FOV Hack"), OBFUSCATE("Custom field of view"), v.fovOn)),
            ICollapse::Child(ISlider(42, OBFUSCATE("FOV"), 50, 150)),
            ICollapse::Child(ICheckBox(43, OBFUSCATE("Third Person"), OBFUSCATE("Third person camera"), v.thirdPerson)),
            ICollapse::Child(IButton(44, OBFUSCATE("Heal Now"))),
    }));

    Widget::Add(ICategory(OBFUSCATE("Weapon")));
    Widget::Add(ICollapse(OBFUSCATE("Weapon Mods"), {
            ICollapse::Child(ICheckBox(50, OBFUSCATE("Damage Multiplier"), OBFUSCATE("Multiply weapon damage"), v.dmgMulOn)),
            ICollapse::Child(ISlider(51, OBFUSCATE("Damage x100"), 100, 2000)),
            ICollapse::Child(ICheckBox(52, OBFUSCATE("Rapid Fire"), OBFUSCATE("Fire rate divider"), v.rapidFireOn)),
            ICollapse::Child(ISlider(53, OBFUSCATE("Rapid x100"), 100, 1000)),
            ICollapse::Child(ICheckBox(54, OBFUSCATE("No Recoil/Sway"), OBFUSCATE("Remove kick and sway"), v.noRecoil)),
            ICollapse::Child(ICheckBox(55, OBFUSCATE("Unlimited Ammo"), OBFUSCATE("Ammo never runs out"), v.unlimAmmo)),
            ICollapse::Child(ICheckBox(56, OBFUSCATE("No Reload"), OBFUSCATE("Instant/no reload"), v.noReload)),
    }));

    Widget::Add(ICategory(OBFUSCATE("World")));
    Widget::Add(ICollapse(OBFUSCATE("World / Enemies"), {
            ICollapse::Child(ICheckBox(60, OBFUSCATE("Time Scale"), OBFUSCATE("Game speed multiplier"), v.timeScaleOn)),
            ICollapse::Child(ISlider(61, OBFUSCATE("Time Scale x100"), 10, 300)),
            ICollapse::Child(ICheckBox(62, OBFUSCATE("Enemy Damage"), OBFUSCATE("Multiply enemy damage taken by you"), v.enemyDmgOn)),
            ICollapse::Child(ISlider(63, OBFUSCATE("Enemy Dmg x100"), 0, 300)),
            ICollapse::Child(ICheckBox(64, OBFUSCATE("Enemy Speed"), OBFUSCATE("Multiply enemy speed"), v.enemySpeedOn)),
            ICollapse::Child(ISlider(65, OBFUSCATE("Enemy Speed x100"), 0, 200)),
            ICollapse::Child(ICheckBox(66, OBFUSCATE("Freeze Enemies"), OBFUSCATE("Freeze all enemies"), v.freezeEnemies)),
            ICollapse::Child(ICheckBox(67, OBFUSCATE("One Hit Kill"), OBFUSCATE("Enemies die in one hit"), v.oneHit)),
            ICollapse::Child(IButton(68, OBFUSCATE("Kill All Enemies"))),
    }));

    Widget::Add(ICategory(OBFUSCATE("Settings")));
    Widget::Add(ICollapse(OBFUSCATE("Settings"), {
            ICollapse::Child(ICheckBox(70, OBFUSCATE("Debug Info"), OBFUSCATE("Show native diagnostics"), v.debugInfo)),
            ICollapse::Child(IButton(71, OBFUSCATE("Reset All Features"))),
    }));
}

void FeatureModule::OnFeatureChanged(JNIEnv *env, jclass clazz, jobject obj, jint featNum, jstring featName, jint value, jboolean boolean, jstring str) {
    (void)clazz; (void)obj;
    if (!env) return;
    auto& v = Vars::PlayerData;
    float f = static_cast<float>(value);

    switch (featNum) {
        case 1: v.espBox = boolean; break;
        case 2: v.espLine = boolean; break;
        case 3: v.espSkeleton = boolean; break;
        case 4: v.espHealth = boolean; break;
        case 5: v.espName = boolean; break;
        case 6: v.espDistance = boolean; break;
        case 7: v.espArrows = boolean; break;
        case 8: v.boxCorner = boolean; break;
        case 9: v.teammates = boolean; break;
        case 10: v.lootEsp = boolean; break;
        case 11: v.espColor = value; break;
        case 12: v.espMaxDist = f; break;
        case 13: v.lineFrom = value; break;

        case 20: v.aimOn = boolean; break;
        case 21: v.aimFov = f; break;
        case 22: v.aimSmooth = f; break;
        case 23: v.aimBone = value; break;
        case 24: v.aimInvertY = boolean; break;

        case 30: v.godMode = boolean; break;
        case 31: v.healLock = boolean; break;
        case 32: v.maxHealth = value; break;
        case 33: v.regenBoost = boolean; break;
        case 34: v.noHunger = boolean; break;
        case 35: v.bulletTimeOn = boolean; break;
        case 36: v.speedOn = boolean; break;
        case 37: v.speedMul = f / 100.f; break;
        case 38: v.jumpOn = boolean; break;
        case 39: v.jumpMul = f / 100.f; break;
        case 40: v.infStamina = boolean; break;
        case 41: v.fovOn = boolean; break;
        case 42: v.fovVal = f; break;
        case 43: v.thirdPerson = boolean; break;
        case 44: v.healPulse = true; break;

        case 50: v.dmgMulOn = boolean; break;
        case 51: v.dmgMul = f / 100.f; break;
        case 52: v.rapidFireOn = boolean; break;
        case 53: v.rapidDiv = f / 100.f; break;
        case 54: v.noRecoil = boolean; break;
        case 55: v.unlimAmmo = boolean; break;
        case 56: v.noReload = boolean; break;

        case 60: v.timeScaleOn = boolean; break;
        case 61: v.timeScale = f / 100.f; break;
        case 62: v.enemyDmgOn = boolean; break;
        case 63: v.enemyDmgMul = f / 100.f; break;
        case 64: v.enemySpeedOn = boolean; break;
        case 65: v.enemySpeedMul = f / 100.f; break;
        case 66: v.freezeEnemies = boolean; break;
        case 67: v.oneHit = boolean; break;
        case 68: v.killAllPulse = true; break;

        case 70: v.debugInfo = boolean; break;
        case 71: Vars::PlayerData.Reset(); break;
        default: break;
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
}
