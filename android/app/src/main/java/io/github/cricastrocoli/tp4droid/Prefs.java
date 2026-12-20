package io.github.cricastrocoli.tp4droid;

import android.content.Context;
import android.content.SharedPreferences;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

// The launcher's settings. The game's own options live in settings.txt ("name value" lines)
// and its controls in controls.txt, both in the app's folder (see src/main.c): the launcher
// reads and writes those same files, so the options menu in the game (Back) and the launcher
// always agree. Touch settings, which only the app knows, are kept in SharedPreferences.
final class Prefs {
    private final Context context;
    private final SharedPreferences sp;
    private final Map<String, Integer> game = new LinkedHashMap<>();

    // Android's defaults in the game (src/main.c): widescreen, full-screen view, smooth
    // motion and high frame rate on; VSync on; the lap counter on; in network races the
    // other player's view in a small window; the rest off.
    private static final String[][] DEFAULTS = {
            {"aspect", "0"}, {"filter", "0"}, {"fullscreen", "1"}, {"integer_scale", "0"}, {"rumble", "1"},
            {"rumble_strong", "0"}, {"keep_music", "1"}, {"md_music", "0"}, {"md_mix", "1"}, {"smooth", "1"}, {"full_view", "1"}, {"tall_road", "0"},
            {"map_top", "0"}, {"speed_bottom", "0"}, {"wide", "1"}, {"side_by_side", "0"}, {"net_own_view", "1"}, {"net_window", "1"}, {"ghost", "0"}, {"best_times", "0"}, {"camera_smoothing", "0"},
            {"auto_save", "1"}, {"high_fps", "1"}, {"tv_colour", "0"}, {"vsync", "1"}, {"rear_warning", "1"}, {"modern_controls", "1"},
            {"stick_deadzone", "4"}, {"lap_counter", "1"}, {"rival_highlight", "1"}, {"blur_fill", "1"}};

    // The stick dead zones offered with the modern controls, in % of the stick's travel.
    static final int[] DEAD_ZONES = {1, 2, 4, 6, 8, 10, 12, 15, 20, 25};

    // The dead zone s steps from cur, stopping at either end.
    static int stepDeadZone(int cur, int s) {
        int i = 0;
        while (i < DEAD_ZONES.length - 1 && DEAD_ZONES[i] < cur) i++;
        return DEAD_ZONES[Math.max(0, Math.min(DEAD_ZONES.length - 1, i + s))];
    }

    Prefs(Context c) {
        context = c;
        sp = c.getSharedPreferences("tp4droid", Context.MODE_PRIVATE);
        load();
        // First run: the game gets the same defaults the launcher shows.
        if (!settingsFile().exists()) set("aspect", get("aspect"));
    }

    // ---- settings.txt ----------------------------------------------------------------------

    private File settingsFile() { return new File(Roms.dir(context), "settings.txt"); }

    void load() {
        game.clear();
        for (String[] d : DEFAULTS) game.put(d[0], Integer.parseInt(d[1]));
        // The game's menus in Portuguese when the phone is.
        game.put("language", "pt".equals(java.util.Locale.getDefault().getLanguage()) ? 1 : 0);
        // Pictures between the game's 60 frames: on by default only on a 120 Hz screen (or
        // faster). A 90 Hz phone may be too slow for them (a Moto G04 stalled until they were
        // turned off); it can still turn them on by hand.
        game.put("high_fps", fastScreen() ? 1 : 0);
        // A 4:3 screen (Pocket Nova and the like) has no room for widescreen: off there.
        game.put("wide", wideScreen() ? 1 : 0);
        String text = read(settingsFile());
        if (text == null) {
            // A new install: the defaults are right.
            sp.edit().putBoolean(HIGH_FPS_120, true).putBoolean(KEEP_MUSIC_ON, true).commit();
            return;
        }
        for (String line : text.split("\n")) {
            String[] p = line.trim().split("\\s+");
            if (p.length != 2) continue;
            if (p[0].equals("net_solo") || p[0].equals("net_inset")) continue;  // the first 1.1 tests' names
            try { game.put(p[0], Integer.parseInt(p[1])); } catch (NumberFormatException ignored) {}
        }
        if (!wideScreen()) game.put("wide", 0);  // even when saved on (the game does the same)
        if (!CAMERA_SMOOTHING && on("camera_smoothing")) set("camera_smoothing", 0);  // off in 1.1, even when saved on
        // Up to 1.0.4 the default was on from 90 Hz, and the first run saved it: once, on the
        // update, it goes off below 120 Hz. From then on the saved choice stands.
        if (!sp.getBoolean(HIGH_FPS_120, false)) {
            sp.edit().putBoolean(HIGH_FPS_120, true).commit();
            if (!fastScreen() && on("high_fps")) set("high_fps", 0);
        }
        // Up to the 1.1 tests "Música inteira" (Top Gear 2: the tyres' squeal no longer cuts the
        // music, as it does on the cartridge) was off by default, and the first run saved it off:
        // once, on the update, it goes on. From then on the saved choice stands.
        if (!sp.getBoolean(KEEP_MUSIC_ON, false)) {
            sp.edit().putBoolean(KEEP_MUSIC_ON, true).commit();
            if (!on("keep_music")) set("keep_music", 1);
        }
    }

