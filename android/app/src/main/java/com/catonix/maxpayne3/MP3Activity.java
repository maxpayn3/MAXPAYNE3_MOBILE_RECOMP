package com.catonix.maxpayne3;

import android.content.pm.ActivityInfo;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.ViewGroup;
import android.system.Os;
import android.util.Log;

import org.libsdl.app.CatonixPad;
import org.libsdl.app.SDLActivity;

import java.io.File;
import java.util.ArrayList;

/** The game: SDL loads libmain.so (Max Payne 3 + ReXGlue runtime) and calls SDL_main. */
public class MP3Activity extends SDLActivity {
    static final String TAG = "MP3Mobile";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // The runtime keeps config, logs, saves and shader caches under HOME / XDG folders.
        File files = getExternalFilesDir(null);
        try {
            String root = files.getAbsolutePath();
            // Custom GPU driver imported from the launcher (loaded through libadrenotools).
            String drv = LauncherActivity.installedDriver(this);
            if (drv != null) {
                Os.setenv("REX_VK_DRIVER_DIR", LauncherActivity.driverDir(this).getAbsolutePath() + "/", true);
                Os.setenv("REX_VK_DRIVER", drv, true);
                Os.setenv("REX_VK_HOOK_DIR", getApplicationInfo().nativeLibraryDir + "/", true);
                // Turnip without its tile-based fast path ("sysmem"): the tiled path ends in VK_ERROR_DEVICE_LOST
                // (KGSL "Resource deadlock would occur") after a few minutes here, as it did in the CATONIX WWE 2K16
                // port, where sysmem fixed it. args.txt "env:TU_DEBUG=..." still wins (applied below).
                boolean tiled = "tiled".equals(LauncherActivity.pref(this, LauncherActivity.KEY_TURNIP_MODE, "sysmem"));
                Os.setenv("TU_DEBUG", tiled ? "" : "sysmem", true);
                Log.i(TAG, "custom GPU driver " + drv + (tiled ? ", Turnip tiled" : ", TU_DEBUG=sysmem"));
            }
            File dumpDir = new File(android.os.Environment.getExternalStorageDirectory(), "Download/MP3Mobile/logs/resolves");
            dumpDir.mkdirs();
            Os.setenv("REX_DUMP_DIR", dumpDir.getAbsolutePath(), true);
            Os.setenv("HOME", root, true);
            Os.setenv("XDG_DATA_HOME", root + "/data", true);
            Os.setenv("XDG_CONFIG_HOME", root + "/config", true);
            Os.setenv("XDG_CACHE_HOME", root + "/cache", true);
            Os.setenv("TMPDIR", getCacheDir().getAbsolutePath(), true);
            // Test switches from args.txt: lines like "env:NAME=VALUE".
            for (String line : LauncherActivity.readEnvLines(new File(android.os.Environment.getExternalStorageDirectory(), "Download/MP3Mobile"))) {
                int eq = line.indexOf('=');
                if (eq > 0) { Os.setenv(line.substring(0, eq), line.substring(eq + 1), true); Log.i(TAG, "env " + line); }
            }
        } catch (Exception e) {
            Log.e(TAG, "setenv failed", e);
        }
        super.onCreate(savedInstanceState);
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        if (mLayout != null) {
            touch = new TouchControls(this);
            mLayout.addView(touch, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT));
        }
        startPerfHint(LauncherActivity.pref(this, LauncherActivity.KEY_PERF, "off"));
        // Register the on-screen controller once SDL's input system is up.
        new Handler(Looper.getMainLooper()).postDelayed(CatonixPad::attach, 2500);
        hookSurface();
    }

    /**
     * Test setting "Performance hint". boost: an Android performance hint session (ADPF) over the
     * game's threads that keeps reporting long work, asking the system for higher CPU clocks.
     * sustained: Android's sustained performance mode (steady clocks, usually lower peaks).
     * What happened is written to Download/MP3Mobile/logs/perf_<time>.txt.
     */
    private void startPerfHint(final String mode) {
        final File dir = new File(android.os.Environment.getExternalStorageDirectory(), "Download/MP3Mobile/logs");
        final File out = new File(dir, "perf_" + new java.text.SimpleDateFormat("yyyyMMdd_HHmmss", java.util.Locale.US)
                .format(new java.util.Date()) + ".txt");
        final StringBuilder note = new StringBuilder("performance hint: " + mode + "\n");
        if ("sustained".equals(mode)) {
            try {
                android.os.PowerManager pm = (android.os.PowerManager) getSystemService(POWER_SERVICE);
                boolean ok = pm != null && pm.isSustainedPerformanceModeSupported();
                if (ok) getWindow().setSustainedPerformanceMode(true);
                note.append("sustained performance mode supported: ").append(ok).append("\n");
            } catch (Throwable t) {
                note.append("sustained failed: ").append(t).append("\n");
            }
            writePerfNote(out, note.toString());
            return;
        }
        if (!"boost".equals(mode) || android.os.Build.VERSION.SDK_INT < 31) {
            if ("boost".equals(mode)) note.append("needs Android 12+\n");
            writePerfNote(out, note.toString());
            return;
        }
        new Thread(() -> {
            android.os.PerformanceHintManager phm = getSystemService(android.os.PerformanceHintManager.class);
            if (phm == null) { note.append("no PerformanceHintManager\n"); writePerfNote(out, note.toString()); return; }
            note.append("preferred update rate ns: ").append(phm.getPreferredUpdateRateNanos()).append("\n");
            android.os.PerformanceHintManager.Session session = null;
            int[] tids = null;
            long lastScan = 0;
            int reports = 0;
            final long target = 16_666_666L;
            while (!isFinishing()) {
                long now = android.os.SystemClock.uptimeMillis();
                if (session == null || now - lastScan > 15000) {
                    lastScan = now;
                    int[] fresh = gameThreads();
                    if (fresh.length > 0 && (tids == null || !java.util.Arrays.equals(fresh, tids))) {
                        try {
                            if (session != null) session.close();
                            session = phm.createHintSession(fresh, target);
                            tids = fresh;
                            note.append("session over ").append(fresh.length).append(" threads: ")
                                .append(session != null ? "created" : "refused").append("\n");
                            writePerfNote(out, note.toString());
                        } catch (Throwable t) {
                            note.append("createHintSession failed: ").append(t).append("\n");
                            writePerfNote(out, note.toString());
                            session = null;
                        }
                    }
                }
                if (session != null) {
                    try { session.reportActualWorkDuration(3 * target); reports++; } catch (Throwable t) { session = null; }
                    if (reports == 600) { note.append("600 reports sent\n"); writePerfNote(out, note.toString()); }
                }
                try { Thread.sleep(100); } catch (InterruptedException e) { break; }
            }
            if (session != null) session.close();
        }, "mp3-perf-hint").start();
    }

    /** The app's own threads except Android runtime housekeeping. */
    private static int[] gameThreads() {
        File[] tasks = new File("/proc/self/task").listFiles();
        if (tasks == null) return new int[0];
        String[] skip = {"binder", "HeapTask", "Finalizer", "Signal", "Jit", "ReferenceQueue", "Profile", "hwui",
                "mp3-perf", "perfetto", "FileObserver", "queued-work", "AsyncTask", "RenderThread", "HwBinder", "Okio"};
        ArrayList<Integer> list = new ArrayList<>();
        for (File t : tasks) {
            String comm = "";
            try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(new File(t, "comm")))) {
                comm = r.readLine();
            } catch (Exception ignored) { }
            boolean keep = comm != null;
            if (keep) for (String p : skip) if (comm.startsWith(p)) { keep = false; break; }
            if (keep) {
                try { list.add(Integer.parseInt(t.getName())); } catch (NumberFormatException ignored) { }
            }
        }
        java.util.Collections.sort(list);
        int[] out = new int[Math.min(list.size(), 32)];
        for (int i = 0; i < out.length; i++) out[i] = list.get(i);
        return out;
    }

    private static void writePerfNote(File out, String text) {
        try (java.io.FileWriter w = new java.io.FileWriter(out, false)) { w.write(text); } catch (Exception ignored) { }
    }

    /** Native side keeps the live ANativeWindow so the renderer survives going to background. */
    static native void nativeCatonixSurface(Object surface);

    private void hookSurface() {
        try {
            if (mSurface == null) return;
            SurfaceHolder holder = mSurface.getHolder();
            holder.addCallback(new SurfaceHolder.Callback() {
                @Override public void surfaceCreated(SurfaceHolder h) { sendSurface(h.getSurface()); }
                @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int hh) { sendSurface(h.getSurface()); }
                @Override public void surfaceDestroyed(SurfaceHolder h) { sendSurface(null); }
            });
            if (holder.getSurface() != null && holder.getSurface().isValid()) sendSurface(holder.getSurface());
        } catch (Throwable t) {
            Log.e(TAG, "surface hook failed", t);
        }
    }

    private static void sendSurface(Object surface) {
        try { nativeCatonixSurface(surface); } catch (Throwable t) { Log.e(TAG, "nativeCatonixSurface", t); }
    }

    private TouchControls touch;

    /** Always landscape: Max Payne 3 menus and gameplay are 16:9. */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    private static boolean fromController(int source) {
        return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (touch != null && fromController(event.getSource())) touch.setHiddenForController(true);
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (touch != null && fromController(event.getSource())) touch.setHiddenForController(true);
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    protected String[] getLibraries() {
        // Native renderer build: SDL is inside the SDK runtime (librexruntime.so); the GPU plugin
        // (librexgpu-xenos.so) is loaded by the runtime itself.
        if (LauncherActivity.isNativeBuild(this)) return new String[] { "c++_shared", "rexruntime", "main" };
        return new String[] { "c++_shared", "SDL3", "main" };
    }

    @Override
    protected String[] getArguments() {
        if (LauncherActivity.isNativeBuild(this)) return nativeArguments();
        File files = getExternalFilesDir(null);
        ArrayList<String> args = new ArrayList<>();
        args.add("--title.game_root=" + LauncherActivity.getGamePath(this));
        args.add("--app.root=" + files.getAbsolutePath());
        // Logs go to Download/MP3Mobile/logs so they can be opened and shared without a PC
        // (Android/data is hidden from file managers on Android 13+). Needs all-files access.
        File logDir = new File(android.os.Environment.getExternalStorageDirectory(), "Download/MP3Mobile/logs");
        if (logDir.isDirectory() || logDir.mkdirs()) {
            args.add("--app.log_root=" + logDir.getAbsolutePath());
        }
        args.add("--log.level=info");
        // Max Payne 3 binds some textures with an "invalid" fetch constant type during cutscenes;
        // the Xbox GPU tolerates it, so let the translator do the same instead of dropping draws.
        args.add("--gpu.xenos.allow_invalid_fetch_constants=true");
        // Full (immediate) resolve readback. Delayed readback removed the GPU waits (v0.7.9-v0.8.1) but Max Payne 3's
        // auto-exposure needs the same frame's luminance: every delayed variant left 18-31% of frames black
        // (v0.8.0 / v0.8.1 videos). With the waits gone the phone's GPU still needed ~110 ms a frame, so the gain was
        // small (7 -> ~9 fps) anyway. "fast" stays available from args.txt for testing.
        // Native renderer build 1: lower shading resolution (VK_KHR_fragment_shading_rate), launcher TEST SETTINGS.
        try {
            String sh = LauncherActivity.pref(this, LauncherActivity.KEY_SHADING, "off");
            Os.setenv("REX_MP3_SHADING_RATE", sh.startsWith("2x2") ? "2x2" : sh.startsWith("2x1") ? "2x1" : "off", true);
            Os.setenv("REX_MP3_SHADING_SCOPE", sh.endsWith("all") ? "all" : "scene", true);
        } catch (Exception e) { Log.e(TAG, "setenv", e); }
        // Native renderer build 1: each pass keeps its own render target (cross-pass EDRAM transfers skipped).
        try {
            Os.setenv("REX_MP3_NATIVE_RESOLVE",
                    LauncherActivity.pref(this, LauncherActivity.KEY_NATIVE_RESOLVE, "off"), true);
            // Diagnostics off (default): no per-function D3D probe, no GPU timestamps, no per-texture stats.
            boolean diag = "on".equals(LauncherActivity.pref(this, LauncherActivity.KEY_DIAG, "off"));
            Os.setenv("MP3_D3D_PROBE", diag ? "1" : "0", true);
            Os.setenv("MP3_GPU_TIMERS", diag ? "1" : "0", true);
            Os.setenv("MP3_DIAG", diag ? "1" : "0", true);
            // Flicker fix: resolves the CPU was seen writing into are read back from then on, remembered here.
            Os.setenv("REX_MP3_RB_LEARN_FILE", new File(getExternalFilesDir(null), "readback_learn.txt").getAbsolutePath(), true);
            Os.setenv("REX_READBACK_MAX_BYTES",
                    LauncherActivity.pref(this, LauncherActivity.KEY_RB_LIMIT, "65536"), true);
            Os.setenv("REX_MP3_UPLOAD_PREFETCH",
                    "off".equals(LauncherActivity.pref(this, LauncherActivity.KEY_UPLOADS, "on")) ? "0" : "1", true);
            Os.setenv("REX_MP3_PRIVATE_PASSES",
                    "private".equals(LauncherActivity.pref(this, LauncherActivity.KEY_PASSES, "emulated")) ? "1" : "0", true);
        } catch (Exception e) { Log.e(TAG, "setenv", e); }
        String readback = LauncherActivity.pref(this, LauncherActivity.KEY_READBACK, "full");
        args.add("--gpu.xenos.readback_resolve=" + ("fast".equals(readback) || "async".equals(readback) ? "fast" : "full"));
        // Occlusion queries: with real host queries every query end submits and waits for the GPU,
        // and the visibility results (lights, flares) change from frame to frame. "fake" answers
        // every query with a fixed visible count: no waits, nothing culled by queries.
        // Shader compile: with async compilation a draw whose pipeline is still compiling is left out
        // of the frame; if that draw is in the lighting / exposure chain the frame goes wrong.
        args.add("--gpu.xenos.async_shader_compilation="
                + ("async".equals(LauncherActivity.pref(this, LauncherActivity.KEY_SHADER_COMPILE, "wait")) ? "true" : "false"));
        args.add("--gpu.xenos.readback_memexport_fast="
                + ("full".equals(LauncherActivity.pref(this, LauncherActivity.KEY_MEMEXPORT, "fast")) ? "false" : "true"));
        args.add("--gpu.xenos.occlusion_query_enable="
                + ("real".equals(LauncherActivity.pref(this, LauncherActivity.KEY_OCCLUSION, "fake")) ? "true" : "false"));
        try { Os.setenv("REX_READBACK_REVALIDATE", "async".equals(readback) ? "1" : "0", true); } catch (Exception ignored) { }
        // Show frames even while new shaders are still compiling. Skipping them made the game look
        // frozen (black scene, stuck picture) at the first gameplay section.
        args.add("--gpu.vulkan.async_skip_incomplete_frames=false");
        args.add("--log.console=true");   // stdout is forwarded to logcat + runtime_stdout.txt
        args.addAll(LauncherActivity.readExtraArgs(files));
        // Easy-to-edit test settings: Download/MP3Mobile/args.txt (one --setting=value per line).
        args.addAll(LauncherActivity.readExtraArgs(new File(android.os.Environment.getExternalStorageDirectory(), "Download/MP3Mobile")));
        Log.i(TAG, "arguments: " + args);
        return args.toArray(new String[0]);
    }

    /**
     * Native renderer build (ReXGlue 0.10 + WWE 2K14 SDK patches): flat --name=value settings. The game's defaults are
     * in native/src/mp3_app.h; the PERFORMANCE card's choices are added here; args.txt lines come last and win.
     */
    private String[] nativeArguments() {
        File files = getExternalFilesDir(null);
        ArrayList<String> args = new ArrayList<>();
        args.add("--game_data_root=" + LauncherActivity.getGamePath(this));
        args.add("--user_data_root=" + files.getAbsolutePath());
        File logDir = new File(android.os.Environment.getExternalStorageDirectory(), "Download/MP3Mobile/logs");
        if (logDir.isDirectory() || logDir.mkdirs()) {
            String stamp = new java.text.SimpleDateFormat("MMdd_HHmmss", java.util.Locale.US).format(new java.util.Date());
            args.add("--log_file=" + new File(logDir, "mp3native_" + stamp + ".log").getAbsolutePath());
        }
        String renderer = LauncherActivity.pref(this, LauncherActivity.KEY_RENDERER, "native");
        try { Os.setenv("MP3_RENDERER", renderer, true); } catch (Exception e) { Log.e(TAG, "setenv", e); }
        boolean nat = !"classic".equals(renderer);
        String res = LauncherActivity.pref(this, LauncherActivity.KEY_RES, "720");
        // Below 720p the native renderer draws the scene smaller and the presenter scales it up.
        if (nat && !"720".equals(res)) args.add("--gpu_native_truth_draw_height=" + res);
        boolean sgsr = "sgsr".equals(LauncherActivity.pref(this, LauncherActivity.KEY_UPSCALER, "sgsr"));
        args.add("--present_effect=" + (sgsr ? "sgsr" : "bilinear"));
        if ("on".equals(LauncherActivity.pref(this, LauncherActivity.KEY_FRAMEGEN, "off"))) {
            args.add("--present_frame_generation=true");
        }
        ArrayList<String> extra = new ArrayList<>(LauncherActivity.readExtraArgs(files));
        extra.addAll(LauncherActivity.readExtraArgs(new File(android.os.Environment.getExternalStorageDirectory(), "Download/MP3Mobile")));
        for (String a : extra) {
            // Classic-build settings (--gpu.xenos.name=...) do not exist in this SDK: skipped, not passed.
            String name = a.startsWith("--") ? a.substring(2).split("=", 2)[0] : a;
            if (name.contains(".")) { Log.i(TAG, "args.txt: classic-build setting skipped: " + a); continue; }
            args.add(a);
        }
        Log.i(TAG, "native renderer build, arguments: " + args);
        return args.toArray(new String[0]);
    }
}
