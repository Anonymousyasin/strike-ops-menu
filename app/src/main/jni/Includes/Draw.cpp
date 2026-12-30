//
// Created by github.com/seedhollow on 17/10/25.
// Patched: cache jclass/jmethodID lookups. The template looked them up on
// EVERY call (60fps x every ESP line) - a major source of in-game lag.
// All calls happen on the single DrawView/UI thread, so plain statics are safe.
//

#include "Draw.hpp"

namespace {
jmethodID g_midDrawLine = nullptr;
jmethodID g_midDrawText = nullptr;
jmethodID g_midDrawCircle = nullptr;
jmethodID g_midDrawFilledCircle = nullptr;
jmethodID g_midGetWidth = nullptr;
jmethodID g_midGetHeight = nullptr;
jclass g_canvasClass = nullptr;
jclass g_viewClass = nullptr;

void ClearExc(JNIEnv* env) {
    if (env && env->ExceptionCheck()) env->ExceptionClear();
}
} // namespace

Draw::Draw() {
    _env = nullptr;
    _cvsView = nullptr;
    _cvs = nullptr;
}

Draw::Draw(JNIEnv* env, jobject cvsView, jobject cvs) {
    this->_env = env;
    this->_cvsView = cvsView;
    this->_cvs = cvs;
    if (env && cvsView && !g_viewClass) {
        g_viewClass = static_cast<jclass>(env->NewGlobalRef(env->GetObjectClass(cvsView)));
        ClearExc(env);
    }
    if (env && cvs && !g_canvasClass) {
        g_canvasClass = static_cast<jclass>(env->NewGlobalRef(env->GetObjectClass(cvs)));
        ClearExc(env);
    }
}

bool Draw::isValid() const {
    return (_env != nullptr && _cvsView != nullptr && _cvs != nullptr);
}

int Draw::getWidth() const {
    if (!isValid() || !g_canvasClass) return 0;
    if (!g_midGetWidth) {
        g_midGetWidth = _env->GetMethodID(g_canvasClass, "getWidth", "()I");
        ClearExc(_env);
        if (!g_midGetWidth) return 0;
    }
    int r = _env->CallIntMethod(_cvs, g_midGetWidth);
    ClearExc(_env);
    return r;
}

int Draw::getHeight() const {
    if (!isValid() || !g_canvasClass) return 0;
    if (!g_midGetHeight) {
        g_midGetHeight = _env->GetMethodID(g_canvasClass, "getHeight", "()I");
        ClearExc(_env);
        if (!g_midGetHeight) return 0;
    }
    int r = _env->CallIntMethod(_cvs, g_midGetHeight);
    ClearExc(_env);
    return r;
}

void Draw::DrawLine(Unity::Color color, float thickness,
                    Unity::Vector2 start, Unity::Vector2 end) {
    if (!isValid() || !g_viewClass) return;
    if (!g_midDrawLine) {
        g_midDrawLine = _env->GetMethodID(g_viewClass, "DrawLine",
                                          "(Landroid/graphics/Canvas;IIIIFFFFF)V");
        ClearExc(_env);
        if (!g_midDrawLine) return;
    }
    _env->CallVoidMethod(_cvsView, g_midDrawLine, _cvs,
                         (int)color.a, (int)color.r, (int)color.g, (int)color.b,
                         thickness, start.x, start.y, end.x, end.y);
    ClearExc(_env);
}

void Draw::DrawText(Unity::Color color, const char* txt,
                    Unity::Vector2 pos, float size) {
    if (!isValid() || !g_viewClass) return;
    if (!g_midDrawText) {
        g_midDrawText = _env->GetMethodID(g_viewClass, "DrawText",
                                          "(Landroid/graphics/Canvas;IIIILjava/lang/String;FFF)V");
        ClearExc(_env);
        if (!g_midDrawText) return;
    }
    _env->CallVoidMethod(_cvsView, g_midDrawText, _cvs,
                         (int)color.a, (int)color.r, (int)color.g, (int)color.b,
                         _env->NewStringUTF(txt), pos.x, pos.y, size);
    ClearExc(_env);
}

void Draw::DrawCircle(Unity::Color color, float stroke,
                      Unity::Vector2 pos, float radius) {
    if (!isValid() || !g_viewClass) return;
    if (!g_midDrawCircle) {
        g_midDrawCircle = _env->GetMethodID(g_viewClass, "DrawCircle",
                                            "(Landroid/graphics/Canvas;IIIIFFFF)V");
        ClearExc(_env);
        if (!g_midDrawCircle) return;
    }
    _env->CallVoidMethod(_cvsView, g_midDrawCircle, _cvs,
                         (int)color.a, (int)color.r, (int)color.g, (int)color.b,
                         stroke, pos.x, pos.y, radius);
    ClearExc(_env);
}

void Draw::DrawFilledCircle(Unity::Color color,
                            Unity::Vector2 pos, float radius) {
    if (!isValid() || !g_viewClass) return;
    if (!g_midDrawFilledCircle) {
        g_midDrawFilledCircle = _env->GetMethodID(g_viewClass, "DrawFilledCircle",
                                                  "(Landroid/graphics/Canvas;IIIIFFF)V");
        ClearExc(_env);
        if (!g_midDrawFilledCircle) return;
    }
    _env->CallVoidMethod(_cvsView, g_midDrawFilledCircle, _cvs,
                         (int)color.a, (int)color.r, (int)color.g, (int)color.b,
                         pos.x, pos.y, radius);
    ClearExc(_env);
}

void Draw::DrawBox(Unity::Color color, float stroke, Unity::Rect rect) {
    Unity::Vector2 v1(rect.fX, rect.fY);
    Unity::Vector2 v2(rect.fX + rect.fWidth, rect.fY);
    Unity::Vector2 v3(rect.fX + rect.fWidth, rect.fY + rect.fHeight);
    Unity::Vector2 v4(rect.fX, rect.fY + rect.fHeight);

    DrawLine(color, stroke, v1, v2);
    DrawLine(color, stroke, v2, v3);
    DrawLine(color, stroke, v3, v4);
    DrawLine(color, stroke, v4, v1);
}

void Draw::DrawHorizontalHealthBar(Unity::Vector2 screenPos,
                                   float width, float maxHealth, float currentHealth) {
    screenPos -= Unity::Vector2(0.0f, 8.0f);
    DrawBox(Unity::Color(0, 0, 0, 255), 3,
            Unity::Rect(screenPos.x, screenPos.y, width + 2, 5.0f));
    screenPos += Unity::Vector2(1.0f, 1.0f);

    Unity::Color clr = Unity::Color(0, 255, 0, 255);
    float hpWidth = (currentHealth * width) / maxHealth;

    if (currentHealth <= (maxHealth * 0.6))
        clr = Unity::Color(255, 255, 0, 255);
    if (currentHealth < (maxHealth * 0.3))
        clr = Unity::Color(255, 0, 0, 255);

    DrawBox(clr, 3, Unity::Rect(screenPos.x, screenPos.y, hpWidth, 3.0f));
}

void Draw::DrawCrosshair(Unity::Color clr,
                         Unity::Vector2 center, int size) {
    float x = center.x - (size / 2.0f);
    float y = center.y - (size / 2.0f);
    DrawLine(clr, 3,
             Unity::Vector2(x, center.y),
             Unity::Vector2(x + size, center.y));
    DrawLine(clr, 3,
             Unity::Vector2(center.x, y),
             Unity::Vector2(center.x, y + size));
}
