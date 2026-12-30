//
// Strike Ops Ultimate - ImGui overlay
// Renders inside the game's own EGL context (eglSwapBuffers hook) with a custom
// GLES3 backend. Touch input arrives from the Java TouchBridge overlay window
// (full-screen, only touchable while the menu is open).
//

#include "ImGuiOverlay.hpp"
#include "ImGui/imgui.h"
#include "Entities.hpp"
#include "Visuals.hpp"
#include "Features.hpp"
#include "Vars.h"
#include "Includes/Logger.h"
#include "Includes/obfuscate.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <dlfcn.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "dobby.h"

extern std::atomic<bool> g_UnityReady;

namespace {

std::atomic<bool> g_menuOpen{true};
std::atomic<bool> g_hookInstalled{false};

struct TouchShared {
    std::mutex m;
    float x = 0.f, y = 0.f;
    float vw = 0.f, vh = 0.f;
    int action = 2; // 0 down, 1 move, 2 up
    uint64_t seq = 0;
};
TouchShared g_touch;

void PushTouch(int action, float x, float y, float vw, float vh) {
    std::lock_guard<std::mutex> lk(g_touch.m);
    g_touch.action = action;
    g_touch.x = x;
    g_touch.y = y;
    g_touch.vw = vw;
    g_touch.vh = vh;
    ++g_touch.seq;
}

// ---- JNI bridge (TouchBridge.java) ----
void JNICALL NativeTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y, jfloat vw, jfloat vh) {
    PushTouch(static_cast<int>(action), x, y, vw, vh);
}
void JNICALL NativeToggle(JNIEnv*, jclass) {
    g_menuOpen.store(!g_menuOpen.load(std::memory_order_acquire), std::memory_order_release);
}
jboolean JNICALL NativeIsOpen(JNIEnv*, jclass) {
    return g_menuOpen.load(std::memory_order_acquire) ? JNI_TRUE : JNI_FALSE;
}

// ---- GLES3 renderer ----
GLuint g_program = 0;
GLuint g_vbo = 0, g_ibo = 0, g_vao = 0;
GLuint g_fontTex = 0;
bool g_inited = false;

GLuint CompileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

void InitRenderer(ImGuiIO& io, int fbW) {
    ImGui::CreateContext();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    float scale = fbW / 1280.0f;
    if (scale < 0.85f) scale = 0.85f;
    if (scale > 1.8f) scale = 1.8f;
    io.FontGlobalScale = scale;

    const char* vs =
        "#version 300 es\n"
        "layout(location = 0) in vec2 Position;\n"
        "layout(location = 1) in vec2 UV;\n"
        "layout(location = 2) in vec4 Color;\n"
        "uniform mat4 ProjMtx;\n"
        "out vec2 Frag_UV;\n"
        "out vec4 Frag_Color;\n"
        "void main() { Frag_UV = UV; Frag_Color = Color; "
        "gl_Position = ProjMtx * vec4(Position.xy, 0.0, 1.0); }\n";
    const char* fs =
        "#version 300 es\n"
        "precision mediump float;\n"
        "in vec2 Frag_UV;\n"
        "in vec4 Frag_Color;\n"
        "uniform sampler2D Texture;\n"
        "out vec4 outColor;\n"
        "void main() { outColor = Frag_Color * texture(Texture, Frag_UV); }\n";
    GLuint vsh = CompileShader(GL_VERTEX_SHADER, vs);
    GLuint fsh = CompileShader(GL_FRAGMENT_SHADER, fs);
    g_program = glCreateProgram();
    glAttachShader(g_program, vsh);
    glAttachShader(g_program, fsh);
    glLinkProgram(g_program);
    glDeleteShader(vsh);
    glDeleteShader(fsh);

    glGenVertexArrays(1, &g_vao);
    glGenBuffers(1, &g_vbo);
    glGenBuffers(1, &g_ibo);

    unsigned char* pixels = nullptr;
    int tw = 0, th = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &tw, &th);
    glGenTextures(1, &g_fontTex);
    glBindTexture(GL_TEXTURE_2D, g_fontTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    io.Fonts->SetTexID(static_cast<ImTextureID>(g_fontTex));
    g_inited = true;
}

