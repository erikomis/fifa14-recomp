package com.fifa14.recompiled;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.SystemClock;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;
import java.util.List;

/**
 * Pro mobile football touch controls overlay for FIFA 14 (Xbox 360 Recompiled).
 *
 * Ergonomic two-hand football layout (EA FC Mobile / eFootball inspired):
 *  - Left side:
 *      * Floating 360-degree analog Left Stick (LS)
 *      * L1 (TROCAR / CAVADINHA) & L2 (CERCADA / DRIBLE) cleanly spaced above LS
 *      * Compact vector-arrow Tactics / Menu D-Pad at mid-left (below scoreboard)
 *  - Right side (spacious, guaranteed zero-overlap action arc):
 *      * PASSE (A), CHUTE (B), CRUZAR (X), ENFIADA (Y)
 *      * CORRER (RT) at outer bottom-right
 *      * COLOCADO (R1 / RB) above CHUTE
 *      * DRIBLE (RS) skill-move flick pad cleanly left of PASSE & below CRUZAR
 *  - Top bar:
 *      * BACK, START, and HUD mode cycle (Normal -> Discreto -> Oculto)
 *
 * Performance note:
 *  - Native input (nativeSetTouchPad) is dispatched immediately on every touch
 *    event with zero latency.
 *  - Visual View.invalidate() during continuous stick drag (ACTION_MOVE) is
 *    throttled to <= 30 Hz and skips sub-pixel jitter so Android HWUI does not
 *    burn GPU time re-compositing a high-res overlay at 120-240 Hz.
 */
public final class TouchControlsView extends View {
    public interface Listener {
        void onTouchPadChanged(int buttons, int lt, int rt, int lx, int ly, int rx, int ry);
    }

    // Xbox 360 X_INPUT_GAMEPAD_BUTTON bitmasks (match rex/input/input.h)
    private static final int BTN_DPAD_UP    = 0x0001;
    private static final int BTN_DPAD_DOWN  = 0x0002;
    private static final int BTN_DPAD_LEFT  = 0x0004;
    private static final int BTN_DPAD_RIGHT = 0x0008;
    private static final int BTN_START      = 0x0010;
    private static final int BTN_BACK       = 0x0020;
    private static final int BTN_LB         = 0x0100;
    private static final int BTN_RB         = 0x0200;
    private static final int BTN_A          = 0x1000;
    private static final int BTN_B          = 0x2000;
    private static final int BTN_X          = 0x4000;
    private static final int BTN_Y          = 0x8000;

    private static final int KIND_BUTTON    = 0;
    private static final int KIND_LT        = 1;
    private static final int KIND_RT        = 2;
    private static final int KIND_HUD_CYCLE = 3;

    // Arrow direction constants for crisp vector D-Pad drawing
    private static final int ARROW_NONE  = 0;
    private static final int ARROW_UP    = 1;
    private static final int ARROW_DOWN  = 2;
    private static final int ARROW_LEFT  = 3;
    private static final int ARROW_RIGHT = 4;

    private static final long MOVE_REDRAW_INTERVAL_MS = 33L;

    private static final class Control {
        final String title;
        final String subtitle;
        final int mask;
        final int kind;
        final int accentColor;
        final boolean pill;
        final int arrowDir;
        float cx, cy, rx, ry;
        int pointerId = -1;

        Control(String title, String subtitle, int mask, int kind,
                int accentColor, boolean pill, int arrowDir) {
            this.title = title;
            this.subtitle = subtitle;
            this.mask = mask;
            this.kind = kind;
            this.accentColor = accentColor;
            this.pill = pill;
            this.arrowDir = arrowDir;
        }

        boolean hitTest(float x, float y, float slop) {
            if (pill) {
                return x >= cx - rx - slop && x <= cx + rx + slop
                        && y >= cy - ry - slop && y <= cy + ry + slop;
            }
            float dx = x - cx;
            float dy = y - cy;
            float r = rx + slop;
            return dx * dx + dy * dy <= r * r;
        }
    }

