package com.android.support;

import android.content.Context;
import android.util.Log;

import org.lsposed.lsparanoid.Obfuscate;
@Obfuscate
public class Loader {

    static boolean libLoaded = false;

    static {
        // Never let <clinit> fail: log, and let Start() fall back to
        // loading libGameHelper directly via Main.
        try {
            System.loadLibrary("Loader");
            libLoaded = true;
            ModLog.i("Loader.<clinit> libLoader.so loaded OK");
        } catch (Throwable t) {
            libLoaded = false;
            ModLog.e("Loader.<clinit> System.loadLibrary(Loader) FAILED", t);
        }
    }

    private static native boolean isRemapSuccess();

    public static void Start(Context context) {
        ModLog.init(context);
        ModLog.i("Loader.Start() entered, libLoaded=" + libLoaded
                + " pkg=" + (context != null ? context.getPackageName() : "null"));
        boolean remapOk = false;
        if (libLoaded) {
            try {
                remapOk = isRemapSuccess();
            } catch (Throwable t) {
                ModLog.e("Loader.Start() isRemapSuccess() threw", t);
            }
        }
        ModLog.i("Loader.Start() remapSuccess=" + remapOk);
        if (remapOk) {
            Log.i("Loader", "Remap success");
        } else {
            // Previously this silently did nothing -> menu never appeared
            // with no explanation. Remap only hides the lib from /proc/maps;
            // Main.Start loads libGameHelper by name and can still work.
            ModLog.w("Loader.Start() remap reported FAILED; falling back to Main.Start() anyway");
            Log.e("Loader", "Failed to remap library (falling back to Main.Start)");
        }
        try {
            Main.Start(context);
            ModLog.i("Loader.Start() Main.Start() returned");
        } catch (Throwable t) {
            ModLog.e("Loader.Start() Main.Start() threw", t);
        }
    }
}
