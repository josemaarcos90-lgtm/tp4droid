package io.github.cricastrocoli.tp4droid;

import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.libsdl.app.R;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

// The game's options menu and the 2-player race's screens, in the launcher's look, over the
// game (GameActivity). The game opens them (src/main.c); this view takes the buttons and
// touches while it shows, and sends back the options changed and what to do next.
final class GameMenu extends FrameLayout {
    interface Listener {
        void set(String name, int value);
        void action(int action);  // RESUME, RESET, QUIT or CONTINUE
        void closed();
        void login();   // RetroAchievements: the login form, then cheevosChanged()
        void signUp();  // the site's sign-up page, in the browser
    }

    static final int RESUME = 1, RESET = 2, QUIT = 3, CONTINUE = 4, CRASH_REPORT = 5;

    private static final int INK = LauncherActivity.INK, INK_DIM = LauncherActivity.INK_DIM, ACCENT = LauncherActivity.ACCENT;
    private static final int ACCENT_DARK = Color.rgb(170, 70, 20);
    private static final int CARD = Color.argb(214, 30, 14, 50);
    private static final int CARD_FOCUS = Color.rgb(255, 242, 228);
    private static final int TEXT_ON_FOCUS = Color.rgb(40, 16, 50);
    private static final int PANEL = Color.argb(236, 18, 9, 32);

    private final Listener listener;
    private final float scale;
    private final Map<String, Integer> values = new HashMap<>();
    private final Set<String> locked = new HashSet<>(), hidden = new HashSet<>();
    private boolean net;
    private final List<Row> rows = new ArrayList<>();
    private int sel;
    private ScrollView scroll;
    private boolean netShowing;
    private int netWhat;  // 1 waiting, 2 failed
    // The tabs: 0 the options, 1 RetroAchievements (L1 / R1). The game's ROM, for its set.
    private int tab;
    private java.io.File rom;
    private Cheevos.GameSet cheevosSet;
    private boolean cheevosLoading;

    // One line of the menu: an action, or an option with a value to step through.
    private abstract class Row {
        LinearLayout view;
        TextView label, value, desc;
        GradientDrawable bg;
        String name;  // the option's (for locking), or null
        String description;
        boolean keepDesc;  // the description shows when not selected too
        abstract void change(int step);  // +1 also for A / a tap
        String valueText() { return null; }
        boolean isLocked() { return name != null && locked.contains(name); }
    }

    GameMenu(Context c, Listener l) {
        super(c);
        listener = l;
        android.util.DisplayMetrics m = getResources().getDisplayMetrics();
        int w = Math.max(m.widthPixels, m.heightPixels), h = Math.min(m.widthPixels, m.heightPixels);
        scale = Math.max(0.7f, Math.min(1f, Math.min(h / m.density / 450f, w / m.density / 820f)));
        setBackgroundColor(Color.argb(150, 0, 0, 0));
        setClickable(true);  // touches stop here, not in the game
        setVisibility(GONE);
    }

    boolean showing() { return getVisibility() == VISIBLE; }

    void setRom(java.io.File f) { rom = f; }

    // After a login: the tab reads the set again.
    void cheevosChanged() {
        cheevosSet = null;
        if (showing() && !netShowing) { build(); select(0); }
    }

    // ---- The options menu ------------------------------------------------------------------

    // settings: "name value" lines; lockedHidden: the names that can't change now, "|", then
    // the ones this game doesn't have.
    void showMenu(String settings, String lockedHidden, boolean isNet) {
        values.clear();
        for (String line : settings.split("\n")) {
            String[] p = line.trim().split("\\s+");
            if (p.length == 2) try { values.put(p[0], Integer.parseInt(p[1])); } catch (NumberFormatException ignored) {}
        }
        String[] lh = lockedHidden.split("\\|", -1);
        locked.clear();
        hidden.clear();
        for (String n : lh[0].trim().split("\\s+")) if (!n.isEmpty()) locked.add(n);
        if (lh.length > 1) for (String n : lh[1].trim().split("\\s+")) if (!n.isEmpty()) hidden.add(n);
        net = isNet;
        netShowing = false;
        cheevosSet = null;  // unlocks may have come since the last look
        build();
        setVisibility(VISIBLE);
        select(0);
    }

    private int get(String n) { Integer v = values.get(n); return v == null ? 0 : v; }
    private boolean on(String n) { return get(n) != 0; }

