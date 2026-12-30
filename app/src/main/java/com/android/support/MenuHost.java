package com.android.support;

import android.app.ActivityManager;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;

import org.lsposed.lsparanoid.Obfuscate;

/**
 * Direct (no-Service) menu host. When the mod is injected into a target
 * app, the target manifest usually does NOT declare our Launcher service,
 * so Context.startService() silently goes nowhere and no overlay ever
 * appears. This host attaches the overlay straight onto the main thread
 * via WindowManager instead, which needs no manifest service entry.
 * Singleton + idempotent: repeated Start() calls just re-show the pill.
 */
@Obfuscate
public final class MenuHost {

    private static volatile Menu sMenu;
    private static volatile boolean sStarted;
    private static Handler sHandler;
    private static Runnable sPoll;
    private static Context sAppContext;

    private MenuHost() {
    }

    public static void start(final Context context) {
        if (context == null) {
            ModLog.e("MenuHost.start() context==null, aborting");
            return;
        }
        try {
            sAppContext = context.getApplicationContext();
        } catch (Throwable t) {
            sAppContext = context;
        }
        ModLog.i("MenuHost.start() pkg=" + context.getPackageName());
        if (sStarted) {
            postToMain(new Runnable() {
                @Override public void run() {
                    try {
                        if (sMenu != null) sMenu.ShowMenu();
                    } catch (Throwable ignored) {
                    }
                }
            });
            return;
        }
        sStarted = true;
        postToMain(new Runnable() {
            @Override public void run() {
                ensureMenuWithPermissionPoll(0);
            }
        });
    }

    public static synchronized void stop() {
        ModLog.i("MenuHost.stop()");
        sStarted = false;
        if (sHandler != null && sPoll != null) {
            try { sHandler.removeCallbacks(sPoll); } catch (Throwable ignored) {}
        }
        if (sMenu != null) {
            try { sMenu.onDestroy(); } catch (Throwable ignored) {}
            sMenu = null;
        }
    }

    private static void postToMain(Runnable r) {
        try {
            if (sHandler == null) sHandler = new Handler(Looper.getMainLooper());
            if (Looper.myLooper() == Looper.getMainLooper()) r.run();
            else sHandler.post(r);
        } catch (Throwable t) {
            ModLog.e("MenuHost.postToMain failed", t);
            try { r.run(); } catch (Throwable ignored) {}
        }
    }

    private static void ensureMenuWithPermissionPoll(final int attempt) {
        if (!sStarted) return;
        boolean granted = false;
        try {
            granted = Utils.CheckOverlayPermissions(sAppContext);
        } catch (Throwable t) {
            ModLog.e("MenuHost CheckOverlayPermissions threw", t);
        }
        ModLog.i("MenuHost ensureMenu attempt=" + attempt + " granted=" + granted);
        if (!granted) {
            if (attempt < 30) {
                postDelayed(new Runnable() {
                    @Override public void run() { ensureMenuWithPermissionPoll(attempt + 1); }
                }, 1000);
            } else {
                ModLog.e("MenuHost overlay permission never granted after 30s; giving up");
                sStarted = false;
            }
            return;
        }
        ensureMenu();
    }

    private static void postDelayed(final Runnable r, long ms) {
        try {
            if (sHandler == null) sHandler = new Handler(Looper.getMainLooper());
            sHandler.postDelayed(r, ms);
        } catch (Throwable t) {
            ModLog.e("MenuHost.postDelayed failed", t);
        }
    }

    private static synchronized void ensureMenu() {
        if (sMenu != null) {
            try { sMenu.ShowMenu(); } catch (Throwable ignored) {}
            return;
        }
        try {
            ModLog.i("MenuHost creating Menu ...");
            sMenu = new Menu(sAppContext);
            ModLog.i("MenuHost Menu constructed, attaching windows ...");
            sMenu.SetWindowManagerWindowService();
            sMenu.ShowMenu();
            ModLog.i("MenuHost overlay attached OK (gear pill should be visible top-left)");
        } catch (Throwable t) {
            ModLog.e("MenuHost Menu construction/attach FAILED", t);
            sMenu = null;
            return;
        }
        startVisibilityPoll();
    }

    private static void startVisibilityPoll() {
        if (sPoll != null) return;
        sPoll = new Runnable() {
            @Override public void run() {
                if (!sStarted) return;
                try {
                    boolean inGame = !isNotInGame();
                    if (sMenu != null) {
                        sMenu.setModMenuVisibility(inGame);
                        sMenu.setEspLayoutVisibility(inGame);
                        try { sMenu.syncTouchBridge(); } catch (Throwable ignored) {}
                    }
                } catch (Throwable ignored) {
                }
                postDelayed(this, 1000);
            }
        };
        postDelayed(sPoll, 1000);
    }

    private static boolean isNotInGame() {
        ActivityManager.RunningAppProcessInfo info = new ActivityManager.RunningAppProcessInfo();
        ActivityManager.getMyMemoryState(info);
        return info.importance != ActivityManager.RunningAppProcessInfo.IMPORTANCE_FOREGROUND;
    }
}
