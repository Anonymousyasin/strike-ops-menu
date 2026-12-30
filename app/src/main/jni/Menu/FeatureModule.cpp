//
// Strike Ops ESP - simple template path: Java Canvas ESP (line + box only)
// Renders from DrawView.onDraw (game UI thread) via the template Draw helper.
// No EGL/ImGui hook, no fullscreen touch window.
//

#include "FeatureModule.hpp"
#include "Hacks/Entities.hpp"

#include <algorithm>
#include <cmath>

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

} // namespace

void FeatureModule::OnDraw(JNIEnv *env, jclass clazz, jobject draw_view, jobject canvas) {
    (void)clazz;
    if (!env || !draw_view || !canvas) return;
    auto& v = Vars::PlayerData;
    if (!v.espBox && !v.espLine) return;

    Draw draw(env, draw_view, canvas);
    if (!draw.isValid()) return;
    const int w = draw.getWidth();
    const int h = draw.getHeight();
    if (w <= 0 || h <= 0) return;

    if (!Ent::Ready()) {
        // On-screen proof the Canvas path is alive while native resolves.
        draw.DrawText(Unity::Color(255.f, 255.f, 255.f, 255.f), "ESP loading...",
                      Unity::Vector2(w * 0.5f, 90.f), 14.f);
        if (env->ExceptionCheck()) env->ExceptionClear();
        return;
    }

    Ent::InitResolve();
    Ent::RefreshCache();
    Ent::BuildSnapshot(w, h);

    const Unity::Color col = EspColor();
    const float cx = w * 0.5f;
    int drawn = 0;

    for (const auto& e : Ent::List()) {
        if (e.kind == 2) continue;              // simple ESP: enemies + bots only
        if (!e.feetOn && !e.headOn) continue;   // off-screen: skip (keeps it simple)
        if (e.dist > v.espMaxDist && v.espMaxDist > 0.f) continue;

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
            draw.DrawLine(col, 2.0f, Unity::Vector2(cx, static_cast<float>(h)),
                          Unity::Vector2(feetX, feetY));
        }
        if (v.espBox) {
            draw.DrawBox(col, 2.0f, Unity::Rect(boxX, top, boxW, boxH));
        }
        ++drawn;
    }

    if (drawn == 0) {
        // Visible diagnostic: tells the user (and us) the pipeline state
        // without needing log files. Disappears once ESP actually draws.
        char buf[128];
        std::snprintf(buf, sizeof(buf), "ESP enemies=%d ai=%d players=%d drawn=0 flags=0x%X",
                      Ent::CountEnemies(), Ent::CountAI(), Ent::CountPlayers(), Ent::DebugFlags());
        draw.DrawText(Unity::Color(255.f, 255.f, 0.f, 255.f), buf,
                      Unity::Vector2(w * 0.5f, 90.f), 13.f);
    }

    static int s_frames = 0;
    if ((++s_frames % 300) == 0) {
        SPLOGI("[esp] frame=%d enemies=%d ai=%d players=%d drawn=%d flags=0x%X",
               s_frames, Ent::CountEnemies(), Ent::CountAI(), Ent::CountPlayers(), drawn, Ent::DebugFlags());
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
}

jstring FeatureModule::GetFeatureList(JNIEnv *env, jobject context) {
    RegisterFeatures();

    std::string json = Widget::ToJsonString();
    return env->NewStringUTF(json.c_str());
}

void FeatureModule::RegisterFeatures() {
    Widget::Add(ITextView(OBFUSCATE("Strike Ops ESP <font color=#00FF00>Line + Box</font>")));
    Widget::Add(ICategory(OBFUSCATE("ESP")));
    Widget::Add(ICollapse(OBFUSCATE("Enemy ESP"), {
            ICollapse::Child(ICheckBox(1, OBFUSCATE("ESP Box"), OBFUSCATE("Draw box around enemies"), Vars::PlayerData.espBox)),
            ICollapse::Child(ICheckBox(2, OBFUSCATE("ESP Line"), OBFUSCATE("Draw snap line to enemies"), Vars::PlayerData.espLine)),
            ICollapse::Child(ISpinner(3, OBFUSCATE("ESP Color"), {OBFUSCATE("Red"), OBFUSCATE("Green"), OBFUSCATE("Cyan"), OBFUSCATE("Yellow"), OBFUSCATE("White")})),
    }));
}

void FeatureModule::OnFeatureChanged(JNIEnv *env, jclass clazz, jobject obj, jint featNum, jstring featName, jint value, jboolean boolean, jstring str) {

    const char* name = env->GetStringUTFChars(featName, nullptr);
    const char* strVal = str != nullptr ? env->GetStringUTFChars(str, nullptr) : "";

    LOGD(OBFUSCATE("Feature changed: [%d] %s | value=%d | bool=%d | str=%s"),
         featNum, name, value, boolean, strVal);

    switch (featNum) {
        case 1: Vars::PlayerData.espBox   = boolean; break;
        case 2: Vars::PlayerData.espLine  = boolean; break;
        case 3: Vars::PlayerData.espColor = value;   break;
        default: break;
    }

    env->ReleaseStringUTFChars(featName, name);
    if (str != nullptr) env->ReleaseStringUTFChars(str, strVal);
}
