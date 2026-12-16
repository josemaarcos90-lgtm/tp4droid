package io.github.cricastrocoli.tp4droid;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.json.JSONArray;
import org.libsdl.app.R;

import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

// RetroAchievements (src/cheevos.c runs the achievements): the login, and the server calls the
// game makes. The login keeps only the user name and the token the server gives back, in
// cheevos.txt next to the settings; the password is sent once and never kept.
final class Cheevos {
    static final String CLIENT = "TP4Droid";
    private static final String LOGIN_URL = "https://retroachievements.org/dorequest.php";
    static final String SIGN_UP_URL = "https://retroachievements.org/createaccount.php";
    private static final String MEDIA = "https://media.retroachievements.org";

    private Cheevos() {}

    private static File file(Context c) { return new File(Roms.dir(c), "cheevos.txt"); }

    private static String field(Context c, String key) {
        try {
            for (String line : new String(Files.readAllBytes(file(c).toPath()), StandardCharsets.UTF_8).split("\n")) {
                if (line.startsWith(key + " ")) return line.substring(key.length() + 1).trim();
            }
        } catch (Exception ignored) {}
        return null;
    }

    // The logged-in user's name, or null.
    static String user(Context c) { return field(c, "user"); }
    private static String token(Context c) { return field(c, "token"); }

    static String version(Context c) {
        try {
            return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
        } catch (Exception e) {
            return "1.0.0";
        }
    }

    static void logout(Context c) {
        //noinspection ResultOfMethodCallIgnored
        file(c).delete();
    }

    static String userAgent(String version) {
        return CLIENT + "/" + version + " (Android " + Build.VERSION.SDK_INT + ")";
    }

    // Logs in (blocks: call it off the UI thread). Returns null on success, else the error.
    static String login(Context c, String user, String password, String version) {
        try {
            String body = "r=login2&u=" + URLEncoder.encode(user, "UTF-8") + "&p=" + URLEncoder.encode(password, "UTF-8");
            String r = http(LOGIN_URL, body, "application/x-www-form-urlencoded", userAgent(version));
            if (r == null) return "";
            JSONObject j = new JSONObject(r.substring(r.indexOf('\n') + 1));
            if (!j.optBoolean("Success")) return j.optString("Error", "");
            String name = j.optString("User", user), token = j.optString("Token", "");
            if (token.isEmpty()) return "";
            try (OutputStream o = new FileOutputStream(file(c))) {
                o.write(("user " + name + "\ntoken " + token + "\n").getBytes(StandardCharsets.UTF_8));
            }
            return null;
        } catch (Exception e) {
            return "";
        }
    }

    // One server call: "status\nbody", or null when there was no answer at all.
    static String http(String url, String post, String contentType, String userAgent) {
        HttpURLConnection h = null;
        try {
            h = (HttpURLConnection) new URL(url).openConnection();
            h.setConnectTimeout(15000);
            h.setReadTimeout(30000);
            h.setRequestProperty("User-Agent", userAgent);
            if (post != null) {
                h.setRequestMethod("POST");
                h.setDoOutput(true);
                if (contentType != null) h.setRequestProperty("Content-Type", contentType);
                try (OutputStream o = h.getOutputStream()) { o.write(post.getBytes(StandardCharsets.UTF_8)); }
            }
            int status = h.getResponseCode();
            InputStream in = status >= 400 ? h.getErrorStream() : h.getInputStream();
            ByteArrayOutputStream b = new ByteArrayOutputStream();
            if (in != null) {
                byte[] buf = new byte[8192];
                for (int n; (n = in.read(buf)) > 0; ) b.write(buf, 0, n);
                in.close();
            }
            return status + "\n" + b.toString("UTF-8");
        } catch (Exception e) {
            return null;
        } finally {
            if (h != null) h.disconnect();
        }
    }
    // ---- What the achievements panels show -------------------------------------------------

    static final class Ach {
        int id, points;
        String title, description, badge;
        boolean unlocked;
    }

    // One game's set and the player's progress in it; error set when it couldn't be read.
    static final class GameSet {
        String title, error;
        int score;  // the player's points (casual), -1 unknown
        boolean noSet;  // the server doesn't know this ROM, or it has no achievements
        final List<Ach> list = new ArrayList<>();
        int unlocked() { int n = 0; for (Ach a : list) if (a.unlocked) n++; return n; }
        int points() { int n = 0; for (Ach a : list) n += a.points; return n; }
        int pointsUnlocked() { int n = 0; for (Ach a : list) if (a.unlocked) n += a.points; return n; }
    }

    private static final Map<String, Integer> gameIds = new HashMap<>();

    private static String md5(File f) throws Exception {
        MessageDigest md = MessageDigest.getInstance("MD5");
        md.update(Files.readAllBytes(f.toPath()));  // the ROMs are kept without a copier header
        StringBuilder b = new StringBuilder();
        for (byte x : md.digest()) b.append(String.format("%02x", x));
        return b.toString();
    }

    private static JSONObject call(Context c, String body) throws Exception {
        String r = http(LOGIN_URL, body, "application/x-www-form-urlencoded", userAgent(version(c)));
        if (r == null) throw new java.io.IOException();
        return new JSONObject(r.substring(r.indexOf('\n') + 1));
    }

    private static String auth(Context c) throws Exception {
        return "&u=" + URLEncoder.encode(user(c), "UTF-8") + "&t=" + URLEncoder.encode(token(c), "UTF-8");
    }

