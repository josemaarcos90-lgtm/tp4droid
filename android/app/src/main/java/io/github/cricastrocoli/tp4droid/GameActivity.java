package io.github.cricastrocoli.tp4droid;

import android.content.Context;
import android.hardware.input.InputManager;
import android.os.Build;
import android.os.Bundle;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.view.InputDevice;
import android.view.ViewGroup;

import org.libsdl.app.SDLActivity;

// The game: SDL's activity running the port (libmain.so) on the ROM the launcher chose, with
// the on-screen controls over it. It runs in its own process (":game", see the manifest), so
// every start is a fresh one: the native code keeps its state in globals.
public class GameActivity extends SDLActivity {
    static final String EXTRA_ROM = "rom", EXTRA_TOUCH = "touch", EXTRA_LAYOUT = "layout";
    // A 2-player race on the network: "host", or the address to join ("192.168.0.5:47820").
    static final String EXTRA_NET = "net";
    // The saved championship is carried on from its next race (src/main.c, --continue).
    static final String EXTRA_CONTINUE = "continue";

    static native void nativeTouch(int mask);
    static native void nativeMenu();
    static native void nativeMenuSet(String name, int value);
    static native void nativeMenuAction(int action);
    static native void nativeCheevosStart();

    private TouchControls touch;
    private GameMenu menu;
    private int touchMode;
    private InputManager inputs;
    private android.net.wifi.WifiManager.WifiLock wifiLock;

