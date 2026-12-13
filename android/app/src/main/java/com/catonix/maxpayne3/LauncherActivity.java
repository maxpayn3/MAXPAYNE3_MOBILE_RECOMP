package com.catonix.maxpayne3;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FileReader;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;
import java.util.ArrayList;
import java.util.List;

/** Launcher: storage access, game folder check, then starts the game in its own process. */
public class LauncherActivity extends Activity {
    static final String PREFS = "mp3";
    static final String KEY_GAME = "game_path";
    static final String DEFAULT_GAME = "/storage/emulated/0/Download/MAXPAYN3/disc1";

    private TextView status;
    private EditText pathEdit;
    private Button playButton;

    static String getGamePath(Context ctx) {
        return ctx.getSharedPreferences(PREFS, MODE_PRIVATE).getString(KEY_GAME, DEFAULT_GAME);
    }

    /** The native renderer build (ci/build_native.sh) ships assets/sdk.txt = "k14". */
    static boolean isNativeBuild(Context ctx) {
        try (InputStream in = ctx.getAssets().open("sdk.txt")) {
            byte[] b = new byte[16];
            int n = in.read(b);
            return n > 0 && new String(b, 0, n).trim().equals("k14");
        } catch (Exception e) {
            return false;
        }
    }

    // Performance settings of the native renderer build (PERFORMANCE card): key, values, labels, default.
    static final String KEY_RENDERER = "perf_renderer", KEY_RES = "perf_resolution", KEY_UPSCALER = "perf_upscaler",
            KEY_FRAMEGEN = "perf_framegen";
    static final String[] RENDERER_VALUES = {"native", "native_plus", "classic"};
    static final String[] RENDERER_LABELS = {"Native", "Native+ (fastest, least tested)", "Classic (emulated)"};
    static final String[] RES_VALUES = {"720", "540", "480", "360"};
    static final String[] RES_LABELS = {"720p (game's own)", "540p", "480p", "360p"};
    static final String[] UPSCALER_VALUES = {"sgsr", "bilinear"};
    static final String[] UPSCALER_LABELS = {"SGSR (sharp)", "Bilinear"};
    static final String[] FRAMEGEN_VALUES = {"off", "on"};
    static final String[] FRAMEGEN_LABELS = {"Off", "On (smoother, adds latency)"};

    // Classic build test switches (TEST SETTINGS card): one install, several configurations.
    static final String KEY_TURNIP_MODE = "test_turnip_mode", KEY_READBACK = "test_readback";
    static final String[] TURNIP_VALUES = {"sysmem", "tiled"};
    static final String[] TURNIP_LABELS = {"Safe (sysmem, no driver crash)", "Fast (tiled, may crash)"};
    static final String[] READBACK_VALUES = {"full", "fast", "async"};
    static final String[] READBACK_LABELS = {"Stable (no flicker)", "Fast (+~2 FPS, flickers)", "Async (new: fast, no flicker?)"};
    static final String KEY_SHADING = "test_shading_rate";
    static final String[] SHADING_VALUES = {"off", "2x1-scene", "2x2-scene", "2x2-all"};
    static final String[] SHADING_LABELS = {"Full (720p)", "Half, 3D only", "Quarter, 3D only", "Quarter, everything"};
    static final String KEY_PASSES = "test_private_passes";
    static final String KEY_UPLOADS = "test_upload_batching";
    static final String KEY_PERF = "test_perf_hint";
    static final String[] PERF_VALUES = {"off", "boost", "sustained"};
    static final String[] PERF_LABELS = {"Off (normal)", "CPU boost hint (ADPF)", "Sustained mode"};
    static final String KEY_NATIVE_RESOLVE = "test_native_resolve";
    static final String[] NATIVE_RESOLVE_VALUES = {"off", "on2", "on", "verify"};
    static final String[] NATIVE_RESOLVE_LABELS = {"Off (emulated, sharp, default)", "On + stage 2", "On (native)", "Verify (check only)"};
    static final String KEY_OCCLUSION = "test_occlusion";
    static final String[] OCCLUSION_VALUES = {"fake", "real"};
    static final String[] OCCLUSION_LABELS = {"Always visible (default, no flicker?)", "Real GPU queries (old)"};
    static final String KEY_DIAG = "test_diagnostics";
    static final String[] DIAG_VALUES = {"off", "on"};
    static final String[] DIAG_LABELS = {"Off (faster, default)", "On (detailed logs)"};
    static final String KEY_RB_LIMIT = "test_readback_limit_v2";  // new key: back to the 64 KB default
    static final String KEY_SHADER_COMPILE = "test_shader_compile";
    static final String[] SHADER_COMPILE_VALUES = {"wait", "async"};
    static final String[] SHADER_COMPILE_LABELS = {"Wait (no skipped draws, default)", "Async (old, may skip draws)"};
    static final String KEY_MEMEXPORT = "test_memexport_readback";
    static final String[] MEMEXPORT_VALUES = {"fast", "full"};
    static final String[] MEMEXPORT_LABELS = {"Fast (default)", "Full (synchronous)"};
    static final String[] RB_LIMIT_VALUES = {"65536", "0", "4096", "1024"};
    static final String[] RB_LIMIT_LABELS = {"64 KB (default)", "No limit (flicker test, slower)", "4 KB (breaks exposure)", "1 KB (breaks exposure)"};
    static final String[] UPLOADS_VALUES = {"on", "off"};
    static final String[] UPLOADS_LABELS = {"Batched (new, faster?)", "Old (per draw)"};
    static final String[] PASSES_VALUES = {"emulated", "private"};
    static final String[] PASSES_LABELS = {"Emulated (exact)", "Native private (faster?)"};