    // Set once "Música inteira" has been turned on (see load).
    private static final String KEEP_MUSIC_ON = "keep_music_on";

    // "Câmera suave" (hills move the horizon gently): off and hidden in 1.1, by the user's decision
    // (2026-12-18, glitches in Top Gear 1); true brings the option back.
    static final boolean CAMERA_SMOOTHING = false;

    // Set once the 90 Hz screens' high frame rate has been turned off (see load).
    private static final String HIGH_FPS_120 = "high_fps_120hz";

    // The screen can refresh at 120 Hz or more (119.88 counts).
    private boolean fastScreen() { return maxRefresh() >= 119; }

    // The screen is wider than about 3:2 (its long side over its short side).
    static boolean wideScreen(Context c) {
        android.util.DisplayMetrics m = new android.util.DisplayMetrics();
        try {
            android.view.Display d = ((android.hardware.display.DisplayManager) c.getSystemService(Context.DISPLAY_SERVICE))
                    .getDisplay(android.view.Display.DEFAULT_DISPLAY);
            if (d == null) return true;
            d.getRealMetrics(m);
        } catch (RuntimeException e) {
            return true;
        }
        int lo = Math.min(m.widthPixels, m.heightPixels), hi = Math.max(m.widthPixels, m.heightPixels);
        return lo <= 0 || hi > lo * 1.45f;
    }

    private boolean wideScreen() { return wideScreen(context); }

    // The fastest refresh rate the screen offers.
    private float maxRefresh() {
        float best = 60;
        try {
            android.view.Display d = ((android.hardware.display.DisplayManager) context.getSystemService(Context.DISPLAY_SERVICE))
                    .getDisplay(android.view.Display.DEFAULT_DISPLAY);
            if (d == null) return best;
            best = Math.max(best, d.getRefreshRate());
            if (android.os.Build.VERSION.SDK_INT >= 23) {
                for (android.view.Display.Mode m : d.getSupportedModes()) best = Math.max(best, m.getRefreshRate());
            }
        } catch (RuntimeException ignored) {
        }
        return best;
    }

    int get(String name) {
        Integer v = game.get(name);
        return v == null ? 0 : v;
    }

    boolean on(String name) { return get(name) != 0; }

    void set(String name, int value) {
        game.put(name, value);
        StringBuilder s = new StringBuilder();
        for (Map.Entry<String, Integer> e : game.entrySet()) s.append(e.getKey()).append(' ').append(e.getValue()).append('\n');
        write(settingsFile(), s.toString());
    }

    void toggle(String name) { set(name, on(name) ? 0 : 1); }

    // The full-screen view: off, on, or on with the tall road.
    int view() { return !on("full_view") ? 0 : on("tall_road") ? 2 : 1; }
    void setView(int v) { set("full_view", v > 0 ? 1 : 0); set("tall_road", v == 2 ? 1 : 0); }

    // Network races: both views, only this device's, or that with the other's in a small window.
    int netView() { return !on("net_own_view") ? 0 : on("net_window") ? 2 : 1; }
    void setNetView(int v) { set("net_own_view", v > 0 ? 1 : 0); set("net_window", v == 2 ? 1 : 0); }

    // Rumble: off, light, strong.
    int rumble() { return !on("rumble") ? 0 : on("rumble_strong") ? 2 : 1; }
    void setRumble(int v) { set("rumble", v > 0 ? 1 : 0); set("rumble_strong", v == 2 ? 1 : 0); }

    // "Light mode", for slow devices: the options that make the game redraw every frame in its own
    // way (the one-player full view, widescreen, smooth motion; src/game.c updateRedraw) are off,
    // and it draws as the cartridge does. Turning it off brings back this device's defaults.
    boolean lightMode() { return view() == 0 && !on("wide") && !on("smooth") && !on("high_fps"); }

    void setLightMode(boolean v) {
        if (v) {
            setView(0);
            set("wide", 0);
            setSmooth(false);  // also turns the high frame rate off
            set("blur_fill", 0);
        } else {
            setView(1);
            set("wide", wideScreen() ? 1 : 0);
            setSmooth(true);
            set("high_fps", fastScreen() ? 1 : 0);
            set("blur_fill", 1);
        }
    }

