package com.android.support;

import android.content.Context;
import android.content.Intent;

import org.lsposed.lsparanoid.Obfuscate;

@Obfuscate
public class Main {

    // constants
    public static final String OVERLAY_PERMISSION_KEY = "OVERLAY_PERMISSION_KEY";

    static boolean libLoaded = false;

    //Load lib
    static {
        // Loading must never fail class init: an Error escaping <clinit>
        // crashes whatever called us (game startup). Log and continue;
        // Start() checks libLoaded before touching natives.
        try {
            System.loadLibrary("GameHelper");
            libLoaded = true;
            ModLog.i("Main.<clinit> libGameHelper.so loaded OK");
        } catch (Throwable t) {
            libLoaded = false;
            ModLog.e("Main.<clinit> System.loadLibrary(GameHelper) FAILED", t);
        }
    }

    public static void Start(Context context) {
        ModLog.init(context);
        ModLog.i("Main.Start() entered, libLoaded=" + libLoaded
                + " pkg=" + (context != null ? context.getPackageName() : "null"));
        if (!libLoaded) {
            ModLog.e("Main.Start() aborting: libGameHelper.so not loaded, "
                    + "native registrations (Menu.Init etc.) unavailable. "
                    + "Check native log for JNI_OnLoad failure.");
            return;
        }
        try {
            CrashHandler.init(context, false);
            ModLog.i("Main.Start() CrashHandler installed");
        } catch (Throwable t) {
            ModLog.e("Main.Start() CrashHandler.init failed (continuing)", t);
        }
        boolean overlayGranted = false;
        try {
            overlayGranted = Utils.CheckOverlayPermissions(context);
        } catch (Throwable t) {
            ModLog.e("Main.Start() CheckOverlayPermissions threw", t);
        }
        ModLog.i("Main.Start() overlay permission granted=" + overlayGranted);
        if (!overlayGranted) {
            try {
                Utils.RequestOverlayPermissions(context);
                ModLog.i("Main.Start() requested overlay permission (settings page)");
            } catch (Throwable t) {
                ModLog.e("Main.Start() RequestOverlayPermissions threw", t);
            }
        }
        // Primary path: attach the overlay directly via MenuHost on the
        // main thread. When injected into a target app the target manifest
        // does not declare our Launcher service, so startService() would
        // silently go nowhere (that was the "log stops here" bug). The
        // service is only a fallback for the standalone APK.
        try {
            MenuHost.start(context);
            ModLog.i("Main.Start() MenuHost.start() requested, overlayExtra=" + overlayGranted);
        } catch (Throwable t) {
            ModLog.e("Main.Start() MenuHost.start() FAILED, trying Launcher service", t);
        }

        if (!overlayGranted) {
            // MenuHost polls for the grant itself; also ask the user once.
            try {
                Intent intent = new Intent(context, Launcher.class);
                intent.putExtra(OVERLAY_PERMISSION_KEY, overlayGranted);
                context.startService(intent);
                ModLog.i("Main.Start() fallback Launcher service start requested");
            } catch (Throwable t2) {
                ModLog.e("Main.Start() fallback startService(Launcher) FAILED (non-fatal)", t2);
            }
        }
    }
}
