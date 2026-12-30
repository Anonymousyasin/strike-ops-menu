package com.android.support;

import android.app.Activity;
import android.os.Bundle;
import android.widget.TextView;
import android.view.ViewGroup;
import android.graphics.Color;
import android.util.Log;

/**
 * Sparta Menu launcher activity.
 * Shows a native loading screen and starts the mod menu service.
 * If the game's activity isn't found (standalone install), we still
 * start the overlay so users can verify the menu works.
 */
public class MainActivity extends Activity {
    private static final String TAG = "SpartaMenu";

    /**
     * Static entry used by injectors/templates that call
     * MainActivity.Start(Context) inside the target app.
     */
    public static void Start(android.content.Context context) {
        ModLog.init(context);
        ModLog.i("MainActivity.Start(Context) entered pkg="
                + (context != null ? context.getPackageName() : "null"));
        try {
            Loader.Start(context);
            ModLog.i("MainActivity.Start(Context) Loader.Start() returned");
        } catch (Throwable t) {
            ModLog.e("MainActivity.Start(Context) Loader.Start() FAILED", t);
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        // simple dark splash while things boot
        android.widget.LinearLayout root = new android.widget.LinearLayout(this);
        root.setOrientation(android.widget.LinearLayout.VERTICAL);
        root.setGravity(android.view.Gravity.CENTER);
        root.setBackgroundColor(Color.parseColor("#0a0e1a"));
        TextView tv = new TextView(this);
        tv.setText("⚔️\n\nStrike Ops ESP");
        tv.setTextSize(22);
        tv.setTextColor(Color.parseColor("#b39dff"));
        tv.setGravity(android.view.Gravity.CENTER);
        root.addView(tv);
        setContentView(root);

        // Start overlay on the UI thread (MenuHost posts to main anyway);
        // catch anything and report on screen.
        String error = null;
        try {
            Start(this);
        } catch (Throwable t) {
            Log.e(TAG, "Loader.Start failed", t);
            error = t.getClass().getSimpleName() + ": " + t.getMessage();
        }
        if (error != null) {
            TextView etv = new TextView(this);
            etv.setText("Overlay failed to start:\n" + error);
            etv.setTextColor(Color.parseColor("#ff5c7a"));
            etv.setTextSize(13);
            etv.setPadding(40, 20, 40, 0);
            root.addView(etv);
        } else {
            ((TextView) root.getChildAt(0)).append(
                    "\n\n✓ Overlay started.\nTap the floating gear pill at the top-left.");
        }
    }
}
