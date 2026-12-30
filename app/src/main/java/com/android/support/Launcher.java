package com.android.support;

import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

import org.lsposed.lsparanoid.Obfuscate;

/**
 * Fallback/standalone entry. The real overlay work lives in MenuHost
 * (direct WindowManager attach, no service dependency); this service
 * exists for the standalone APK and for Main.Start's fallback path.
 */
@Obfuscate
public class Launcher extends Service {

    @Override
    public void onCreate() {
        super.onCreate();
        ModLog.init(this);
        ModLog.i("Launcher.onCreate() pkg=" + getPackageName());
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onDestroy() {
        ModLog.i("Launcher.onDestroy()");
        super.onDestroy();
    }

    @Override
    public void onTaskRemoved(Intent intent) {
        super.onTaskRemoved(intent);
        ModLog.i("Launcher.onTaskRemoved() stopping");
        stopSelf();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        ModLog.i("Launcher.onStartCommand() intent=" + (intent != null)
                + " flags=" + flags + " startId=" + startId);
        try {
            MenuHost.start(this);
            ModLog.i("Launcher.onStartCommand() MenuHost.start() requested");
        } catch (Throwable t) {
            ModLog.e("Launcher.onStartCommand() MenuHost.start() FAILED", t);
        }
        return Service.START_NOT_STICKY;
    }
}
