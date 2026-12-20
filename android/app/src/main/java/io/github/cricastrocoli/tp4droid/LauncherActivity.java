package io.github.cricastrocoli.tp4droid;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.RenderEffect;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.libsdl.app.R;

// The launcher: the games' ROMs (import), settings and controls before playing. Pages: home,
// settings (gameplay and video), controls, about. Works with a controller (D-pad to move, A to
// select, B to go back, left/right to change a setting, LB / RB to switch games) and by touch.
public class LauncherActivity extends Activity {
    private static final int REQ_IMPORT = 1;

    // Colours: the logo's sunset.
    static final int INK = Color.rgb(250, 240, 232);
    static final int INK_DIM = Color.rgb(196, 180, 206);
    static final int ACCENT = Color.rgb(255, 160, 70);
    private static final int ACCENT_DARK = Color.rgb(170, 70, 20);
    private static final int CARD = Color.argb(214, 30, 14, 50);
    private static final int CARD_FOCUS = Color.rgb(255, 242, 228);
    private static final int TEXT_ON_FOCUS = Color.rgb(40, 16, 50);
    private static final int OK = Color.rgb(120, 220, 140);
    private static final int WARN = Color.rgb(255, 190, 90);

    static final String GITHUB_URL = "https://github.com/cricastrocoli/tp4droid";
    static final String YOUTUBE_URL = "https://www.youtube.com/@cricas";

    private enum Page { HOME, SETTINGS, CONTROLS, NET, ABOUT, CHEEVOS, SLOTS }

    private final Handler ui = new Handler(Looper.getMainLooper());
    private Prefs prefs;
    private FrameLayout pageHolder;
    private TextView statusText, statusDot;
    private LinearLayout hints;
    private Page page = Page.HOME;
    private float uiScale = 1f;
    private View defaultFocus, backArrow, pageHead;
    private boolean importing;
    // The 2-player page: the races found on the network, and the list that shows them.
    private NetLobby lobby;
    private LinearLayout netList;
    private String netShown = "";

