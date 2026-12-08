package com.catonix.maxpayne3;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

import org.libsdl.app.CatonixPad;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * On-screen Xbox 360 controller for Max Payne 3 (landscape).
 * Left half: floating move stick. Right half (outside buttons): drag to look (right stick).
 * Buttons: A B X Y, LB RB, LT RT (aim / shoot), L3 R3, D-pad, BACK START.
 */
public class TouchControls extends View {
    private static final int T_BUTTON = 0, T_TRIGGER = 1;

    private static final class Ctl {
        final String label; final int type; final int code; String sub = "";
        float x, y, r; boolean down;
        final float fx, fy, fr;   // position as fraction of view size, radius as fraction of height
        Ctl(String label, int type, int code, float fx, float fy, float fr) {
            this.label = label; this.type = type; this.code = code; this.fx = fx; this.fy = fy; this.fr = fr;
        }
    }

    private final List<Ctl> ctls = new ArrayList<>();
    private final Map<Integer, Ctl> pointerCtl = new HashMap<>();
    private int stickPointer = -1, lookPointer = -1;
    private float stickCx, stickCy, stickX, stickY, lookSx, lookSy, lookX, lookY;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), ring = new Paint(Paint.ANTI_ALIAS_FLAG),
            text = new Paint(Paint.ANTI_ALIAS_FLAG), knob = new Paint(Paint.ANTI_ALIAS_FLAG);
    private float stickRadius;
    private boolean hidden = false;

    public TouchControls(Context ctx) {
        super(ctx);
        // right-hand face buttons
        ctls.add(new Ctl("A", T_BUTTON, CatonixPad.A, 0.880f, 0.80f, 0.075f));
        ctls.add(new Ctl("B", T_BUTTON, CatonixPad.B, 0.955f, 0.64f, 0.075f));
        ctls.add(new Ctl("X", T_BUTTON, CatonixPad.X, 0.805f, 0.64f, 0.075f));
        ctls.add(new Ctl("Y", T_BUTTON, CatonixPad.Y, 0.880f, 0.48f, 0.075f));
        // triggers + shoulders
        ctls.add(sub(new Ctl("RT", T_TRIGGER, CatonixPad.AXIS_RT, 0.935f, 0.22f, 0.085f), "FIRE"));
        ctls.add(sub(new Ctl("LT", T_TRIGGER, CatonixPad.AXIS_LT, 0.065f, 0.22f, 0.085f), "AIM"));
        ctls.add(sub(new Ctl("RB", T_BUTTON, CatonixPad.RB, 0.810f, 0.17f, 0.065f), "DODGE"));
        ctls.add(sub(new Ctl("LB", T_BUTTON, CatonixPad.LB, 0.190f, 0.17f, 0.065f), "WEAPONS"));
        // R3 (click right stick) = Bullet Time; the game shows it as an "R" icon
        ctls.add(sub(new Ctl("R3", T_BUTTON, CatonixPad.R3, 0.705f, 0.80f, 0.070f), "BULLET TIME"));
        ctls.add(sub(new Ctl("L3", T_BUTTON, CatonixPad.L3, 0.300f, 0.86f, 0.055f), "CROUCH"));
        // d-pad (weapons / painkillers)
        ctls.add(new Ctl("▲", T_BUTTON, CatonixPad.UP, 0.060f, 0.47f, 0.050f));
        ctls.add(new Ctl("▼", T_BUTTON, CatonixPad.DOWN, 0.060f, 0.67f, 0.050f));
        ctls.add(new Ctl("◀", T_BUTTON, CatonixPad.LEFT, 0.025f, 0.57f, 0.045f));
        ctls.add(new Ctl("▶", T_BUTTON, CatonixPad.RIGHT, 0.105f, 0.57f, 0.050f));
        // menu buttons
        ctls.add(new Ctl("BACK", T_BUTTON, CatonixPad.BACK, 0.430f, 0.07f, 0.050f));
        ctls.add(new Ctl("START", T_BUTTON, CatonixPad.START, 0.570f, 0.07f, 0.050f));

        fill.setStyle(Paint.Style.FILL);
        ring.setStyle(Paint.Style.STROKE);
        ring.setStrokeWidth(4f);
        ring.setColor(Color.argb(150, 255, 255, 255));
        text.setColor(Color.argb(220, 255, 255, 255));
        text.setTextAlign(Paint.Align.CENTER);
        text.setTypeface(Typeface.DEFAULT_BOLD);
        knob.setColor(Color.argb(140, 200, 40, 40));
        setHapticFeedbackEnabled(true);
    }

    private static Ctl sub(Ctl c, String text) { c.sub = text; return c; }

    /** Hidden while a real controller is in use; shown again on the next screen touch. */
    public void setHiddenForController(boolean h) {
        if (hidden != h) { hidden = h; releaseAll(); invalidate(); }
    }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        for (Ctl c : ctls) { c.x = c.fx * w; c.y = c.fy * h; c.r = c.fr * h; }
        stickRadius = 0.16f * h;
        text.setTextSize(0.045f * h);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (hidden) return;
        for (Ctl c : ctls) {
            fill.setColor(c.down ? Color.argb(150, 200, 40, 40) : Color.argb(70, 0, 0, 0));
            canvas.drawCircle(c.x, c.y, c.r, fill);
            canvas.drawCircle(c.x, c.y, c.r, ring);
            float ts = c.label.length() > 2 ? 0.55f : 1f;
            float old = text.getTextSize();
            text.setTextSize(old * ts);
            canvas.drawText(c.label, c.x, c.y - (text.descent() + text.ascent()) / 2, text);
            text.setTextSize(old);
            if (!c.sub.isEmpty()) {
                text.setTextSize(old * 0.42f);
                canvas.drawText(c.sub, c.x, c.y + c.r + text.getTextSize() * 1.1f, text);
                text.setTextSize(old);
            }
        }
        if (stickPointer >= 0) {
            fill.setColor(Color.argb(60, 0, 0, 0));
            canvas.drawCircle(stickCx, stickCy, stickRadius, fill);
            canvas.drawCircle(stickCx, stickCy, stickRadius, ring);
            canvas.drawCircle(stickX, stickY, stickRadius * 0.42f, knob);
        } else {
            ring.setAlpha(60);
            canvas.drawCircle(getWidth() * 0.20f, getHeight() * 0.62f, stickRadius, ring);
            ring.setAlpha(150);
        }
    }

    private Ctl hit(float x, float y) {
        for (Ctl c : ctls) {
            float dx = x - c.x, dy = y - c.y, rr = c.r * 1.25f;
            if (dx * dx + dy * dy <= rr * rr) return c;
        }
        return null;
    }

    private void press(Ctl c, boolean down) {
        if (c.down == down) return;
        c.down = down;
        if (c.type == T_TRIGGER) CatonixPad.axis(c.code, down ? 1f : -1f);
        else CatonixPad.button(c.code, down);
        InputLog.write(c.label + (down ? " down" : " up") + (CatonixPad.isAttached() ? "" : " (pad not attached!)"));
        if (down) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
    }

    private void releaseAll() {
        for (Ctl c : ctls) press(c, false);
        pointerCtl.clear();
        stickPointer = -1; lookPointer = -1;
        CatonixPad.axis(CatonixPad.AXIS_LX, 0); CatonixPad.axis(CatonixPad.AXIS_LY, 0);
        CatonixPad.axis(CatonixPad.AXIS_RX, 0); CatonixPad.axis(CatonixPad.AXIS_RY, 0);
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (hidden) { setHiddenForController(false); }
        CatonixPad.attach();
        int action = e.getActionMasked();
        int idx = e.getActionIndex();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int id = e.getPointerId(idx);
                float x = e.getX(idx), y = e.getY(idx);
                Ctl c = hit(x, y);
                if (c != null) { pointerCtl.put(id, c); press(c, true); }
                else if (x < getWidth() * 0.5f && stickPointer < 0) {
                    stickPointer = id; stickCx = stickX = x; stickCy = stickY = y;
                } else if (x >= getWidth() * 0.5f && lookPointer < 0) {
                    lookPointer = id; lookSx = lookX = x; lookSy = lookY = y;
                }
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    int id = e.getPointerId(i);
                    float x = e.getX(i), y = e.getY(i);
                    if (id == stickPointer) {
                        float dx = x - stickCx, dy = y - stickCy;
                        float len = (float) Math.hypot(dx, dy);
                        if (len > stickRadius) { dx = dx / len * stickRadius; dy = dy / len * stickRadius; }
                        stickX = stickCx + dx; stickY = stickCy + dy;
                        CatonixPad.axis(CatonixPad.AXIS_LX, dx / stickRadius);
                        CatonixPad.axis(CatonixPad.AXIS_LY, dy / stickRadius);
                    } else if (id == lookPointer) {
                        // relative drag -> right stick; the anchor follows the finger so it feels like a mouse
                        float dx = (x - lookX) / (getHeight() * 0.035f);
                        float dy = (y - lookY) / (getHeight() * 0.035f);
                        lookX += (x - lookX) * 0.35f; lookY += (y - lookY) * 0.35f;
                        CatonixPad.axis(CatonixPad.AXIS_RX, dx);
                        CatonixPad.axis(CatonixPad.AXIS_RY, dy);
                    } else {
                        Ctl c = pointerCtl.get(id);
                        Ctl now = hit(x, y);
                        if (c != null && now != c && now != null) {   // slide between buttons
                            press(c, false); press(now, true); pointerCtl.put(id, now);
                        }
                    }
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_CANCEL: {
                if (action == MotionEvent.ACTION_CANCEL) { releaseAll(); break; }
                int id = e.getPointerId(idx);
                if (id == stickPointer) {
                    stickPointer = -1;
                    CatonixPad.axis(CatonixPad.AXIS_LX, 0); CatonixPad.axis(CatonixPad.AXIS_LY, 0);
                } else if (id == lookPointer) {
                    lookPointer = -1;
                    CatonixPad.axis(CatonixPad.AXIS_RX, 0); CatonixPad.axis(CatonixPad.AXIS_RY, 0);
                } else {
                    Ctl c = pointerCtl.remove(id);
                    if (c != null) press(c, false);
                }
                break;
            }
        }
        invalidate();
        return true;
    }
}
