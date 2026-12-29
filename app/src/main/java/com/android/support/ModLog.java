package com.android.support;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileWriter;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * Intensive diagnostic logger for the mod menu lifecycle.
 * Mirrors every line to logcat (tag SpartaMenu) and appends it to
 * /storage/emulated/0/Documents/sparta_menu_log.txt so the user can
 * share the file directly (same folder as the mod_menu_crash logs).
 * Every write is flushed/closed immediately so lines survive a crash.
 */
public final class ModLog {

    public static final String TAG = "SpartaMenu";

    private static Context sContext;
    private static final Object LOCK = new Object();

    private ModLog() {
    }

    public static synchronized void init(Context context) {
        if (context != null) {
            try {
                sContext = context.getApplicationContext();
            } catch (Throwable ignored) {
                sContext = context;
            }
        }
    }

    private static File logFile() {
        try {
            File dir = new File("/storage/emulated/0/Documents");
            if ((dir.exists() && dir.isDirectory()) || dir.mkdirs()) {
                return new File(dir, "sparta_menu_log.txt");
            }
        } catch (Throwable ignored) {
        }
        try {
            if (sContext != null) {
                File ext = sContext.getExternalFilesDir(null);
                if (ext != null) return new File(ext, "sparta_menu_log.txt");
                File cache = sContext.getCacheDir();
                if (cache != null) return new File(cache, "sparta_menu_log.txt");
            }
        } catch (Throwable ignored) {
        }
        return null;
    }

    public static void i(String msg) {
        write(Log.INFO, "I", msg, null);
    }

    public static void w(String msg) {
        write(Log.WARN, "W", msg, null);
    }

    public static void e(String msg) {
        write(Log.ERROR, "E", msg, null);
    }

    public static void e(String msg, Throwable t) {
        write(Log.ERROR, "E", msg, t);
    }

    private static void write(int prio, String level, String msg, Throwable t) {
        String line;
        synchronized (LOCK) {
            SimpleDateFormat fmt = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.US);
            line = fmt.format(new Date()) + " [" + Thread.currentThread().getName() + "] "
                    + level + "/ " + msg;
            if (t != null) {
                line += " -> " + t.getClass().getName() + ": " + t.getMessage();
            }
            try {
                Log.println(prio, TAG, line);
            } catch (Throwable ignored) {
            }
            File f = logFile();
            if (f == null) return;
            FileWriter w = null;
            try {
                w = new FileWriter(f, true);
                w.write(line + "\n");
                if (t != null) {
                    w.write(Log.getStackTraceString(t) + "\n");
                }
                w.flush();
            } catch (Throwable ignored) {
            } finally {
                try {
                    if (w != null) w.close();
                } catch (Throwable ignored) {
                }
            }
        }
    }
}