    private final Listener listener;
    private final List<Control> controls = new ArrayList<>();
    private final Control hudToggle;

    // HUD opacity modes: 0 = Normal (100%), 1 = Discreto (45%), 2 = Hidden (corner HUD pill only)
    private int hudMode = 0;

    // Left analog stick (floating within bottom-left movement zone)
    private float lsRestX, lsRestY, lsRadius, lsKnobRadius;
    private float lsCenterX, lsCenterY, lsKnobX, lsKnobY;
    private int lsPointerId = -1;
    private int curLx = 0, curLy = 0;

    // Right analog stick (skill moves flick pad)
    private float rsCenterX, rsCenterY, rsRadius, rsKnobRadius;
    private float rsKnobX, rsKnobY;
    private int rsPointerId = -1;
    private int curRx = 0, curRy = 0;

    // Visual redraw throttling state (keeps HWUI GPU cost near zero while input is 100% instant)
    private long lastDrawMs = 0L;
    private float lastDrawnLsX = -1f, lastDrawnLsY = -1f;
    private float lastDrawnRsX = -1f, lastDrawnRsY = -1f;

    // Cached last dispatched state
    private int lastButtons = -1, lastLt = -1, lastRt = -1;
    private int lastLx = 0, lastLy = 0, lastRx = 0, lastRy = 0;

    // Reusable paints and geometry (zero allocations in onDraw)
    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint strokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint glowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint titlePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint subPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF tempRect = new RectF();
    private final Path arrowPath = new Path();

