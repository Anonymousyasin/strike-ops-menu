//
// Strike Ops Ultimate - ImGui (GLES3) overlay via eglSwapBuffers hook
//

#pragma once

#include <jni.h>

namespace ImGuiOverlay {
    bool Install();       // true once the eglSwapBuffers hook is in
    bool IsInstalled();
    bool IsMenuOpen();
    void SetMenuOpen(bool open);
    void ToggleMenu();
    int RegisterTouchBridge(JNIEnv* env);
}
