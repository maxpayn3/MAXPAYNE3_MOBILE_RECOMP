package org.libsdl.app;

import android.view.KeyEvent;

/**
 * Virtual Xbox-style gamepad registered with SDL (MP3 Android port, CATONIX).
 * Lives in org.libsdl.app because SDL's JNI entry points are package-private.
 * Axis order follows SDL's generated Android mapping: 0/1 left stick, 2/3 right stick,
 * 4/5 left/right trigger (-1 released .. +1 fully pressed).
 */
public final class CatonixPad {
    public static final int DEVICE_ID = 0x4D503301;
    public static final int AXIS_LX = 0, AXIS_LY = 1, AXIS_RX = 2, AXIS_RY = 3, AXIS_LT = 4, AXIS_RT = 5;
    private static boolean added = false;

    private CatonixPad() { }

    public static synchronized void attach() {
        if (added) return;
        try {
            // A, B, X, Y, BACK, START, L3, R3, LB, RB, DPAD up/down/left/right
            int buttonMask = (1 << 0) | (1 << 1) | (1 << 2) | (1 << 3) | (1 << 4) | (1 << 6) | (1 << 7)
                    | (1 << 8) | (1 << 9) | (1 << 10) | (1 << 11) | (1 << 12) | (1 << 13) | (1 << 14);
            // SDL's Java differs between the classic build's SDL and the native build's (11 or 13 arguments):
            // found by reflection so one source compiles with both.
            java.lang.reflect.Method add = null;
            for (java.lang.reflect.Method m : SDLControllerManager.class.getDeclaredMethods()) {
                if (m.getName().equals("nativeAddJoystick")) { add = m; break; }
            }
            if (add == null) throw new NoSuchMethodException("nativeAddJoystick");
            add.setAccessible(true);
            Object[] common = {DEVICE_ID, "CATONIX Touch Controller", "catonix-touch-pad", 0, 0, buttonMask, 6, 0x003f, 0};
            Object[] callArgs = new Object[add.getParameterCount()];
            for (int i = 0; i < callArgs.length; i++) callArgs[i] = i < common.length ? common[i] : Boolean.FALSE;
            add.invoke(null, callArgs);
            added = true;
            axis(AXIS_LT, -1f);
            axis(AXIS_RT, -1f);
        } catch (Throwable t) {
            android.util.Log.e("MP3Mobile", "virtual pad attach failed", t);
        }
    }

    public static synchronized void detach() {
        if (!added) return;
        try { SDLControllerManager.nativeRemoveJoystick(DEVICE_ID); } catch (Throwable ignored) { }
        added = false;
    }

    public static boolean isAttached() { return added; }

    private static java.lang.reflect.Method sPadDown, sPadUp;

    private static java.lang.reflect.Method find(String name) throws NoSuchMethodException {
        for (java.lang.reflect.Method m : SDLControllerManager.class.getDeclaredMethods()) {
            if (m.getName().equals(name)) { m.setAccessible(true); return m; }
        }
        throw new NoSuchMethodException(name);
    }

    private static java.lang.reflect.Method padDown() throws NoSuchMethodException {
        if (sPadDown == null) sPadDown = find("onNativePadDown");
        return sPadDown;
    }

    private static java.lang.reflect.Method padUp() throws NoSuchMethodException {
        if (sPadUp == null) sPadUp = find("onNativePadUp");
        return sPadUp;
    }

    public static void button(int keycode, boolean down) {
        if (!added) return;
        try {
            java.lang.reflect.Method m = down ? padDown() : padUp();
            if (m.getParameterCount() == 3) m.invoke(null, DEVICE_ID, keycode, 0);
            else m.invoke(null, DEVICE_ID, keycode);
        } catch (Throwable ignored) { }
    }

    public static void axis(int axis, float value) {
        if (!added) return;
        try { SDLControllerManager.onNativeJoy(DEVICE_ID, axis, Math.max(-1f, Math.min(1f, value))); } catch (Throwable ignored) { }
    }

    public static final int A = KeyEvent.KEYCODE_BUTTON_A, B = KeyEvent.KEYCODE_BUTTON_B,
            X = KeyEvent.KEYCODE_BUTTON_X, Y = KeyEvent.KEYCODE_BUTTON_Y,
            LB = KeyEvent.KEYCODE_BUTTON_L1, RB = KeyEvent.KEYCODE_BUTTON_R1,
            L3 = KeyEvent.KEYCODE_BUTTON_THUMBL, R3 = KeyEvent.KEYCODE_BUTTON_THUMBR,
            START = KeyEvent.KEYCODE_BUTTON_START, BACK = KeyEvent.KEYCODE_BUTTON_SELECT,
            UP = KeyEvent.KEYCODE_DPAD_UP, DOWN = KeyEvent.KEYCODE_DPAD_DOWN,
            LEFT = KeyEvent.KEYCODE_DPAD_LEFT, RIGHT = KeyEvent.KEYCODE_DPAD_RIGHT;
}