    @Override
    protected String[] getArguments() {
        String rom = getIntent().getStringExtra(EXTRA_ROM);
        String net = getIntent().getStringExtra(EXTRA_NET);
        java.util.List<String> args = new java.util.ArrayList<>();
        if ("host".equals(net)) args.add("--net-host");
        else if (net != null) { args.add("--net-join"); args.add(net); }
        if (net != null) { args.add("--net-name"); args.add(Build.MODEL.replace('_', ' ')); }
        if (net == null && getIntent().getBooleanExtra(EXTRA_CONTINUE, false)) args.add("--continue");
        if (rom != null) args.add(rom);
        return args.toArray(new String[0]);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // Bars hidden before SDL makes its surface, so its first size is the whole screen.
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            android.view.WindowInsetsController ic = getWindow().getDecorView().getWindowInsetsController();
            if (ic != null) {
                ic.hide(android.view.WindowInsets.Type.systemBars());
                ic.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        }
        super.onCreate(savedInstanceState);
        if (mLayout == null) return;  // SDL couldn't start (it says why)
        // The game draws edge to edge: no bar backgrounds or contrast scrims over it (with the
        // touch controls showing, Android otherwise paints the hidden bars' strips black).
        android.view.Window w = getWindow();
        // and no window background: the hole Android cuts in it for the game keeps the size the
        // screen had before the bars hid, so the background would cover the game's edges.
        w.setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(android.graphics.Color.TRANSPARENT));
        w.setStatusBarColor(android.graphics.Color.TRANSPARENT);
        w.setNavigationBarColor(android.graphics.Color.TRANSPARENT);
        if (Build.VERSION.SDK_INT >= 29) {
            w.setStatusBarContrastEnforced(false);
            w.setNavigationBarContrastEnforced(false);
        }
        if (Build.VERSION.SDK_INT >= 30) w.setDecorFitsSystemWindows(false);
        if (getIntent().getStringExtra(EXTRA_NET) != null) wifiLock = NetLobby.wifiLock(this);
        menu = new GameMenu(this, new GameMenu.Listener() {
            public void set(String name, int value) { nativeMenuSet(name, value); }
            public void action(int a) { nativeMenuAction(a); }
            public void closed() { updateTouch(); }
            public void login() {
                Cheevos.showLogin(GameActivity.this, () -> {
                    nativeCheevosStart();  // the achievements start in this game right away
                    menu.cheevosChanged();
                });
            }
            public void signUp() { Cheevos.openSignUp(GameActivity.this); }
        });
        String romPath = getIntent().getStringExtra(EXTRA_ROM);
        if (romPath != null) menu.setRom(new java.io.File(romPath));
        mLayout.addView(menu, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        touchMode = getIntent().getIntExtra(EXTRA_TOUCH, 0);
        if (touchMode == 2) return;  // never
        touch = new TouchControls(this);
        touch.setMegaDrive(romPath != null && Roms.isMdFile(romPath));
        touch.setLayout(getIntent().getStringExtra(EXTRA_LAYOUT));
        touch.setListener(new TouchControls.Listener() {
            public void buttons(int mask) { nativeTouch(mask); }
            public void menu() { nativeMenu(); }
        });
        mLayout.addView(touch, mLayout.indexOfChild(menu), new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        inputs = (InputManager) getSystemService(Context.INPUT_SERVICE);
        inputs.registerInputDeviceListener(devices, null);
        updateTouch();
    }

    // Automatic: the controls show only while no controller is connected, and go as soon as one
    // is (and come back when it goes).
    private void updateTouch() {
        if (touch == null) return;
        boolean show = (touchMode == 1 || !controllerConnected()) && (menu == null || !menu.showing());
        if (!show) touch.releaseAll();
        touch.setVisibility(show ? android.view.View.VISIBLE : android.view.View.GONE);
    }

    private boolean controllerConnected() {
        for (int id : inputs.getInputDeviceIds()) {
            InputDevice d = inputs.getInputDevice(id);
            if (d == null || d.isVirtual()) continue;
            int s = d.getSources();
            if ((s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) return true;
        }
        return false;
    }

    private final InputManager.InputDeviceListener devices = new InputManager.InputDeviceListener() {
        public void onInputDeviceAdded(int id) { updateTouch(); }
        public void onInputDeviceRemoved(int id) { updateTouch(); }
        public void onInputDeviceChanged(int id) { updateTouch(); }
    };

    @Override
    protected void onPause() {
        if (touch != null) touch.releaseAll();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        if (inputs != null) inputs.unregisterInputDeviceListener(devices);
        if (wifiLock != null && wifiLock.isHeld()) wifiLock.release();
        super.onDestroy();
        // Back to the launcher (its own process) with nothing of this run left behind.
        if (isFinishing()) System.exit(0);
    }

    // Called from the game (src/main.c, openMenu): the options menu, over the game.
    public void showMenu(String settings, String lockedHidden, int game, int unused) {
        boolean net = getIntent().getStringExtra(EXTRA_NET) != null;
        runOnUiThread(() -> {
            if (menu == null) return;
            menu.showMenu(settings, lockedHidden, net);
            updateTouch();
        });
    }

    // Called from the game (src/main.c, androidNetScreen): a 2-player race's waiting or
    // stopped screen (what 1 or 2), or none (0).
    public void netScreen(String address, String player, int what, int error) {
        runOnUiThread(() -> {
            if (menu == null) return;
            int p = 1;
            try { p = Integer.parseInt(player); } catch (NumberFormatException ignored) {}
            menu.netScreen(what, p, address, error);
            updateTouch();
        });
    }

    // While the menu shows it has the buttons; the game still gets their releases, so none
    // stays held (Select + Start, say, which opened it).
    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent e) {
        int code = e.getKeyCode();
        if (menu != null && menu.showing() && code != android.view.KeyEvent.KEYCODE_VOLUME_UP
                && code != android.view.KeyEvent.KEYCODE_VOLUME_DOWN) {
            if (e.getAction() == android.view.KeyEvent.ACTION_UP) handleKeyEvent(null, code, e, null);
            return menu.key(e);
        }
        // Android's Back opens the menu (the game also takes it, but only with its view focused).
        if (code == android.view.KeyEvent.KEYCODE_BACK && menu != null) {
            if (e.getAction() == android.view.KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) nativeMenu();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean dispatchGenericMotionEvent(android.view.MotionEvent e) {
        if (menu != null && menu.showing()) menu.motion(e);
        return super.dispatchGenericMotionEvent(e);
    }

    // A RetroAchievements server call from the game (src/cheevos.c), on its own thread.
    public String http(String url, String post, String contentType, String userAgent) {
        return Cheevos.http(url, post, contentType, userAgent);
    }

    // Called from the game (src/main.c, androidVibrate): the device's own vibrator, for
    // playing by touch. strength 0..1.
    @SuppressWarnings("deprecation")
    public void vibrate(int ms, float strength) {
        Vibrator v = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        if (v == null || !v.hasVibrator()) return;
        int amp = Math.max(1, Math.min(255, Math.round(strength * 255)));
        if (Build.VERSION.SDK_INT >= 26) v.vibrate(VibrationEffect.createOneShot(ms, v.hasAmplitudeControl() ? amp : VibrationEffect.DEFAULT_AMPLITUDE));
        else v.vibrate(ms);
    }
}
