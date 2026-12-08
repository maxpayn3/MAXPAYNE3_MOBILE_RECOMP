package com.catonix.maxpayne3;

import android.os.Environment;
import android.os.SystemClock;

import java.io.File;
import java.io.FileWriter;

/** Writes on-screen controller presses to Download/MP3Mobile/logs/input_log.txt (debug builds). */
final class InputLog {
    private static FileWriter out;
    private static long start = SystemClock.elapsedRealtime();

    private InputLog() { }

    static synchronized void write(String line) {
        try {
            if (out == null) {
                File dir = new File(Environment.getExternalStorageDirectory(), "Download/MP3Mobile/logs");
                dir.mkdirs();
                out = new FileWriter(new File(dir, "input_log.txt"), false);
                start = SystemClock.elapsedRealtime();
            }
            out.write(String.format(java.util.Locale.US, "%8.3f %s%n", (SystemClock.elapsedRealtime() - start) / 1000f, line));
            out.flush();
        } catch (Exception ignored) { }
    }
}
