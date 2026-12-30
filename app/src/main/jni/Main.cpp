#include <list>
#include <vector>
#include <cstring>
#include <pthread.h>
#include <thread>
#include <jni.h>
#include <unistd.h>
#include <fstream>
#include <iostream>
#include <dlfcn.h>
#include <atomic>
#include <numbers>

#include "Includes/Logger.h"
#include "Includes/obfuscate.h"
#include "dobby/dobby.h"
#include "Menu/FeatureModule.hpp"
#include "UnityResolve/UnityResolve.hpp"
#include "Includes/Utils.hpp"
#include "Includes/RemapTools.h"
#include "KittyMemory/MemoryPatch.h"
#include "Includes/ObscuredTypes.hpp"
#include "Includes/ESPManager.h"
#include "Menu/JNILoader.hpp"
#include "Menu/Setup.hpp"
#include "Hacks/Hooks.hpp"
#include "Hacks/ImGuiOverlay.hpp"

#define IL2CPP_MODULE OBFUSCATE("libil2cpp.so")

std::atomic<bool> g_UnityReady{false};
JavaVM* g_vm = nullptr;

void *hack_thread(void *) {
    SPLOGI("[hack] thread started pid=%d tid=%d", getpid(), gettid());
    LOGI(OBFUSCATE("pthread created"));

    espManager = new ESPManager();

    // Install the ImGui eglSwapBuffers hook FIRST, before waiting for
    // IL2CPP. The menu must be visible even while Unity is still loading
    // (RenderFrame gates ESP/features on g_UnityReady, not the menu).
    // Previously the hook only installed after Unity became ready, so if
    // IL2CPP never finished resolving the menu never appeared at all.
    for (int i = 0; i < 120 && !ImGuiOverlay::Install(); ++i) {
        if (i == 0 || (i % 10) == 0) SPLOGI("[overlay] waiting for eglSwapBuffers (%ds)", i);
        sleep(1);
    }
    SPLOGI("[overlay] hook installed=%d", ImGuiOverlay::IsInstalled() ? 1 : 0);

    // Check if target lib is loaded
    int waited = 0;
    while (!KittyMemory::getLibraryMap(IL2CPP_MODULE).isValid()) {
        sleep(1);
        waited++;
        if (waited == 5 || (waited % 30) == 0) {
            SPLOGI("[hack] waiting for libil2cpp.so (%ds)", waited);
        }
    }
    SPLOGI("[hack] libil2cpp.so mapped after %ds", waited);

    LOGI(OBFUSCATE("%s has been loaded"), (const char *) IL2CPP_MODULE);
    LOGI(OBFUSCATE("Trying to hook in il2cpp now..."));

    // Do not touch IL2CPP until its runtime domain is actually alive.
    void* p_handler = dlopen(IL2CPP_MODULE, RTLD_NOW);
    if (!p_handler) {
        SPLOGE("[hack] dlopen libil2cpp failed: %s", dlerror());
        LOGE(OBFUSCATE("Failed to dlopen %s: %s"), (const char *) IL2CPP_MODULE, dlerror());
        return nullptr;
    }
    SPLOGI("[hack] libil2cpp handle=%p", p_handler);

    auto domainGet = reinterpret_cast<void*(*)()>(dlsym(p_handler, "il2cpp_domain_get"));
    if (!domainGet) {
        SPLOGE("[hack] il2cpp_domain_get missing");
        return nullptr;
    }
    int domainWait = 0;
    while (domainGet() == nullptr) {
        sleep(1);
        domainWait++;
        if (domainWait == 5 || (domainWait % 10) == 0) {
            SPLOGI("[hack] waiting for il2cpp domain (%ds)", domainWait);
        }
        if (domainWait > 180) {
            SPLOGE("[hack] il2cpp domain never became ready");
            return nullptr;
        }
    }
    SPLOGI("[hack] il2cpp domain ready after %ds; waiting for runtime init", domainWait);
    sleep(3);

    UnityResolve::Init(p_handler);
    SPLOGI("[hack] UnityResolve::Init done assemblies=%zu cs=%d", UnityResolve::assembly.size(),
           UnityResolve::Get("Assembly-CSharp.dll") ? 1 : 0);

    if (!UnityResolve::Get("Assembly-CSharp.dll")) {
        // Give IL2CPP metadata a bit more time and re-init once if needed.
        for (int i = 0; i < 10 && !UnityResolve::Get("Assembly-CSharp.dll"); ++i) {
            sleep(1);
        }
    }
    if (!UnityResolve::Get("Assembly-CSharp.dll")) {
        SPLOGE("[hack] Assembly-CSharp.dll not found after wait; ESP disabled");
    }

    g_UnityReady.store(true, std::memory_order_release);
    SPLOGI("[hack] g_UnityReady=1");

    // Start hooks (none needed for read-only ESP)
    LOGI(OBFUSCATE("Starting hooks"));
    Hooks::InitHooks();
    SPLOGI("[hack] Hooks::InitHooks returned");

    // Register TouchBridge natives from hack_thread in case JNI_OnLoad wasn't called
    if (g_vm) {
        JNIEnv *env;
        if (g_vm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
            ImGuiOverlay::RegisterTouchBridge(env);
            g_vm->DetachCurrentThread();
        }
    }
    SPLOGI("[hack] thread done");
    return nullptr;
}

__attribute__((constructor))
void init() {
    SPLOGI("[loader] libGameHelper constructor pid=%d", getpid());
    // Create a new thread so it does not block the main thread, means the game would not freeze
    pthread_t ptid;
    pthread_create(&ptid, NULL, hack_thread, NULL);
    // Remap disabled: optional anti-/proc/maps hiding is not worth the crash surface.
}

extern "C"
JNIEXPORT jint JNICALL
JNI_OnLoad(JavaVM *vm, void *reserved) {
    SPLOGI("[jni] JNI_OnLoad vm=%p", vm);
    g_vm = vm;
    JNIEnv *env;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        SPLOGE("[jni] GetEnv failed");
        return JNI_ERR; // Failed to obtain JNIEnv
    }

    if (JNILoader::RegisterAll(env) != JNI_OK) {
        SPLOGE("[jni] JNILoader::RegisterAll reported failure (continuing)");
    }

    if (RegisterMenu(env) != 0) {
        SPLOGE("[jni] RegisterMenu reported failure (continuing)");
    }

    ImGuiOverlay::RegisterTouchBridge(env);

    SPLOGI("[jni] JNI_OnLoad done");
    return JNI_VERSION_1_6;
}