    private void put(String n, int v) {
        values.put(n, v);
        listener.set(n, v);
    }

    private String onOff(boolean b) { return getContext().getString(b ? R.string.on : R.string.off); }
    private String str(int id) { return getContext().getString(id); }

    private void build() {
        removeAllViews();
        rows.clear();
        sel = 0;
        LinearLayout panel = panel(true);
        LinearLayout head = new LinearLayout(getContext());
        head.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = text(str(R.string.menu_title), 26, INK, true);
        head.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        TextView brand = text(str(R.string.app_name).toUpperCase(java.util.Locale.ROOT), 13, ACCENT, true);
        brand.setLetterSpacing(0.15f);
        head.addView(brand);
        // A back arrow for touch, as on the launcher's pages; it goes when a controller is connected.
        if (!controllerConnected()) {
            TextView back = text("◀", 17, ACCENT, true);
            back.setGravity(Gravity.CENTER);
            back.setIncludeFontPadding(false);
            GradientDrawable ring = new GradientDrawable();
            ring.setShape(GradientDrawable.OVAL);
            ring.setColor(CARD);
            ring.setStroke(dp(2), ACCENT);
            back.setBackground(ring);
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(dp(44), dp(44));
            blp.leftMargin = dp(14);
            back.setOnClickListener(v -> close(RESUME));
            head.addView(back, blp);
        }
        head.setPadding(dp(22), dp(14), dp(22), dp(8));
        panel.addView(head);
        LinearLayout tabs = new LinearLayout(getContext());
        tabs.setGravity(Gravity.CENTER_VERTICAL);
        tabs.setPadding(dp(18), 0, dp(22), dp(8));
        String[] names = {str(R.string.menu_tab_options), "RetroAchievements"};
        for (int i = 0; i < names.length; i++) {
            boolean on = i == tab;
            TextView chip = text(names[i], 14, on ? TEXT_ON_FOCUS : INK, true);
            chip.setPadding(dp(14), dp(5), dp(14), dp(5));
            GradientDrawable bg = new GradientDrawable();
            bg.setCornerRadius(dp(40));
            bg.setColor(on ? CARD_FOCUS : CARD);
            if (on) bg.setStroke(dp(2), ACCENT);
            chip.setBackground(bg);
            int t = i;
            chip.setOnClickListener(v -> switchTab(t));
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            lp.rightMargin = dp(8);
            tabs.addView(chip, lp);
        }
        TextView shoulder = text("L1 / R1", 13, INK_DIM, false);
        shoulder.setPadding(dp(6), 0, 0, 0);
        tabs.addView(shoulder);
        panel.addView(tabs);

        LinearLayout list = new LinearLayout(getContext());
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(0, 0, 0, dp(10));
        if (tab == 1) {
            buildCheevos(list);
            finish(panel, list);
            return;
        }
        // What to do first: back to the race, carry the championship on, start over, leave.
        action(list, R.string.menu_resume, () -> close(RESUME));
        if (!net && !hidden.contains("continue")) action(list, R.string.menu_continue, () -> close(CONTINUE));
        if (!net && !hidden.contains("reset")) action(list, R.string.menu_reset, () -> close(RESET));
        action(list, R.string.menu_quit, () -> close(QUIT));
        // A testing aid: the last two minutes, to find what made the game go wrong.
        if (!net) action(list, R.string.menu_crash_report, () -> {
            android.widget.Toast.makeText(getContext(), R.string.menu_crash_report_saved, android.widget.Toast.LENGTH_LONG).show();
            close(CRASH_REPORT);
        });

        section(list, R.string.section_screen);
        option(list, R.string.setting_view, R.string.setting_view_desc, "full_view", new Opt() {
            final int[] names = {R.string.off, R.string.view_on, R.string.view_tall};
            int cur() { return !on("full_view") ? 0 : on("tall_road") ? 2 : 1; }
            public String text() { return str(names[cur()]); }
            public void step(int s) {
                int v = ((cur() + s) % 3 + 3) % 3;
                put("full_view", v > 0 ? 1 : 0);
                put("tall_road", v == 2 ? 1 : 0);
            }
        });
        option(list, R.string.setting_map, R.string.setting_map_desc, "map_top", new Opt() {
            public String text() { return str(on("map_top") ? R.string.pos_top : R.string.pos_bottom); }
            public void step(int s) { put("map_top", on("map_top") ? 0 : 1); }
        });
        option(list, R.string.setting_speed, R.string.setting_speed_desc, "speed_bottom", new Opt() {
            public String text() { return str(on("speed_bottom") ? R.string.pos_bottom : R.string.pos_top); }
            public void step(int s) { put("speed_bottom", on("speed_bottom") ? 0 : 1); }
        });
        // "Câmera suave" is off and hidden in 1.1 (decision of 2026-12-18: visual glitches in
        // Top Gear 1); it comes back once tuned (Prefs.CAMERA_SMOOTHING).
        if (Prefs.CAMERA_SMOOTHING) toggle(list, R.string.setting_camera, R.string.setting_camera_desc, "camera_smoothing");
        toggle(list, R.string.setting_side, R.string.setting_side_desc, "side_by_side");
        option(list, R.string.setting_netview, R.string.setting_netview_desc, "net_own_view", new Opt() {
            final int[] names = {R.string.netview_both, R.string.netview_own, R.string.netview_inset};
            int cur() { return !on("net_own_view") ? 0 : on("net_window") ? 2 : 1; }
            public String text() { return str(names[cur()]); }
            public void step(int s) {
                int v = ((cur() + s) % 3 + 3) % 3;
                put("net_own_view", v > 0 ? 1 : 0);
                put("net_window", v == 2 ? 1 : 0);
            }
        });

        section(list, R.string.section_assists);
        toggle(list, R.string.setting_laps, R.string.setting_laps_desc, "lap_counter");
        toggle(list, R.string.setting_rival, R.string.setting_rival_desc, "rival_highlight");
        toggle(list, R.string.setting_rear, R.string.setting_rear_desc, "rear_warning");
        toggle(list, R.string.setting_ghost, R.string.setting_ghost_desc, "ghost");
        toggle(list, R.string.setting_best, R.string.setting_best_desc, "best_times");

        section(list, R.string.controls);
        toggle(list, R.string.setting_modern, R.string.setting_modern_desc, "modern_controls");
        option(list, R.string.setting_deadzone, R.string.setting_deadzone_desc, "stick_deadzone", new Opt() {
            public String text() { return get("stick_deadzone") + "%"; }
            public void step(int s) { put("stick_deadzone", Prefs.stepDeadZone(get("stick_deadzone"), s)); }
        });
        option(list, R.string.setting_rumble, R.string.setting_rumble_desc, "rumble", new Opt() {
            final int[] names = {R.string.off, R.string.rumble_light, R.string.rumble_strong};
            int cur() { return !on("rumble") ? 0 : on("rumble_strong") ? 2 : 1; }
            public String text() { return str(names[cur()]); }
            public void step(int s) {
                int v = ((cur() + s) % 3 + 3) % 3;
                put("rumble", v > 0 ? 1 : 0);
                put("rumble_strong", v == 2 ? 1 : 0);
            }
        });
        TextView more = text(str(R.string.menu_more), 13, INK_DIM, false);
        more.setPadding(dp(26), dp(2), dp(26), dp(8));
        list.addView(more);

        section(list, R.string.section_game);
        option(list, R.string.setting_language, R.string.setting_language_desc, "language", new Opt() {
            public String text() { return str(on("language") ? R.string.language_pt : R.string.language_en); }
            public void step(int s) { put("language", on("language") ? 0 : 1); }
        });
        toggle(list, R.string.setting_autosave, R.string.setting_autosave_desc, "auto_save");
        toggle(list, R.string.setting_music, R.string.setting_music_desc, "keep_music");
        toggle(list, R.string.setting_md_music, R.string.setting_md_music_desc, "md_music");
        toggle(list, R.string.setting_md_mix, R.string.setting_md_mix_desc, "md_mix");

        section(list, R.string.section_video);
        toggle(list, R.string.setting_wide, R.string.setting_wide_desc, "wide");
        toggle(list, R.string.setting_blur, R.string.setting_blur_desc, "blur_fill");
        option(list, R.string.setting_aspect, R.string.setting_aspect_desc, "aspect", new Opt() {
            public String text() { return str(get("aspect") == 1 ? R.string.aspect_87 : R.string.aspect_43); }
            public void step(int s) { put("aspect", get("aspect") == 1 ? 0 : 1); }
        });
        option(list, R.string.setting_filter, R.string.setting_filter_desc, "filter", new Opt() {
            final int[] names = {R.string.filter_sharp, R.string.filter_smooth, R.string.filter_scanlines};
            public String text() { return str(names[Math.max(0, Math.min(2, get("filter")))]); }
            public void step(int s) { put("filter", ((get("filter") + s) % 3 + 3) % 3); }
        });
        toggle(list, R.string.setting_integer, R.string.setting_integer_desc, "integer_scale");
        toggle(list, R.string.setting_tv, R.string.setting_tv_desc, "tv_colour");

        section(list, R.string.section_performance);
        option(list, R.string.setting_smooth, R.string.setting_smooth_desc, "smooth", new Opt() {
            public String text() { return onOff(on("smooth")); }
            public void step(int s) {
                boolean v = !on("smooth");
                put("smooth", v ? 1 : 0);
                if (!v && on("high_fps")) put("high_fps", 0);  // in-between pictures need it
            }
        });
        option(list, R.string.setting_highfps, R.string.setting_highfps_desc, "high_fps", new Opt() {
            public String text() { return onOff(on("high_fps")); }
            public void step(int s) {
                boolean v = !on("high_fps");
                put("high_fps", v ? 1 : 0);
                if (v && !on("smooth")) put("smooth", 1);
            }
        });
        toggle(list, R.string.setting_vsync, R.string.setting_vsync_desc, "vsync");
        finish(panel, list);
    }

