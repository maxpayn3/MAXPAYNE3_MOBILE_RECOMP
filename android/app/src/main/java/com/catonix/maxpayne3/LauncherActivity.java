package com.catonix.maxpayne3;

import android.app.Activity;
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
import java.io.FileReader;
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

    /** Optional extra settings, one per line, from <app files>/args.txt (e.g. --gpu.vsync=false). */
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
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(48, 36, 48, 36);
        root.setBackgroundColor(Color.rgb(12, 12, 12));

        TextView title = new TextView(this);
        title.setText("MAX PAYNE 3");
        title.setTextColor(Color.WHITE);
        title.setTextSize(30);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        root.addView(title);

        TextView sub = new TextView(this);
        sub.setText("Android port by CATONIX  ·  build " + BuildConfigVersion());
        sub.setTextColor(Color.rgb(200, 40, 40));
        sub.setTextSize(14);
        root.addView(sub);

        TextView label = new TextView(this);
        label.setText("\nGame folder (extracted Disc 1, must contain default.xex):");
        label.setTextColor(Color.LTGRAY);
        root.addView(label);

        pathEdit = new EditText(this);
        pathEdit.setText(getGamePath(this));
        pathEdit.setTextColor(Color.WHITE);
        pathEdit.setSingleLine(true);
        root.addView(pathEdit);

        status = new TextView(this);
        status.setTextColor(Color.WHITE);
        status.setPadding(0, 24, 0, 24);
        root.addView(status);

        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        Button perm = new Button(this);
        perm.setText("Allow storage access");
        perm.setOnClickListener(v -> requestStorage());
        row.addView(perm);
        playButton = new Button(this);
        playButton.setText("PLAY");
        playButton.setOnClickListener(v -> play());
        row.addView(playButton);
        root.addView(row);

        TextView info = new TextView(this);
        info.setText("\nLogs: " + getExternalFilesDir(null) + "/logs\nExtra settings: put lines like --gpu.vsync=false in "
                + getExternalFilesDir(null) + "/args.txt");
        info.setTextColor(Color.GRAY);
        info.setTextSize(12);
        root.addView(info);

        ScrollView sv = new ScrollView(this);
        sv.addView(root);
        setContentView(sv);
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
    }

    private void play() {
        String path = pathEdit.getText().toString().trim();
        SharedPreferences.Editor e = getSharedPreferences(PREFS, MODE_PRIVATE).edit();
        e.putString(KEY_GAME, path);
        e.commit();   // commit (not apply): the game process reads it right away
        startActivity(new Intent(this, MP3Activity.class));
    }
}