    // Controls page: the SNES button waiting for a gamepad button (-1: none).
    private int capturing = -1;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        prefs = new Prefs(this);
        DisplayMetrics m = new DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(m);
        int w = Math.max(m.widthPixels, m.heightPixels), h = Math.min(m.widthPixels, m.heightPixels);
        // Laid out for a handheld's screen (about 450 x 820 dp, the Retroid Pocket 6); smaller
        // ones get the whole interface scaled down rather than cut off.
        uiScale = Math.max(0.7f, Math.min(1f, Math.min(h / m.density / 450f, w / m.density / 820f)));

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.rgb(18, 9, 32));
        ImageView background = new ImageView(this);
        background.setScaleType(ImageView.ScaleType.CENTER_CROP);
        BitmapDrawable art = (BitmapDrawable) getDrawable(R.drawable.banner);
        if (art != null) art.setFilterBitmap(false);
        background.setImageDrawable(art);
        if (Build.VERSION.SDK_INT >= 31)
            background.setRenderEffect(RenderEffect.createBlurEffect(dp(2), dp(2), Shader.TileMode.CLAMP));
        background.setAlpha(0.7f);
        root.addView(background, match());
        View shade = new View(this);
        shade.setBackground(new GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT,
                new int[]{Color.argb(235, 16, 6, 30), Color.argb(150, 16, 6, 30), Color.argb(205, 16, 6, 30)}));
        root.addView(shade, match());

        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(dp(32), dp(20), dp(32), dp(16));
        root.addView(column, match());

        // Header: the logo and the name; the ROMs' status on the right.
        LinearLayout header = row();
        ImageView logo = new ImageView(this);
        BitmapDrawable logoArt = (BitmapDrawable) getDrawable(R.drawable.logo);
        if (logoArt != null) logoArt.setFilterBitmap(false);
        logo.setImageDrawable(logoArt);
        header.addView(logo, new LinearLayout.LayoutParams(dp(42), dp(42)));
        TextView name = text("TP4Droid", 24, INK, true);
        name.setPadding(dp(12), 0, 0, 0);
        header.addView(name);
        TextView nameSub = text(getString(R.string.tagline), 13, ACCENT, true);
        nameSub.setPadding(dp(10), dp(6), 0, 0);
        nameSub.setLetterSpacing(0.2f);
        header.addView(nameSub);
        header.addView(new View(this), new LinearLayout.LayoutParams(0, 1, 1));
        // A newer version on GitHub (see UpdateCheck): a notice before the ROMs' status.
        updateSlot = new FrameLayout(this);
        updateSlot.setPadding(0, 0, dp(14), 0);
        header.addView(updateSlot);
        statusDot = text("●", 12, OK, false);
        header.addView(statusDot);
        statusText = text("", 14, INK_DIM, false);
        statusText.setPadding(dp(8), 0, 0, 0);
        header.addView(statusText);
        column.addView(header);

        pageHolder = new FrameLayout(this);
        pageHolder.setPadding(dp(8), dp(6), dp(8), dp(6));
        // A focused tile grows a little past its place: its outline isn't cut at the page's edges.
        pageHolder.setClipChildren(false);
        pageHolder.setClipToPadding(false);
        column.setClipChildren(false);
        column.setClipToPadding(false);
        column.addView(pageHolder, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        // Footer: controller hints, the credit, links and version.
        LinearLayout footer = row();
        hints = row();
        footer.addView(hints);
        TextView madeBy = text("", 13, INK_DIM, false);
        madeBy.setText(getText(R.string.made_by));
        madeBy.setPadding(0, 0, dp(10), 0);
        madeBy.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
        madeBy.setSingleLine(true);
        madeBy.setEllipsize(android.text.TextUtils.TruncateAt.END);
        footer.addView(madeBy, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        footer.addView(link(R.drawable.ic_github, true, getString(R.string.link_github), GITHUB_URL));
        footer.addView(link(R.drawable.ic_youtube, false, getString(R.string.link_youtube), YOUTUBE_URL));
        TextView ver = text("v" + version(), 12, INK_DIM, false);
        ver.setPadding(dp(6), 0, 0, 0);
        footer.addView(ver);
        column.addView(footer);

        setContentView(root);
        hideSystemBars();
        showPage(Page.HOME);
        android.content.IntentFilter installFilter = new android.content.IntentFilter(ACTION_INSTALL_STATUS);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(installStatus, installFilter, RECEIVER_NOT_EXPORTED);
        else registerReceiver(installStatus, installFilter);
    }

    @Override
    protected void onDestroy() {
        unregisterReceiver(installStatus);
        super.onDestroy();
    }

    @Override
    protected void onStart() {
        super.onStart();
        ((android.hardware.input.InputManager) getSystemService(INPUT_SERVICE)).registerInputDeviceListener(devices, ui);
    }

    @Override
    protected void onStop() {
        ((android.hardware.input.InputManager) getSystemService(INPUT_SERVICE)).unregisterInputDeviceListener(devices);
        super.onStop();
    }

    @Override
    protected void onResume() {
        super.onResume();
        hideSystemBars();
        // The game may have changed its options (its menu writes settings.txt).
        prefs.load();
        if (page != Page.HOME || !importing) showPage(page);
        // Back from Android's confirmation without the update (cancelled; it doesn't always
        // say so): the notice offers it again.
        if (updating && confirmShown) {
            updating = false;
            confirmShown = false;
        }
        showUpdate();
        // At most once a day; when a newer version turns up, the header shows it.
        UpdateCheck.checkIfDue(this, () -> ui.post(() -> { if (!isFinishing()) showUpdate(); }));
    }

    // ---- Updating --------------------------------------------------------------------------
    //
    // The update notice shows what's new, then downloads the new release's APK into Android's
    // installer (UpdateCheck), with the progress in the notice; Android then asks the player to
    // confirm (the first time, also to let this app install apps). Without an APK in the
    // release, or if anything fails, it opens the release's page instead.

    private static final String ACTION_INSTALL_STATUS = "io.github.cricastrocoli.tp4droid.INSTALL_STATUS";
    private FrameLayout updateSlot;
    private boolean updating;
    private boolean confirmShown;  // Android's install confirmation is (or was) up
    private String[] updateInfo;

    private void showUpdate() {
        if (updating || updateSlot == null) return;
        updateSlot.removeAllViews();
        String[] update = UpdateCheck.available(this, version());
        if (update == null) return;
        LinearLayout u = row();
        u.setPadding(dp(10), dp(5), dp(12), dp(5));
        ImageView i = new ImageView(this);
        i.setImageResource(R.drawable.ic_github);
        i.setColorFilter(INK);
        i.setAdjustViewBounds(true);
        u.addView(i, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(16)));
        TextView label = text(getString(R.string.update_available, update[0]), 13, ACCENT, true);
        label.setPadding(dp(7), 0, 0, 0);
        u.addView(label);
        u.setContentDescription(label.getText());
        focusable(u, new TextView[]{label}, v -> whatsNew(update, label));
        updateSlot.addView(u, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
    }

    private final android.content.BroadcastReceiver installStatus = new android.content.BroadcastReceiver() {
        @Override
        public void onReceive(android.content.Context c, Intent intent) {
            int status = intent.getIntExtra(android.content.pm.PackageInstaller.EXTRA_STATUS, -999);
            if (status == android.content.pm.PackageInstaller.STATUS_PENDING_USER_ACTION) {
                Intent confirm = intent.getParcelableExtra(Intent.EXTRA_INTENT);
                if (confirm != null) {
                    confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    startActivity(confirm);
                    confirmShown = true;
                }
            } else if (status != android.content.pm.PackageInstaller.STATUS_SUCCESS) {
                // Cancelled by the player, or refused: back to the notice.
                updating = false;
                showUpdate();
                if (status != android.content.pm.PackageInstaller.STATUS_FAILURE_ABORTED) {
                    android.util.Log.w("TP4Droid", "update install: " + status + " "
                            + intent.getStringExtra(android.content.pm.PackageInstaller.EXTRA_STATUS_MESSAGE));
                    updateFailed();
                }
            }
        }
    };

    // Before updating: what's new in that version (its release notes), with Update and Not now.
    private void whatsNew(String[] update, TextView label) {
        if (updating) return;
        String notes = UpdateCheck.notes(this);
        if (notes == null) { startUpdate(update, label); return; }
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(getString(R.string.update_whats_new, update[0]))
                .setMessage(android.text.Html.fromHtml(notes, android.text.Html.FROM_HTML_MODE_LEGACY))
                .setPositiveButton(R.string.update_now, (d, w) -> startUpdate(update, label))
                .setNegativeButton(R.string.update_later, null)
                .show();
    }

    private void startUpdate(String[] update, TextView label) {
        if (updating) return;
        updateInfo = update;
        if (update[2] == null) { openLink(update[1]); return; }
        updating = true;
        label.setText(getString(R.string.update_downloading, update[0], 0));
        Intent status = new Intent(ACTION_INSTALL_STATUS).setPackage(getPackageName());
        int flags = android.app.PendingIntent.FLAG_UPDATE_CURRENT
                | (Build.VERSION.SDK_INT >= 31 ? android.app.PendingIntent.FLAG_MUTABLE : 0);
        android.content.IntentSender sender = android.app.PendingIntent.getBroadcast(this, 0, status, flags).getIntentSender();
        new Thread(() -> {
            try {
                UpdateCheck.install(this, update[2], sender, percent -> ui.post(() ->
                        label.setText(getString(R.string.update_downloading, update[0], Math.max(0, percent)))));
                ui.post(() -> label.setText(getString(R.string.update_ready, update[0])));
            } catch (Exception e) {
                android.util.Log.w("TP4Droid", "update download: " + e);
                ui.post(() -> { updating = false; showUpdate(); updateFailed(); });
            }
        }, "update").start();
    }

    private void updateFailed() {
        android.widget.Toast.makeText(this, R.string.update_failed, android.widget.Toast.LENGTH_LONG).show();
        if (updateInfo != null) openLink(updateInfo[1]);
    }

    // ---- Pages -----------------------------------------------------------------------------

    private void showPage(Page p) {
        View keep = getCurrentFocus();
        CharSequence keepDesc = keep != null && page == p ? keep.getContentDescription() : null;
        page = p;
        capturing = -1;
        defaultFocus = null;
        backArrow = null;
        pageHolder.removeAllViews();
        netList = null;
        netShown = "";
        if (p == Page.NET) startLobby(); else stopLobby();
        View v;
        switch (p) {
            case SETTINGS: v = settingsPage(); break;
            case CONTROLS: v = controlsPage(); break;
            case ABOUT: v = aboutPage(); break;
            case NET: v = netPage(); break;
            case CHEEVOS: v = cheevosPage(); break;
            case SLOTS: v = slotsPage(); break;
            default: v = homePage(); break;
        }
        pageHolder.addView(v, match());
        View first = keepDesc != null ? findDesc(pageHolder, keepDesc.toString()) : null;
        View focus = first != null ? first : defaultFocus;
        if (focus != null) pageHolder.post(focus::requestFocus);
        refreshStatus();
        setHints(p);
    }

    private void refreshStatus() {
        int g = prefs.selected();
        boolean ready = Roms.have(this, g);
        statusDot.setTextColor(ready ? OK : WARN);
        statusText.setText(ready ? getString(R.string.status_ready, Roms.name(this, g)) : getString(R.string.status_missing, Roms.name(this, g)));
    }

    private View homePage() {
        int g = prefs.selected();
        boolean ready = Roms.have(this, g);

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setGravity(Gravity.CENTER_VERTICAL);
        page.setClipChildren(false);

        page.addView(text(ready ? Roms.name(this, g) : getString(R.string.home_missing, Roms.name(this, g)), 34, INK, true));
        TextView sub = text(getString(ready ? R.string.home_ready_sub : R.string.home_missing_sub), 15, INK_DIM, false);
        sub.setPadding(0, dp(4), 0, dp(10));
        page.addView(sub);
        LinearLayout.LayoutParams cp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        cp.bottomMargin = dp(18);
        page.addView(gameRow(), cp);

        tiles.clear();
        LinearLayout grid = row();
        grid.setGravity(Gravity.TOP);
        grid.setClipChildren(false);
        // The big card: play, or import the ROM when it isn't there yet.
        View main = card(getString(ready ? R.string.play : R.string.import_rom),
                ready ? getString(R.string.play_sub) : getString(R.string.import_sub),
                ready ? "▶" : "⤓", true, v -> {
                    if (Roms.have(this, prefs.selected())) play(); else pickFiles();
                });
        grid.addView(main, weighted(dp(210), 1.05f, 0, dp(14)));

        LinearLayout right = new LinearLayout(this);
        right.setOrientation(LinearLayout.VERTICAL);
        right.setClipChildren(false);
        LinearLayout top = row(), bottom = row();
        top.setClipChildren(false);
        bottom.setClipChildren(false);
        top.addView(card(getString(R.string.settings), getString(R.string.settings_sub), "⚙", false,
                v -> showPage(Page.SETTINGS)), weighted(dp(98), 1, 0, dp(14)));
        top.addView(card(getString(R.string.controls), getString(R.string.controls_sub), "✥", false,
                v -> showPage(Page.CONTROLS)), weighted(dp(98), 1, 0, dp(14)));
        top.addView(card(getString(R.string.cheevos_title), getString(R.string.cheevos_sub), "🏆", false,
                v -> showPage(Page.CHEEVOS)), weighted(dp(98), 1, 0, 0));
        bottom.addView(card(getString(R.string.net_short), getString(R.string.net_sub), "⇄", false,
                v -> showPage(Page.NET)), weighted(dp(98), 1.2f, 0, dp(14)));
        bottom.addView(card(getString(R.string.roms), getString(R.string.roms_sub), "⤓", false,
                v -> pickFiles()), weighted(dp(98), 1, 0, dp(14)));
        bottom.addView(card(getString(R.string.about), getString(R.string.about_sub), "★", false,
                v -> showPage(Page.ABOUT)), weighted(dp(98), 1, 0, 0));
        right.addView(top);
        LinearLayout.LayoutParams bp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        bp.topMargin = dp(14);
        right.addView(bottom, bp);
        grid.addView(right, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 2));
        // The tiles' words are fitted once they are laid out but before they are first drawn
        // (that frame is skipped), so they never show unfitted for a frame.
        right.getViewTreeObserver().addOnPreDrawListener(new android.view.ViewTreeObserver.OnPreDrawListener() {
            @Override
            public boolean onPreDraw() {
                if (right.getWidth() <= 0) return true;
                right.getViewTreeObserver().removeOnPreDrawListener(this);
                fitHeight(page, grid, main);
                fitTiles();
                return false;
            }
        });
        page.addView(grid);
        // Again when the page's height changes (Android's bars coming and going).
        page.addOnLayoutChangeListener((v, l, t, rr, b, ol, ot, or, ob) -> {
            if (b - t != ob - ot && ob != ot) page.post(() -> fitHeight(page, grid, main));
        });
        defaultFocus = main;
        return page;
    }

    // The game Play starts: a chip for each, the chosen one lit; one without its ROM is dimmer
    // (choosing it offers the import). LB / RB change it too.
    private View gameRow() {
        LinearLayout r = row();
        r.setClipChildren(false);
        for (int g = 0; g < Roms.COUNT; g++) {
            boolean on = g == prefs.selected(), have = Roms.have(this, g);
            TextView chip = text(Roms.name(this, g) + (have ? "" : "  ⤓"), 14,
                    on ? TEXT_ON_FOCUS : have ? INK : INK_DIM, on);
            chip.setPadding(dp(14), dp(5), dp(14), dp(5));
            chip.setContentDescription("game" + g);
            GradientDrawable bg = new GradientDrawable();
            bg.setCornerRadius(dp(40));
            bg.setColor(on ? CARD_FOCUS : CARD);
            if (on) bg.setStroke(dp(2), ACCENT);
            chip.setBackground(bg);
            int game = g;
            chip.setFocusable(true);
            chip.setClickable(true);
            if (Build.VERSION.SDK_INT >= 26) chip.setDefaultFocusHighlightEnabled(false);
            chip.setOnClickListener(v -> selectGame(game));
            chip.setOnFocusChangeListener((v, has) -> {
                bg.setStroke(has ? dp(3) : on ? dp(2) : 0, has && on ? ACCENT_DARK : ACCENT);
                v.animate().scaleX(has ? 1.06f : 1f).scaleY(has ? 1.06f : 1f).setDuration(120);
            });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT);
            lp.rightMargin = dp(8);
            r.addView(chip, lp);
        }
        return r;
    }

    private void selectGame(int g) {
        if (g == prefs.selected()) return;
        View f = getCurrentFocus();
        CharSequence d = f != null ? f.getContentDescription() : null;
        prefs.setSelected(g);
        showPage(Page.HOME);
        View v = d == null ? null : findDesc(pageHolder, d.toString().startsWith("game") ? "game" + g : d.toString());
        if (v != null) pageHolder.post(v::requestFocus);
    }

    // ---- Settings --------------------------------------------------------------------------

    private interface Choice {
        String label();
        void change(int step);
    }

    private String onOff(boolean b) { return getString(b ? R.string.on : R.string.off); }

    // An on / off option kept in settings.txt.
    private View toggle(LinearLayout list, int label, int desc, String key) {
        return option(list, label, desc, new Choice() {
            public String label() { return onOff(prefs.on(key)); }
            public void change(int s) { prefs.toggle(key); }
        });
    }

    private View settingsPage() {
        LinearLayout list = pageColumn(R.string.settings);
        section(list, R.string.section_screen);
        View first = option(list, R.string.setting_view, R.string.setting_view_desc, new Choice() {
            final int[] names = {R.string.off, R.string.view_on, R.string.view_tall};
            public String label() { return getString(names[prefs.view()]); }
            public void change(int s) { prefs.setView(wrap(prefs.view() + s, 3)); }
        });
        option(list, R.string.setting_map, R.string.setting_map_desc, new Choice() {
            public String label() { return getString(prefs.on("map_top") ? R.string.pos_top : R.string.pos_bottom); }
            public void change(int s) { prefs.toggle("map_top"); }
        });
        option(list, R.string.setting_speed, R.string.setting_speed_desc, new Choice() {
            public String label() { return getString(prefs.on("speed_bottom") ? R.string.pos_bottom : R.string.pos_top); }
            public void change(int s) { prefs.toggle("speed_bottom"); }
        });
        // "Câmera suave" is off and hidden in 1.1 (decision of 2026-12-18: visual glitches in
        // Top Gear 1); it comes back once tuned (Prefs.CAMERA_SMOOTHING).
        if (Prefs.CAMERA_SMOOTHING) toggle(list, R.string.setting_camera, R.string.setting_camera_desc, "camera_smoothing");
        if (Prefs.wideScreen(this)) toggle(list, R.string.setting_side, R.string.setting_side_desc, "side_by_side");
        option(list, R.string.setting_netview, R.string.setting_netview_desc, new Choice() {
            final int[] names = {R.string.netview_both, R.string.netview_own, R.string.netview_inset};
            public String label() { return getString(names[prefs.netView()]); }
            public void change(int s) { prefs.setNetView(wrap(prefs.netView() + s, 3)); }
        });
        section(list, R.string.section_assists);
        toggle(list, R.string.setting_laps, R.string.setting_laps_desc, "lap_counter");
        toggle(list, R.string.setting_rival, R.string.setting_rival_desc, "rival_highlight");
        toggle(list, R.string.setting_rear, R.string.setting_rear_desc, "rear_warning");
        toggle(list, R.string.setting_ghost, R.string.setting_ghost_desc, "ghost");
        toggle(list, R.string.setting_best, R.string.setting_best_desc, "best_times");
        section(list, R.string.controls);
        toggle(list, R.string.setting_modern, R.string.setting_modern_desc, "modern_controls");
        option(list, R.string.setting_deadzone, R.string.setting_deadzone_desc, new Choice() {
            public String label() { return prefs.get("stick_deadzone") + "%"; }
            public void change(int s) { prefs.set("stick_deadzone", Prefs.stepDeadZone(prefs.get("stick_deadzone"), s)); }
        });
        section(list, R.string.section_game);
        option(list, R.string.setting_language, R.string.setting_language_desc, new Choice() {
            public String label() { return getString(prefs.on("language") ? R.string.language_pt : R.string.language_en); }
            public void change(int s) { prefs.toggle("language"); }
        });
        toggle(list, R.string.setting_autosave, R.string.setting_autosave_desc, "auto_save");
        toggle(list, R.string.setting_music, R.string.setting_music_desc, "keep_music");
        // Listed even without the Mega Drive ROM, saying how to get it.
        if (Roms.haveMd(this)) toggle(list, R.string.setting_md_music, R.string.setting_md_music_desc, "md_music");
        if (Roms.have(this, Roms.MD_TG2)) toggle(list, R.string.setting_md_mix, R.string.setting_md_mix_desc, "md_mix");
        if (!Roms.haveMd(this)) option(list, R.string.setting_md_music, R.string.setting_md_music_need_rom, new Choice() {
            public String label() { return onOff(false); }
            public void change(int s) { message(getString(R.string.setting_md_music_need_rom)); }
        });
        section(list, R.string.section_video);
        if (Prefs.wideScreen(this)) toggle(list, R.string.setting_wide, R.string.setting_wide_desc, "wide");
        toggle(list, R.string.setting_blur, R.string.setting_blur_desc, "blur_fill");
        option(list, R.string.setting_aspect, R.string.setting_aspect_desc, new Choice() {
            public String label() { return getString(prefs.get("aspect") == 1 ? R.string.aspect_87 : R.string.aspect_43); }
            public void change(int s) { prefs.set("aspect", prefs.get("aspect") == 1 ? 0 : 1); }
        });
        option(list, R.string.setting_filter, R.string.setting_filter_desc, new Choice() {
            final int[] names = {R.string.filter_sharp, R.string.filter_smooth, R.string.filter_scanlines};
            public String label() { return getString(names[Math.max(0, Math.min(2, prefs.get("filter")))]); }
            public void change(int s) { prefs.set("filter", wrap(prefs.get("filter") + s, 3)); }
        });
        toggle(list, R.string.setting_integer, R.string.setting_integer_desc, "integer_scale");
        toggle(list, R.string.setting_tv, R.string.setting_tv_desc, "tv_colour");
        section(list, R.string.section_performance);
        option(list, R.string.setting_light, R.string.setting_light_desc, new Choice() {
            public String label() { return onOff(prefs.lightMode()); }
            public void change(int s) { prefs.setLightMode(!prefs.lightMode()); }
        });
        option(list, R.string.setting_smooth, R.string.setting_smooth_desc, new Choice() {
            public String label() { return onOff(prefs.on("smooth")); }
            public void change(int s) { prefs.setSmooth(!prefs.on("smooth")); }
        });
        option(list, R.string.setting_highfps, R.string.setting_highfps_desc, new Choice() {
            public String label() { return onOff(prefs.on("high_fps")); }
            public void change(int s) { prefs.setHighFps(!prefs.on("high_fps")); }
        });
        toggle(list, R.string.setting_vsync, R.string.setting_vsync_desc, "vsync");
        option(list, R.string.setting_resolution, R.string.setting_resolution_desc, new Choice() {
            public String label() {
                int lines = Prefs.RESOLUTIONS[prefs.resolution()];
                return lines == 0 ? getString(R.string.resolution_auto) : lines + "p";
            }
            public void change(int s) { prefs.setResolution(wrap(prefs.resolution() + s, Prefs.RESOLUTIONS.length)); }
        });
        defaultFocus = first;
        return scroll(list);
    }

    // ---- Achievements (RetroAchievements) ----------------------------------------------------

    // The game whose achievements show (L1 / R1 change it), and what was read for each.
    private int cheevosTab = -1;
    private final Cheevos.GameSet[] cheevosSets = new Cheevos.GameSet[Roms.COUNT];
    private final boolean[] cheevosLoading = new boolean[Roms.COUNT];

    private View cheevosPage() {
        if (cheevosTab < 0) cheevosTab = prefs.selected();
        LinearLayout list = pageColumn(R.string.cheevos_title);
        String user = Cheevos.user(this);
        View first;
        if (user == null) {
            TextView about = text(getString(R.string.cheevos_about), 16, INK_DIM, false);
            about.setPadding(dp(26), 0, dp(26), dp(12));
            about.setLineSpacing(0, 1.15f);
            list.addView(about);
            first = actionRow(list, getString(R.string.cheevos_login), getString(R.string.cheevos_login_desc),
                    () -> Cheevos.showLogin(this, () -> { cheevosSets[cheevosTab] = null; showPage(Page.CHEEVOS); }));
            actionRow(list, getString(R.string.cheevos_sign_up), getString(R.string.cheevos_sign_up_desc), () -> Cheevos.openSignUp(this));
            defaultFocus = first;
            return scroll(list);
        }
        // The games as tabs.
        LinearLayout tabs = row();
        tabs.setPadding(dp(22), 0, 0, dp(10));
        for (int g = 0; g < Roms.COUNT; g++) {
            boolean on = g == cheevosTab;
            TextView chip = text(Roms.name(this, g), 14, on ? TEXT_ON_FOCUS : INK, on);
            chip.setPadding(dp(14), dp(5), dp(14), dp(5));
            GradientDrawable bg = new GradientDrawable();
            bg.setCornerRadius(dp(40));
            bg.setColor(on ? CARD_FOCUS : CARD);
            if (on) bg.setStroke(dp(2), ACCENT);
            chip.setBackground(bg);
            int game = g;
            chip.setOnClickListener(v -> { cheevosTab = game; showPage(Page.CHEEVOS); });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            lp.rightMargin = dp(8);
            tabs.addView(chip, lp);
        }
        TextView shoulder = text("L1 / R1", 13, INK_DIM, false);
        shoulder.setPadding(dp(6), 0, 0, 0);
        tabs.addView(shoulder);
        list.addView(tabs);

        int g = cheevosTab;
        Cheevos.GameSet set = cheevosSets[g];
        TextView head = text("", 16, INK, true);
        head.setPadding(dp(26), 0, dp(26), dp(8));
        list.addView(head);
        first = null;
        if (!Roms.haveRom(this, g)) {
            head.setText(getString(R.string.cheevos_no_rom));
        } else if (set == null) {
            head.setText(getString(R.string.cheevos_loading));
            if (!cheevosLoading[g]) {
                cheevosLoading[g] = true;
                java.io.File rom = Roms.rom(this, g);
                new Thread(() -> {
                    Cheevos.GameSet r = Cheevos.load(this, rom);
                    runOnUiThread(() -> {
                        cheevosLoading[g] = false;
                        cheevosSets[g] = r;
                        if (page == Page.CHEEVOS && cheevosTab == g) showPage(Page.CHEEVOS);
                    });
                }).start();
            }
        } else if (set.error != null) {
            head.setText(set.error.isEmpty() ? getString(R.string.cheevos_no_answer) : set.error);
            first = actionRow(list, getString(R.string.cheevos_retry), null, () -> { cheevosSets[g] = null; showPage(Page.CHEEVOS); });
        } else if (set.noSet) {
            head.setText(getString(R.string.cheevos_no_set));
        } else {
            head.setText(set.score >= 0 ? getString(R.string.cheevos_user_line, user, set.score) : user);
            TextView progress = text(getString(R.string.cheevos_progress, set.unlocked(), set.list.size(), set.pointsUnlocked(), set.points()),
                    14, ACCENT, true);
            progress.setPadding(dp(26), 0, dp(26), dp(10));
            list.addView(progress);
            for (Cheevos.Ach a : set.list) {
                View r = achievementRow(list, a);
                if (first == null) first = r;
            }
        }
        View out = actionRow(list, getString(R.string.cheevos_logout), getString(R.string.cheevos_logout_desc, user), () ->
                new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                        .setMessage(getString(R.string.cheevos_logout_ask, user))
                        .setPositiveButton(R.string.cheevos_logout, (x, y) -> {
                            Cheevos.logout(this);
                            java.util.Arrays.fill(cheevosSets, null);
                            showPage(Page.CHEEVOS);
                        })
                        .setNegativeButton(android.R.string.cancel, null).show());
        defaultFocus = first != null ? first : out;
        return scroll(list);
    }

    // A row that does something when chosen.
    private View actionRow(LinearLayout list, String label, String desc, Runnable run) {
        LinearLayout r = row();
        r.setPadding(dp(18), dp(12), dp(18), dp(12));
        r.setContentDescription(label);
        LinearLayout texts = new LinearLayout(this);
        texts.setOrientation(LinearLayout.VERTICAL);
        TextView l = text(label, 17, ACCENT, true);
        texts.addView(l);
        TextView d = desc != null ? text(desc, 13, INK_DIM, false) : null;
        if (d != null) texts.addView(d);
        r.addView(texts, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        focusable(r, new TextView[]{l, d}, v -> run.run());
        list.addView(r, listItem());
        return r;
    }

    // One achievement: its badge (grey while locked), title, description and points.
    private View achievementRow(LinearLayout list, Cheevos.Ach a) {
        LinearLayout r = row();
        r.setPadding(dp(12), dp(10), dp(18), dp(10));
        r.setContentDescription("ach" + a.id);
        ImageView badge = new ImageView(this);
        badge.setScaleType(ImageView.ScaleType.FIT_CENTER);
        Cheevos.badge(this, a.badge, !a.unlocked, badge);
        LinearLayout.LayoutParams bp = new LinearLayout.LayoutParams(dp(48), dp(48));
        bp.rightMargin = dp(14);
        r.addView(badge, bp);
        LinearLayout texts = new LinearLayout(this);
        texts.setOrientation(LinearLayout.VERTICAL);
        TextView t = text(a.title, 16, a.unlocked ? INK : INK_DIM, true);
        texts.addView(t);
        TextView d = text(a.description, 13, INK_DIM, false);
        texts.addView(d);
        r.addView(texts, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        TextView pts = text((a.unlocked ? "✓  " : "") + a.points, 16, a.unlocked ? ACCENT : INK_DIM, true);
        pts.setPadding(dp(12), 0, 0, 0);
        r.addView(pts);
        r.setAlpha(a.unlocked ? 1f : 0.75f);
        focusable(r, new TextView[]{t, d, pts}, v -> {});
        list.addView(r, listItem());
        return r;
    }

    private void section(LinearLayout list, int title) {
        TextView t = text(getString(title).toUpperCase(java.util.Locale.ROOT), 14, ACCENT, true);
        t.setLetterSpacing(0.15f);
        t.setPadding(dp(26), dp(14), 0, dp(4));
        list.addView(t);
    }

    private View option(LinearLayout list, int label, int desc, Choice c) {
        LinearLayout r = row();
        r.setPadding(dp(18), dp(12), dp(18), dp(12));
        r.setContentDescription(getString(label));
        LinearLayout texts = new LinearLayout(this);
        texts.setOrientation(LinearLayout.VERTICAL);
        TextView l = text(getString(label), 17, INK, true);
        texts.addView(l);
        TextView d = desc != 0 ? text(getString(desc), 13, INK_DIM, false) : null;
        if (d != null) texts.addView(d);
        r.addView(texts, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        TextView value = text("◀  " + c.label() + "  ▶", 17, ACCENT, true);
        value.setPadding(dp(12), 0, 0, 0);
        r.addView(value);
        // A tap on the value's left half (◀) goes back; anywhere else on the row, forward.
        float[] tapX = {-1};
        r.setOnTouchListener((v, e) -> {
            if (e.getActionMasked() == MotionEvent.ACTION_UP) tapX[0] = e.getX();
            return false;
        });
        focusable(r, new TextView[]{l, d, value}, v -> {
            boolean back = tapX[0] >= value.getLeft() && tapX[0] < value.getLeft() + value.getWidth() / 2f;
            tapX[0] = -1;
            c.change(back ? -1 : 1);
            value.setText("◀  " + c.label() + "  ▶");
        });
        r.setOnKeyListener((v, code, e) -> {
            if (e.getAction() != KeyEvent.ACTION_DOWN) return false;
            int step = code == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : code == KeyEvent.KEYCODE_DPAD_RIGHT ? 1 : 0;
            if (step == 0) return false;
            c.change(step);
            value.setText("◀  " + c.label() + "  ▶");
            return true;
        });
        list.addView(r, listItem());
        return r;
    }

    // ---- Controls --------------------------------------------------------------------------

    private static final int[] SNES_LABELS = {R.string.snes_b, R.string.snes_a, R.string.snes_y, R.string.snes_x,
            R.string.snes_l, R.string.snes_r, R.string.snes_start, R.string.snes_select};

    private View controlsPage() {
        LinearLayout list = pageColumn(R.string.controls);
        View first = option(list, R.string.setting_touch, R.string.setting_touch_desc, new Choice() {
            final int[] names = {R.string.touch_auto, R.string.touch_always, R.string.touch_never};
            public String label() { return getString(names[prefs.touchMode()]); }
            public void change(int s) { prefs.setTouchMode(wrap(prefs.touchMode() + s, 3)); }
        });
        // The layout editor: where the touch buttons sit, their sizes and how visible they are.
        LinearLayout layoutRow = row();
        layoutRow.setPadding(dp(18), dp(12), dp(18), dp(12));
        layoutRow.setContentDescription("layout");
        LinearLayout layoutTexts = new LinearLayout(this);
        layoutTexts.setOrientation(LinearLayout.VERTICAL);
        TextView ll = text("✥  " + getString(R.string.layout_open), 17, ACCENT, true);
        layoutTexts.addView(ll);
        TextView ld = text(getString(R.string.layout_open_desc), 13, INK_DIM, false);
        layoutTexts.addView(ld);
        layoutRow.addView(layoutTexts);
        focusable(layoutRow, new TextView[]{ll, ld}, v -> startActivity(new Intent(this, TouchLayoutActivity.class)));
        list.addView(layoutRow, listItem());
        option(list, R.string.setting_rumble, R.string.setting_rumble_desc, new Choice() {
            final int[] names = {R.string.off, R.string.rumble_light, R.string.rumble_strong};
            public String label() { return getString(names[prefs.rumble()]); }
            public void change(int s) { prefs.setRumble(wrap(prefs.rumble() + s, 3)); }
        });
        section(list, R.string.section_pad);
        TextView desc = text(getString(R.string.controls_desc), 13, INK_DIM, false);
        desc.setPadding(dp(26), 0, dp(24), dp(8));
        list.addView(desc);
        String[] pad = prefs.padButtons();
        for (int i = 0; i < Prefs.SNES.length; i++) {
            final int snes = i;
            LinearLayout r = row();
            r.setPadding(dp(18), dp(9), dp(18), dp(9));
            r.setContentDescription("snes" + i);
            TextView l = text(getString(SNES_LABELS[i]), 16, INK, false);
            r.addView(l, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            TextView value = text(padLabel(pad[i]), 16, ACCENT, true);
            r.addView(value);
            focusable(r, new TextView[]{l, value}, v -> {
                capturing = snes;
                value.setText(R.string.controls_press);
            });
            list.addView(r, listItem());
        }
        LinearLayout reset = row();
        reset.setPadding(dp(18), dp(12), dp(18), dp(12));
        reset.setContentDescription("reset");
        TextView rl = text(getString(R.string.controls_reset), 16, ACCENT, true);
        reset.addView(rl);
        focusable(reset, new TextView[]{rl}, v -> { prefs.resetPad(); showPage(Page.CONTROLS); });
        list.addView(reset, listItem());
        TextView combo = text(getString(R.string.controls_combo), 13, INK_DIM, false);
        combo.setPadding(dp(26), dp(6), dp(24), 0);
        list.addView(combo);
        defaultFocus = first;
        return scroll(list);
    }

    // The gamepad button as the RP6 / Xbox controllers label it.
    private static String padLabel(String b) {
        switch (b) {
            case "a": return "A";
            case "b": return "B";
            case "x": return "X";
            case "y": return "Y";
            case "leftshoulder": return "LB";
            case "rightshoulder": return "RB";
            case "leftstick": return "L3";
            case "rightstick": return "R3";
            case "start": return "Start";
            case "back": return "Select";
            default: return b;
        }
    }

    // An Android key as SDL names the gamepad button (null: not one that can be bound).
    private static String padFor(int code) {
        switch (code) {
            case KeyEvent.KEYCODE_BUTTON_A: return "a";
            case KeyEvent.KEYCODE_BUTTON_B: return "b";
            case KeyEvent.KEYCODE_BUTTON_X: return "x";
            case KeyEvent.KEYCODE_BUTTON_Y: return "y";
            case KeyEvent.KEYCODE_BUTTON_L1: return "leftshoulder";
            case KeyEvent.KEYCODE_BUTTON_R1: return "rightshoulder";
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return "leftstick";
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return "rightstick";
            case KeyEvent.KEYCODE_BUTTON_START: return "start";
            case KeyEvent.KEYCODE_BUTTON_SELECT: return "back";
            default: return null;
        }
    }

    private void finishCapture(String pad) {
        int snes = capturing;
        capturing = -1;
        if (pad != null) prefs.setPadButton(snes, pad);
        showPage(Page.CONTROLS);
        View r = findDesc(pageHolder, "snes" + snes);
        if (r != null) pageHolder.post(r::requestFocus);
    }

    // ---- 2 players on Wi-Fi ----------------------------------------------------------------

    private View netPage() {
        LinearLayout list = pageColumn(R.string.net);
        TextView d = text(getString(R.string.net_desc), 14, INK_DIM, false);
        d.setPadding(dp(26), 0, dp(24), dp(10));
        list.addView(d);
        int g = prefs.selected();
        LinearLayout host = row();
        host.setPadding(dp(18), dp(12), dp(18), dp(12));
        host.setContentDescription("host");
        LinearLayout ht = new LinearLayout(this);
        ht.setOrientation(LinearLayout.VERTICAL);
        TextView hl = text("▶  " + getString(R.string.net_host, Roms.name(this, g)), 17, ACCENT, true);
        ht.addView(hl);
        TextView hd = text(getString(Roms.have(this, g) ? R.string.net_host_desc : R.string.net_need_rom), 13, INK_DIM, false);
        ht.addView(hd);
        host.addView(ht);
        focusable(host, new TextView[]{hl, hd}, v -> {
            if (Roms.have(this, prefs.selected())) play("host"); else pickFiles();
        });
        list.addView(host, listItem());
        section(list, R.string.net_found);
        netList = new LinearLayout(this);
        netList.setOrientation(LinearLayout.VERTICAL);
        list.addView(netList);
        refreshNetList();
        defaultFocus = host;
        return scroll(list);
    }

    private void startLobby() {
        if (lobby != null) return;
        lobby = new NetLobby(this, () -> ui.post(this::refreshNetList));
        lobby.start();
    }

    private void stopLobby() {
        if (lobby != null) lobby.stop();
        lobby = null;
    }

    // The races found, as rows to join (rebuilt only when the list changes, so the focus stays).
    private void refreshNetList() {
        if (netList == null || lobby == null) return;
        java.util.List<NetLobby.Host> hs = lobby.hosts();
        StringBuilder key = new StringBuilder();
        for (NetLobby.Host h : hs) key.append(h.address).append(':').append(h.port).append(';');
        if (key.toString().equals(netShown)) return;
        netShown = key.toString();
        View f = getCurrentFocus();
        CharSequence fd = f != null ? f.getContentDescription() : null;
        netList.removeAllViews();
        if (hs.isEmpty()) {
            TextView none = text(getString(R.string.net_none), 14, INK_DIM, false);
            none.setPadding(dp(26), dp(4), dp(24), dp(8));
            netList.addView(none);
            return;
        }
        for (NetLobby.Host h : hs) {
            LinearLayout r = row();
            r.setPadding(dp(18), dp(12), dp(18), dp(12));
            String desc = "join " + h.address + ":" + h.port;
            r.setContentDescription(desc);
            boolean known = h.game >= 0 && h.game < Roms.COUNT;
            LinearLayout t = new LinearLayout(this);
            t.setOrientation(LinearLayout.VERTICAL);
            TextView l = text(getString(R.string.net_join, h.name), 17, INK, true);
            t.addView(l);
            boolean have = known && Roms.have(this, h.game);
            TextView sub = text(known ? (have ? Roms.name(this, h.game) + "  ·  " + h.address
                    : getString(R.string.net_join_need, Roms.name(this, h.game))) : h.address, 13, INK_DIM, false);
            t.addView(sub);
            r.addView(t);
            focusable(r, new TextView[]{l, sub}, v -> {
                if (!have) { message(getString(R.string.net_join_need, known ? Roms.name(this, h.game) : "?")); return; }
                prefs.setSelected(h.game);
                play(h.address + ":" + h.port);
            });
            netList.addView(r, listItem());
            if (desc.equals(String.valueOf(fd))) r.post(r::requestFocus);
        }
    }

    @Override
    protected void onPause() {
        stopLobby();
        super.onPause();
    }

    // ---- About -----------------------------------------------------------------------------

    private View aboutPage() {
        LinearLayout list = pageColumn(R.string.about);
        TextView t = text(getString(R.string.credits_port), 15, INK, false);
        t.setPadding(dp(26), 0, dp(24), dp(10));
        list.addView(t);
        section(list, R.string.credits_built_on_title);
        TextView b = text(getString(R.string.credits_built_on), 14, INK_DIM, false);
        b.setPadding(dp(26), 0, dp(24), dp(10));
        list.addView(b);
        section(list, R.string.credits_md_title);  // the Mega Drive game's own
        TextView m = text(getString(R.string.credits_md_port), 15, INK, false);
        m.setPadding(dp(26), 0, dp(24), dp(10));
        list.addView(m);
        TextView n = text(getString(R.string.credits_notice), 13, INK_DIM, false);
        n.setPadding(dp(26), dp(6), dp(24), dp(6));
        list.addView(n);
        TextView gpl = text(getString(R.string.about_license), 13, INK_DIM, false);
        gpl.setPadding(dp(26), 0, dp(24), dp(14));
        list.addView(gpl);
        LinearLayout gh = row();
        gh.setPadding(dp(18), dp(12), dp(18), dp(12));
        gh.setContentDescription("github");
        TextView gl = text("↗  " + getString(R.string.about_source), 16, ACCENT, true);
        gh.addView(gl);
        focusable(gh, new TextView[]{gl}, v -> openLink(GITHUB_URL));
        list.addView(gh, listItem());
        LinearLayout pc = row();
        pc.setPadding(dp(18), dp(12), dp(18), dp(12));
        pc.setContentDescription("pcport");
        TextView pl = text("↗  " + getString(R.string.about_pc_port), 16, ACCENT, true);
        pc.addView(pl);
        focusable(pc, new TextView[]{pl}, v -> openLink("https://github.com/thebradshaw/topgear-pc"));
        list.addView(pc, listItem());
        actionRow(list, getString(R.string.about_licenses), null, this::showLicenses);
        defaultFocus = gh;
        return scroll(list);
    }

    // ---- ROMs ------------------------------------------------------------------------------

    private void pickFiles() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        try {
            startActivityForResult(i, REQ_IMPORT);
        } catch (android.content.ActivityNotFoundException e) {
            message(getString(R.string.import_no_picker));
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_IMPORT || resultCode != RESULT_OK || data == null) return;
        java.util.List<Uri> uris = new java.util.ArrayList<>();
        if (data.getClipData() != null) {
            for (int i = 0; i < data.getClipData().getItemCount(); i++) uris.add(data.getClipData().getItemAt(i).getUri());
        } else if (data.getData() != null) {
            uris.add(data.getData());
        }
        importing = true;
        new Thread(() -> {
            Roms.Result r = new Roms.Result();
            boolean failed = false;
            for (Uri u : uris) {
                try { Roms.importUri(this, u, r); } catch (Exception e) { failed = true; }
            }
            boolean err = failed;
            ui.post(() -> {
                importing = false;
                importDone(r, err);
            });
        }, "import").start();
    }

    private void importDone(Roms.Result r, boolean failed) {
        StringBuilder s = new StringBuilder();
        int firstGame = -1;
        for (int g = 0; g < Roms.COUNT; g++) {
            if (!r.games[g]) continue;
            if (firstGame < 0) firstGame = g;
            s.append(getString(R.string.import_found, Roms.name(this, g))).append('\n');
        }
        if (r.md) s.append(getString(R.string.import_md_found)).append('\n');
        if (r.dsp) s.append(getString(R.string.import_dsp_not_needed)).append('\n');
        if (r.unknown > 0 || failed) s.append(getString(R.string.import_unknown)).append('\n');
        if (firstGame >= 0) prefs.setSelected(firstGame);
        showPage(Page.HOME);
        message(s.toString().trim());
    }

    private void message(String m) {
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setMessage(m).setPositiveButton(android.R.string.ok, null).show();
    }

    // The app's licence and its libraries' (the repository's own files, packed by build.gradle).
    private void showLicenses() {
        StringBuilder s = new StringBuilder();
        for (String name : new String[]{"THIRD_PARTY_NOTICES.md", "LICENSE"}) {
            try (java.io.InputStream in = getAssets().open("licenses/" + name)) {
                java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream();
                byte[] b = new byte[8192];
                int n;
                while ((n = in.read(b)) > 0) o.write(b, 0, n);
                s.append(o.toString("UTF-8")).append("\n\n");
            } catch (java.io.IOException e) {
                s.append(name).append(": ").append(GITHUB_URL).append("\n\n");
            }
        }
        message(s.toString());
    }

    // With championships saved, asks first which to carry on, or whether to start another: the
    // game opens at its own title, as if nothing had been kept.
    private void play() {
        if (!prefs.on("auto_save") || Roms.championships(this, prefs.selected()).isEmpty()) { play(null, false, 0); return; }
        slotsMode = SLOTS_PLAY;
        showPage(Page.SLOTS);
    }

    private static final int SLOTS_PLAY = 0, SLOTS_DELETE = 1, SLOTS_REPLACE = 2;
    private int slotsMode;

    private View slotsPage() {
        int g = prefs.selected();
        java.util.List<Roms.Slot> all = Roms.championships(this, g);
        LinearLayout list = pageColumn(slotsMode == SLOTS_DELETE ? R.string.slots_delete
                : slotsMode == SLOTS_REPLACE ? R.string.slots_replace : R.string.slots_title);
        if (slotsMode == SLOTS_REPLACE) list.addView(text(getString(R.string.slots_replace_desc, Roms.SLOTS), 14, INK_DIM, false), listItem());
        for (Roms.Slot s : all) {
            String when = android.text.format.DateUtils.formatDateTime(this, s.file.lastModified(),
                    android.text.format.DateUtils.FORMAT_SHOW_DATE | android.text.format.DateUtils.FORMAT_SHOW_TIME);
            String label = s.where != null ? s.where : Roms.name(this, g);
            View r = actionRow(list, label, getString(R.string.slot_saved, when), () -> {
                if (slotsMode == SLOTS_PLAY) play(null, true, s.number);
                else if (slotsMode == SLOTS_REPLACE) askSlot(R.string.slots_replace_ask, R.string.slots_replace_yes, label, () -> play(null, false, s.number));
                else askSlot(R.string.slots_delete_ask, R.string.slots_delete_yes, label, () -> {
                    Roms.deleteChampionship(s);
                    if (Roms.championships(this, g).isEmpty()) showPage(Page.HOME);
                    else showPage(Page.SLOTS);
                });
            });
            r.setContentDescription(label + " " + s.number);  // two may be at the same race
            if (defaultFocus == null) defaultFocus = r;
        }
        if (slotsMode == SLOTS_PLAY) {
            actionRow(list, getString(R.string.slots_new), getString(R.string.slots_new_desc), () -> {
                if (all.size() < Roms.SLOTS) { play(null, false, 0); return; }
                slotsMode = SLOTS_REPLACE;
                showPage(Page.SLOTS);
            });
            actionRow(list, getString(R.string.slots_delete), null, () -> {
                slotsMode = SLOTS_DELETE;
                showPage(Page.SLOTS);
            });
        }
        return scroll(list);
    }

    // Something that can't be undone: No is chosen to begin with, and the chosen one is filled
    // in, as a controller has no other way to tell them apart.
    private void askSlot(int question, int yes, String what, Runnable run) {
        if (asking != null && asking.isShowing()) return;
        asking = new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(question)
                .setMessage(what)
                .setPositiveButton(yes, (d, w) -> run.run())
                .setNegativeButton(android.R.string.cancel, null)
                .show();
        for (int b : new int[]{AlertDialog.BUTTON_NEGATIVE, AlertDialog.BUTTON_POSITIVE}) {
            android.widget.Button button = asking.getButton(b);
            GradientDrawable fill = new GradientDrawable();
            fill.setColor(ACCENT);
            fill.setCornerRadius(dp(10));
            android.graphics.drawable.StateListDrawable back = new android.graphics.drawable.StateListDrawable();
            back.addState(new int[]{android.R.attr.state_focused}, fill);
            back.addState(new int[]{android.R.attr.state_selected}, fill);
            back.addState(new int[]{android.R.attr.state_pressed}, fill);
            back.addState(new int[0], new android.graphics.drawable.ColorDrawable(Color.TRANSPARENT));
            button.setBackground(back);
            button.setTextColor(new android.content.res.ColorStateList(
                    new int[][]{{android.R.attr.state_focused}, {android.R.attr.state_selected}, {android.R.attr.state_pressed}, {}},
                    new int[]{Color.rgb(30, 16, 40), Color.rgb(30, 16, 40), Color.rgb(30, 16, 40), Color.WHITE}));
            button.setPadding(dp(22), 0, dp(22), 0);
        }
        // After a touch Android gives no button the focus: the chosen one still shows, and A takes it.
        android.widget.Button go = asking.getButton(AlertDialog.BUTTON_POSITIVE), no = asking.getButton(AlertDialog.BUTTON_NEGATIVE);
        no.setSelected(true);
        go.setOnFocusChangeListener((v, focused) -> no.setSelected(!focused));
        asking.setOnKeyListener((d, code, e) -> {
            if (code != KeyEvent.KEYCODE_BUTTON_A && code != KeyEvent.KEYCODE_DPAD_CENTER && code != KeyEvent.KEYCODE_ENTER) return false;
            if (go.isFocused() || no.isFocused()) return false;
            if (e.getAction() == KeyEvent.ACTION_UP) no.performClick();
            return true;
        });
        no.requestFocus();
    }

    private AlertDialog asking;

    private void play(String net) { play(net, false, 0); }

    // net: null for one device, "host" to wait for player 2, or the address to join. slot: the
    // saved championship to carry on, or the one a new championship takes the place of.
    private void play(String net, boolean carryOn, int slot) {
        int g = prefs.selected();
        Intent i = new Intent(this, CreditsActivity.class);
        i.putExtra(GameActivity.EXTRA_ROM, Roms.rom(this, g).getAbsolutePath());
        i.putExtra(GameActivity.EXTRA_TOUCH, prefs.touchMode());
        i.putExtra(GameActivity.EXTRA_LAYOUT, prefs.layout(g == Roms.MD_TG2));
        if (net != null) i.putExtra(GameActivity.EXTRA_NET, net);
        if (carryOn) i.putExtra(GameActivity.EXTRA_CONTINUE, true);
        if (slot > 0) i.putExtra(GameActivity.EXTRA_SLOT, slot);
        if (page == Page.SLOTS) page = Page.HOME;  // where the launcher is on coming back
        startActivity(i);
        overridePendingTransition(android.R.anim.fade_in, android.R.anim.fade_out);
    }

    // ---- Input -----------------------------------------------------------------------------

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int code = e.getKeyCode();
        if (capturing >= 0) {
            // Waiting for a button: Android's Back cancels, a gamepad button is it.
            if (e.getAction() == KeyEvent.ACTION_UP) {
                if (code == KeyEvent.KEYCODE_BACK) finishCapture(null);
                else { String b = padFor(code); if (b != null) finishCapture(b); }
            }
            return true;
        }
        if (getCurrentFocus() == null && defaultFocus != null && e.getAction() == KeyEvent.ACTION_DOWN
                && (code == KeyEvent.KEYCODE_BUTTON_A || (code >= KeyEvent.KEYCODE_DPAD_UP && code <= KeyEvent.KEYCODE_DPAD_RIGHT))) {
            defaultFocus.setFocusableInTouchMode(true);
            defaultFocus.requestFocus();
            defaultFocus.setFocusableInTouchMode(false);
            return true;
        }
        if (code == KeyEvent.KEYCODE_BUTTON_A) {
            if (e.getAction() == KeyEvent.ACTION_UP) {
                View f = getCurrentFocus();
                if (f != null) f.performClick();
            }
            return true;
        }
        if ((code == KeyEvent.KEYCODE_BUTTON_L1 || code == KeyEvent.KEYCODE_BUTTON_R1) && page == Page.CHEEVOS) {
            if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0 && Cheevos.user(this) != null) {
                cheevosTab = wrap(cheevosTab + (code == KeyEvent.KEYCODE_BUTTON_L1 ? -1 : 1), Roms.COUNT);
                showPage(Page.CHEEVOS);
            }
            return true;
        }
        if ((code == KeyEvent.KEYCODE_BUTTON_L1 || code == KeyEvent.KEYCODE_BUTTON_R1) && page == Page.HOME) {
            if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0)
                selectGame(wrap(prefs.selected() + (code == KeyEvent.KEYCODE_BUTTON_L1 ? -1 : 1), Roms.COUNT));
            return true;
        }
        if (code == KeyEvent.KEYCODE_BUTTON_START && page == Page.HOME) {
            if (e.getAction() == KeyEvent.ACTION_UP && Roms.have(this, prefs.selected())) play();
            return true;
        }
        if (code == KeyEvent.KEYCODE_BUTTON_B || code == KeyEvent.KEYCODE_BACK) {
            if (e.getAction() == KeyEvent.ACTION_UP) goBack();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    private void goBack() {
        if (page == Page.HOME) { finish(); return; }
        if (page == Page.SLOTS) {
            boolean list = slotsMode != SLOTS_PLAY;
            slotsMode = SLOTS_PLAY;
            showPage(list ? Page.SLOTS : Page.HOME);  // Home starts on Play
            return;
        }
        Page from = page;
        showPage(Page.HOME);
        String title = getString(from == Page.SETTINGS ? R.string.settings : from == Page.CONTROLS ? R.string.controls
                : from == Page.NET ? R.string.net : from == Page.CHEEVOS ? R.string.cheevos_title : R.string.about);
        View card = findDesc(pageHolder, title);
        if (card != null) pageHolder.post(card::requestFocus);
    }

    private static View findDesc(ViewGroup g, String desc) {
        for (int i = 0; i < g.getChildCount(); i++) {
            View c = g.getChildAt(i);
            if (desc.equals(String.valueOf(c.getContentDescription()))) return c;
            if (c instanceof ViewGroup) {
                View r = findDesc((ViewGroup) c, desc);
                if (r != null) return r;
            }
        }
        return null;
    }

    private void setHints(Page p) {
        hints.removeAllViews();
        hint("✥", R.string.hint_move);
        hint("A", R.string.hint_select);
        if (p == Page.SETTINGS || p == Page.CONTROLS) hint("◀▶", R.string.hint_change);
        if (p == Page.HOME) hint("LB RB", R.string.hint_game);
        hint("B", R.string.hint_back);
    }

    private void hint(String glyph, int label) {
        TextView g = text(glyph, 13, ACCENT, true);
        g.setPadding(0, 0, dp(6), 0);
        hints.addView(g);
        TextView l = text(getString(label), 13, INK_DIM, false);
        l.setPadding(0, 0, dp(18), 0);
        hints.addView(l);
    }

    // ---- Building blocks -------------------------------------------------------------------

    private View card(String title, String sub, String icon, boolean big, View.OnClickListener click) {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(big ? LinearLayout.VERTICAL : LinearLayout.HORIZONTAL);
        c.setGravity(big ? Gravity.BOTTOM : Gravity.CENTER);
        // Narrower screens (4:3 handhelds) get tighter small cards, so their words stay whole.
        boolean compact = getResources().getConfiguration().screenWidthDp < 760;
        int side = big ? dp(22) : compact ? dp(12) : dp(18);
        c.setPadding(side, dp(14), big ? dp(18) : side, dp(16));
        c.setContentDescription(title);
        TextView i = text(icon, big ? 34 : 24, ACCENT, false);
        TextView t = text(title, big ? (title.length() > 12 ? 26 : 32) : 19, INK, true);
        TextView s = text(sub, big ? 15 : 13, INK_DIM, false);
        if (big) t.setMaxLines(2); else t.setSingleLine(true);
        s.setMaxLines(2);
        if (big) {
            c.addView(i);
            c.addView(new View(this), new LinearLayout.LayoutParams(1, 0, 1));
            c.addView(t);
            c.addView(s);
        } else {
            i.setGravity(Gravity.CENTER);
            c.addView(i);
            LinearLayout texts = new LinearLayout(this);
            texts.setOrientation(LinearLayout.VERTICAL);
            texts.setPadding(compact ? dp(10) : dp(14), 0, 0, 0);
            texts.addView(t);
            texts.addView(s);
            c.addView(texts);
            c.setTag(new TextView[]{i, t, s});
            tiles.add(c);
        }
        focusable(c, new TextView[]{t, s, i}, click);
        return c;
    }

    // The home tiles' words, once their width is known: beside the icon when they fit there
    // whole (the title may shrink a little), else every tile stacked (icon, title, words), the
    // sizes brought down until no word is cut.
    private final java.util.List<LinearLayout> tiles = new java.util.ArrayList<>();

    private static float longestWord(android.graphics.Paint p, String s) {
        float best = 0;
        for (String w : s.split(" ")) best = Math.max(best, p.measureText(w));
        return best;
    }

    private static float fit(float size, float width, float avail) {
        return width <= avail || width <= 0 ? size : (float) Math.floor(size * avail / width * 2) / 2;
    }

    // A low screen (a phone's) hasn't room for the home cards' full height: they take what is
    // left under the games' row.
    private void fitHeight(LinearLayout page, View grid, View main) {
        int room = page.getHeight() - (grid.getTop() - page.getChildAt(0).getTop());
        if (page.getHeight() <= 0 || room <= dp(60)) return;
        int big = Math.min(dp(210), room);
        if (main.getLayoutParams().height == big) return;
        setHeight(main, big);
        for (LinearLayout c : tiles) setHeight(c, (big - dp(14)) / 2);
    }

    private void fitTiles() {
        boolean stacked = false;
        for (LinearLayout c : tiles) {
            TextView[] v = (TextView[]) c.getTag();
            if (c.getWidth() <= 0) return;
            float beside = c.getWidth() - c.getPaddingLeft() - c.getPaddingRight() - v[0].getWidth()
                    - ((View) v[1].getParent()).getPaddingLeft();
            float title = v[1].getPaint().measureText(v[1].getText().toString());
            float word = longestWord(v[2].getPaint(), v[2].getText().toString());
            if (fit(19, title, beside) < 16 || word > beside) stacked = true;
        }
        for (LinearLayout c : tiles) {
            TextView[] v = (TextView[]) c.getTag();
            LinearLayout texts = (LinearLayout) v[1].getParent();
            float sp = getResources().getDisplayMetrics().scaledDensity * uiScale;
            if (!stacked) {
                float beside = c.getWidth() - c.getPaddingLeft() - c.getPaddingRight() - v[0].getWidth() - texts.getPaddingLeft();
                float title = v[1].getPaint().measureText(v[1].getText().toString());
                v[1].setTextSize(TypedValue.COMPLEX_UNIT_SP, fit(19, title / (v[1].getTextSize() / sp) * 19, beside) * uiScale);
                continue;
            }
            int avail = c.getWidth() - 2 * dp(10);
            c.setOrientation(LinearLayout.VERTICAL);
            c.setGravity(Gravity.CENTER);
            c.setPadding(dp(10), dp(6), dp(10), dp(6));
            v[0].setTextSize(TypedValue.COMPLEX_UNIT_SP, 20 * uiScale);
            for (TextView x : v) x.setIncludeFontPadding(false);
            v[1].setPadding(0, dp(3), 0, dp(2));
            texts.setPadding(0, 0, 0, 0);
            texts.setGravity(Gravity.CENTER_HORIZONTAL);
            v[1].setGravity(Gravity.CENTER_HORIZONTAL);
            v[2].setGravity(Gravity.CENTER_HORIZONTAL);
            v[1].setTextSize(TypedValue.COMPLEX_UNIT_SP, 18 * uiScale);
            v[1].setTextSize(TypedValue.COMPLEX_UNIT_SP, fit(18, v[1].getPaint().measureText(v[1].getText().toString()), avail) * uiScale);
            v[2].setTextSize(TypedValue.COMPLEX_UNIT_SP, 13 * uiScale);
            v[2].setTextSize(TypedValue.COMPLEX_UNIT_SP, fit(13, longestWord(v[2].getPaint(), v[2].getText().toString()), avail) * uiScale);
        }
    }

    private View link(int icon, boolean tint, String label, String url) {
        LinearLayout b = row();
        b.setPadding(dp(10), dp(5), dp(12), dp(5));
        b.setContentDescription(label);
        ImageView i = new ImageView(this);
        i.setImageResource(icon);
        if (tint) i.setColorFilter(INK);
        b.addView(i, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(16)));
        i.setAdjustViewBounds(true);
        TextView t = text(label, 13, INK, true);
        t.setPadding(dp(7), 0, 0, 0);
        b.addView(t);
        focusable(b, new TextView[]{t}, v -> openLink(url));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.rightMargin = dp(6);
        b.setLayoutParams(lp);
        return b;
    }

    private void openLink(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (android.content.ActivityNotFoundException e) {
            message(url);
        }
    }

    // A focusable, clickable tile that lights up when focused.
    private void focusable(View v, TextView[] texts, View.OnClickListener click) {
        v.setFocusable(true);
        v.setClickable(true);
        if (Build.VERSION.SDK_INT >= 26) v.setDefaultFocusHighlightEnabled(false);
        v.setOnClickListener(click);
        int[] colours = new int[texts.length];
        for (int i = 0; i < texts.length; i++) if (texts[i] != null) colours[i] = texts[i].getCurrentTextColor();
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(16));
        bg.setColor(CARD);
        v.setBackground(bg);
        v.setOnFocusChangeListener((view, has) -> {
            bg.setColor(has ? CARD_FOCUS : CARD);
            bg.setStroke(has ? dp(3) : 0, ACCENT);
            for (int i = 0; i < texts.length; i++) {
                if (texts[i] == null) continue;
                texts[i].setTextColor(has ? (colours[i] == ACCENT ? ACCENT_DARK : TEXT_ON_FOCUS) : colours[i]);
            }
            view.animate().scaleX(has ? 1.02f : 1f).scaleY(has ? 1.02f : 1f).setDuration(120);
        });
    }

    private LinearLayout pageColumn(int title) {
        LinearLayout list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(0, dp(4), dp(6), dp(10));
        LinearLayout head = row();
        // (The room under it is the row's: a margin on the arrow pushed it up out of the row.)
        head.setPadding(0, dp(4), dp(6), dp(8));
        // A back arrow for touch; it goes when a controller is connected.
        TextView back = text("◀", 17, ACCENT, true);
        back.setGravity(Gravity.CENTER);
        back.setIncludeFontPadding(false);
        GradientDrawable ring = new GradientDrawable();
        ring.setShape(GradientDrawable.OVAL);
        ring.setColor(CARD);
        ring.setStroke(dp(2), ACCENT);
        back.setBackground(ring);
        LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(dp(44), dp(44));
        blp.rightMargin = dp(10);
        back.setLayoutParams(blp);
        back.setOnClickListener(v -> goBack());
        back.setVisibility(controllerConnected() ? View.GONE : View.VISIBLE);
        backArrow = back;
        TextView t = text(getString(title), 28, INK, true);
        t.setPadding(dp(24), 0, 0, 0);
        head.addView(t, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        head.addView(back);
        pageHead = head;
        return list;
    }

    private boolean controllerConnected() {
        android.hardware.input.InputManager im = (android.hardware.input.InputManager) getSystemService(INPUT_SERVICE);
        for (int id : im.getInputDeviceIds()) {
            InputDevice d = im.getInputDevice(id);
            if (d == null || d.isVirtual()) continue;
            int src = d.getSources();
            if ((src & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    || (src & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) return true;
        }
        return false;
    }

    private final android.hardware.input.InputManager.InputDeviceListener devices =
            new android.hardware.input.InputManager.InputDeviceListener() {
                private void update() {
                    if (backArrow != null) backArrow.setVisibility(controllerConnected() ? View.GONE : View.VISIBLE);
                }
                public void onInputDeviceAdded(int id) { update(); }
                public void onInputDeviceRemoved(int id) { update(); }
                public void onInputDeviceChanged(int id) { update(); }
            };

    // A page: its title and back arrow stay put, the list scrolls under them. The edges fade,
    // and a focused row stops short of them, so its outline shows whole.
    private View scroll(View content) {
        ScrollView s = new ScrollView(this);
        s.setVerticalScrollBarEnabled(false);
        s.setVerticalFadingEdgeEnabled(true);
        s.setFadingEdgeLength(dp(12));
        s.addView(content);
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.addView(pageHead);
        column.addView(s, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        return column;
    }

    private LinearLayout.LayoutParams listItem() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(8);
        lp.leftMargin = dp(20);
        lp.rightMargin = dp(24);
        return lp;
    }

    private LinearLayout row() {
        LinearLayout r = new LinearLayout(this);
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setGravity(Gravity.CENTER_VERTICAL);
        return r;
    }

    private TextView text(String s, int sp, int colour, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp * uiScale);
        t.setTextColor(colour);
        if (bold) t.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD));
        return t;
    }

    private LinearLayout.LayoutParams weighted(int height, float weight, int top, int right) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, height, weight);
        lp.topMargin = top;
        lp.rightMargin = right;
        return lp;
    }

    private static void setHeight(View v, int height) {
        ViewGroup.LayoutParams lp = v.getLayoutParams();
        lp.height = height;
        v.setLayoutParams(lp);
    }

    private static FrameLayout.LayoutParams match() {
        return new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density * uiScale);
    }

    private static int wrap(int v, int n) {
        return ((v % n) + n) % n;
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception e) {
            return "?";
        }
    }

    private void hideSystemBars() {
        if (Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.hide(WindowInsets.Type.systemBars());
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        }
    }
}
