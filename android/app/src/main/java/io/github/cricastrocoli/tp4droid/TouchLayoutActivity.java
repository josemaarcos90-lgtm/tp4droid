package io.github.cricastrocoli.tp4droid;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.libsdl.app.R;

// The touch controls' layout editor: the controls as in a race, over a racing scene, to drag
// where they suit the player's hands, size one by one (pinch, or the − / + buttons), hide,
// duplicate and make more or less visible. Save keeps it for the next race; Cancel or Back
// leaves the layout as it was. The Mega Drive game, when it is the launcher's chosen one,
// has its own buttons and layout.
public class TouchLayoutActivity extends Activity {
    private static final int GOLD = LauncherActivity.ACCENT, INK = LauncherActivity.INK,
            INK_DIM = LauncherActivity.INK_DIM, PANEL = Color.argb(225, 26, 12, 44);  // the launcher's
    private static final float[] OPACITIES = {0.5f, 0.75f, 1f, 1.5f, 2f, 3f};

    private final Handler ui = new Handler(Looper.getMainLooper());
    private TouchControls controls;
    private TextView sizeLabel, opacityLabel, hint, hideButton, copyButton;
    private float density;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        density = getResources().getDisplayMetrics().density;
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);

        // A racing scene behind the controls (the app's banner), so they can see what the
        // buttons cover.
        ImageView back = new ImageView(this);
        back.setScaleType(ImageView.ScaleType.CENTER_CROP);
        back.setAlpha(0.75f);
        android.graphics.drawable.BitmapDrawable art = (android.graphics.drawable.BitmapDrawable) getDrawable(R.drawable.banner);
        if (art != null) art.setFilterBitmap(false);
        back.setImageDrawable(art);
        root.addView(back, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));

        Prefs prefs = new Prefs(this);
        controls = new TouchControls(this);
        boolean md = prefs.selected() == Roms.MD_TG2;
        controls.setMegaDrive(md);
        controls.setLayout(prefs.layout(md));
        controls.setEditing(true, this::update);
        root.addView(controls, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));

        // The panel: in the middle at the top, clear of the D-pad (left), the face buttons
        // (right), L and R (top corners) and Start and Select (bottom).
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        int p = dp(12);
        panel.setPadding(p, dp(8), p, dp(8));
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(14));
        bg.setColor(PANEL);
        panel.setBackground(bg);

        // The title is the panel's handle: drag it to see what's under the panel.
        TextView title = text("✥  " + getString(R.string.layout_title) + (md ? " · " + getString(R.string.console_md) : ""), 17, INK, true);
        panel.addView(title);
        hint = text(getString(R.string.layout_hint), 12, INK_DIM, false);
        hint.setPadding(0, dp(2), 0, dp(8));
        hint.setMaxWidth(dp(250));
        panel.addView(hint);

        sizeLabel = text("", 14, INK, false);
        panel.addView(stepper(R.string.layout_size, sizeLabel, v -> {
            controls.scaleSelected(-0.1f);
            update();
        }, v -> {
            controls.scaleSelected(0.1f);
            update();
        }));
        opacityLabel = text("", 14, INK, false);
        panel.addView(stepper(R.string.layout_opacity, opacityLabel, v -> stepOpacity(-1), v -> stepOpacity(1)));

        LinearLayout actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        actions.setPadding(0, dp(8), 0, 0);
        // Hide or show the picked button, or remove a copy.
        hideButton = button(getString(R.string.layout_hide), false, v -> {
            controls.toggleSelected();
            update();
        });
        // A second one of the picked button (accelerate on both sides, say).
        copyButton = button(getString(R.string.layout_duplicate), false, v -> {
            controls.copySelected();
            update();
        });
        // The picked button's own row, above the panel's.
        LinearLayout picked = new LinearLayout(this);
        picked.setOrientation(LinearLayout.HORIZONTAL);
        picked.setPadding(0, dp(6), 0, 0);
        picked.addView(hideButton);
        picked.addView(copyButton);
        panel.addView(picked);
        actions.addView(button(getString(R.string.layout_reset), false, v -> {
            controls.setLayout("");
            update();
        }));
        actions.addView(button(getString(android.R.string.cancel), false, v -> finish()));
        actions.addView(button(getString(R.string.layout_save), true, v -> {
            prefs.setLayout(md, controls.layout());
            finish();
        }));
        panel.addView(actions);

        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.START);
        lp.leftMargin = dp(215);
        lp.topMargin = dp(62);
        root.addView(panel, lp);
        title.setOnTouchListener(new View.OnTouchListener() {
            float startX, startY;
            int left, top;

            @Override
            public boolean onTouch(View v, android.view.MotionEvent e) {
                switch (e.getActionMasked()) {
                    case android.view.MotionEvent.ACTION_DOWN:
                        startX = e.getRawX();
                        startY = e.getRawY();
                        left = lp.leftMargin;
                        top = lp.topMargin;
                        return true;
                    case android.view.MotionEvent.ACTION_MOVE:
                        lp.leftMargin = Math.max(0, Math.min(root.getWidth() - panel.getWidth(),
                                left + Math.round(e.getRawX() - startX)));
                        lp.topMargin = Math.max(0, Math.min(root.getHeight() - panel.getHeight(),
                                top + Math.round(e.getRawY() - startY)));
                        panel.setLayoutParams(lp);
                        return true;
                }
                return true;
            }
        });

        setContentView(root);
        hideSystemBars();
        update();
    }

    @Override
    protected void onResume() {
        super.onResume();
        hideSystemBars();
    }

    private void stepOpacity(int step) {
        int i = 0;
        float o = controls.opacity();
        for (int k = 0; k < OPACITIES.length; k++) if (Math.abs(OPACITIES[k] - o) < Math.abs(OPACITIES[i] - o)) i = k;
        i = Math.max(0, Math.min(OPACITIES.length - 1, i + step));
        controls.setOpacity(OPACITIES[i]);
        update();
    }

    private void update() {
        TouchControls.Button b = controls.selected();
        sizeLabel.setText(b != null ? controls.name(b) + "  " + Math.round(b.scale * 100) + "%"
                : getString(R.string.layout_pick));
        opacityLabel.setText(Math.round(controls.opacity() * 100) + "%");
        hideButton.setText(b != null && b.copy() ? R.string.layout_remove
                : b != null && b.hidden ? R.string.layout_show : R.string.layout_hide);
        boolean copyable = controls.canCopy();
        copyButton.setEnabled(copyable);
        copyButton.setAlpha(copyable ? 1f : 0.4f);
        hideButton.setEnabled(b != null);
        hideButton.setAlpha(b != null ? 1f : 0.4f);
    }

    private LinearLayout stepper(int label, TextView value, View.OnClickListener minus, View.OnClickListener plus) {
        LinearLayout r = new LinearLayout(this);
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setPadding(0, dp(3), 0, dp(3));
        TextView l = text(getString(label), 14, INK_DIM, false);
        r.addView(l, new LinearLayout.LayoutParams(dp(92), ViewGroup.LayoutParams.WRAP_CONTENT));
        r.addView(button("−", false, minus));
        value.setGravity(Gravity.CENTER);
        r.addView(value, new LinearLayout.LayoutParams(dp(110), ViewGroup.LayoutParams.WRAP_CONTENT));
        r.addView(button("+", false, plus));
        return r;
    }

    private TextView button(String s, boolean primary, View.OnClickListener click) {
        TextView b = text(s, 15, primary ? Color.rgb(30, 26, 18) : GOLD, true);
        b.setGravity(Gravity.CENTER);
        b.setPadding(dp(14), dp(7), dp(14), dp(7));
        b.setMinWidth(dp(40));
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(10));
        bg.setColor(primary ? GOLD : Color.argb(60, 214, 170, 82));
        b.setBackground(bg);
        b.setOnClickListener(click);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.rightMargin = dp(6);
        b.setLayoutParams(lp);
        return b;
    }

    private TextView text(String s, int sp, int colour, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(colour);
        if (bold) t.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD));
        return t;
    }

    private int dp(float v) {
        return Math.round(v * density);
    }

    private void hideSystemBars() {
        if (Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.hide(WindowInsets.Type.systemBars());
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }
}
