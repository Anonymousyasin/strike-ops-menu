//
// Strike Ops ESP - feature registration
//

#include "FeatureModule.hpp"


void FeatureModule::OnDraw(JNIEnv *env, jclass clazz, jobject draw_view, jobject canvas) {
    // ESP now renders through the ImGui overlay (eglSwapBuffers).
    // The Java canvas view is kept only as a transparent shell.
    (void)env; (void)clazz; (void)draw_view; (void)canvas;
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
