package com.android.support;

import android.app.ActivityManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.os.Handler;
import android.os.IBinder;
import android.util.Log;

import org.lsposed.lsparanoid.Obfuscate;

@Obfuscate
public class Launcher extends Service {

    Menu menu;
    private boolean menuStarted = false;
    private Handler visibilityHandler;
    private Runnable visibilityRunnable;

    //When this Class is called the code in this function will be executed
    @Override
    public void onCreate() {
        super.onCreate();
        menu = new Menu(this);
    }

    private void startMenu() {
        if (menu == null) return;
        // onStartCommand() can fire repeatedly for the same service
        // instance. Re-running the setup re-adds views that already
        // have a parent (IllegalStateException crash in ShowMenu)
        // and leaks one polling loop per call, so only start once.
        if (menuStarted) {
            menu.ShowMenu();
            return;
        }
        menuStarted = true;
        menu.SetWindowManagerWindowService();
        menu.ShowMenu();

        visibilityHandler = new Handler();
        visibilityRunnable = new Runnable() {
            public void run() {
                UpdateMenuVisibility();
                if (menuStarted) {
                    visibilityHandler.postDelayed(this, 1000);
                }
            }
        };
        visibilityHandler.post(visibilityRunnable);
    }

    private void pollForPermissionGrant(Context context) {
        final Handler handler = new Handler();
        handler.post(new Runnable() {
            private int attempts = 0;

            @Override
            public void run() {
                if (Utils.CheckOverlayPermissions(context)) {
                    if (BuildConfig.DEBUG) Log.d(Menu.TAG, "Permission Granted Starting Menu");
                    startMenu();
                } else if (attempts < 10) {
                    if (BuildConfig.DEBUG) Log.d(Menu.TAG, "Permission Not Granted,Attempt: " + attempts + " Checking Again");
                    attempts++;
                    handler.postDelayed(this, 1000);
                } else {
                    if (BuildConfig.DEBUG) Log.d(Menu.TAG, "Permission Not Granted,Attempt: " + attempts + " Stopping service");
                    stopSelf();
                }
            }
        });
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    //Check if we are still in the game. If now our menu and menu button will dissapear
    private boolean isNotInGame() {
        ActivityManager.RunningAppProcessInfo runningAppProcessInfo = new ActivityManager.RunningAppProcessInfo();
        ActivityManager.getMyMemoryState(runningAppProcessInfo);
        return runningAppProcessInfo.importance != 100;
    }

    private void UpdateMenuVisibility() {
        menu.setModMenuVisibility(!isNotInGame());
        menu.setEspLayoutVisibility(!isNotInGame());
        try {
            menu.syncTouchBridge();
        } catch (Throwable ignored) {
        }
    }

    //Destroy our View
    @Override
    public void onDestroy() {
        menuStarted = false;
        if (visibilityHandler != null && visibilityRunnable != null) {
            visibilityHandler.removeCallbacks(visibilityRunnable);
        }
        super.onDestroy();
        if (menu != null) menu.onDestroy();
    }

    //Same as above so it wont crash in the background and therefore use alot of Battery life
    @Override
    public void onTaskRemoved(Intent intent) {
        super.onTaskRemoved(intent);
        try {
            Thread.sleep(100);
        } catch (InterruptedException e) {
            e.printStackTrace();
        }
        stopSelf();
    }

    //Override our Start Command so the Service doesnt try to recreate itself when the App is closed
    public int onStartCommand(Intent intent, int i, int i2) {
        if (intent != null) {
            if (intent.getBooleanExtra(Main.OVERLAY_PERMISSION_KEY, true)) {
                startMenu();
            } else {
                pollForPermissionGrant(this);
            }
        }
        return Service.START_NOT_STICKY;
    }
}
