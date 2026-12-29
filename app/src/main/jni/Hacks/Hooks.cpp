//
// Strike Ops Ultimate - installs the ImGui eglSwapBuffers overlay hook.
// ESP/features read live state by name; no game-method hooks required.
//

#include "Hooks.hpp"
#include "ImGuiOverlay.hpp"


void Hooks::InitHooks() {
    ImGuiOverlay::Install();
}
