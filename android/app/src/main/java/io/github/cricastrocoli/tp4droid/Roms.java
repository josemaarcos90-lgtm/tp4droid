package io.github.cricastrocoli.tp4droid;

import org.libsdl.app.R;
import android.content.Context;
import android.net.Uri;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.security.MessageDigest;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

// The games' files: each ROM is recognised by its size
// and SHA-256, as the game does (src/rom.c), and kept in the app's folder under the name the
// game looks for. A .zip holding them works too.
final class Roms {
    // The fourth is the Mega Drive Top Gear 2 (USA), run on the app's own Mega Drive; its file
    // is also where the SNES Top Gear 2 finds the Mega Drive music.
    static final int TG = 0, TG2 = 1, TG3000 = 2, MD_TG2 = 3, COUNT = 4;
    static final String[] FILES = {"Top Gear (USA).sfc", "Top Gear 2 (USA).sfc", "Top Gear 3000 (USA).sfc", "Top Gear 2 (Mega Drive).md"};
    private static final String[] NAMES = {"Top Gear", "Top Gear 2", "Top Gear 3000"};

    // The game's name on screen: the fourth has its console's, Genesis in English.
    static String name(Context c, int g) { return g == MD_TG2 ? c.getString(R.string.credits_md_title) : NAMES[g]; }

    private static final String[] SHA = {
            "ca9889f17f184b3d99a2eaaa82af73e366f03ed00313fdd369e5e023b208e788",
            "76b2702c4be8b668c1017f2817c280283c275eaa41535bf6ffa2b8d2220b68c6",
            "6be49983976564f1fd9eff2f14f5bb41d3a0ff48573e39318088ecce286aca62",
            "b41909d53090e28c1d1e50941dad01676dd3d19caf26c75f66aac6a3ad689ba6"};
    private static final int[] SIZE = {0x80000, 0x100000, 0x100000, 0x100000};
    // Top Gear 3000's DSP-4 chip is built in; a firmware dump still gets recognised, so the
    // import can say it isn't needed.
    private static final int DSP_SIZE = 8192;
    // Top Gear 2's Mega Drive version: its music plays in the SNES game (an enhancement). Known
    // by its name and its sound driver's (as src/md/md_music.c does), any dump of it.
    static final String MD_FILE = "Top Gear 2 (Mega Drive).md";
    private static final int MD_DRIVER = 0x2589A + 8;
    private static final byte[] MD_DRIVER_NAME = "Genesis Music / FX by Sound Images".getBytes(java.nio.charset.StandardCharsets.US_ASCII);
    private static final byte[] MD_GAME_NAME = "TOP GEAR 2".getBytes(java.nio.charset.StandardCharsets.US_ASCII);

    static File mdRom(Context c) { return new File(dir(c), MD_FILE); }
    static boolean isMdFile(String path) { return MD_FILE.equals(new File(path).getName()); }
    static boolean haveMd(Context c) { return mdRom(c).length() > MD_DRIVER + 64; }

    private static boolean isMd(byte[] d) {
        if (d.length < 0xF0100 || d.length > 0x400000) return false;
        for (int i = 0; i < MD_GAME_NAME.length; i++) if (d[0x120 + i] != MD_GAME_NAME[i]) return false;
        for (int i = 0; i < MD_DRIVER_NAME.length; i++) if (d[MD_DRIVER + i] != MD_DRIVER_NAME[i]) return false;
        return true;
    }

    private Roms() {}

    static File dir(Context c) {
        File d = c.getExternalFilesDir(null);
        if (d == null) d = c.getFilesDir();
        d.mkdirs();
        return d;
    }

    // The game's saved championships, each in its slot: the same files and sizes as src/main.c
    // (checkpointFile, slotUsed). The first slot's name is the one from before there were slots.
    static final int SLOTS = 10;
    private static final String[][] CHAMPIONSHIPS = {{"championship", ".bin"}, {"championship2", ".bin"},
            {"championship3", ".state"}, {"championship-md", ".state"}};
    private static final int[] CHAMPIONSHIP_SIZE = {0x100, 0x11C, 0, 0};  // 0: any

    static final class Slot {
        int number;
        File file;
        String where;  // where the championship is, or null
    }

    private static File slotFile(Context c, int game, int slot) {
        return new File(dir(c), CHAMPIONSHIPS[game][0] + (slot > 1 ? "-slot" + slot : "") + CHAMPIONSHIPS[game][1]);
    }

    // The last saved first.
    static java.util.List<Slot> championships(Context c, int game) {
        java.util.List<Slot> all = new java.util.ArrayList<>();
        for (int i = 1; i <= SLOTS; i++) {
            Slot s = new Slot();
            s.number = i;
            s.file = slotFile(c, game, i);
            long n = s.file.length();
            if (n == 0 || (CHAMPIONSHIP_SIZE[game] != 0 && n != CHAMPIONSHIP_SIZE[game])) continue;
            s.where = where(c, game, s.file);
            all.add(s);
        }
        java.util.Collections.sort(all, (a, b) -> Long.compare(b.file.lastModified(), a.file.lastModified()));
        return all;
    }

    static void deleteChampionship(Slot s) {
        s.file.delete();
        info(s.file).delete();
    }

    // Beside a saved machine (Top Gear 3000, the Mega Drive game), what src/main.c says of it.
    private static File info(File save) { return new File(save.getPath() + ".txt"); }