    // Reads a game's set and the player's unlocks (blocks: call it off the UI thread).
    static GameSet load(Context c, File rom) {
        GameSet g = new GameSet();
        g.score = -1;
        try {
            String hash = md5(rom);
            Integer id = gameIds.get(hash);
            if (id == null) {
                JSONObject j = call(c, "r=gameid&m=" + hash);
                id = j.optInt("GameID", 0);
                gameIds.put(hash, id);
            }
            if (id == 0) { g.noSet = true; return g; }
            String a = auth(c);
            JSONObject me = call(c, "r=login2" + a);
            if (!me.optBoolean("Success")) { g.error = me.optString("Error", ""); return g; }
            g.score = me.optInt("SoftcoreScore", me.optInt("Score", -1));
            JSONObject patch = call(c, "r=patch&g=" + id + a);
            if (!patch.optBoolean("Success")) { g.error = patch.optString("Error", ""); return g; }
            JSONObject data = patch.getJSONObject("PatchData");
            g.title = data.optString("Title", "");
            Set<Integer> got = new HashSet<>();
            for (int h = 0; h <= 1; h++) {  // casual unlocks, and hardcore ones (which count too)
                JSONObject u = call(c, "r=unlocks&g=" + id + "&h=" + h + a);
                JSONArray ids = u.optJSONArray("UserUnlocks");
                if (ids != null) for (int i = 0; i < ids.length(); i++) got.add(ids.optInt(i));
            }
            JSONArray list = data.optJSONArray("Achievements");
            if (list != null) {
                for (int i = 0; i < list.length(); i++) {
                    JSONObject o = list.getJSONObject(i);
                    if (o.optInt("Flags", 3) != 3) continue;  // only the official set
                    Ach x = new Ach();
                    x.id = o.optInt("ID");
                    x.title = o.optString("Title", "");
                    x.description = o.optString("Description", "");
                    x.points = o.optInt("Points");
                    x.badge = o.optString("BadgeName", "");
                    x.unlocked = got.contains(x.id);
                    g.list.add(x);
                }
            }
            if (g.list.isEmpty()) g.noSet = true;
            // Unlocked first, each part in the set's own order.
            java.util.Collections.sort(g.list, (p, q) -> p.unlocked != q.unlocked ? (p.unlocked ? -1 : 1) : 0);
        } catch (Exception e) {
            g.error = "";
        }
        return g;
    }

    // Badges: downloaded once, kept in the app's cache.
    private static final Map<String, Bitmap> badges = new HashMap<>();
    private static final Handler ui = new Handler(Looper.getMainLooper());

    static void badge(Context c, String name, boolean locked, ImageView into) {
        if (name == null || name.isEmpty()) return;
        String key = name + (locked ? "_lock" : "");
        into.setTag(key);
        Bitmap b = badges.get(key);
        if (b != null) { into.setImageBitmap(b); return; }
        File cache = new File(c.getCacheDir(), "badge_" + key + ".png");
        new Thread(() -> {
            Bitmap bmp = null;
            try {
                if (!cache.exists()) {
                    HttpURLConnection h = (HttpURLConnection) new URL(MEDIA + "/Badge/" + key + ".png").openConnection();
                    h.setRequestProperty("User-Agent", userAgent(version(c)));
                    try (InputStream in = h.getInputStream(); OutputStream o = new FileOutputStream(cache)) {
                        byte[] buf = new byte[8192];
                        for (int n; (n = in.read(buf)) > 0; ) o.write(buf, 0, n);
                    } finally {
                        h.disconnect();
                    }
                }
                bmp = BitmapFactory.decodeFile(cache.getPath());
            } catch (Exception e) {
                //noinspection ResultOfMethodCallIgnored
                cache.delete();
            }
            Bitmap done = bmp;
            ui.post(() -> {
                if (done == null) return;
                badges.put(key, done);
                if (key.equals(into.getTag())) into.setImageBitmap(done);
            });
        }).start();
    }

    // ---- Login ----------------------------------------------------------------------------

    // The login form; done runs after a successful login.
    static void showLogin(Activity a, Runnable done) {
        float d = a.getResources().getDisplayMetrics().density;
        LinearLayout form = new LinearLayout(a);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding((int) (22 * d), (int) (8 * d), (int) (22 * d), 0);
        EditText user = new EditText(a);
        user.setHint(R.string.cheevos_user);
        user.setSingleLine(true);
        user.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        EditText pass = new EditText(a);
        pass.setHint(R.string.cheevos_password);
        pass.setSingleLine(true);
        pass.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD);
        form.addView(user);
        form.addView(pass);
        TextView note = new TextView(a);
        note.setText(R.string.cheevos_note);
        note.setPadding(0, (int) (8 * d), 0, 0);
        form.addView(note);
        AlertDialog dialog = new AlertDialog.Builder(a, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(R.string.cheevos_login_title).setView(form)
                .setPositiveButton(R.string.cheevos_login, null).setNegativeButton(android.R.string.cancel, null).create();
        dialog.setOnShowListener(x -> dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(b -> {
            String u = user.getText().toString().trim(), p = pass.getText().toString();
            if (u.isEmpty() || p.isEmpty()) return;
            b.setEnabled(false);
            String ver = version(a);
            new Thread(() -> {
                String error = login(a, u, p, ver);
                a.runOnUiThread(() -> {
                    if (error == null) {
                        dialog.dismiss();
                        if (done != null) done.run();
                    } else {
                        b.setEnabled(true);
                        new AlertDialog.Builder(a, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                                .setMessage(error.isEmpty() ? a.getString(R.string.cheevos_no_answer) : error)
                                .setPositiveButton(android.R.string.ok, null).show();
                    }
                });
            }).start();
        }));
        dialog.show();
    }

    static void openSignUp(Activity a) {
        try {
            a.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(SIGN_UP_URL)));
        } catch (Exception ignored) {}
    }
}
