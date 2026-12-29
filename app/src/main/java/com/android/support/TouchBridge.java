package com.android.support;

import android.content.Context;
import android.graphics.Color;
import android.view.MotionEvent;
import android.view.View;

import org.lsposed.lsparanoid.Obfuscate;

/**
 * Full-screen transparent touch forwarder for the ImGui overlay.
 * The window is only touchable while the ImGui menu is open
 * (see Menu.syncTouchBridge). Coordinates are raw view pixels.
 */
@Obfuscate
public class TouchBridge extends View {

    static {
        try {
            System.loadLibrary("GameHelper");
        } catch (Throwable ignored) {
        }
    }

    // action: 0 = down, 1 = move, 2 = up/cancel
    public static native void nativeTouch(int action, float x, float y, float vw, float vh);

    public static native void toggleMenu();

    public static native boolean isMenuOpen();

    public TouchBridge(Context context) {
        super(context);
        setBackgroundColor(Color.TRANSPARENT);
        setFocusable(false);
        setFocusableInTouchMode(false);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        try {
            int a;
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    a = 0;
                    break;
                case MotionEvent.ACTION_MOVE:
                    a = 1;
                    break;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    a = 2;
                    break;
                default:
                    return true;
            }
            nativeTouch(a, event.getX(), event.getY(), getWidth(), getHeight());
        } catch (Throwable ignored) {
        }
        return true;
    }
}
