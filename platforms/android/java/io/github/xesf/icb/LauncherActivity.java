package io.github.xesf.icb;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.InsetDrawable;
import android.graphics.drawable.StateListDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/*
 * Chooses the game. Brings each game's folder (or a zip of it) into the app's
 * external files folder and starts GameActivity with the one to play. The
 * game reads <files>/icb or <files>/eldorado, so copying the data there by
 * hand (USB, adb push) works too.
 */
public class LauncherActivity extends Activity {
    private static final String[] GAMES = { "icb", "eldorado" };
    private static final String[] TITLES = { "In Cold Blood", "El Dorado" };
    /* A folder only this game has, in m/. */
    private static final String[] MISSION = { "1qyuoaa", "ajbgzhb" };
    /* What the game reads; the installers and the manual stay behind. */
    private static final String[] KEEP = { "__support", "a", "c", "engine", "g", "gmovies", "m", "movies", "saves" };
    private static final int REQ_FOLDER = 1, REQ_ZIP = 2;

    private File filesDir;
    private TextView status;
    private final List<Button> buttons = new ArrayList<>();
    private final TextView[] gameState = new TextView[2];
    private final Button[] playButton = new Button[2];
    private final Button[] removeButton = new Button[2];
    private String pendingGame;
    private volatile boolean busy;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        filesDir = getExternalFilesDir(null);
        if (filesDir == null) filesDir = getFilesDir();
        setContentView(buildUi());
        refresh();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!busy) refresh();
    }

    /* ── UI ─────────────────────────────────────────────── */

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private TextView text(String s, float size, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(Color.rgb(0xe8, 0xe2, 0xd6));
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    /* A button's looks; the one a gamepad is on stands out. */
    private StateListDrawable face() {
        StateListDrawable s = new StateListDrawable();
        s.addState(new int[] { android.R.attr.state_pressed }, plate(0xffc08a28, 0xffffe08a));
        s.addState(new int[] { android.R.attr.state_focused }, plate(0xff7a5a1c, 0xffffd060));
        s.addState(new int[] { }, plate(0xff34383c, 0xff34383c));
        return s;
    }

    private InsetDrawable plate(int fill, int edge) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(dp(6));
        d.setStroke(dp(3), edge);
        return new InsetDrawable(d, dp(4));
    }

    private Button button(String label, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setBackground(face());
        b.setPadding(dp(18), dp(8), dp(18), dp(8));
        b.setOnClickListener(l);
        buttons.add(b);
        return b;
    }

    private LinearLayout row() {
        LinearLayout r = new LinearLayout(this);
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setGravity(Gravity.CENTER_VERTICAL);
        return r;
    }

    private View buildUi() {
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(dp(24), dp(24), dp(24), dp(24));
        col.setBackgroundColor(Color.BLACK);

        col.addView(text("In Cold Blood / El Dorado", 28, true));
        col.addView(text("Choose the game to play. You need your own copy: import the folder it "
                + "is installed in (the one that holds a, c, g and m), or a zip of it.", 14, false));

        for (int i = 0; i < GAMES.length; i++) {
            final String game = GAMES[i];
            TextView title = text(TITLES[i], 20, true);
            title.setPadding(0, dp(20), 0, 0);
            col.addView(title);
            gameState[i] = text("", 14, false);
            col.addView(gameState[i]);
            LinearLayout r = row();
            playButton[i] = button("Play", v -> play(game));
            /* Focused from the start, so that a gamepad's first press counts;
             * a touch must then do the click itself. */
            playButton[i].setFocusableInTouchMode(true);
            playButton[i].setOnTouchListener((v, e) -> {
                if (e.getAction() == MotionEvent.ACTION_DOWN) v.requestFocus();
                if (e.getAction() == MotionEvent.ACTION_UP) v.performClick();
                return true;
            });
            r.addView(playButton[i]);
            r.addView(button("Import folder", v -> pick(game, REQ_FOLDER)));
            r.addView(button("Import zip", v -> pick(game, REQ_ZIP)));
            removeButton[i] = button("Remove", v -> remove(game));
            r.addView(removeButton[i]);
            col.addView(r);
        }

        status = text("", 14, false);
        status.setPadding(0, dp(16), 0, 0);
        col.addView(status);

        TextView notes = text("You can also copy the folders by hand to:\n"
                + filesDir.getAbsolutePath() + "/icb and /eldorado\n\n"
                + "Saved games are kept in each game's saves folder; Remove deletes them too.", 13, false);
        notes.setTextColor(Color.rgb(0x9a, 0x92, 0x84));
        notes.setPadding(0, dp(16), 0, 0);
        col.addView(notes);

        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(Color.BLACK);
        scroll.addView(col);
        return scroll;
    }

    private void setBusy(boolean b) {
        busy = b;
        for (Button btn : buttons) btn.setEnabled(!b);
        if (!b) refresh();
    }

    private void refresh() {
        for (int i = 0; i < GAMES.length; i++) {
            boolean ok = installed(GAMES[i]);
            gameState[i].setText(ok ? "Installed." : "Not imported yet.");
            playButton[i].setEnabled(ok && !busy);
            removeButton[i].setEnabled(ok && !busy);
        }
        /* A gamepad starts on a game that can be played. */
        for (Button b : playButton)
            if (b.isEnabled()) {
                b.requestFocus();
                break;
            }
    }

    private void setStatus(final String s) {
        runOnUiThread(() -> status.setText(s));
    }

    /* ── Library ────────────────────────────────────────── */

    private static File childCI(File dir, String name) {
        String[] names = dir.list();
        if (names == null) return null;
        for (String n : names)
            if (n.equalsIgnoreCase(name)) return new File(dir, n);
        return null;
    }

    private static int index(String game) {
        return game.equals(GAMES[0]) ? 0 : 1;
    }

    private boolean installed(String game) {
        File m = childCI(new File(filesDir, game), "m");
        return m != null && childCI(m, MISSION[index(game)]) != null;
    }

    private static void deleteTree(File f) {
        File[] kids = f.listFiles();
        if (kids != null) for (File k : kids) deleteTree(k);
        f.delete();
    }

    private void remove(String game) {
        new AlertDialog.Builder(this)
            .setMessage("Remove " + TITLES[index(game)] + " and its saved games from this device?")
            .setPositiveButton("Remove", (d, w) -> {
                setBusy(true);
                new Thread(() -> {
                    deleteTree(new File(filesDir, game));
                    runOnUiThread(() -> setBusy(false));
                }).start();
            })
            .setNegativeButton("Cancel", null)
            .show();
    }

    private void play(String game) {
        Intent i = new Intent(this, GameActivity.class);
        i.putExtra("game", game);
        startActivity(i);
    }

    /* ── Import ─────────────────────────────────────────── */

    private void pick(String game, int req) {
        pendingGame = game;
        Intent i;
        if (req == REQ_FOLDER) {
            i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        } else {
            i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("application/zip");
        }
        startActivityForResult(i, req);
    }

    @Override
    protected void onActivityResult(int req, int result, Intent data) {
        super.onActivityResult(req, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        final Uri uri = data.getData();
        final String game = pendingGame;
        setBusy(true);
        new Thread(() -> {
            String err = null;
            try {
                if (req == REQ_FOLDER) importTree(game, uri);
                else importZip(game, uri);
            } catch (Exception e) {
                err = e.getMessage() != null ? e.getMessage() : e.toString();
            }
            final String msg = err == null ? "Import finished." : "Import failed: " + err;
            runOnUiThread(() -> {
                status.setText(msg);
                setBusy(false);
            });
        }).start();
    }

    private static boolean wanted(List<String> parts) {
        for (String p : parts) if (p.startsWith(".")) return false;
        for (String k : KEEP) if (parts.size() > 1 && parts.get(0).equalsIgnoreCase(k)) return true;
        return false;
    }

    /* The game's folder with its data gone and its saved games kept. */
    private File freshGameDir(String game) throws IOException {
        File dir = new File(filesDir, game);
        File[] old = dir.listFiles();
        if (old != null)
            for (File f : old) if (!f.getName().equalsIgnoreCase("saves")) deleteTree(f);
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        return dir;
    }

    private static long copy(InputStream in, File dst) throws IOException {
        File parent = dst.getParentFile();
        if (parent != null) parent.mkdirs();
        long n = 0;
        try (OutputStream out = new FileOutputStream(dst)) {
            byte[] buf = new byte[1 << 16];
            int r;
            while ((r = in.read(buf)) > 0) {
                out.write(buf, 0, r);
                n += r;
            }
        }
        return n;
    }

    /* A document in a picked tree. */
    private static final class Doc {
        final String id, name;
        final boolean dir;
        final long size;
        Doc(String id, String name, boolean dir, long size) {
            this.id = id; this.name = name; this.dir = dir; this.size = size;
        }
    }

    private List<Doc> children(Uri tree, String parentId) {
        List<Doc> out = new ArrayList<>();
        Uri kids = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parentId);
        String[] cols = { Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME,
                          Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE };
        try (Cursor c = getContentResolver().query(kids, cols, null, null, null)) {
            while (c != null && c.moveToNext())
                out.add(new Doc(c.getString(0), c.getString(1),
                                Document.MIME_TYPE_DIR.equals(c.getString(2)), c.getLong(3)));
        }
        return out;
    }

    private Doc childCI(List<Doc> docs, String name, boolean dir) {
        for (Doc d : docs) if (d.dir == dir && d.name.equalsIgnoreCase(name)) return d;
        return null;
    }

    /* The game's folder holds m/<mission>; look up to two levels down. */
    private String findRoot(Uri tree, String id, String mission, int depth) {
        List<Doc> kids = children(tree, id);
        Doc m = childCI(kids, "m", true);
        if (m != null && childCI(children(tree, m.id), mission, true) != null) return id;
        if (depth == 0) return null;
        for (Doc d : kids) {
            if (!d.dir) continue;
            String r = findRoot(tree, d.id, mission, depth - 1);
            if (r != null) return r;
        }
        return null;
    }

    private void listTree(Uri tree, String id, List<String> path, List<Object[]> out) {
        for (Doc d : children(tree, id)) {
            List<String> p = new ArrayList<>(path);
            p.add(d.name);
            if (path.isEmpty() && d.dir && !wanted(java.util.Arrays.asList(d.name, "x"))) continue;
            if (d.dir) listTree(tree, d.id, p, out);
            else if (wanted(p)) out.add(new Object[] { p, d });
        }
    }

    @SuppressWarnings("unchecked")
    private void importTree(String game, Uri tree) throws IOException {
        setStatus("Looking for the game…");
        String rootId = findRoot(tree, DocumentsContract.getTreeDocumentId(tree), MISSION[index(game)], 2);
        if (rootId == null) throw new IOException(TITLES[index(game)] + " is not in that folder");
        List<Object[]> files = new ArrayList<>();
        listTree(tree, rootId, new ArrayList<>(), files);
        long total = 0, done = 0;
        for (Object[] f : files) total += ((Doc) f[1]).size;

        File dir = freshGameDir(game);
        ContentResolver cr = getContentResolver();
        for (Object[] f : files) {
            List<String> parts = (List<String>) f[0];
            Doc d = (Doc) f[1];
            Uri u = DocumentsContract.buildDocumentUriUsingTree(tree, d.id);
            try (InputStream in = cr.openInputStream(u)) {
                if (in == null) throw new IOException("cannot read " + d.name);
                done += copy(in, new File(dir, String.join("/", parts)));
            }
            setStatus(String.format(Locale.ROOT, "Importing… %d%%", total > 0 ? done * 100 / total : 100));
        }
    }

    /* Two passes over the stream: find the root, then copy below it. */
    private void importZip(String game, Uri uri) throws IOException {
        setStatus("Reading the zip…");
        ContentResolver cr = getContentResolver();
        String prefix = null;
        try (ZipInputStream zin = new ZipInputStream(cr.openInputStream(uri))) {
            for (ZipEntry e; (e = zin.getNextEntry()) != null; ) {
                String n = e.getName().replace('\\', '/');
                String low = n.toLowerCase(Locale.ROOT);
                int at = ("/" + low).indexOf("/m/" + MISSION[index(game)] + "/");
                if (at >= 0) {
                    String p = n.substring(0, at);
                    if (prefix == null || p.length() < prefix.length()) prefix = p;
                }
            }
        }
        if (prefix == null) throw new IOException(TITLES[index(game)] + " is not in the zip");

        File dir = freshGameDir(game);
        int count = 0;
        try (ZipInputStream zin = new ZipInputStream(cr.openInputStream(uri))) {
            for (ZipEntry e; (e = zin.getNextEntry()) != null; ) {
                String n = e.getName().replace('\\', '/');
                if (e.isDirectory() || !n.startsWith(prefix)) continue;
                String rel = n.substring(prefix.length());
                List<String> parts = new ArrayList<>();
                for (String p : rel.split("/")) if (!p.isEmpty()) parts.add(p);
                if (parts.isEmpty() || !wanted(parts) || parts.contains("..")) continue;
                copy(zin, new File(dir, String.join("/", parts)));
                if (++count % 50 == 0) setStatus("Importing… " + count + " files");
            }
        }
    }
}
