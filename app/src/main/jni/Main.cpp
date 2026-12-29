#include <list>
#include <vector>
#include <cstring>
#include <pthread.h>
#include <thread>
#include <cstring>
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

//Target lib here
#define IL2CPP_MODULE OBFUSCATE("libil2cpp.so")

std::atomic<bool> g_UnityReady{false};
JavaVM* g_vm = nullptr;

void *hack_thread(void *) {
    LOGI(OBFUSCATE("pthread created"));

    espManager = new ESPManager();

    //Check if target lib is loaded
    do {
        sleep(1);
    } while (!KittyMemory::getLibraryMap(IL2CPP_MODULE).isValid());

    LOGI(OBFUSCATE("%s has been loaded"), (const char *) IL2CPP_MODULE);
    LOGI(OBFUSCATE("Trying to hook in il2cpp now..."));

    sleep(5); // this is optional depending on your game if it takes time to load all the symbols

    auto p_handler = dlopen(IL2CPP_MODULE, RTLD_NOW);

    // check if dlopen succeeded
    if (!p_handler) {
        LOGE(OBFUSCATE("Failed to dlopen %s: %s"), (const char *) IL2CPP_MODULE, dlerror());
        return NULL;
    }

    UnityResolve::Init(p_handler);
    g_UnityReady.store(true, std::memory_order_release);

    // Start hooks (none needed for read-only ESP)
    LOGI(OBFUSCATE("Starting hooks"));
    Hooks::InitHooks();

    // Register TouchBridge natives from hack_thread in case JNI_OnLoad wasn't called
    if (g_vm) {
        JNIEnv *env;
        if (g_vm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
            ImGuiOverlay::RegisterTouchBridge(env);
            g_vm->DetachCurrentThread();
        }
    }

    return NULL;
}

__attribute__((constructor))
void init() {
    // Create a new thread so it does not block the main thread, means the game would not freeze
    pthread_t ptid;
    pthread_create(&ptid, NULL, hack_thread, NULL);
    RemapTools::RemapLibrary(OBFUSCATE("libLoader.so"));
}

extern "C"
JNIEXPORT jint JNICALL
JNI_OnLoad(JavaVM *vm, void *reserved) {
    JNIEnv *env;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        return JNI_ERR; // Failed to obtain JNIEnv
    }

    if (JNILoader::RegisterAll(env) != JNI_OK)
        return JNI_ERR;

    if (RegisterMenu(env) != 0)
        return JNI_ERR;

    // Store JavaVM pointer for use in hack_thread
    g_vm = vm;

    ImGuiOverlay::RegisterTouchBridge(env);

    return JNI_VERSION_1_6;
}