    static String pref(Context ctx, String key, String def) {
        return ctx.getSharedPreferences(PREFS, MODE_PRIVATE).getString(key, def);
    }

    /** Optional extra settings, one per line, from <app files>/args.txt (e.g. --gpu.vsync=false). */
    /** "env:NAME=VALUE" lines from <dir>/args.txt, returned as "NAME=VALUE". */
    static List<String> readEnvLines(File dir) {
        List<String> out = new ArrayList<>();
        File f = new File(dir, "args.txt");
        if (!f.exists()) return out;
        try (BufferedReader r = new BufferedReader(new FileReader(f))) {
            String line;
            while ((line = r.readLine()) != null) {
                line = line.trim();
                if (line.startsWith("env:")) out.add(line.substring(4));
            }
        } catch (Exception ignored) { }
        return out;
    }

    static List<String> readExtraArgs(File files) {
        List<String> out = new ArrayList<>();
        File f = new File(files, "args.txt");
        if (!f.exists()) return out;
        try (BufferedReader r = new BufferedReader(new FileReader(f))) {
            String line;
            while ((line = r.readLine()) != null) {
                line = line.trim();
                if (line.startsWith("--")) out.add(line);
            }
        } catch (Exception ignored) { }
        return out;
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // New test settings defaults: on the first start of this build every TEST SETTINGS choice goes
        // back to its default (the best known values), so old experiments don't stay switched on.
        android.content.SharedPreferences sp = getSharedPreferences(PREFS, MODE_PRIVATE);
        final int settingsVersion = 110;
        if (sp.getInt("test_settings_version", 0) < settingsVersion) {
            android.content.SharedPreferences.Editor ed = sp.edit();
            for (String k : sp.getAll().keySet()) if (k.startsWith("test_")) ed.remove(k);
            ed.putInt("test_settings_version", settingsVersion).apply();
        }
        final int bg = Color.rgb(10, 10, 12);
        final int card = Color.rgb(24, 24, 28);
        final int accent = Color.rgb(196, 30, 36);

        LinearLayout outer = new LinearLayout(this);
        outer.setOrientation(LinearLayout.HORIZONTAL);
        outer.setPadding(dp(28), dp(20), dp(28), dp(20));
        outer.setBackgroundColor(bg);

        // Left column: title, game folder, status, PLAY.
        LinearLayout left = new LinearLayout(this);
        left.setOrientation(LinearLayout.VERTICAL);
        left.setPadding(0, 0, dp(16), 0);

        TextView title = new TextView(this);
        title.setText("MAX PAYNE 3");
        title.setTextColor(Color.WHITE);
        title.setTextSize(34);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setLetterSpacing(0.08f);
        left.addView(title);

        TextView sub = new TextView(this);
        sub.setText("ANDROID PORT BY CATONIX   \u00b7   BUILD " + BuildConfigVersion());
        sub.setTextColor(accent);
        sub.setTextSize(12);
        sub.setLetterSpacing(0.12f);
        sub.setTypeface(Typeface.DEFAULT_BOLD);
        left.addView(sub);

        LinearLayout folderCard = cardLayout(card);
        TextView label = new TextView(this);
        label.setText("GAME FOLDER  (extracted Disc 1, contains default.xex)");
        label.setTextColor(Color.rgb(150, 150, 155));
        label.setTextSize(11);
        label.setLetterSpacing(0.06f);
        folderCard.addView(label);
        pathEdit = new EditText(this);
        pathEdit.setText(getGamePath(this));
        pathEdit.setTextColor(Color.WHITE);
        pathEdit.setTextSize(14);
        pathEdit.setSingleLine(true);
        pathEdit.setBackground(rounded(Color.rgb(36, 36, 42), dp(8)));
        pathEdit.setPadding(dp(12), dp(10), dp(12), dp(10));
        folderCard.addView(pathEdit, matchWrap(dp(8)));
        left.addView(folderCard, matchWrap(dp(16)));

        status = new TextView(this);
        status.setTextColor(Color.rgb(220, 220, 225));
        status.setTextSize(13);
        status.setPadding(dp(2), dp(12), dp(2), dp(4));
        left.addView(status);

        playButton = styledButton("PLAY", accent, Color.WHITE, 22);
        playButton.setOnClickListener(v -> play());
        LinearLayout.LayoutParams playLp = matchWrap(dp(10));
        playLp.height = dp(72);
        left.addView(playButton, playLp);

        Button perm = styledButton("ALLOW STORAGE ACCESS", Color.rgb(44, 44, 50), Color.WHITE, 13);
        perm.setOnClickListener(v -> requestStorage());
        left.addView(perm, matchWrap(dp(10)));

        // Right column: graphics driver and support tools.
        LinearLayout right = new LinearLayout(this);
        right.setOrientation(LinearLayout.VERTICAL);
        right.setPadding(dp(16), 0, 0, 0);

        LinearLayout driverCard = cardLayout(card);
        driverCard.addView(sectionLabel("GRAPHICS DRIVER"));
        TextView driverNote = new TextView(this);
        driverNote.setText("Recommended: custom Adreno driver (correct graphics, faster). "
                + "Put the driver .zip in Download/MP3Mobile/driver, then import it.");
        driverNote.setTextColor(Color.rgb(170, 170, 175));
        driverNote.setTextSize(12);
        driverCard.addView(driverNote, matchWrap(dp(6)));
        Button driver = styledButton(driverLabel(), Color.rgb(44, 44, 50), Color.WHITE, 13);
        driver.setOnClickListener(v -> { status.setText(importDriver()); driver.setText(driverLabel()); });
        driverCard.addView(driver, matchWrap(dp(10)));
        Button sysDriver = styledButton("USE PHONE'S OWN DRIVER", Color.rgb(36, 36, 42),
                Color.rgb(200, 200, 205), 12);
        sysDriver.setOnClickListener(v -> {
            File[] old = driverDir(this).listFiles();
            if (old != null) for (File f : old) f.delete();
            status.setText("Custom GPU driver removed. The phone's own driver will be used.");
            driver.setText(driverLabel());
        });
        driverCard.addView(sysDriver, matchWrap(dp(8)));
        right.addView(driverCard, matchWrap(dp(0)));

        if (!isNativeBuild(this)) {
            LinearLayout testCard = cardLayout(card);
            testCard.addView(sectionLabel("TEST SETTINGS"));
            TextView testNote = new TextView(this);
            testNote.setText("Change these between test runs instead of installing a new APK.");
            testNote.setTextColor(Color.rgb(170, 170, 175));
            testNote.setTextSize(12);
            testCard.addView(testNote, matchWrap(dp(6)));
            testCard.addView(choiceButton("Turnip mode", KEY_TURNIP_MODE, TURNIP_VALUES, TURNIP_LABELS), matchWrap(dp(10)));
            testCard.addView(choiceButton("Exposure readback", KEY_READBACK, READBACK_VALUES, READBACK_LABELS),
                    matchWrap(dp(8)));
            testCard.addView(choiceButton("Shading resolution", KEY_SHADING, SHADING_VALUES, SHADING_LABELS),
                    matchWrap(dp(8)));
            testCard.addView(choiceButton("Pass targets", KEY_PASSES, PASSES_VALUES, PASSES_LABELS), matchWrap(dp(8)));
            testCard.addView(choiceButton("Vertex uploads", KEY_UPLOADS, UPLOADS_VALUES, UPLOADS_LABELS), matchWrap(dp(8)));
            testCard.addView(choiceButton("Readback size limit", KEY_RB_LIMIT, RB_LIMIT_VALUES, RB_LIMIT_LABELS), matchWrap(dp(8)));
            testCard.addView(choiceButton("Native resolve", KEY_NATIVE_RESOLVE, NATIVE_RESOLVE_VALUES, NATIVE_RESOLVE_LABELS), matchWrap(dp(8)));
            testCard.addView(choiceButton("Performance hint", KEY_PERF, PERF_VALUES, PERF_LABELS), matchWrap(dp(8)));
            testCard.addView(choiceButton("Shader compile", KEY_SHADER_COMPILE, SHADER_COMPILE_VALUES, SHADER_COMPILE_LABELS), matchWrap(dp(8)));
            testCard.addView(choiceButton("Memexport readback", KEY_MEMEXPORT, MEMEXPORT_VALUES, MEMEXPORT_LABELS), matchWrap(dp(8)));
            testCard.addView(choiceButton("Occlusion queries", KEY_OCCLUSION, OCCLUSION_VALUES, OCCLUSION_LABELS), matchWrap(dp(8)));
            testCard.addView(choiceButton("Diagnostics", KEY_DIAG, DIAG_VALUES, DIAG_LABELS), matchWrap(dp(8)));
            right.addView(testCard, matchWrap(dp(14)));
        }
        if (isNativeBuild(this)) {
            LinearLayout perfCard = cardLayout(card);
            perfCard.addView(sectionLabel("PERFORMANCE  \u00b7  NATIVE RENDERER"));
            TextView perfNote = new TextView(this);
            perfNote.setText("Lower resolution = more FPS. The picture is scaled back up to the screen.");
            perfNote.setTextColor(Color.rgb(170, 170, 175));
            perfNote.setTextSize(12);
            perfCard.addView(perfNote, matchWrap(dp(6)));
            perfCard.addView(choiceButton("Renderer", KEY_RENDERER, RENDERER_VALUES, RENDERER_LABELS), matchWrap(dp(10)));
            perfCard.addView(choiceButton("Resolution", KEY_RES, RES_VALUES, RES_LABELS), matchWrap(dp(8)));
            perfCard.addView(choiceButton("Upscaler", KEY_UPSCALER, UPSCALER_VALUES, UPSCALER_LABELS), matchWrap(dp(8)));
            perfCard.addView(choiceButton("Frame generation", KEY_FRAMEGEN, FRAMEGEN_VALUES, FRAMEGEN_LABELS),
                    matchWrap(dp(8)));
            right.addView(perfCard, matchWrap(dp(14)));
        }

        LinearLayout supportCard = cardLayout(card);
        supportCard.addView(sectionLabel("SUPPORT"));
        Button share = styledButton("ZIP + SHARE LOGS", Color.rgb(44, 44, 50), Color.WHITE, 13);
        share.setOnClickListener(v -> shareLogs());
        supportCard.addView(share, matchWrap(dp(8)));
        TextView info = new TextView(this);
        info.setText("Logs: Download/MP3Mobile/logs\nTest settings: Download/MP3Mobile/args.txt");
        info.setTextColor(Color.rgb(120, 120, 125));
        info.setTextSize(11);
        supportCard.addView(info, matchWrap(dp(8)));
        right.addView(supportCard, matchWrap(dp(14)));

        outer.addView(left, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1.15f));
        outer.addView(right, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        ScrollView sv = new ScrollView(this);
        sv.setBackgroundColor(bg);
        sv.setFillViewport(true);
        sv.addView(outer);
        setContentView(sv);
    }

