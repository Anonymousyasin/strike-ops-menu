//
// Strike Ops Ultimate - ImGui ESP (box / line / skeleton / health / name / distance / arrows / loot)
// Pure 2D drawing from the precomputed Snapshot: zero engine calls on the
// render thread.
//

#include "Visuals.hpp"
#include "Entities.hpp"
#include "Vars.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "../ImGui/imgui_internal.h"

namespace {

using Unity = UnityResolve::UnityType;

ImU32 EspColor() {
    auto& v = Vars::PlayerData;
    const float* c = v.espRGB;
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], 1.0f));
}

ImU32 LootColor(const std::string& label) {
    if (label == "Health") return IM_COL32(80, 255, 120, 255);
    if (label == "Ammo") return IM_COL32(255, 190, 60, 255);
    if (label == "Weapon" || label == "Weapon Spawn") return IM_COL32(120, 180, 255, 255);
    if (label == "Barrel") return IM_COL32(255, 90, 60, 255);
    if (label == "Candy") return IM_COL32(255, 120, 230, 255);
    if (label == "Food") return IM_COL32(255, 220, 120, 255);
    if (label == "Drink") return IM_COL32(90, 220, 255, 255);
    if (label == "Airdrop") return IM_COL32(255, 255, 90, 255);
    return IM_COL32(200, 200, 200, 255);
}

void DrawCornerBox(ImDrawList* dl, const ImRect& r, ImU32 col, float thick) {
    float len = std::min(r.GetWidth(), r.GetHeight()) * 0.28f;
    if (len < 4.f) len = 4.f;
    ImVec2 tl = r.Min, tr(r.Max.x, r.Min.y), br = r.Max, bl(r.Min.x, r.Max.y);
    dl->AddLine(tl, ImVec2(tl.x + len, tl.y), col, thick);
    dl->AddLine(tl, ImVec2(tl.x, tl.y + len), col, thick);
    dl->AddLine(tr, ImVec2(tr.x - len, tr.y), col, thick);
    dl->AddLine(tr, ImVec2(tr.x, tr.y + len), col, thick);
    dl->AddLine(br, ImVec2(br.x - len, br.y), col, thick);
    dl->AddLine(br, ImVec2(br.x, br.y - len), col, thick);
    dl->AddLine(bl, ImVec2(bl.x + len, bl.y), col, thick);
    dl->AddLine(bl, ImVec2(bl.x, bl.y - len), col, thick);
}

void DrawArrow(ImDrawList* dl, const ImVec2& center, const ImVec2& dir, float sw, float sh, ImU32 col) {
    float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
    if (len < 0.001f) return;
    ImVec2 d(dir.x / len, dir.y / len);
    float margin = 42.f;
    float t = 1e9f;
    if (d.x > 0.001f) t = std::min(t, (sw - margin - center.x) / d.x);
    if (d.x < -0.001f) t = std::min(t, (margin - center.x) / d.x);
    if (d.y > 0.001f) t = std::min(t, (sh - margin - center.y) / d.y);
    if (d.y < -0.001f) t = std::min(t, (margin - center.y) / d.y);
    if (t <= 0.f || t > 1e8f) t = 100.f;
    ImVec2 p(center.x + d.x * t, center.y + d.y * t);
    ImVec2 perp(-d.y, d.x);
    ImVec2 tip(p.x + d.x * 14.f, p.y + d.y * 14.f);
    ImVec2 l(p.x - d.x * 10.f + perp.x * 9.f, p.y - d.y * 10.f + perp.y * 9.f);
    ImVec2 r(p.x - d.x * 10.f - perp.x * 9.f, p.y - d.y * 10.f - perp.y * 9.f);
    dl->AddTriangleFilled(tip, l, r, col);
}

void DrawHealthBar(ImDrawList* dl, const ImRect& box, float hp, float maxHp) {
    if (maxHp <= 0.f) return;
    float pct = std::max(0.f, std::min(1.f, hp / maxHp));
    float x = box.Min.x - 7.f;
    float y0 = box.Min.y, y1 = box.Max.y;
    dl->AddRectFilled(ImVec2(x - 1.f, y0 - 1.f), ImVec2(x + 3.f, y1 + 1.f), IM_COL32(0, 0, 0, 200));
    float hh = (y1 - y0) * pct;
    ImU32 col = pct > 0.55f ? IM_COL32(60, 255, 90, 255)
              : pct > 0.28f ? IM_COL32(255, 220, 60, 255)
                            : IM_COL32(255, 70, 60, 255);
    dl->AddRectFilled(ImVec2(x, y1 - hh), ImVec2(x + 2.f, y1), col);
}