    public TouchControlsView(Context context, Listener listener) {
        super(context);
        this.listener = listener;
        setWillNotDraw(false);
        setFocusable(false);
        setClickable(false);

        strokePaint.setStyle(Paint.Style.STROKE);
        glowPaint.setStyle(Paint.Style.STROKE);

        titlePaint.setTextAlign(Paint.Align.CENTER);
        titlePaint.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
        subPaint.setTextAlign(Paint.Align.CENTER);
        subPaint.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));

        // 0..3: Primary 4-button football action arc (right thumb)
        controls.add(new Control("PASSE",   "CONTER · A",   BTN_A, KIND_BUTTON, Color.rgb(34, 197, 94),  false, ARROW_NONE));
        controls.add(new Control("CHUTE",   "BOTE · B",     BTN_B, KIND_BUTTON, Color.rgb(239, 68, 68),  false, ARROW_NONE));
        controls.add(new Control("CRUZAR",  "CARRINHO · X", BTN_X, KIND_BUTTON, Color.rgb(59, 130, 246), false, ARROW_NONE));
        controls.add(new Control("ENFIADA", "PROF. · Y",    BTN_Y, KIND_BUTTON, Color.rgb(245, 158, 11), false, ARROW_NONE));

        // 4..7: Sprint (RT), Jockey (L2), Switch/Lob (L1), Finesse/Press (R1)
        controls.add(new Control("CORRER",   "RT", 0,      KIND_RT,     Color.rgb(250, 204, 21), false, ARROW_NONE));
        controls.add(new Control("CERCADA",  "L2", 0,      KIND_LT,     Color.rgb(168, 85, 247), false, ARROW_NONE));
        controls.add(new Control("TROCAR",   "L1", BTN_LB, KIND_BUTTON, Color.rgb(56, 189, 248), false, ARROW_NONE));
        controls.add(new Control("COLOCADO", "R1", BTN_RB, KIND_BUTTON, Color.rgb(251, 146, 60), false, ARROW_NONE));

        // 8..11: Compact Tactics / Menu D-Pad (mid-left, below scoreboard)
        controls.add(new Control("", "", BTN_DPAD_UP,    KIND_BUTTON, Color.rgb(226, 232, 240), false, ARROW_UP));
        controls.add(new Control("", "", BTN_DPAD_DOWN,  KIND_BUTTON, Color.rgb(226, 232, 240), false, ARROW_DOWN));
        controls.add(new Control("", "", BTN_DPAD_LEFT,  KIND_BUTTON, Color.rgb(226, 232, 240), false, ARROW_LEFT));
        controls.add(new Control("", "", BTN_DPAD_RIGHT, KIND_BUTTON, Color.rgb(226, 232, 240), false, ARROW_RIGHT));

        // 12..14: Top utility pills
        controls.add(new Control("BACK",  "", BTN_BACK,  KIND_BUTTON, Color.rgb(203, 213, 225), true, ARROW_NONE));
        controls.add(new Control("START", "", BTN_START, KIND_BUTTON, Color.rgb(250, 204, 21),  true, ARROW_NONE));

        hudToggle = new Control("HUD", "", 0, KIND_HUD_CYCLE, Color.rgb(148, 163, 184), true, ARROW_NONE);
        controls.add(hudToggle);
    }

    public void resetInput() {
        lsPointerId = -1;
        rsPointerId = -1;
        curLx = curLy = curRx = curRy = 0;
        lsCenterX = lsRestX;
        lsCenterY = lsRestY;
        lsKnobX = lsRestX;
        lsKnobY = lsRestY;
        rsKnobX = rsCenterX;
        rsKnobY = rsCenterY;
        for (Control c : controls) c.pointerId = -1;
        dispatchState(true);
        requestImmediateRedraw();
    }

    private float dp(float v) {
        return v * getResources().getDisplayMetrics().density;
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        if (w <= 0 || h <= 0) return;

        // Balanced sizing for phones and high-DPI tablets (zero overlapping controls)
        float r = Math.min(dp(38), h * 0.076f);      // standard action button radius
        float bigR = r * 1.14f;                      // primary PASSE / CORRER radius
        float shR = r * 0.86f;                       // shoulder L1/L2/R1 radius
        float gap = Math.max(dp(14), r * 0.36f);     // guaranteed minimum edge-to-edge gap

        float safeX = Math.max(dp(30), w * 0.030f);
        float safeBottom = Math.max(dp(42), h * 0.064f);
        float safeTop = Math.max(dp(18), h * 0.030f);

        // ================= LEFT SIDE =================

        // Floating Analog Left Stick (bottom-left)
        lsRadius = Math.min(dp(88), h * 0.175f);
        lsKnobRadius = lsRadius * 0.40f;
        lsRestX = safeX + lsRadius * 1.06f;
        lsRestY = h - safeBottom - lsRadius * 0.92f;
        lsCenterX = lsRestX;
        lsCenterY = lsRestY;
        lsKnobX = lsRestX;
        lsKnobY = lsRestY;

        // L1 (TROCAR) & L2 (CERCADA) cleanly spaced above the left stick
        float leftShoulderY = lsRestY - lsRadius - shR - gap * 1.15f;
        Control btnLB = controls.get(6);
        btnLB.rx = btnLB.ry = shR;
        btnLB.cx = safeX + shR * 1.12f;
        btnLB.cy = leftShoulderY;

        Control btnLT = controls.get(5);
        btnLT.rx = btnLT.ry = shR;
        btnLT.cx = btnLB.cx + shR * 2.0f + gap * 1.10f;
        btnLT.cy = leftShoulderY;

        // Compact Tactics / Menu D-Pad positioned cleanly BELOW the match scoreboard
        // (around 34% down the left edge) and well ABOVE TROCAR/CERCADA.
        float dpadBtnR = Math.min(dp(20), h * 0.038f);
        float dpadStep = dpadBtnR * 2.25f;
        float dpadCx = safeX + dpadStep + dpadBtnR * 0.70f;
        float dpadMinY = Math.max(h * 0.30f, safeTop + dp(110) + dpadStep);
        float dpadMaxY = leftShoulderY - shR - dpadStep - dpadBtnR - gap * 1.30f;
        float dpadCy = (dpadMinY <= dpadMaxY)
                ? (dpadMinY + Math.min(dpadMaxY, h * 0.38f)) * 0.5f
                : Math.max(safeTop + dp(90), dpadMaxY);

        Control dUp = controls.get(8);
        dUp.cx = dpadCx; dUp.cy = dpadCy - dpadStep; dUp.rx = dUp.ry = dpadBtnR;
        Control dDown = controls.get(9);
        dDown.cx = dpadCx; dDown.cy = dpadCy + dpadStep; dDown.rx = dDown.ry = dpadBtnR;
        Control dLeft = controls.get(10);
        dLeft.cx = dpadCx - dpadStep; dLeft.cy = dpadCy; dLeft.rx = dLeft.ry = dpadBtnR;
        Control dRight = controls.get(11);
        dRight.cx = dpadCx + dpadStep; dRight.cy = dpadCy; dRight.rx = dRight.ry = dpadBtnR;

        // ================= RIGHT SIDE (ZERO-OVERLAP FOOTBALL ARC) =================

        float rightEdge = w - safeX;
        float bottomEdge = h - safeBottom;

        // 4: CORRER (RT) — outer bottom-right anchor
        Control btnRT = controls.get(4);
        btnRT.rx = btnRT.ry = bigR;
        btnRT.cx = rightEdge - bigR;
        btnRT.cy = bottomEdge - bigR;

        // 0: PASSE (A) — primary bottom thumb button, cleanly left of CORRER
        Control btnA = controls.get(0);
        btnA.rx = btnA.ry = bigR;
        btnA.cx = btnRT.cx - (bigR * 2.0f + gap);
        btnA.cy = bottomEdge - bigR;

        // 1: CHUTE (B) — directly above CORRER
        Control btnB = controls.get(1);
        btnB.rx = btnB.ry = r * 1.05f;
        btnB.cx = btnRT.cx;
        btnB.cy = btnRT.cy - (bigR + btnB.ry + gap);

        // 7: COLOCADO (R1 / RB) — cleanly spaced directly above CHUTE
        Control btnRB = controls.get(7);
        btnRB.rx = btnRB.ry = shR;
        btnRB.cx = btnB.cx;
        btnRB.cy = btnB.cy - (btnB.ry + shR + gap);

        // 3: ENFIADA (Y) — upper-middle of the arc, cleanly left of CHUTE and above PASSE
        Control btnY = controls.get(3);
        btnY.rx = btnY.ry = r;
        btnY.cx = btnA.cx + r * 0.16f;
        btnY.cy = btnA.cy - (bigR + btnY.ry + gap * 1.15f);

        // 2: CRUZAR (X) — upper-left of ENFIADA along the football arc (high enough to clear RS)
        Control btnX = controls.get(2);
        btnX.rx = btnX.ry = r;
        btnX.cx = btnY.cx - (btnY.rx + btnX.rx + gap * 1.05f);
        btnX.cy = btnY.cy + r * 0.22f;

        // Right Stick (DRIBLE / RS) — bottom-inner-right, cleanly left of PASSE & below CRUZAR
        rsRadius = r * 1.02f;
        rsKnobRadius = rsRadius * 0.42f;
        rsCenterX = btnA.cx - (bigR + rsRadius + gap * 1.20f);
        rsCenterY = btnA.cy;

        // Mathematical guarantee: enforce at least `gap` clearance between CRUZAR and DRIBLE (RS)
        float dxXR = rsCenterX - btnX.cx;
        float dyXR = rsCenterY - btnX.cy;
        float minXR = btnX.ry + rsRadius + gap;
        float distXR = (float) Math.hypot(dxXR, dyXR);
        if (distXR < minXR) {
            float lift = (minXR - distXR) + dp(4);
            btnX.cy -= lift;
        }
        rsKnobX = rsCenterX;
        rsKnobY = rsCenterY;

        // ================= TOP UTILITY BAR =================
        float utilY = safeTop + dp(18);
        float utilH = dp(17);
        float utilW = dp(36);
        float utilGap = dp(12);

        hudToggle.rx = dp(30);
        hudToggle.ry = utilH;
        hudToggle.cx = rightEdge - hudToggle.rx;
        hudToggle.cy = utilY;

        Control btnStart = controls.get(13);
        btnStart.rx = utilW;
        btnStart.ry = utilH;
        btnStart.cx = hudToggle.cx - hudToggle.rx - utilGap - btnStart.rx;
        btnStart.cy = utilY;

        Control btnBack = controls.get(12);
        btnBack.rx = utilW;
        btnBack.ry = utilH;
        btnBack.cx = btnStart.cx - btnStart.rx - utilGap - btnBack.rx;
        btnBack.cy = utilY;
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        final int action = event.getActionMasked();
        final int actionIndex = event.getActionIndex();
        final int pointerId = event.getPointerId(actionIndex);
        final float slop = dp(8);

        boolean changed = false;
        boolean discreteChange = false;

        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                float x = event.getX(actionIndex);
                float y = event.getY(actionIndex);

                if (hudToggle.hitTest(x, y, slop)) {
                    hudMode = (hudMode + 1) % 3;
                    performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                    if (hudMode == 2) resetInput();
                    else requestImmediateRedraw();
                    return true;
                }

                if (hudMode == 2) return false;

                Control hit = findHitControl(x, y, slop);
                if (hit != null && hit != hudToggle) {
                    hit.pointerId = pointerId;
                    performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                    changed = true;
                    discreteChange = true;
                } else if (rsPointerId == -1 && hitCircle(x, y, rsCenterX, rsCenterY, rsRadius + slop)) {
                    rsPointerId = pointerId;
                    updateRightStick(x, y);
                    changed = true;
                    discreteChange = true;
                } else if (lsPointerId == -1 && x < getWidth() * 0.42f && y > getHeight() * 0.42f) {
                    lsPointerId = pointerId;
                    float minX = lsRadius + dp(14);
                    float maxX = getWidth() * 0.38f;
                    float minY = getHeight() * 0.50f;
                    float maxY = getHeight() - lsRadius - dp(14);
                    lsCenterX = clamp(x, minX, maxX);
                    lsCenterY = clamp(y, minY, maxY);
                    updateLeftStick(x, y);
                    changed = true;
                    discreteChange = true;
                }
                break;
            }

            case MotionEvent.ACTION_MOVE: {
                if (hudMode == 2) return false;
                final int count = event.getPointerCount();
                for (int i = 0; i < count; i++) {
                    int pid = event.getPointerId(i);
                    if (pid == lsPointerId) {
                        updateLeftStick(event.getX(i), event.getY(i));
                        changed = true;
                    } else if (pid == rsPointerId) {
                        updateRightStick(event.getX(i), event.getY(i));
                        changed = true;
                    }
                }
                break;
            }

            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                if (pointerId == lsPointerId) {
                    lsPointerId = -1;
                    lsCenterX = lsRestX;
                    lsCenterY = lsRestY;
                    lsKnobX = lsRestX;
                    lsKnobY = lsRestY;
                    curLx = 0;
                    curLy = 0;
                    changed = true;
                    discreteChange = true;
                }
                if (pointerId == rsPointerId) {
                    rsPointerId = -1;
                    rsKnobX = rsCenterX;
                    rsKnobY = rsCenterY;
                    curRx = 0;
                    curRy = 0;
                    changed = true;
                    discreteChange = true;
                }
                for (Control c : controls) {
                    if (c.pointerId == pointerId) {
                        c.pointerId = -1;
                        changed = true;
                        discreteChange = true;
                    }
                }
                break;
            }

            case MotionEvent.ACTION_CANCEL: {
                resetInput();
                return true;
            }
        }

        if (changed) {
            // Native gamepad input is ALWAYS dispatched immediately (zero latency).
            dispatchState(false);
            if (discreteChange) {
                requestImmediateRedraw();
            } else {
                requestThrottledStickRedraw();
            }
        }
        return true;
    }

    private void requestImmediateRedraw() {
        lastDrawMs = SystemClock.uptimeMillis();
        lastDrawnLsX = lsKnobX;
        lastDrawnLsY = lsKnobY;
        lastDrawnRsX = rsKnobX;
        lastDrawnRsY = rsKnobY;
        invalidate();
    }

    private void requestThrottledStickRedraw() {
        long now = SystemClock.uptimeMillis();
        if (now - lastDrawMs < MOVE_REDRAW_INTERVAL_MS) return;

        float threshSq = dp(2.5f);
        threshSq *= threshSq;
        float dLsX = lsKnobX - lastDrawnLsX;
        float dLsY = lsKnobY - lastDrawnLsY;
        float dRsX = rsKnobX - lastDrawnRsX;
        float dRsY = rsKnobY - lastDrawnRsY;

        if ((dLsX * dLsX + dLsY * dLsY) >= threshSq || (dRsX * dRsX + dRsY * dRsY) >= threshSq) {
            requestImmediateRedraw();
        }
    }

    private Control findHitControl(float x, float y, float slop) {
        Control best = null;
        float bestDistSq = Float.MAX_VALUE;
        for (Control c : controls) {
            if (c.hitTest(x, y, slop)) {
                float dx = x - c.cx;
                float dy = y - c.cy;
                float d2 = dx * dx + dy * dy;
                if (d2 < bestDistSq) {
                    bestDistSq = d2;
                    best = c;
                }
            }
        }
        return best;
    }

    private static boolean hitCircle(float x, float y, float cx, float cy, float r) {
        float dx = x - cx;
        float dy = y - cy;
        return dx * dx + dy * dy <= r * r;
    }

    private void updateLeftStick(float x, float y) {
        float dx = x - lsCenterX;
        float dy = y - lsCenterY;
        float dist = (float) Math.hypot(dx, dy);
        float maxDist = lsRadius * 0.85f;
        if (dist > maxDist && dist > 0.001f) {
            dx = dx / dist * maxDist;
            dy = dy / dist * maxDist;
            dist = maxDist;
        }
        lsKnobX = lsCenterX + dx;
        lsKnobY = lsCenterY + dy;

        float norm = dist / maxDist;
        if (norm < 0.06f) {
            curLx = 0;
            curLy = 0;
            return;
        }
        float scaled = (norm - 0.06f) / 0.94f;
        float ux = dx / dist;
        float uy = dy / dist;
        curLx = clampAxis(Math.round(ux * scaled * 32767.0f));
        curLy = clampAxis(Math.round(-uy * scaled * 32767.0f));
    }

    private void updateRightStick(float x, float y) {
        float dx = x - rsCenterX;
        float dy = y - rsCenterY;
        float dist = (float) Math.hypot(dx, dy);
        float maxDist = rsRadius * 0.85f;
        if (dist > maxDist && dist > 0.001f) {
            dx = dx / dist * maxDist;
            dy = dy / dist * maxDist;
            dist = maxDist;
        }
        rsKnobX = rsCenterX + dx;
        rsKnobY = rsCenterY + dy;

        float norm = dist / maxDist;
        if (norm < 0.10f) {
            curRx = 0;
            curRy = 0;
            return;
        }
        float ux = dx / dist;
        float uy = dy / dist;
        curRx = clampAxis(Math.round(ux * norm * 32767.0f));
        curRy = clampAxis(Math.round(-uy * norm * 32767.0f));
    }

    private void dispatchState(boolean force) {
        int buttons = 0;
        int lt = 0;
        int rt = 0;
        for (Control c : controls) {
            if (c.pointerId == -1) continue;
            if (c.kind == KIND_BUTTON) buttons |= c.mask;
            else if (c.kind == KIND_LT) lt = 255;
            else if (c.kind == KIND_RT) rt = 255;
        }
        if (force || buttons != lastButtons || lt != lastLt || rt != lastRt
                || curLx != lastLx || curLy != lastLy || curRx != lastRx || curRy != lastRy) {
            lastButtons = buttons;
            lastLt = lt;
            lastRt = rt;
            lastLx = curLx;
            lastLy = curLy;
            lastRx = curRx;
            lastRy = curRy;
            if (listener != null) {
                listener.onTouchPadChanged(buttons, lt, rt, curLx, curLy, curRx, curRy);
            }
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        float globalAlpha = (hudMode == 0) ? 1.0f : (hudMode == 1 ? 0.42f : 0.0f);

        if (hudMode != 2) {
            drawAnalogStick(canvas, lsCenterX, lsCenterY, lsRadius, lsKnobX, lsKnobY, lsKnobRadius,
                    lsPointerId != -1, Color.rgb(34, 197, 94), null, globalAlpha);
            drawAnalogStick(canvas, rsCenterX, rsCenterY, rsRadius, rsKnobX, rsKnobY, rsKnobRadius,
                    rsPointerId != -1, Color.rgb(56, 189, 248), "DRIBLE", globalAlpha * 0.90f);

            for (Control c : controls) {
                if (c == hudToggle) continue;
                drawControl(canvas, c, globalAlpha);
            }
        }

        drawHudToggle(canvas, hudMode == 2 ? 0.35f : globalAlpha * 0.85f);
    }

    private void drawHudToggle(Canvas canvas, float alpha) {
        String label = (hudMode == 0) ? "HUD" : (hudMode == 1 ? "HUD ½" : "HUD");
        drawControlWithTitle(canvas, hudToggle, label, alpha);
    }

    private void drawAnalogStick(Canvas canvas, float cx, float cy, float r,
                                 float kx, float ky, float kr,
                                 boolean active, int accent, String label, float alpha) {
        int bgA = Math.round((active ? 105 : 64) * alpha);
        fillPaint.setColor(Color.argb(bgA, 10, 18, 34));
        canvas.drawCircle(cx, cy, r, fillPaint);

        int ringA = Math.round((active ? 225 : 140) * alpha);
        strokePaint.setStrokeWidth(dp(active ? 2.5f : 1.8f));
        strokePaint.setColor(withAlpha(active ? accent : Color.WHITE, ringA));
        canvas.drawCircle(cx, cy, r, strokePaint);

        strokePaint.setStrokeWidth(dp(1.0f));
        strokePaint.setColor(Color.argb(Math.round(55 * alpha), 255, 255, 255));
        canvas.drawCircle(cx, cy, r * 0.50f, strokePaint);

        if (label != null && !active) {
            subPaint.setTextSize(r * 0.22f);
            subPaint.setColor(Color.argb(Math.round(195 * alpha), 226, 232, 240));
            canvas.drawText(label, cx, cy - r * 0.56f, subPaint);
        }

        int knobBgA = Math.round((active ? 220 : 145) * alpha);
        fillPaint.setColor(withAlpha(active ? accent : Color.rgb(226, 232, 240), knobBgA));
        canvas.drawCircle(kx, ky, kr, fillPaint);

        strokePaint.setStrokeWidth(dp(2.0f));
        strokePaint.setColor(Color.argb(Math.round((active ? 245 : 175) * alpha), 255, 255, 255));
        canvas.drawCircle(kx, ky, kr, strokePaint);
    }

    private void drawControl(Canvas canvas, Control c, float alpha) {
        drawControlWithTitle(canvas, c, c.title, alpha);
    }

    private void drawControlWithTitle(Canvas canvas, Control c, String displayTitle, float alpha) {
        boolean pressed = c.pointerId != -1;
        float scale = pressed ? 0.93f : 1.0f;
        float rx = c.rx * scale;
        float ry = c.ry * scale;

        int fillA = Math.round((pressed ? 210 : 108) * alpha);
        int borderA = Math.round((pressed ? 255 : 210) * alpha);
        int textA = Math.round((pressed ? 255 : 242) * alpha);

        int bgColor = pressed
                ? withAlpha(c.accentColor, fillA)
                : Color.argb(fillA, 12, 20, 38);
        int borderColor = withAlpha(c.accentColor, borderA);

        fillPaint.setColor(bgColor);
        strokePaint.setColor(borderColor);
        strokePaint.setStrokeWidth(dp(pressed ? 2.8f : 2.0f));

        if (c.pill) {
            tempRect.set(c.cx - rx, c.cy - ry, c.cx + rx, c.cy + ry);
            canvas.drawRoundRect(tempRect, ry, ry, fillPaint);
            canvas.drawRoundRect(tempRect, ry, ry, strokePaint);
        } else {
            if (pressed) {
                glowPaint.setColor(withAlpha(c.accentColor, Math.round(95 * alpha)));
                glowPaint.setStrokeWidth(dp(6.0f));
                canvas.drawCircle(c.cx, c.cy, rx + dp(3), glowPaint);
            }
            canvas.drawCircle(c.cx, c.cy, rx, fillPaint);
            canvas.drawCircle(c.cx, c.cy, rx, strokePaint);
        }

        if (c.arrowDir != ARROW_NONE) {
            drawArrow(canvas, c.cx, c.cy, rx * 0.42f, c.arrowDir, Color.argb(textA, 255, 255, 255));
            return;
        }

        boolean hasSub = c.subtitle != null && !c.subtitle.isEmpty();
        float titleSize = c.pill
                ? Math.min(ry * 0.78f, dp(13.0f))
                : Math.min(rx * 0.34f, dp(14.0f));
        titlePaint.setTextSize(titleSize);
        titlePaint.setColor(Color.argb(textA, 255, 255, 255));

        if (hasSub) {
            float titleY = c.cy + titleSize * 0.06f;
            canvas.drawText(displayTitle, c.cx, titleY, titlePaint);

            float subSize = Math.min(rx * 0.21f, dp(9.2f));
            subPaint.setTextSize(subSize);
            subPaint.setColor(withAlpha(pressed ? Color.WHITE : c.accentColor, Math.round(235 * alpha)));
            canvas.drawText(c.subtitle, c.cx, titleY + subSize * 1.32f, subPaint);
        } else {
            Paint.FontMetrics fm = titlePaint.getFontMetrics();
            float baseline = c.cy - (fm.ascent + fm.descent) * 0.5f;
            canvas.drawText(displayTitle, c.cx, baseline, titlePaint);
        }
    }

    private void drawArrow(Canvas canvas, float cx, float cy, float size, int dir, int color) {
        arrowPath.reset();
        switch (dir) {
            case ARROW_UP:
                arrowPath.moveTo(cx, cy - size);
                arrowPath.lineTo(cx - size * 0.90f, cy + size * 0.65f);
                arrowPath.lineTo(cx + size * 0.90f, cy + size * 0.65f);
                break;
            case ARROW_DOWN:
                arrowPath.moveTo(cx, cy + size);
                arrowPath.lineTo(cx - size * 0.90f, cy - size * 0.65f);
                arrowPath.lineTo(cx + size * 0.90f, cy - size * 0.65f);
                break;
            case ARROW_LEFT:
                arrowPath.moveTo(cx - size, cy);
                arrowPath.lineTo(cx + size * 0.65f, cy - size * 0.90f);
                arrowPath.lineTo(cx + size * 0.65f, cy + size * 0.90f);
                break;
            case ARROW_RIGHT:
                arrowPath.moveTo(cx + size, cy);
                arrowPath.lineTo(cx - size * 0.65f, cy - size * 0.90f);
                arrowPath.lineTo(cx - size * 0.65f, cy + size * 0.90f);
                break;
            default:
                return;
        }
        arrowPath.close();
        fillPaint.setColor(color);
        canvas.drawPath(arrowPath, fillPaint);
    }

    private static int withAlpha(int color, int alpha) {
        return (color & 0x00FFFFFF) | (Math.max(0, Math.min(255, alpha)) << 24);
    }

    private static float clamp(float v, float lo, float hi) {
        return Math.max(lo, Math.min(hi, v));
    }

    private static int clampAxis(int v) {
        return Math.max(-32768, Math.min(32767, v));
    }
}