    /** A button that steps through a setting's choices on each tap and saves the choice. */
    private Button choiceButton(String name, String key, String[] values, String[] labels) {
        Button b = styledButton("", Color.rgb(44, 44, 50), Color.WHITE, 13);
        b.setGravity(android.view.Gravity.START | android.view.Gravity.CENTER_VERTICAL);
        Runnable show = () -> {
            String v = pref(this, key, values[0]);
            int i = java.util.Arrays.asList(values).indexOf(v);
            b.setText(name + ":   " + labels[Math.max(i, 0)]);
        };
        show.run();
        b.setOnClickListener(v -> {
            String cur = pref(this, key, values[0]);
            int i = java.util.Arrays.asList(values).indexOf(cur);
            String next = values[(Math.max(i, 0) + 1) % values.length];
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString(key, next).apply();
            show.run();
        });
        return b;
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private android.graphics.drawable.GradientDrawable rounded(int color, int radius) {
        android.graphics.drawable.GradientDrawable d = new android.graphics.drawable.GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(radius);
        return d;
    }

    private LinearLayout cardLayout(int color) {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setBackground(rounded(color, dp(14)));
        c.setPadding(dp(16), dp(14), dp(16), dp(16));
        return c;
    }

    private TextView sectionLabel(String text) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextColor(Color.WHITE);
        t.setTextSize(13);
        t.setTypeface(Typeface.DEFAULT_BOLD);
        t.setLetterSpacing(0.1f);
        return t;
    }

