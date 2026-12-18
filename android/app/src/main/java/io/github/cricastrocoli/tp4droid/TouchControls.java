package io.github.cricastrocoli.tp4droid;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

// The on-screen SNES pad: a D-pad, B A Y X, L R, Start, Select and a MENU button (the game's
// options menu). A finger can slide from one button to the next (from accelerating onto the
// nitro, say) and the D-pad follows the thumb in eight directions. The same view is the layout
// editor's canvas (editing): there a touch picks a button and drags it, a pinch resizes it.
// The Mega Drive game gets that console's pad instead (setMegaDrive): a round D-pad, A B C in
// a rising row and Start above them. They send the SNES buttons the game reads as A, B and C
// (src/game.c, mdButtons).
public class TouchControls extends View {
    // The buttons, in the game's TG_BTN_* bits (src/game.h); MENU is the app's own.
    static final int DPAD = 0, B = 1, A = 2, Y = 3, X = 4, L = 5, R = 6, START = 7, SELECT = 8, MENU = 9, KINDS = 10;
    static final int COPY = 100;  // a copy's id: COPY * n + kind
    private static final int BTN_B = 1, BTN_Y = 2, BTN_SELECT = 4, BTN_START = 8, BTN_UP = 16, BTN_DOWN = 32,
            BTN_LEFT = 64, BTN_RIGHT = 128, BTN_A = 256, BTN_X = 512, BTN_L = 1024, BTN_R = 2048;
    private static final int[] MASK = {0, BTN_B, BTN_A, BTN_Y, BTN_X, BTN_L, BTN_R, BTN_START, BTN_SELECT, 0};
    private static final String[] LABEL = {"", "B", "A", "Y", "X", "L", "R", "START", "SELECT", "MENU"};
    // The Super Famicom's colours for the face buttons.
    private static final int[] COLOUR = {Color.WHITE, Color.rgb(250, 200, 40), Color.rgb(230, 50, 50),
            Color.rgb(60, 180, 80), Color.rgb(70, 110, 230), Color.WHITE, Color.WHITE, Color.WHITE, Color.WHITE,
            Color.rgb(255, 160, 70)};
    // The default layout (the user's, 2026-12-17): centre (fraction of the screen), radius (dp)
    // and, optionally, a nudge from that centre in dp, so groups keep their spacing on any screen
    // (A B X Y as a diamond around one point; Start beside Menu). Every pill has the same size.
    private static final float PILL = 25, FACE = 28.8f, DIAMOND = 48;
    private static final float[][] DEFAULT = {
            {0.13f, 0.66f, 59.2f}, {0.87f, 0.66f, FACE, 0, DIAMOND}, {0.87f, 0.66f, FACE, DIAMOND, 0},
            {0.87f, 0.66f, FACE, -DIAMOND, 0}, {0.87f, 0.66f, FACE, 0, -DIAMOND},
            {0.07f, 0.24f, PILL}, {0.93f, 0.24f, PILL}, {0.93f, 0.08f, PILL, -90, 0}, {0.07f, 0.08f, PILL},
            {0.93f, 0.08f, PILL}};
    // The Mega Drive pad's: A, B and C are Y, B and A here; X, L, R and Select aren't on it.
    private static final String[] MD_LABEL = {"", "B", "C", "A", null, null, null, "START", null, "MENU"};
    private static final float MD_FACE = 32.8f;
    private static final float[][] MD_DEFAULT = {
            {0.13f, 0.66f, 62.4f}, {0.84f, 0.66f, MD_FACE}, {0.84f, 0.66f, MD_FACE, 70, -28},
            {0.84f, 0.66f, MD_FACE, -70, 28}, null, null, null, {0.5f, 0.08f, PILL, -45, 0}, null,
            {0.5f, 0.08f, PILL, 45, 0}};
    private boolean md;
    static final int MAX_COPIES = 4;

    static final class Button {
        final int id, kind;
        float x, y;       // centre, fraction of the view
        float ox, oy;     // the default's nudge, dp (0 once placed by hand or loaded)
        float scale = 1f;
        boolean hidden;
        Button(int id, float x, float y) { this.id = id; this.kind = id % COPY; this.x = x; this.y = y; }
        boolean copy() { return id >= COPY; }
    }