void RenderDrawData(ImDrawData* drawData, int fbW, int fbH) {
    if (!drawData || drawData->TotalVtxCount <= 0) return;

    // Save state
    GLint lastProgram = 0, lastTex = 0, lastArrayBuf = 0, lastVAO = 0;
    GLint viewport[4] = {0, 0, 0, 0}, scissorBox[4] = {0, 0, 0, 0};
    GLint blendSrc = 0, blendDst = 0;
    GLboolean blendEn = glIsEnabled(GL_BLEND), depthEn = glIsEnabled(GL_DEPTH_TEST);
    GLboolean scissorEn = glIsEnabled(GL_SCISSOR_TEST), cullEn = glIsEnabled(GL_CULL_FACE);
    glGetIntegerv(GL_CURRENT_PROGRAM, &lastProgram);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &lastTex);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &lastArrayBuf);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &lastVAO);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
    glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrc);
    glGetIntegerv(GL_BLEND_DST_RGB, &blendDst);

    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_ibo);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(ImDrawVert),
                          reinterpret_cast<void*>(offsetof(ImDrawVert, pos)));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(ImDrawVert),
                          reinterpret_cast<void*>(offsetof(ImDrawVert, uv)));
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(ImDrawVert),
                          reinterpret_cast<void*>(offsetof(ImDrawVert, col)));

    glUseProgram(g_program);
    float mvp[16] = {
        2.0f / fbW, 0.f, 0.f, 0.f,
        0.f, -2.0f / fbH, 0.f, 0.f,
        0.f, 0.f, 1.f, 0.f,
        -1.f, 1.f, 0.f, 1.f,
    };
    glUniformMatrix4fv(glGetUniformLocation(g_program, "ProjMtx"), 1, GL_FALSE, mvp);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_SCISSOR_TEST);

    for (int n = 0; n < drawData->CmdListsCount; ++n) {
        const ImDrawList* cmdList = drawData->CmdLists[n];
        glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(cmdList->VtxBuffer.Size * sizeof(ImDrawVert)),
                     cmdList->VtxBuffer.Data, GL_STREAM_DRAW);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(cmdList->IdxBuffer.Size * sizeof(ImDrawIdx)),
                     cmdList->IdxBuffer.Data, GL_STREAM_DRAW);
        for (int i = 0; i < cmdList->CmdBuffer.Size; ++i) {
            const ImDrawCmd* cmd = &cmdList->CmdBuffer[i];
            if (cmd->UserCallback) continue;
            GLuint tex = static_cast<GLuint>(static_cast<uintptr_t>(cmd->TextureId));
            glBindTexture(GL_TEXTURE_2D, tex);
            glScissor(static_cast<GLint>(cmd->ClipRect.x),
                      static_cast<GLint>(fbH - cmd->ClipRect.w),
                      static_cast<GLint>(cmd->ClipRect.z - cmd->ClipRect.x),
                      static_cast<GLint>(cmd->ClipRect.w - cmd->ClipRect.y));
            glDrawElements(GL_TRIANGLES, cmd->ElemCount, GL_UNSIGNED_SHORT,
                                     reinterpret_cast<void*>(static_cast<uintptr_t>(cmd->IdxOffset * sizeof(ImDrawIdx))));
        }
    }

    // Restore state
    glUseProgram(lastProgram);
    glBindTexture(GL_TEXTURE_2D, lastTex);
    glBindBuffer(GL_ARRAY_BUFFER, lastArrayBuf);
    glBindVertexArray(lastVAO);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
    glBlendFunc(blendSrc, blendDst);
    if (blendEn) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (depthEn) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (scissorEn) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (cullEn) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
}