    private Button styledButton(String text, int bgColor, int textColor, int textSp) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(textColor);
        b.setTextSize(textSp);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setBackground(rounded(bgColor, dp(10)));
        b.setPadding(dp(14), dp(12), dp(14), dp(12));
        b.setStateListAnimator(null);
        return b;
    }

    private LinearLayout.LayoutParams matchWrap(int topMargin) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = topMargin;
        return lp;
    }

    private String BuildConfigVersion() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception e) { return "?"; }
    }

    private boolean hasStorage() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) return Environment.isExternalStorageManager();
        return true;
    }

    private void requestStorage() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                Intent i = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:" + getPackageName()));
                startActivity(i);
            } catch (Exception e) {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            }
        }
    }

    private void refresh() {
        boolean storage = hasStorage();
        File xex = new File(pathEdit.getText().toString().trim(), "default.xex");
        boolean found = storage && xex.isFile();
        StringBuilder sb = new StringBuilder();
        sb.append(storage ? "✓ Storage access granted\n" : "✗ Storage access needed - tap 'Allow storage access'\n");
        sb.append(found ? "✓ default.xex found\n" : "✗ default.xex not found in this folder\n");
        status.setText(sb.toString());
        playButton.setEnabled(found);
    }

    @Override
    protected void onResume() {
        super.onResume();
        refresh();
        String report = saveCrashReport();
        if (report != null) status.append("\n" + report);
    }

    static File logDir() {
        File d = new File(Environment.getExternalStorageDirectory(), "Download/MP3Mobile/logs");
        d.mkdirs();
        return d;
    }

    /** After the game process ends, saves why it ended (Android exit info + tombstone) and logcat. */
    private String saveCrashReport() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R || !hasStorage()) return null;
        try {
            SharedPreferences prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
            long seen = prefs.getLong("last_exit_ts", 0);
            ActivityManager am = (ActivityManager) getSystemService(ACTIVITY_SERVICE);
            List<ApplicationExitInfo> exits = am.getHistoricalProcessExitReasons(getPackageName(), 0, 10);
            ApplicationExitInfo last = null;
            for (ApplicationExitInfo e : exits) {
                if (e.getProcessName().endsWith(":game") && e.getTimestamp() > seen) { last = e; break; }
            }
            if (last == null) return null;
            prefs.edit().putLong("last_exit_ts", last.getTimestamp()).commit();
            String stamp = new SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(new Date(last.getTimestamp()));
            File dir = logDir();
            StringBuilder sb = new StringBuilder();
            sb.append("Max Payne 3 Mobile ").append(BuildConfigVersion()).append("\n");
            sb.append("device: ").append(Build.MANUFACTURER).append(" ").append(Build.MODEL)
              .append("  SoC: ").append(Build.SOC_MANUFACTURER).append(" ").append(Build.SOC_MODEL)
              .append("  Android ").append(Build.VERSION.RELEASE).append(" (API ").append(Build.VERSION.SDK_INT).append(")\n");
            sb.append("reason: ").append(last.getReason()).append("  status: ").append(last.getStatus())
              .append("  importance: ").append(last.getImportance()).append("\n");
            sb.append("description: ").append(last.getDescription()).append("\n");
            try (OutputStream o = new FileOutputStream(new File(dir, "crash_" + stamp + ".txt"))) {
                o.write(sb.toString().getBytes());
                o.write("\n---- logcat (this app) ----\n".getBytes());
                Process p = Runtime.getRuntime().exec(new String[] {"logcat", "-d", "-v", "threadtime"});
                copy(p.getInputStream(), o);
            }
            InputStream trace = last.getTraceInputStream();
            if (trace != null) {
                try (OutputStream o = new FileOutputStream(new File(dir, "crash_" + stamp + ".tombstone"))) {
                    copy(trace, o);
                }
            }
            File zip = zipLogs(stamp);
            String what = last.getReason() == ApplicationExitInfo.REASON_CRASH_NATIVE ? "native crash"
                    : last.getReason() == ApplicationExitInfo.REASON_CRASH ? "Java crash"
                    : last.getReason() == ApplicationExitInfo.REASON_EXIT_SELF ? "exited" : "ended (reason " + last.getReason() + ")";
            return "Last run: " + what + "\nSend this file: Download/MP3Mobile/" + (zip != null ? zip.getName() : "logs");
        } catch (Exception e) {
            return "Crash report failed: " + e;
        }
    }

    // ---- Custom GPU driver (Mesa Turnip) -------------------------------------------------
    static File driverDir(Context c) {
        File d = new File(c.getFilesDir(), "driver");
        d.mkdirs();
        return d;
    }

    /** Name of the installed custom driver .so, or null. */
    static String installedDriver(Context c) {
        File[] fs = driverDir(c).listFiles();
        if (fs == null) return null;
        for (File f : fs) if (f.getName().endsWith(".so")) return f.getName();
        return null;
    }

    private String driverLabel() {
        String d = installedDriver(this);
        return d == null ? "IMPORT GPU DRIVER (Download/MP3Mobile/driver)" : "GPU DRIVER: " + d + " (tap to re-import)";
    }

    /** Copies a Turnip driver (.zip or .so) from Download/MP3Mobile/driver into app storage. */
    private String importDriver() {
        if (!hasStorage()) return "Allow storage access first.";
        File src = new File(Environment.getExternalStorageDirectory(), "Download/MP3Mobile/driver");
        File[] fs = src.listFiles();
        if (fs == null || fs.length == 0) return "Put a Turnip driver .zip (or its .so) in Download/MP3Mobile/driver first.";
        File dst = driverDir(this);
        File[] old = dst.listFiles();
        if (old != null) for (File f : old) f.delete();
        try {
            for (File f : fs) {
                if (f.getName().endsWith(".so")) {
                    copyFile(f, new File(dst, f.getName()));
                    return "Driver installed: " + f.getName();
                }
            }
            for (File f : fs) {
                if (!f.getName().endsWith(".zip")) continue;
                try (java.util.zip.ZipInputStream z = new java.util.zip.ZipInputStream(new java.io.FileInputStream(f))) {
                    java.util.zip.ZipEntry e;
                    while ((e = z.getNextEntry()) != null) {
                        String n = new File(e.getName()).getName();
                        if (e.isDirectory() || !n.endsWith(".so")) continue;
                        try (OutputStream out = new FileOutputStream(new File(dst, n))) { copyKeepOpen(z, out); }
                        return "Driver installed: " + n + " (from " + f.getName() + ")";
                    }
                }
            }
        } catch (Exception e) {
            return "Driver import failed: " + e;
        }
        return "No .so driver found in Download/MP3Mobile/driver.";
    }

    private static void copyFile(File from, File to) throws java.io.IOException {
        try (InputStream in = new java.io.FileInputStream(from); OutputStream out = new FileOutputStream(to)) {
            copyKeepOpen(in, out);
        }
    }

    /** Zips all logs now and opens Android's share menu (Telegram, WhatsApp, Drive...). */
    private void shareLogs() {
        if (!hasStorage()) { status.setText("Allow storage access first."); return; }
        String stamp = new SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(new Date());
        status.setText("Packing logs...");
        // Off the UI thread: zipping on it froze the launcher ("app not responding").
        new Thread(() -> {
            File zip = zipLogs(stamp);
            runOnUiThread(() -> {
                if (zip == null) { status.setText("Could not create the logs zip."); return; }
                status.setText("Logs saved: Download/MP3Mobile/" + zip.getName()
                        + " (" + Math.max(1, zip.length() / 1024) + " KB)");
                android.media.MediaScannerConnection.scanFile(this, new String[] {zip.getAbsolutePath()},
                        new String[] {"application/zip"}, (path, uri) -> runOnUiThread(() -> {
                            if (uri == null) return;
                            Intent send = new Intent(Intent.ACTION_SEND);
                            send.setType("application/zip");
                            send.putExtra(Intent.EXTRA_STREAM, uri);
                            send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                            try { startActivity(Intent.createChooser(send, "Send MP3 logs")); } catch (Exception ignored) { }
                        }));
            });
        }, "mp3-zip-logs").start();
    }

    // Logs older than this are left out of the zip (they stay in the folder).
    private static final long ZIP_MAX_AGE_MS = 2L * 60 * 60 * 1000;
    private static final int ZIP_MAX_FILES = 25;

    /**
     * Packs the recent logs into Download/MP3Mobile/MP3Mobile_logs_<time>.zip: the newest files of the last two hours
     * (at most 25), without the big diagnostic dump folders (shaders/, resolves/) that made the zip huge and slow.
     */
    private File zipLogs(String stamp) {
        File dir = logDir();
        File zip = new File(dir.getParentFile(), "MP3Mobile_logs_" + stamp + ".zip");
        File[] files = dir.listFiles(File::isFile);
        if (files == null) files = new File[0];
        java.util.Arrays.sort(files, (a, b) -> Long.compare(b.lastModified(), a.lastModified()));
        long now = System.currentTimeMillis();
        try (ZipOutputStream z = new ZipOutputStream(new FileOutputStream(zip))) {
            int n = 0;
            for (File f : files) {
                if (n >= ZIP_MAX_FILES) break;
                if (n > 0 && now - f.lastModified() > ZIP_MAX_AGE_MS) break;
                z.putNextEntry(new ZipEntry(f.getName()));
                try (InputStream in = new java.io.FileInputStream(f)) { copyKeepOpen(in, z); }
                z.closeEntry();
                n++;
            }
            return zip;
        } catch (Exception e) {
            return null;
        }
    }

    private static void copyKeepOpen(InputStream in, OutputStream out) throws java.io.IOException {
        byte[] buf = new byte[65536];
        int n;
        while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        in.close();
    }

    private static void copy(InputStream in, OutputStream out) throws java.io.IOException {
        byte[] buf = new byte[65536];
        int n;
        while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        in.close();
    }

    private void play() {
        String path = pathEdit.getText().toString().trim();
        SharedPreferences.Editor e = getSharedPreferences(PREFS, MODE_PRIVATE).edit();
        e.putString(KEY_GAME, path);
        e.commit();   // commit (not apply): the game process reads it right away
        startActivity(new Intent(this, MP3Activity.class));
    }
}