    interface Listener {
        void buttons(int mask);
        void menu();
    }

    private final List<Button> buttons = new ArrayList<>();
    private float size = 1f;     // every button's size
    private float opacity = 1f;  // how visible they are
    private final float density;
    private Listener listener;
    private int mask = -1;
    // Each pointer's button (-1: none) and, on the D-pad, its direction bits.
    private final int[] pointerButton = new int[10];
    private final int[] pointerDpad = new int[10];

    // Layout editor.
    private boolean editing;
    private Button selected;
    private Runnable onSelect;
    private float dragDX, dragDY, pinchStart, pinchScale;

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), stroke = new Paint(Paint.ANTI_ALIAS_FLAG),
            label = new Paint(Paint.ANTI_ALIAS_FLAG);

    public TouchControls(Context c) {
        super(c);
        density = c.getResources().getDisplayMetrics().density;
        stroke.setStyle(Paint.Style.STROKE);
        label.setTextAlign(Paint.Align.CENTER);
        label.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD));
        java.util.Arrays.fill(pointerButton, -1);
        setLayout("");
    }

    void setListener(Listener l) { listener = l; }

    // The Mega Drive's pad (before setLayout).
    void setMegaDrive(boolean on) { md = on; setLayout(""); }

    private float[][] places() { return md ? MD_DEFAULT : DEFAULT; }
    private String label(Button b) { return (md ? MD_LABEL : LABEL)[b.kind]; }

    // ---- Layout ----------------------------------------------------------------------------

    // "size opacity;id x y scale hidden;..." ("" = the default).
    void setLayout(String s) {
        buttons.clear();
        size = 1f;
        opacity = 1f;
        for (int k = 0; k < KINDS; k++) {
            float[] at = places()[k];
            if (at == null) continue;
            Button b = new Button(k, at[0], at[1]);
            if (at.length > 3) { b.ox = at[3]; b.oy = at[4]; }
            buttons.add(b);
        }
        if (s != null && !s.isEmpty()) {
            String[] parts = s.split(";");
            try {
                String[] g = parts[0].split(" ");
                size = Float.parseFloat(g[0]);
                opacity = Float.parseFloat(g[1]);
                for (int i = 1; i < parts.length; i++) {
                    String[] p = parts[i].split(" ");
                    int id = Integer.parseInt(p[0]);
                    if (id % COPY >= KINDS || places()[id % COPY] == null) continue;
                    Button b = find(id);
                    if (b == null) { b = new Button(id, 0, 0); buttons.add(b); }
                    b.ox = b.oy = 0;
                    b.x = Float.parseFloat(p[1]);
                    b.y = Float.parseFloat(p[2]);
                    b.scale = Float.parseFloat(p[3]);
                    b.hidden = p[4].equals("1");
                }
            } catch (RuntimeException e) {
                setLayout("");
                return;
            }
        }
        invalidate();
    }

    String layout() {
        StringBuilder s = new StringBuilder(String.format(Locale.ROOT, "%.2f %.2f", size, opacity));
        for (Button b : buttons) {
            s.append(String.format(Locale.ROOT, ";%d %.4f %.4f %.2f %d", b.id, fx(b), fy(b), b.scale, b.hidden ? 1 : 0));
        }
        return s.toString();
    }

    private Button find(int id) {
        for (Button b : buttons) if (b.id == id) return b;
        return null;
    }

    float size() { return size; }
    void setSize(float s) { size = s; invalidate(); }
    float opacity() { return opacity; }
    void setOpacity(float o) { opacity = o; invalidate(); }

    private float radius(Button b) { return places()[b.kind][2] * density * size * b.scale; }

    private static boolean pill(Button b) { return b.kind == L || b.kind == R || b.kind >= START; }

    // A button's centre as a fraction of the view, its nudge included.
    private float fx(Button b) { return b.ox == 0 || getWidth() == 0 ? b.x : b.x + b.ox * density * size / getWidth(); }
    private float fy(Button b) { return b.oy == 0 || getHeight() == 0 ? b.y : b.y + b.oy * density * size / getHeight(); }

    // Where a button is drawn: its place on the screen (a fraction of each side), moved in just
    // enough to stay whole (buttons are sized in dp, so on a narrower screen the edge ones would
    // stick out).
    private float cx(Button b) {
        float half = pill(b) ? radius(b) * 1.5f : radius(b), edge = 4 * density, w = getWidth();
        return w <= 2 * (half + edge) ? w / 2 : Math.max(half + edge, Math.min(w - half - edge, fx(b) * w));
    }

    private float cy(Button b) {
        float half = pill(b) ? radius(b) * 0.62f : radius(b), edge = 4 * density, h = getHeight();
        return h <= 2 * (half + edge) ? h / 2 : Math.max(half + edge, Math.min(h - half - edge, fy(b) * h));
    }

    // ---- Editor ----------------------------------------------------------------------------

    void setEditing(boolean e, Runnable onSelect) { editing = e; this.onSelect = onSelect; invalidate(); }
    Button selected() { return selected; }
    String name(Button b) { return b.kind == DPAD ? "D-PAD" : label(b); }

    void scaleSelected(float step) {
        if (selected == null) return;
        selected.scale = Math.max(0.6f, Math.min(2f, selected.scale + step));
        invalidate();
    }

    // Hides a button, shows a hidden one, or removes a copy.
    void toggleSelected() {
        if (selected == null) return;
        if (selected.copy()) { buttons.remove(selected); selected = null; }
        else selected.hidden = !selected.hidden;
        invalidate();
    }

    boolean canCopy() {
        if (selected == null || selected.kind == MENU) return false;
        int n = 0;
        for (Button b : buttons) if (b.kind == selected.kind && b.copy()) n++;
        return n < MAX_COPIES;
    }

    // A copy of the picked button, beside it (towards the middle of the screen).
    void copySelected() {
        if (!canCopy()) return;
        int n = 1;
        while (find(COPY * n + selected.kind) != null) n++;
        float dx = (selected.x < 0.5f ? 1 : -1) * radius(selected) * 2.4f / Math.max(1, getWidth());
        Button c = new Button(COPY * n + selected.kind, fx(selected) + dx, fy(selected));
        c.scale = selected.scale;
        buttons.add(c);
        selected = c;
        invalidate();
        if (onSelect != null) onSelect.run();
    }

    // ---- Drawing ---------------------------------------------------------------------------

    @Override
    protected void onDraw(Canvas c) {
        for (Button b : buttons) {
            if (b.hidden && !editing) continue;
            float alpha = (b.hidden ? 0.3f : 1f) * Math.min(1f, opacity);
            boolean pressed = !editing && isPressed(b);
            float r = radius(b), cx = cx(b), cy = cy(b);
            stroke.setStrokeWidth(2.5f * density);
            if (b.kind == DPAD) drawDpad(c, b, cx, cy, r, alpha);
            else {
                int col = md && b.kind != MENU ? Color.WHITE : COLOUR[b.kind];
                fill.setColor(pressed ? withAlpha(col, 0.55f * alpha) : Color.argb(Math.min(255, (int) ((md ? 120 : 70) * alpha * opacity)), 0, 0, 0));
                stroke.setColor(withAlpha(b.kind <= X ? col : Color.WHITE, 0.75f * alpha));
                if (b.kind == L || b.kind == R || b.kind >= START) {
                    RectF rect = new RectF(cx - r * 1.5f, cy - r * 0.62f, cx + r * 1.5f, cy + r * 0.62f);
                    c.drawRoundRect(rect, r * 0.62f, r * 0.62f, fill);
                    c.drawRoundRect(rect, r * 0.62f, r * 0.62f, stroke);
                } else {
                    c.drawCircle(cx, cy, r, fill);
                    c.drawCircle(cx, cy, r, stroke);
                    if (md) {  // the buttons' dished top
                        stroke.setStrokeWidth(1.2f * density);
                        stroke.setColor(withAlpha(col, 0.3f * alpha));
                        c.drawCircle(cx, cy, r * 0.8f, stroke);
                    }
                }
                label.setColor(withAlpha(Color.WHITE, 0.9f * alpha));
                label.setTextSize(b.kind >= START ? r * 0.55f : r * 0.8f);
                c.drawText(label(b), cx, cy + label.getTextSize() * 0.35f, label);
            }
            if (editing && b == selected) {
                stroke.setColor(Color.rgb(255, 160, 70));
                stroke.setStrokeWidth(4 * density);
                float rr = b.kind == L || b.kind == R || b.kind >= START ? r * 1.6f : r * 1.12f;
                c.drawCircle(cx, cy, rr, stroke);
            }
        }
    }

    private void drawDpad(Canvas c, Button b, float cx, float cy, float r, float alpha) {
        int dir = 0;
        for (int i = 0; i < pointerButton.length; i++) if (pointerButton[i] == b.id) dir |= pointerDpad[i];
        float w = r * 0.36f;
        if (md) {  // the cross on a round base
            fill.setColor(Color.argb(Math.min(255, (int) (70 * alpha * opacity)), 0, 0, 0));
            c.drawCircle(cx, cy, r, fill);
            stroke.setColor(withAlpha(Color.WHITE, 0.45f * alpha));
            c.drawCircle(cx, cy, r, stroke);
            r *= 0.86f;
            w = r * 0.34f;
        }
        Path p = new Path();
        p.addRoundRect(new RectF(cx - w, cy - r, cx + w, cy + r), w * 0.4f, w * 0.4f, Path.Direction.CW);
        p.addRoundRect(new RectF(cx - r, cy - w, cx + r, cy + w), w * 0.4f, w * 0.4f, Path.Direction.CW);
        p.setFillType(Path.FillType.WINDING);
        fill.setColor(Color.argb((int) (70 * alpha * opacity), 0, 0, 0));
        c.drawPath(p, fill);
        stroke.setColor(withAlpha(Color.WHITE, 0.7f * alpha));
        c.drawRoundRect(new RectF(cx - w, cy - r, cx + w, cy + r), w * 0.4f, w * 0.4f, stroke);
        c.drawRoundRect(new RectF(cx - r, cy - w, cx + r, cy + w), w * 0.4f, w * 0.4f, stroke);
        fill.setColor(withAlpha(Color.rgb(255, 160, 70), 0.6f * alpha));
        if ((dir & BTN_UP) != 0) c.drawRect(cx - w, cy - r, cx + w, cy - w, fill);
        if ((dir & BTN_DOWN) != 0) c.drawRect(cx - w, cy + w, cx + w, cy + r, fill);
        if ((dir & BTN_LEFT) != 0) c.drawRect(cx - r, cy - w, cx - w, cy + w, fill);
        if ((dir & BTN_RIGHT) != 0) c.drawRect(cx + w, cy - w, cx + r, cy + w, fill);
    }

    private static int withAlpha(int colour, float a) {
        return Color.argb(Math.max(0, Math.min(255, (int) (255 * a))), Color.red(colour), Color.green(colour), Color.blue(colour));
    }

    private boolean isPressed(Button b) {
        for (int p : pointerButton) if (p == b.id) return true;
        return false;
    }

    // ---- Touch -----------------------------------------------------------------------------

    // The button under a point: the nearest within reach (a little beyond its edge).
    private Button hit(float x, float y) {
        Button best = null;
        float bestD = Float.MAX_VALUE;
        for (Button b : buttons) {
            if (b.hidden && !editing) continue;
            float r = radius(b);
            float rx = b.kind == L || b.kind == R || b.kind >= START ? r * 1.6f : r;
            float dx = (x - cx(b)) / rx, dy = (y - cy(b)) / (b.kind == L || b.kind == R || b.kind >= START ? r * 0.8f : r);
            float d = dx * dx + dy * dy;
            if (d < 1.5f && d < bestD) { best = b; bestD = d; }
        }
        return best;
    }

    private int dpadBits(Button b, float x, float y) {
        float dx = x - cx(b), dy = y - cy(b);
        float dead = radius(b) * 0.22f;
        if (dx * dx + dy * dy < dead * dead) return 0;
        double a = Math.toDegrees(Math.atan2(dy, dx));  // 0 right, 90 down
        int bits = 0;
        if (a > -67.5 && a < 67.5) bits |= BTN_RIGHT;
        if (a > 22.5 && a < 157.5) bits |= BTN_DOWN;
        if (a > 112.5 || a < -112.5) bits |= BTN_LEFT;
        if (a > -157.5 && a < -22.5) bits |= BTN_UP;
        return bits;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (editing) return editTouch(e);
        int action = e.getActionMasked();
        int idx = e.getActionIndex();
        for (int i = 0; i < e.getPointerCount(); i++) {
            int id = e.getPointerId(i);
            if (id >= pointerButton.length) continue;
            boolean up = (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) && i == idx;
            boolean down = (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) && i == idx;
            if (action == MotionEvent.ACTION_CANCEL || up) {
                pointerButton[id] = -1;
                pointerDpad[id] = 0;
                continue;
            }
            float x = e.getX(i), y = e.getY(i);
            Button cur = pointerButton[id] >= 0 ? find(pointerButton[id]) : null;
            if (cur != null && cur.kind == DPAD) {
                pointerDpad[id] = dpadBits(cur, x, y);  // the thumb stays on the D-pad
                continue;
            }
            if (!down && action != MotionEvent.ACTION_MOVE) continue;
            Button b = hit(x, y);
            if (b != null && b.kind == MENU) {
                if (down && listener != null) listener.menu();
                pointerButton[id] = -1;
                continue;
            }
            if (b != null && b.kind == DPAD && !down && cur != null) b = cur;  // sliding doesn't grab the D-pad
            pointerButton[id] = b == null ? -1 : b.id;
            pointerDpad[id] = b != null && b.kind == DPAD ? dpadBits(b, x, y) : 0;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
            java.util.Arrays.fill(pointerButton, -1);
            java.util.Arrays.fill(pointerDpad, 0);
        }
        send();
        return true;
    }

    private void send() {
        int m = 0;
        for (int i = 0; i < pointerButton.length; i++) {
            if (pointerButton[i] < 0) continue;
            Button b = find(pointerButton[i]);
            if (b != null) m |= b.kind == DPAD ? pointerDpad[i] : MASK[b.kind];
        }
        if (m != mask) {
            mask = m;
            if (listener != null) listener.buttons(m);
            invalidate();
        }
    }

    // Lets go of everything (the controls hidden, the app paused).
    void releaseAll() {
        java.util.Arrays.fill(pointerButton, -1);
        java.util.Arrays.fill(pointerDpad, 0);
        send();
    }

    private boolean editTouch(MotionEvent e) {
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                Button b = hit(e.getX(), e.getY());
                selected = b;
                if (b != null) {
                    dragDX = cx(b) - e.getX();
                    dragDY = cy(b) - e.getY();
                }
                if (onSelect != null) onSelect.run();
                break;
            }
            case MotionEvent.ACTION_POINTER_DOWN:
                if (selected != null && e.getPointerCount() == 2) {
                    pinchStart = spread(e);
                    pinchScale = selected.scale;
                }
                break;
            case MotionEvent.ACTION_MOVE:
                if (selected == null) break;
                if (e.getPointerCount() >= 2 && pinchStart > 0) {
                    selected.scale = Math.max(0.6f, Math.min(2f, pinchScale * spread(e) / pinchStart));
                    if (onSelect != null) onSelect.run();
                } else if (e.getPointerCount() == 1) {
                    selected.ox = selected.oy = 0;
                    selected.x = Math.max(0.02f, Math.min(0.98f, (e.getX() + dragDX) / getWidth()));
                    selected.y = Math.max(0.03f, Math.min(0.97f, (e.getY() + dragDY) / getHeight()));
                }
                break;
            case MotionEvent.ACTION_POINTER_UP:
                pinchStart = 0;
                // The finger left keeps dragging without a jump.
                if (selected != null) {
                    int keep = e.getActionIndex() == 0 ? 1 : 0;
                    dragDX = cx(selected) - e.getX(keep);
                    dragDY = cy(selected) - e.getY(keep);
                }
                break;
            default:
                break;
        }
        invalidate();
        return true;
    }

    private static float spread(MotionEvent e) {
        float dx = e.getX(0) - e.getX(1), dy = e.getY(0) - e.getY(1);
        return (float) Math.sqrt(dx * dx + dy * dy);
    }
}