void ApplyStyle() {
    ImGuiStyle& st = ImGui::GetStyle();
    auto& v = Vars::PlayerData;
    ImVec4 acc(v.accentRGB[0], v.accentRGB[1], v.accentRGB[2], 1.0f);
    st.WindowRounding = 14.f;
    st.ChildRounding = 10.f;
    st.FrameRounding = 8.f;
    st.PopupRounding = 10.f;
    st.ScrollbarRounding = 8.f;
    st.GrabRounding = 6.f;
    st.WindowPadding = ImVec2(14, 14);
    st.FramePadding = ImVec2(10, 6);
    st.ItemSpacing = ImVec2(10, 8);
    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.043f, 0.055f, 0.086f, 0.94f);
    c[ImGuiCol_ChildBg] = ImVec4(0.062f, 0.078f, 0.118f, 0.90f);
    c[ImGuiCol_Border] = ImVec4(acc.x, acc.y, acc.z, 0.55f);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = ImVec4(0.10f, 0.13f, 0.20f, 1.0f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.14f, 0.18f, 0.27f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.18f, 0.23f, 0.34f, 1.0f);
    c[ImGuiCol_TitleBg] = ImVec4(0.05f, 0.07f, 0.11f, 1.0f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.07f, 0.10f, 0.16f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(acc.x, acc.y, acc.z, 0.35f);
    c[ImGuiCol_HeaderHovered] = ImVec4(acc.x, acc.y, acc.z, 0.55f);
    c[ImGuiCol_HeaderActive] = ImVec4(acc.x, acc.y, acc.z, 0.75f);
    c[ImGuiCol_Button] = ImVec4(0.11f, 0.15f, 0.23f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(acc.x * 0.7f, acc.y * 0.7f, acc.z * 0.7f, 1.0f);
    c[ImGuiCol_ButtonActive] = acc;
    c[ImGuiCol_CheckMark] = acc;
    c[ImGuiCol_SliderGrab] = acc;
    c[ImGuiCol_SliderGrabActive] = ImVec4(acc.x, acc.y, acc.z, 0.85f);
    c[ImGuiCol_Separator] = ImVec4(acc.x, acc.y, acc.z, 0.35f);
    c[ImGuiCol_Text] = ImVec4(0.92f, 0.94f, 0.98f, 1.0f);
    c[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.60f, 0.70f, 1.0f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.25f, 0.30f, 0.40f, 0.8f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(acc.x, acc.y, acc.z, 0.8f);
}

void DrawMenu(int fbW, int fbH) {
    auto& v = Vars::PlayerData;
    ApplyStyle();
    float s = ImGui::GetIO().FontGlobalScale;
    if (s < 0.5f) s = 1.f;
    ImGui::SetNextWindowSize(ImVec2(700.f * s, 470.f * s), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(fbW * 0.5f, fbH * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    bool open = true;
    if (!ImGui::Begin("Strike Ops Ultimate##main", &open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        if (!open) g_menuOpen.store(false, std::memory_order_release);
        return;
    }
    if (!open) {
        g_menuOpen.store(false, std::memory_order_release);
        ImGui::End();
        return;
    }

    static int tab = 0;
    const char* tabs[] = {"ESP", "Aimbot", "Player", "Weapon", "World", "Loot", "Settings"};
    ImGui::BeginChild("##sidebar", ImVec2(128.f * s, 0), true);
    for (int i = 0; i < 7; ++i) {
        bool active = (tab == i);
        ImVec4 acc(v.accentRGB[0], v.accentRGB[1], v.accentRGB[2], 1.0f);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(acc.x * 0.55f, acc.y * 0.55f, acc.z * 0.55f, 1.0f));
        if (ImGui::Button(tabs[i], ImVec2(-1.f, 34.f * s))) tab = i;
        if (active) ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    ImGui::TextDisabled("v2 Ultimate");
    ImGui::TextDisabled("%.0f FPS", ImGui::GetIO().Framerate);
    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("##content", ImVec2(0, 0), true);
    if (tab == 0) {
        ImGui::SeparatorText("Enemy ESP");
        ImGui::Checkbox("ESP Box", &v.espBox);
        ImGui::Checkbox("Corner Box Style", &v.boxCorner);
        ImGui::Checkbox("ESP Line (snapline)", &v.espLine);
        const char* fromItems[] = {"Bottom of screen", "Top of screen", "Crosshair"};
        ImGui::Combo("Line from", &v.lineFrom, fromItems, 3);
        ImGui::Checkbox("Skeleton", &v.espSkeleton);
        ImGui::Checkbox("Health Bar", &v.espHealth);
        ImGui::Checkbox("Name", &v.espName);
        ImGui::Checkbox("Distance", &v.espDistance);
        ImGui::Checkbox("Offscreen Arrows", &v.espArrows);
        ImGui::SliderFloat("Line Thickness", &v.lineThick, 1.0f, 8.0f);
        ImGui::SliderFloat("Box Thickness", &v.boxThick, 1.0f, 8.0f);
        ImGui::SliderFloat("Max Distance (m)", &v.espMaxDist, 30.0f, 600.0f);
        ImGui::ColorEdit3("ESP Color", v.espRGB);
    } else if (tab == 1) {
        ImGui::SeparatorText("Aimbot");
        ImGui::Checkbox("Aimbot", &v.aimOn);
        ImGui::SliderFloat("FOV Radius (px)", &v.aimFov, 40.0f, 700.0f);
        ImGui::SliderFloat("Smooth (100 = snap)", &v.aimSmooth, 1.0f, 100.0f);
        const char* bones[] = {"Head", "Chest", "Feet"};
        ImGui::Combo("Target Bone", &v.aimBone, bones, 3);
        ImGui::Checkbox("Invert Y", &v.aimInvertY);
        ImGui::TextWrapped("Locks the closest enemy near the crosshair onto the selected bone.");
    } else if (tab == 2) {
        ImGui::SeparatorText("Player");
        ImGui::Checkbox("God Mode", &v.godMode);
        ImGui::Checkbox("Health Lock", &v.healLock);
        ImGui::SliderInt("Max Health (0 = off)", &v.maxHealth, 0, 5000);
        ImGui::Checkbox("Fast Regen", &v.regenBoost);
        ImGui::Checkbox("No Hunger / Thirst", &v.noHunger);
        ImGui::Checkbox("Bullet Time", &v.bulletTimeOn);
        ImGui::Checkbox("Speed Hack", &v.speedOn);
        ImGui::SliderFloat("Speed Multiplier", &v.speedMul, 0.2f, 5.0f);
        ImGui::Checkbox("Jump Hack", &v.jumpOn);
        ImGui::SliderFloat("Jump Multiplier", &v.jumpMul, 0.2f, 5.0f);
        ImGui::Checkbox("Infinite Stamina", &v.infStamina);
        ImGui::Checkbox("FOV Hack", &v.fovOn);
        ImGui::SliderFloat("FOV", &v.fovVal, 50.0f, 150.0f);
        ImGui::Checkbox("Third Person", &v.thirdPerson);
        if (ImGui::Button("Heal Now", ImVec2(-1.f, 0))) v.healPulse = true;
    } else if (tab == 3) {
        ImGui::SeparatorText("Weapon");
        ImGui::Checkbox("Damage Multiplier", &v.dmgMulOn);
        ImGui::SliderFloat("Damage Multiplier", &v.dmgMul, 1.0f, 20.0f);
        ImGui::Checkbox("Rapid Fire", &v.rapidFireOn);
        ImGui::SliderFloat("Fire Rate Divisor", &v.rapidDiv, 1.0f, 10.0f);
        ImGui::Checkbox("No Recoil / Sway", &v.noRecoil);
        ImGui::Checkbox("Unlimited Ammo", &v.unlimAmmo);
        ImGui::Checkbox("No Reload", &v.noReload);
    } else if (tab == 4) {
        ImGui::SeparatorText("World / Enemies");
        ImGui::Checkbox("Time Scale", &v.timeScaleOn);
        ImGui::SliderFloat("Time Scale", &v.timeScale, 0.1f, 3.0f);
        ImGui::Checkbox("Enemy Damage Control", &v.enemyDmgOn);
        ImGui::SliderFloat("Enemy Damage Multiplier", &v.enemyDmgMul, 0.0f, 3.0f);
        ImGui::Checkbox("Enemy Speed Control", &v.enemySpeedOn);
        ImGui::SliderFloat("Enemy Speed Multiplier", &v.enemySpeedMul, 0.0f, 2.0f);
        ImGui::Checkbox("Freeze Enemies", &v.freezeEnemies);
        ImGui::Checkbox("One Hit Kill", &v.oneHit);
        if (ImGui::Button("Kill All Enemies", ImVec2(-1.f, 0))) v.killAllPulse = true;
    } else if (tab == 5) {
        ImGui::SeparatorText("Loot ESP");
        ImGui::Checkbox("Loot ESP", &v.lootEsp);
        ImGui::SliderFloat("Loot Distance (m)", &v.lootMaxDist, 10.0f, 300.0f);
        ImGui::TextColored(ImVec4(80.f / 255.f, 1.f, 120.f / 255.f, 1.f), "Health pickup");
        ImGui::TextColored(ImVec4(1.f, 190.f / 255.f, 60.f / 255.f, 1.f), "Ammo pickup");
        ImGui::TextColored(ImVec4(120.f / 255.f, 180.f / 255.f, 1.f, 1.f), "Weapon / Weapon Spawn");
        ImGui::TextColored(ImVec4(1.f, 90.f / 255.f, 60.f / 255.f, 1.f), "Explosive barrel");
        ImGui::TextColored(ImVec4(1.f, 120.f / 255.f, 230.f / 255.f, 1.f), "Candy / Food / Drink / Airdrop");
    } else {
        ImGui::SeparatorText("Settings");
        ImGui::ColorEdit3("Menu Accent", v.accentRGB);
        ImGui::Checkbox("Debug Info Overlay", &v.debugInfo);
        ImGui::Text("Enemies cached: %d", Ent::CountEnemies());
        ImGui::Text("Bots cached: %d", Ent::CountAI());
        ImGui::Text("Loot cached: %d", Ent::CountLoot());
        ImGui::Text("Resolve flags: 0x%X", Ent::DebugFlags());
        ImGui::Text("Camera: %s", Ent::MainCameraPtr() ? "OK" : "null");
        ImGui::Text("Player: %s", Ent::Player() ? "OK" : "null");
        if (ImGui::Button("Reset All Features", ImVec2(-1.f, 0))) Vars::PlayerData.Reset();
        if (ImGui::Button("Close Menu (tap gear pill top-left)", ImVec2(-1.f, 0)))
            g_menuOpen.store(false, std::memory_order_release);
        ImGui::TextWrapped("Reopen: tap the floating gear pill at the top-left of the screen.");
    }
    ImGui::EndChild();
    ImGui::End();
}

uint64_t g_lastTouchSeq = 0;

void FeedTouch(int fbW, int fbH) {
    float x, y, vw, vh; int action; uint64_t seq;
    {
        std::lock_guard<std::mutex> lk(g_touch.m);
        x = g_touch.x; y = g_touch.y;
        vw = g_touch.vw; vh = g_touch.vh;
        action = g_touch.action;
        seq = g_touch.seq;
    }
    if (seq == g_lastTouchSeq || vw <= 0.f || vh <= 0.f) return;
    g_lastTouchSeq = seq;
    ImGuiIO& io = ImGui::GetIO();
    float mx = x * static_cast<float>(fbW) / vw;
    float my = y * static_cast<float>(fbH) / vh;
    io.AddMousePosEvent(mx, my);
    if (action == 0) io.AddMouseButtonEvent(0, true);
    else if (action == 2) io.AddMouseButtonEvent(0, false);
}

void RenderFrame(int fbW, int fbH) {
    ImGuiIO& io = ImGui::GetIO();
    if (!g_inited) InitRenderer(io, fbW);
    else if (fbW != static_cast<int>(io.DisplaySize.x)) {
        float scale = fbW / 1280.0f;
        if (scale < 0.85f) scale = 0.85f;
        if (scale > 1.8f) scale = 1.8f;
        io.FontGlobalScale = scale;
    }
    io.DisplaySize = ImVec2(static_cast<float>(fbW), static_cast<float>(fbH));
    io.DisplayFramebufferScale = ImVec2(1.f, 1.f);
    FeedTouch(fbW, fbH);

    ImGui::NewFrame();

    if (g_UnityReady.load(std::memory_order_acquire)) {
        Ent::InitResolve();
        Ent::RefreshCache();
        Ent::BuildSnapshot(fbW, fbH);
        Features_Apply(fbW, fbH);
        Visuals::DrawEsp(ImGui::GetBackgroundDrawList(), fbW, fbH);
        if (Vars::PlayerData.debugInfo) {
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            char buf[256];
            std::snprintf(buf, sizeof(buf),
                          "StrikeOps src=0x%X cam=%s player=%s enemies=%d bots=%d loot=%d drawn=%d",
                          Ent::DebugFlags(),
                          Ent::MainCameraPtr() ? "OK" : "null",
                          Ent::Player() ? "OK" : "null",
                          Ent::CountEnemies(), Ent::CountAI(), Ent::CountLoot(),
                          static_cast<int>(Ent::List().size()));
            dl->AddText(ImVec2(16.f, 16.f), IM_COL32(255, 255, 0, 255), buf);
        }
    }

    if (g_menuOpen.load(std::memory_order_acquire)) DrawMenu(fbW, fbH);

    ImGui::Render();
    RenderDrawData(ImGui::GetDrawData(), fbW, fbH);
}

using PFN_eglSwapBuffers = EGLBoolean (*)(EGLDisplay, EGLSurface);
PFN_eglSwapBuffers g_origSwap = nullptr;

EGLBoolean HookSwap(EGLDisplay dpy, EGLSurface surf) {
    static std::atomic<int> s_swapCount{0};
    int sc = s_swapCount.fetch_add(1, std::memory_order_relaxed);
    if (sc < 3 || (sc % 600) == 0) {
        SPLOGI("[swap] frame=%d dpy=%p surf=%p ready=%d", sc, (void*)dpy, (void*)surf, g_UnityReady.load() ? 1 : 0);
    }
    EGLint w = 0, h = 0;
    if (dpy != EGL_NO_DISPLAY && surf != EGL_NO_SURFACE) {
        eglQuerySurface(dpy, surf, EGL_WIDTH, &w);
        eglQuerySurface(dpy, surf, EGL_HEIGHT, &h);
    }
    if (w > 0 && h > 0) {
        RenderFrame(w, h);
    }
    return g_origSwap ? g_origSwap(dpy, surf) : EGL_FALSE;
}

} // namespace

namespace ImGuiOverlay {

bool Install() {
    if (g_hookInstalled.load(std::memory_order_acquire)) return true;
    // Make sure libEGL is loaded, then resolve the symbol from it.
    void* egl = dlopen("libEGL.so", RTLD_NOW);
    void* sym = egl ? dlsym(egl, "eglSwapBuffers") : nullptr;
    if (!sym) sym = dlsym(RTLD_DEFAULT, "eglSwapBuffers");
    SPLOGI("[overlay] Install() eglSwapBuffers=%p", sym);
    if (!sym) {
        LOGE(OBFUSCATE("eglSwapBuffers not found"));
        return false;
    }
    if (!g_hookInstalled.exchange(true, std::memory_order_acq_rel)) {
        int rc = DobbyHook(sym, reinterpret_cast<void*>(HookSwap),
                           reinterpret_cast<void**>(&g_origSwap));
        SPLOGI("[overlay] DobbyHook rc=%d orig=%p", rc, (void*)g_origSwap);
        if (rc != 0 || !g_origSwap) {
            LOGE(OBFUSCATE("eglSwapBuffers hook failed rc=%d"), rc);
            g_hookInstalled.store(false, std::memory_order_release);
            return false;
        }
        LOGI(OBFUSCATE("ImGui eglSwapBuffers hook installed"));
    }
    return true;
}

bool IsInstalled() { return g_hookInstalled.load(std::memory_order_acquire); }

bool IsMenuOpen() { return g_menuOpen.load(std::memory_order_acquire); }
void SetMenuOpen(bool open) { g_menuOpen.store(open, std::memory_order_release); }
void ToggleMenu() { g_menuOpen.store(!g_menuOpen.load(std::memory_order_acquire), std::memory_order_release); }

// FindClass() resolves through the calling thread's class loader. On
// hack_thread (AttachCurrentThread) there is no app class loader, so
// FindClass fails and leaves a pending ClassNotFoundException that
// then throws in that thread -> FATAL EXCEPTION [Thread-23] crash.
// Fall back to the Application's class loader via Class.forName, and
// always clear any pending exception before returning.
namespace {

std::atomic<bool> g_touchBridgeRegistered{false};

jclass FindTouchBridgeClass(JNIEnv* env) {
    // Fast path: works in JNI_OnLoad (loadLibrary caller's loader).
    jclass clazz = env->FindClass(OBFUSCATE("com/android/support/TouchBridge"));
    if (clazz) return clazz;
    env->ExceptionClear();

    // Fallback for attached native threads: Application class loader.
    auto bail = [&]() -> jclass {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return nullptr;
    };

    jclass activityThread = env->FindClass(OBFUSCATE("android/app/ActivityThread"));
    if (!activityThread) return bail();
    jmethodID currentApp = env->GetStaticMethodID(
        activityThread, OBFUSCATE("currentApplication"), OBFUSCATE("()Landroid/app/Application;"));
    if (!currentApp) return bail();
    jobject app = env->CallStaticObjectMethod(activityThread, currentApp);
    if (!app || env->ExceptionCheck()) return bail();

    jclass appClass = env->GetObjectClass(app);
    if (!appClass) return bail();
    jmethodID getLoader = env->GetMethodID(
        appClass, OBFUSCATE("getClassLoader"), OBFUSCATE("()Ljava/lang/ClassLoader;"));
    if (!getLoader) return bail();
    jobject loader = env->CallObjectMethod(app, getLoader);
    if (!loader || env->ExceptionCheck()) return bail();

    jclass classClass = env->FindClass(OBFUSCATE("java/lang/Class"));
    if (!classClass) return bail();
    jmethodID forName = env->GetStaticMethodID(
        classClass, OBFUSCATE("forName"),
        OBFUSCATE("(Ljava/lang/String;ZLjava/lang/ClassLoader;)Ljava/lang/Class;"));
    if (!forName) return bail();
    jstring name = env->NewStringUTF(OBFUSCATE("com.android.support.TouchBridge"));
    if (!name) return bail();
    // initialize=false: TouchBridge <clinit> calls System.loadLibrary,
    // which must not re-enter while we are inside JNI_OnLoad.
    jobject cls = env->CallStaticObjectMethod(classClass, forName, name, JNI_FALSE, loader);
    if (!cls || env->ExceptionCheck()) return bail();
    return reinterpret_cast<jclass>(cls);
}

} // namespace

int RegisterTouchBridge(JNIEnv* env) {
    if (g_touchBridgeRegistered.load(std::memory_order_acquire)) return JNI_OK;
    jclass clazz = FindTouchBridgeClass(env);
    if (!clazz) {
        LOGE(OBFUSCATE("TouchBridge class not found"));
        return JNI_ERR;
    }
    static const JNINativeMethod methods[] = {
        {OBFUSCATE("nativeTouch"), OBFUSCATE("(IFFFF)V"), reinterpret_cast<void*>(NativeTouch)},
        {OBFUSCATE("toggleMenu"), OBFUSCATE("()V"), reinterpret_cast<void*>(NativeToggle)},
        {OBFUSCATE("isMenuOpen"), OBFUSCATE("()Z"), reinterpret_cast<void*>(NativeIsOpen)},
    };
    if (env->RegisterNatives(clazz, methods, sizeof(methods) / sizeof(methods[0])) != 0) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        LOGE(OBFUSCATE("Failed to register TouchBridge natives"));
        return JNI_ERR;
    }
    g_touchBridgeRegistered.store(true, std::memory_order_release);
    LOGI(OBFUSCATE("TouchBridge registered"));
    return JNI_OK;
}

} // namespace ImGuiOverlay
