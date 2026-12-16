package io.github.cricastrocoli.tp4droid;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.libsdl.app.R;

// The opening screen: credits for the port and the free software it is built on, and the
// trademark notice, shown when the launcher's Play starts the game (the game's ROM path
// and the touch settings go on to it as extras). Any button or a tap
// continues; it also moves on by itself. The Mega Drive game, made apart from the SNES ones,
// has its own credits and colours. The launcher's settings go on to the game.
public class CreditsActivity extends Activity {
    private static final long AUTO_CONTINUE_MS = 15000;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean done;
    private float uiScale = 1f;  // as in the launcher: smaller on screens under 450 x 820 dp

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        android.util.DisplayMetrics m = new android.util.DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(m);
        uiScale = Math.max(0.7f, Math.min(1f, Math.min(Math.min(m.widthPixels, m.heightPixels) / m.density / 450f,
                Math.max(m.widthPixels, m.heightPixels) / m.density / 820f)));
        String rom = getIntent().getStringExtra(GameActivity.EXTRA_ROM);
        boolean md = rom != null && Roms.isMdFile(rom);
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER);
        column.setBackgroundColor(md ? Color.rgb(8, 10, 22) : Color.rgb(18, 9, 32));
        int accent = md ? Color.rgb(90, 160, 255) : Color.rgb(255, 160, 70);
        int pad = dp(48);
        column.setPadding(pad, dp(28), pad, dp(28));

        android.widget.ImageView logo = new android.widget.ImageView(this);
        android.graphics.drawable.BitmapDrawable art = (android.graphics.drawable.BitmapDrawable) getDrawable(R.drawable.logo);
        if (art != null) art.setFilterBitmap(false);  // sharp pixels
        logo.setImageDrawable(art);
        logo.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dp(96), dp(96));
        lp.gravity = Gravity.CENTER_HORIZONTAL;
        lp.bottomMargin = dp(10);
        column.addView(logo, lp);
        column.addView(text(R.string.credits_title, 30, Color.rgb(250, 240, 230), true, 0));
        if (md) column.addView(text(R.string.credits_md_title, 17, accent, true, dp(4)));
        column.addView(text(md ? R.string.credits_md_port : R.string.credits_port, 16, Color.rgb(236, 222, 230), false, dp(14)));
        column.addView(text(R.string.credits_built_on_title, 14, accent, true, dp(26)));
        column.addView(text(md ? R.string.credits_md_built_on : R.string.credits_built_on, 13, Color.rgb(200, 186, 210), false, dp(6)));
        column.addView(text(md ? R.string.credits_md_notice : R.string.credits_notice, 12, Color.rgb(150, 136, 165), false, dp(22)));
        TextView cont = text(R.string.credits_continue, 13, Color.rgb(250, 240, 230), true, dp(26));
        column.addView(cont);
        cont.animate().alpha(0.35f).setDuration(900).withEndAction(new Runnable() {
            @Override public void run() {
                if (done) return;
                float next = cont.getAlpha() < 0.5f ? 1f : 0.35f;
                cont.animate().alpha(next).setDuration(900).withEndAction(this);
            }
        });

        setContentView(column);
        hideSystemBars();
        column.setAlpha(0f);
        column.animate().alpha(1f).setDuration(500);
        handler.postDelayed(this::startGame, AUTO_CONTINUE_MS);
    }

    private TextView text(int id, int sp, int color, boolean bold, int topMargin) {
        TextView t = new TextView(this);
        t.setText(id);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp * uiScale);
        t.setTextColor(color);
        t.setGravity(Gravity.CENTER);
        t.setLineSpacing(0, 1.25f);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = topMargin;
        t.setLayoutParams(lp);
        return t;
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density * uiScale);
    }

    private void hideSystemBars() {
        if (android.os.Build.VERSION.SDK_INT >= 30) {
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

    private void startGame() {
        if (done) return;
        done = true;
        handler.removeCallbacksAndMessages(null);
        Intent game = new Intent(this, GameActivity.class);
        if (getIntent().getExtras() != null) game.putExtras(getIntent().getExtras());
        startActivity(game);
        overridePendingTransition(android.R.anim.fade_in, android.R.anim.fade_out);
        finish();
    }

    // Any controller or keyboard button continues (on release, so the press doesn't reach
    // the game), as does a tap.
    @Override
    public boolean onKeyUp(int keyCode, KeyEvent event) {
        startGame();
        return true;
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        return true;
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (event.getAction() == MotionEvent.ACTION_UP) startGame();
        return true;
    }
}
