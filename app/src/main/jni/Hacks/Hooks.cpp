//
// Strike Ops ESP (simple template build) - no EGL hook, no method hooks.
// ESP renders on the Java Canvas (DrawView) on the game UI thread.
//

#include "Hooks.hpp"
#include "Includes/Logger.h"


void Hooks::InitHooks() {
    SPLOGI("[hooks] InitHooks: no-op (Canvas ESP path)");
}