    // High frame rate turns smooth motion on with it (as --high-fps does).
    void setHighFps(boolean v) { set("high_fps", v ? 1 : 0); if (v) set("smooth", 1); }
    void setSmooth(boolean v) { set("smooth", v ? 1 : 0); if (!v) set("high_fps", 0); }

    // ---- controls.txt: the gamepad buttons for each SNES button ----------------------------

    static final String[] SNES = {"B", "A", "Y", "X", "L", "R", "START", "SELECT"};
    private static final String[] PAD_DEFAULT = {"a", "b", "x", "y", "leftshoulder", "rightshoulder", "start", "back"};

    private File controlsFile() { return new File(Roms.dir(context), "controls.txt"); }

    // The gamepad button bound to each of SNES (the first "pad" line for it).
    String[] padButtons() {
        String[] r = PAD_DEFAULT.clone();
        String text = read(controlsFile());
        if (text == null) return r;
        boolean[] seen = new boolean[SNES.length];
        for (String line : text.split("\n")) {
            String[] p = line.trim().split("\\s+");
            if (p.length != 3 || !p[1].equalsIgnoreCase("pad")) continue;
            for (int i = 0; i < SNES.length; i++) {
                if (p[0].equalsIgnoreCase(SNES[i]) && !seen[i]) { r[i] = p[2]; seen[i] = true; }
            }
        }
        return r;
    }

    // Binds a SNES button to a gamepad button; a button already used by another SNES button
    // swaps with it. The keyboard lines and the D-pad stay as they are.
    void setPadButton(int snes, String pad) {
        String[] cur = padButtons();
        for (int i = 0; i < cur.length; i++) if (i != snes && cur[i].equals(pad)) cur[i] = cur[snes];
        cur[snes] = pad;
        writePad(cur);
    }

    void resetPad() { writePad(PAD_DEFAULT.clone()); }

    private void writePad(String[] pad) {
        String text = read(controlsFile());
        if (text == null) text = "UP key Up\nDOWN key Down\nLEFT key Left\nRIGHT key Right\nB key Z\nA key X\nY key A\n"
                + "X key S\nL key Q\nR key W\nSTART key Return\nSELECT key Right Shift\n"
                + "UP pad dpup\nDOWN pad dpdown\nLEFT pad dpleft\nRIGHT pad dpright\n";
        StringBuilder s = new StringBuilder();
        for (String line : text.split("\n")) {
            String[] p = line.trim().split("\\s+");
            boolean ours = false;
            if (p.length == 3 && p[1].equalsIgnoreCase("pad")) for (String b : SNES) ours |= p[0].equalsIgnoreCase(b);
            if (!ours) s.append(line).append('\n');
        }
        for (int i = 0; i < SNES.length; i++) s.append(SNES[i]).append(" pad ").append(pad[i]).append('\n');
        write(controlsFile(), s.toString());
    }

    // ---- The app's own ---------------------------------------------------------------------

    int selected() { return sp.getInt("game", 0); }
    void setSelected(int g) { sp.edit().putInt("game", g).apply(); }

    // Touch controls: 0 automatic (only without a controller), 1 always, 2 never.
    // The resolution the game draws at: the height of its surface in lines, which the screen
    // then scales up to its own size (0 = the screen's own). Fewer lines means less for a slow
    // graphics chip to fill. It takes effect when a game starts (GameActivity).
    static final int[] RESOLUTIONS = {0, 1080, 720, 540, 480};
    int resolution() { int v = sp.getInt("resolution", 0); return v >= 0 && v < RESOLUTIONS.length ? v : 0; }
    void setResolution(int i) { sp.edit().putInt("resolution", Math.max(0, Math.min(RESOLUTIONS.length - 1, i))).apply(); }

    int touchMode() { return sp.getInt("touch", 0); }
    void setTouchMode(int m) { sp.edit().putInt("touch", m).apply(); }

    // The touch layout, as TouchControls writes it ("" = the default).
    // The Mega Drive game has its own buttons, so its own layout.
    String layout(boolean md) { return sp.getString(md ? "layout_md" : "layout", ""); }
    void setLayout(boolean md, String l) { sp.edit().putString(md ? "layout_md" : "layout", l).apply(); }

    // ---- Files -----------------------------------------------------------------------------

    private static String read(File f) {
        if (!f.exists()) return null;
        try {
            return new String(java.nio.file.Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8);
        } catch (Exception e) {
            return null;
        }
    }

    private static void write(File f, String s) {
        try (FileOutputStream o = new FileOutputStream(f)) {
            o.write(s.getBytes(StandardCharsets.UTF_8));
        } catch (Exception ignored) {
        }
    }
}