    private static byte[] read(File f) throws IOException {
        try (InputStream in = new java.io.FileInputStream(f)) {
            byte[] d = new byte[0x200];
            int n = 0, r;
            while (n < d.length && (r = in.read(d, n, d.length - n)) > 0) n += r;
            return java.util.Arrays.copyOf(d, n);
        }
    }

    // The country, the race and the level the championship is at. Top Gear's file is the game's
    // memory from $1F00 (the course at $1F06, the level at $1F10); Top Gear 2's, from $1CD7 (the
    // country at $1CE1, the race at $1CE5).
    private static String where(Context c, int game, File save) {
        try {
            if (game == TG) {
                byte[] d = read(save);
                int course = d[0x06] & 31, level = d[0x10] & 0xFF;
                String[] levels = c.getResources().getStringArray(R.array.tg_levels);
                String s = race(c, R.array.tg_countries, course);
                return level < levels.length ? s + " · " + levels[level] : s;
            }
            if (game == TG2) {
                byte[] d = read(save);
                return race(c, R.array.tg2_countries, (d[0x0A] & 15) * 4 + (d[0x0E] & 3));
            }
            String[] words = new String(read(info(save)), "US-ASCII").trim().split(" ");
            int n = Integer.parseInt(words[1]);
            if (game == MD_TG2) return race(c, R.array.tg2_countries, n & 63);
            return n == 0 ? c.getString(R.string.slot_races_none) : c.getResources().getQuantityString(R.plurals.slot_races, n, n);
        } catch (IOException | RuntimeException e) {
            return null;  // one from before this was kept
        }
    }

    private static String race(Context c, int countries, int course) {
        return c.getString(R.string.slot_race, c.getResources().getStringArray(countries)[course / 4], course % 4 + 1);
    }

    static File rom(Context c, int game) { return new File(dir(c), FILES[game]); }

    static boolean have(Context c, int game) {
        File f = rom(c, game);
        return f.length() == SIZE[game];
    }

    static boolean haveRom(Context c, int game) { return rom(c, game).length() == SIZE[game]; }

    static boolean any(Context c) {
        for (int g = 0; g < COUNT; g++) if (have(c, g)) return true;
        return false;
    }

    // What an import found.
    static final class Result {
        final boolean[] games = new boolean[COUNT];
        boolean dsp;
        boolean md;  // Top Gear 2's Mega Drive version (its music)
        int unknown;  // files that are none of these
        boolean anything() { return dsp || md || games[0] || games[1] || games[2] || games[3]; }
    }

    static Result importUri(Context c, Uri uri, Result r) throws IOException {
        byte[] data;
        try (InputStream in = c.getContentResolver().openInputStream(uri)) {
            if (in == null) throw new IOException("no stream");
            data = readAll(in, 16 << 20);
        }
        if (data.length > 4 && data[0] == 'P' && data[1] == 'K' && data[2] == 3 && data[3] == 4) {
            int before = count(r);
            try (ZipInputStream z = new ZipInputStream(new java.io.ByteArrayInputStream(data))) {
                ZipEntry e;
                while ((e = z.getNextEntry()) != null) {
                    if (e.isDirectory()) continue;
                    byte[] d = readAll(z, 16 << 20);
                    if (!keep(c, d, r) && d.length > 4096) r.unknown++;
                }
            }
            if (count(r) == before && r.unknown == 0) r.unknown++;
        } else if (!keep(c, data, r)) {
            r.unknown++;
        }
        return r;
    }

    private static int count(Result r) {
        int n = (r.dsp ? 1 : 0) + (r.md ? 1 : 0);
        for (boolean g : r.games) if (g) n++;
        return n;
    }

    // Keeps the file if it is one of the games (a copier's 512-byte header is dropped). A DSP-4
    // firmware dump is noted but not kept: the chip is built in.
    private static boolean keep(Context c, byte[] d, Result r) throws IOException {
        if (d.length == DSP_SIZE) {
            r.dsp = true;
            return true;
        }
        if (isMd(d)) {
            write(mdRom(c), d, 0, d.length);
            r.md = true;
            // The dump the game itself runs (any dump still gives the SNES game its music).
            if (d.length == SIZE[MD_TG2] && sha256(d, 0, d.length).equals(SHA[MD_TG2])) r.games[MD_TG2] = true;
            return true;
        }
        int off = d.length % 1024 == 512 ? 512 : 0;
        int len = d.length - off;
        String sha = sha256(d, off, len);
        for (int g = 0; g < COUNT; g++) {
            if (len == SIZE[g] && sha.equals(SHA[g])) {
                write(rom(c, g), d, off, len);
                r.games[g] = true;
                return true;
            }
        }
        return false;
    }

    private static void write(File f, byte[] d, int off, int len) throws IOException {
        File tmp = new File(f.getPath() + ".part");
        try (FileOutputStream o = new FileOutputStream(tmp)) { o.write(d, off, len); }
        if (!tmp.renameTo(f)) throw new IOException("rename");
    }

    static void remove(Context c, int game) {
        rom(c, game).delete();
    }

    private static byte[] readAll(InputStream in, int max) throws IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] b = new byte[65536];
        int n;
        while ((n = in.read(b)) > 0) {
            o.write(b, 0, n);
            if (o.size() > max) throw new IOException("too big");
        }
        return o.toByteArray();
    }

    private static String sha256(byte[] d, int off, int len) {
        try {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            md.update(d, off, len);
            StringBuilder s = new StringBuilder();
            for (byte b : md.digest()) s.append(String.format("%02x", b));
            return s.toString();
        } catch (Exception e) {
            return "";
        }
    }
}