    private void finish(LinearLayout panel, LinearLayout list) {
        scroll = new ScrollView(getContext());
        scroll.setVerticalScrollBarEnabled(false);
        scroll.addView(list);
        panel.addView(scroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        panel.addView(hints(new String[][]{{"✥", str(R.string.hint_move)}, {"A", str(R.string.hint_select)},
                {"◀▶", str(R.string.hint_change)}, {"B", str(R.string.hint_back)}}));
    }

    private void switchTab(int t) {
        if (t == tab) return;
        tab = t;
        build();
        select(0);
    }

    // The RetroAchievements tab: the login while there's none; then the running game's set.
    private void buildCheevos(LinearLayout list) {
        String user = Cheevos.user(getContext());
        if (user == null) {
            TextView about = text(str(R.string.cheevos_about), 15, INK_DIM, false);
            about.setPadding(dp(26), 0, dp(26), dp(10));
            about.setLineSpacing(0, 1.15f);
            list.addView(about);
            action(list, R.string.cheevos_login, () -> listener.login());
            action(list, R.string.cheevos_sign_up, () -> listener.signUp());
            return;
        }
        TextView head = text("", 16, INK, true);
        head.setPadding(dp(26), 0, dp(26), dp(6));
        list.addView(head);
        Cheevos.GameSet set = cheevosSet;
        if (rom == null) {
            head.setText(user);
        } else if (set == null) {
            head.setText(str(R.string.cheevos_loading));
            if (!cheevosLoading) {
                cheevosLoading = true;
                java.io.File f = rom;
                new Thread(() -> {
                    Cheevos.GameSet r = Cheevos.load(getContext(), f);
                    post(() -> {
                        cheevosLoading = false;
                        cheevosSet = r;
                        if (showing() && !netShowing && tab == 1) { build(); select(0); }
                    });
                }).start();
            }
        } else if (set.error != null) {
            head.setText(set.error.isEmpty() ? str(R.string.cheevos_no_answer) : set.error);
            action(list, R.string.cheevos_retry, this::cheevosChanged);
        } else if (set.noSet) {
            head.setText(str(R.string.cheevos_no_set));
        } else {
            head.setText(set.score >= 0 ? getContext().getString(R.string.cheevos_user_line, user, set.score) : user);
            TextView progress = text(getContext().getString(R.string.cheevos_progress, set.unlocked(), set.list.size(),
                    set.pointsUnlocked(), set.points()), 14, ACCENT, true);
            progress.setPadding(dp(26), 0, dp(26), dp(10));
            list.addView(progress);
            for (Cheevos.Ach a : set.list) achievementRow(list, a);
        }
    }

    // One achievement: badge, title, description (always shown) and points.
    private void achievementRow(LinearLayout list, Cheevos.Ach a) {
        Row r = new Row() {
            void change(int step) {}
        };
        r.description = a.description;
        r.keepDesc = true;
        android.widget.ImageView badge = new android.widget.ImageView(getContext());
        Cheevos.badge(getContext(), a.badge, !a.unlocked, badge);
        addRow(list, r, a.title, badge, (a.unlocked ? "✓  " : "") + a.points);
        r.view.setAlpha(a.unlocked ? 1f : 0.75f);
    }

    private interface Opt {
        String text();
        void step(int s);
    }

    private void toggle(LinearLayout list, int label, int desc, String key) {
        option(list, label, desc, key, new Opt() {
            public String text() { return onOff(on(key)); }
            public void step(int s) { put(key, on(key) ? 0 : 1); }
        });
    }

    private void option(LinearLayout list, int label, int desc, String key, Opt o) {
        if (hidden.contains(key)) return;
        Row r = new Row() {
            void change(int step) {
                if (isLocked()) return;
                o.step(step);
                refreshValues();
            }
            String valueText() { return needsMdRom() ? onOff(false) : o.text(); }
            boolean needsMdRom() { return isLocked() && "md_music".equals(key) && !net; }
        };
        r.name = key;
        // The Mega Drive music is listed even without that ROM, to say how to get it.
        if (r.isLocked() && "md_music".equals(key) && !net) r.description = str(R.string.setting_md_music_need_rom);
        else r.description = r.isLocked() ? str(net ? R.string.menu_locked_net : R.string.menu_locked_replay) : str(desc);
        addRow(list, r, str(label));
    }

    private void action(LinearLayout list, int label, Runnable run) {
        Row r = new Row() {
            void change(int step) { if (step > 0) run.run(); }
        };
        addRow(list, r, str(label));
    }

    private void addRow(LinearLayout list, Row r, String label) { addRow(list, r, label, null, null); }

    // icon: a picture before the texts; fixed: a value that doesn't change (no ◀ ▶).
    private void addRow(LinearLayout list, Row r, String label, View icon, String fixed) {
        LinearLayout v = new LinearLayout(getContext());
        v.setGravity(Gravity.CENTER_VERTICAL);
        v.setPadding(dp(18), dp(10), dp(18), dp(10));
        if (icon != null) {
            LinearLayout.LayoutParams ip = new LinearLayout.LayoutParams(dp(44), dp(44));
            ip.rightMargin = dp(14);
            v.addView(icon, ip);
        }
        LinearLayout texts = new LinearLayout(getContext());
        texts.setOrientation(LinearLayout.VERTICAL);
        r.label = text(label, 17, r.isLocked() ? INK_DIM : INK, true);
        texts.addView(r.label);
        if (r.description != null) {
            r.desc = text(r.description, 13, INK_DIM, false);
            r.desc.setVisibility(r.keepDesc ? VISIBLE : GONE);  // only the selected row's
            texts.addView(r.desc);
        }
        v.addView(texts, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        if (r.valueText() != null) {
            r.value = text("", 17, r.isLocked() ? INK_DIM : ACCENT, true);
            r.value.setPadding(dp(12), 0, 0, 0);
            v.addView(r.value);
        } else if (fixed != null) {
            TextView f = text(fixed, 16, ACCENT, true);
            f.setPadding(dp(12), 0, 0, 0);
            v.addView(f);
        }
        r.bg = new GradientDrawable();
        r.bg.setCornerRadius(dp(16));
        r.bg.setColor(CARD);
        v.setBackground(r.bg);
        r.view = v;
        int index = rows.size();
        // A tap selects the row and changes it: on the value's left half (◀) back, else forward.
        float[] tapX = {-1};
        v.setOnTouchListener((view, e) -> {
            if (e.getActionMasked() == MotionEvent.ACTION_UP) tapX[0] = e.getX();
            return false;
        });
        v.setOnClickListener(view -> {
            select(index);
            boolean back = r.value != null && tapX[0] >= r.value.getLeft() && tapX[0] < r.value.getLeft() + r.value.getWidth() / 2f;
            r.change(back ? -1 : 1);
        });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(6);
        lp.leftMargin = dp(16);
        lp.rightMargin = dp(16);
        list.addView(v, lp);
        rows.add(r);
        paint(r, false);
    }

    private void section(LinearLayout list, int title) {
        TextView t = text(str(title).toUpperCase(java.util.Locale.ROOT), 14, ACCENT, true);
        t.setLetterSpacing(0.15f);
        t.setPadding(dp(22), dp(12), 0, dp(4));
        list.addView(t);
    }

    private void refreshValues() {
        for (Row r : rows) if (r.value != null) r.value.setText(r.isLocked() ? r.valueText() : "◀  " + r.valueText() + "  ▶");
    }

    private void paint(Row r, boolean focus) {
        r.bg.setColor(focus ? CARD_FOCUS : CARD);
        r.bg.setStroke(focus ? dp(3) : 0, ACCENT);
        boolean dim = r.isLocked();
        r.label.setTextColor(focus ? TEXT_ON_FOCUS : dim ? INK_DIM : INK);
        if (r.value != null) r.value.setTextColor(focus ? (dim ? TEXT_ON_FOCUS : ACCENT_DARK) : dim ? INK_DIM : ACCENT);
        if (r.desc != null) {
            r.desc.setTextColor(focus ? TEXT_ON_FOCUS : INK_DIM);
            r.desc.setVisibility(focus || r.keepDesc ? VISIBLE : GONE);
        }
        if (r.value != null) refreshValues();
    }

    private void select(int i) {
        if (rows.isEmpty()) return;
        i = ((i % rows.size()) + rows.size()) % rows.size();
        if (sel < rows.size()) paint(rows.get(sel), false);
        sel = i;
        Row r = rows.get(sel);
        paint(r, true);
        // Keep it in view (after its description has been laid out).
        ScrollView scroll = this.scroll;
        if (scroll == null) return;  // the race screens don't scroll
        r.view.post(() -> {
            int top = r.view.getTop() - dp(30), bottom = r.view.getBottom() + dp(16);
            int y = scroll.getScrollY(), h = scroll.getHeight();
            if (sel == 0) scroll.smoothScrollTo(0, 0);
            else if (top < y) scroll.smoothScrollTo(0, top);
            else if (bottom > y + h) scroll.smoothScrollTo(0, bottom - h);
        });
    }

    private boolean controllerConnected() {
        android.hardware.input.InputManager im =
                (android.hardware.input.InputManager) getContext().getSystemService(Context.INPUT_SERVICE);
        for (int id : im.getInputDeviceIds()) {
            android.view.InputDevice d = im.getInputDevice(id);
            if (d == null || d.isVirtual()) continue;
            int src = d.getSources();
            if ((src & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
                    || (src & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK) return true;
        }
        return false;
    }

    private void close(int action) {
        setVisibility(GONE);
        removeAllViews();
        listener.action(action);
        listener.closed();
    }

    // ---- The 2-player race's screens -------------------------------------------------------

    // what: 0 none, 1 waiting for the other device, 2 the race stopped (error: NetError).
    void netScreen(int what, int player, String address, int error) {
        if (what == 0) {
            if (netShowing) { netShowing = false; setVisibility(GONE); removeAllViews(); listener.closed(); }
            return;
        }
        netShowing = true;
        netWhat = what;
        removeAllViews();
        rows.clear();
        scroll = null;
        sel = 0;
        LinearLayout panel = panel(false);
        LinearLayout body = new LinearLayout(getContext());
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(30), dp(24), dp(30), dp(24));
        TextView head = text(str(player == 2 ? R.string.net_title_join : R.string.net_title_host).toUpperCase(java.util.Locale.ROOT), 14, ACCENT, true);
        head.setLetterSpacing(0.12f);
        body.addView(head);
        String title, desc;
        if (what == 2) {
            title = str(R.string.net_ended);
            int[] errors = {R.string.net_err_lost, R.string.net_err_socket, R.string.net_err_port, R.string.net_err_address,
                    R.string.net_err_no_answer, R.string.net_err_lost, R.string.net_err_drift, R.string.net_err_game,
                    R.string.net_err_old_here, R.string.net_err_old_there};
            desc = str(errors[error >= 0 && error < errors.length ? error : 0]);
        } else if (player == 2) {
            title = str(R.string.net_connecting);
            desc = "";
        } else {
            title = str(R.string.net_waiting);
            desc = str(R.string.net_waiting_desc) + (address.isEmpty() ? "" : "\n" + getContext().getString(R.string.net_this_device, address));
        }
        TextView t = text(title, 28, INK, true);
        t.setPadding(0, dp(6), 0, dp(6));
        body.addView(t);
        if (!desc.isEmpty()) {
            TextView d = text(desc, 16, INK_DIM, false);
            d.setLineSpacing(0, 1.15f);
            body.addView(d);
        }
        LinearLayout list = new LinearLayout(getContext());
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(0, dp(18), 0, 0);
        list.setTranslationX(-dp(16));  // the button's edge under the text's
        action(list, what == 2 ? R.string.ok : R.string.net_cancel, () -> {
            setVisibility(GONE);
            removeAllViews();
            netShowing = false;
            listener.action(QUIT);
        });
        body.addView(list, new LinearLayout.LayoutParams(dp(260), ViewGroup.LayoutParams.WRAP_CONTENT));
        panel.addView(body);
        setVisibility(VISIBLE);
        select(0);
    }

    // ---- Input -----------------------------------------------------------------------------

    // A button while showing (all are taken: the game doesn't see them).
    boolean key(KeyEvent e) {
        if (e.getAction() != KeyEvent.ACTION_DOWN) return true;
        int code = e.getKeyCode();
        boolean first = e.getRepeatCount() == 0;
        switch (code) {
            case KeyEvent.KEYCODE_DPAD_UP: move(-1); break;
            case KeyEvent.KEYCODE_DPAD_DOWN: move(1); break;
            case KeyEvent.KEYCODE_DPAD_LEFT: step(-1); break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: step(1); break;
            case KeyEvent.KEYCODE_BUTTON_L1: case KeyEvent.KEYCODE_BUTTON_R1:
                if (first && !netShowing) switchTab(1 - tab);
                break;
            case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_DPAD_CENTER: case KeyEvent.KEYCODE_ENTER:
                if (first && !rows.isEmpty()) rows.get(sel).change(1);
                break;
            case KeyEvent.KEYCODE_BUTTON_B: case KeyEvent.KEYCODE_BACK: case KeyEvent.KEYCODE_ESCAPE:
            case KeyEvent.KEYCODE_BUTTON_START: case KeyEvent.KEYCODE_BUTTON_MODE:
                if (!first) break;
                if (netShowing) { if (code != KeyEvent.KEYCODE_BUTTON_START || netWhat == 2) rows.get(0).change(1); }
                else close(RESUME);
                break;
            default: break;
        }
        return true;
    }

    private void move(int d) {
        if (!netShowing) select(sel + d);
    }

    private void step(int d) {
        if (netShowing || rows.isEmpty()) return;
        Row r = rows.get(sel);
        if (r.value != null) r.change(d);
    }

    // The D-pad as a hat, or the left stick: newly pushed directions move.
    private int lastX, lastY;
    void motion(MotionEvent e) {
        float x = e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        if (Math.abs(x) < 0.5f) x = e.getAxisValue(MotionEvent.AXIS_X);
        if (Math.abs(y) < 0.5f) y = e.getAxisValue(MotionEvent.AXIS_Y);
        int dx = x > 0.6f ? 1 : x < -0.6f ? -1 : 0, dy = y > 0.6f ? 1 : y < -0.6f ? -1 : 0;
        if (dy != 0 && dy != lastY) move(dy);
        if (dx != 0 && dx != lastX) step(dx);
        lastX = dx;
        lastY = dy;
    }

    // ---- Look ------------------------------------------------------------------------------

    // The menu's panel fills the height; a race screen's is as tall as what it says.
    private LinearLayout panel(boolean full) {
        LinearLayout panel = new LinearLayout(getContext());
        panel.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(22));
        bg.setColor(PANEL);
        bg.setStroke(dp(2), Color.argb(120, 255, 160, 70));
        panel.setBackground(bg);
        panel.setClickable(true);
        android.util.DisplayMetrics m = getResources().getDisplayMetrics();
        int w = Math.min(m.widthPixels - dp(32), dp(760));
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(w, full ? ViewGroup.LayoutParams.MATCH_PARENT : ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER);
        lp.topMargin = lp.bottomMargin = dp(14);
        addView(panel, lp);
        return panel;
    }

    private LinearLayout hints(String[][] items) {
        LinearLayout h = new LinearLayout(getContext());
        h.setGravity(Gravity.CENTER_VERTICAL);
        h.setPadding(dp(22), dp(8), dp(22), dp(12));
        for (String[] it : items) {
            TextView g = text(it[0], 14, ACCENT, true);
            h.addView(g);
            TextView l = text(it[1], 14, INK_DIM, false);
            l.setPadding(dp(6), 0, dp(18), 0);
            h.addView(l);
        }
        return h;
    }

    private TextView text(String s, int sp, int colour, boolean bold) {
        TextView t = new TextView(getContext());
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp * scale);
        t.setTextColor(colour);
        if (bold) t.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD));
        return t;
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density * scale);
    }
}
