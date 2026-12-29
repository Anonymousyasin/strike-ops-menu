//
// Strike Ops Ultimate - ImGui (GLES3) overlay via eglSwapBuffers hook
//

#pragma once

#include <jni.h>

namespace ImGuiOverlay {
    void Install();
    bool IsMenuOpen();
    void SetMenuOpen(bool open);
    void ToggleMenu();
    int RegisterTouchBridge(JNIEnv* env);
}