void DrawTextCentered(ImDrawList* dl, const ImVec2& pos, const std::string& txt, ImU32 col) {
    ImVec2 sz = ImGui::CalcTextSize(txt.c_str());
    ImVec2 p(pos.x - sz.x * 0.5f, pos.y);
    dl->AddText(ImVec2(p.x + 1, p.y + 1), IM_COL32(0, 0, 0, 220), txt.c_str());
    dl->AddText(p, col, txt.c_str());
}

const int kSkeleton[][2] = {
    {10, 9}, {9, 0}, {0, 1}, {1, 2}, {0, 3}, {3, 4},
    {9, 5}, {5, 6}, {9, 7}, {7, 8},
};

} // namespace

void Visuals::DrawEsp(ImDrawList* dl, int screenW, int screenH) {
    if (!dl || screenW <= 0 || screenH <= 0) return;
    auto& v = Vars::PlayerData;
    if (!v.espBox && !v.espLine && !v.espSkeleton && !v.espArrows && !v.lootEsp) return;

    const ImU32 col = EspColor();
    const float fw = static_cast<float>(screenW);
    const float fh = static_cast<float>(screenH);
    ImVec2 center(fw * 0.5f, fh * 0.5f);
    ImVec2 lineFrom(0.f, fh);
    if (v.lineFrom == 1) lineFrom = ImVec2(fw * 0.5f, 0.f);
    else if (v.lineFrom == 2) lineFrom = center;

    const auto& list = Ent::List();
    for (const auto& e : list) {
        if (e.kind == 2) {
            if (!v.lootEsp || e.dist > v.lootMaxDist || !e.feetOn) continue;
            ImU32 lc = LootColor(e.label);
            ImVec2 sp(e.feetX, e.feetY);
            ImVec2 tp = e.headOn ? ImVec2(e.headX, e.headY) : ImVec2(sp.x, sp.y - 14.f);
            dl->AddCircleFilled(sp, 3.5f, lc);
            dl->AddLine(tp, sp, lc, 1.5f);
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%s [%.0fm]", e.label.c_str(), e.dist);
            DrawTextCentered(dl, ImVec2(sp.x, sp.y - 20.f), buf, lc);
            continue;
        }

        if (!e.feetOn) {
            if (v.espArrows && e.rawOk) {
                ImVec2 dir(e.rawX - center.x, e.rawY - center.y);
                if (e.rawZ <= 0.05f) dir = ImVec2(center.x - e.rawX, e.rawY - center.y);
                DrawArrow(dl, center, dir, fw, fh, col);
            }
            continue;
        }
        if (e.dist > v.espMaxDist && v.espMaxDist > 0.f) continue;

        ImVec2 feet(e.feetX, e.feetY);
        ImVec2 head = e.headOn ? ImVec2(e.headX, e.headY) : ImVec2(feet.x, feet.y - 40.f);
        float top = std::min(head.y, feet.y);
        float bottom = std::max(head.y, feet.y);
        float boxH = bottom - top;
        if (boxH < 6.f) boxH = 6.f;
        float boxW = boxH * 0.55f;
        float left = feet.x - boxW * 0.5f;
        top = bottom - boxH;
        ImRect box(left, top, left + boxW, bottom);
        bool visible = !(box.Max.x < 0.f || box.Min.x > fw || box.Max.y < 0.f || box.Min.y > fh);

        if (v.espLine) {
            dl->AddLine(lineFrom, feet, col, v.lineThick);
        }
        if (!visible) continue;

        if (v.espBox) {
            if (v.boxCorner) DrawCornerBox(dl, box, col, v.boxThick);
            else dl->AddRect(box.Min, box.Max, col, 0.f, 0, v.boxThick);
        }
        if (v.espHealth) DrawHealthBar(dl, box, e.hp, e.maxHp);
        if (v.espSkeleton && e.kind == 0 && e.hasBones) {
            ImVec2 pts[11];
            bool ok[11] = {};
            for (int b = 0; b <= 10; ++b) {
                if (e.boneOk[b]) { pts[b] = ImVec2(e.boneX[b], e.boneY[b]); ok[b] = true; }
            }
            for (auto& pair : kSkeleton) {
                if (ok[pair[0]] && ok[pair[1]])
                    dl->AddLine(pts[pair[0]], pts[pair[1]], col, 1.5f);
            }
        }
        if (v.espName && !e.label.empty()) {
            DrawTextCentered(dl, ImVec2(feet.x, top - 34.f), e.label, IM_COL32(255, 255, 255, 255));
        }
        if (v.espDistance) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "[%.0fm]", e.dist);
            DrawTextCentered(dl, ImVec2(feet.x, bottom + 4.f), buf, col);
        }
    }
}
