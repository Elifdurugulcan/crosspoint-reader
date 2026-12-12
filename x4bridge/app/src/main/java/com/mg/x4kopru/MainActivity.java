package com.mg.x4kopru;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.provider.Settings;
import android.text.InputType;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

/** One screen: start/stop the bridge, see what it is doing, set the addresses. */
public class MainActivity extends Activity {
    private TextView status;
    private EditText notesUrl;
    private EditText imageUrl;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Runnable tick = new Runnable() {
        @Override
        public void run() {
            showStatus();
            ui.postDelayed(this, 2000);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        int pad = (int) (16 * getResources().getDisplayMetrics().density);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("X4 Köprü");
        title.setTextSize(24);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        root.addView(title);

        TextView about = new TextView(this);
        about.setText("Notları ve resmi internetten alır, X4 her uyandığında Bluetooth ile ona verir. "
                + "Telefon yanındayken arabada, kafede, her yerde çalışır.");
        about.setPadding(0, pad / 2, 0, pad);
        root.addView(about);

        status = new TextView(this);
        status.setTextSize(15);
        status.setPadding(0, 0, 0, pad);
        root.addView(status);

        root.addView(button("Başlat", v -> start()));
        root.addView(button("Durdur", v -> stop()));
        root.addView(button("Notları şimdi yenile", v -> refresh()));
        root.addView(button("Pil kısıtlamasını kaldır", v -> askBatteryExemption()));

        TextView urls = new TextView(this);
        urls.setText("Adresler");
        urls.setTypeface(Typeface.DEFAULT_BOLD);
        urls.setPadding(0, pad, 0, 0);
        root.addView(urls);
        notesUrl = field(Prefs.notesUrl(this), "https://.../n/ANAHTAR.txt");
        imageUrl = field(Prefs.imageUrl(this), "https://.../i/ANAHTAR.bmp");
        root.addView(label("Notlar"));
        root.addView(notesUrl);
        root.addView(label("Resim"));
        root.addView(imageUrl);
        root.addView(button("Adresleri kaydet", v -> {
            Prefs.setUrls(this, notesUrl.getText().toString(), imageUrl.getText().toString());
            refresh();
        }));

        ScrollView scroll = new ScrollView(this);
        scroll.addView(root);
        setContentView(scroll);
    }

    @Override
    protected void onResume() {
        super.onResume();
        ui.post(tick);
    }

    @Override
    protected void onPause() {
        super.onPause();
        ui.removeCallbacks(tick);
    }

    private Button button(String text, android.view.View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setOnClickListener(l);
        b.setLayoutParams(new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        return b;
    }

    private EditText field(String value, String hint) {
        EditText e = new EditText(this);
        e.setText(value);
        e.setHint(hint);
        e.setTextSize(12);
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        return e;
    }

    private TextView label(String text) {
        TextView t = new TextView(this);
        t.setText(text);
        return t;
    }

    private void showStatus() {
        boolean battery = true;
        PowerManager pm = (PowerManager) getSystemService(POWER_SERVICE);
        if (pm != null) battery = pm.isIgnoringBatteryOptimizations(getPackageName());
        status.setText("Durum: " + (Prefs.enabled(this) ? "Açık" : "Kapalı")
                + "\nBluetooth: " + Prefs.status(this, "ble")
                + "\nİnternet: " + Prefs.status(this, "fetch")
                + "\nResim: " + Prefs.status(this, "picture")
                + "\nX4: " + Prefs.status(this, "x4")
                + "\nPil kısıtlaması: " + (battery ? "Kaldırıldı" : "VAR (kaldırın)"));
    }

    private String[] missingPermissions() {
        List<String> need = new ArrayList<>();
        if (Build.VERSION.SDK_INT >= 31) {
            need.add(Manifest.permission.BLUETOOTH_ADVERTISE);
            need.add(Manifest.permission.BLUETOOTH_CONNECT);
        }
        if (Build.VERSION.SDK_INT >= 33) need.add(Manifest.permission.POST_NOTIFICATIONS);
        List<String> missing = new ArrayList<>();
        for (String p : need) {
            if (checkSelfPermission(p) != PackageManager.PERMISSION_GRANTED) missing.add(p);
        }
        return missing.toArray(new String[0]);
    }

    private void start() {
        String[] missing = missingPermissions();
        if (missing.length > 0) {
            requestPermissions(missing, 1);
            return;
        }
        Prefs.setEnabled(this, true);
        startForegroundService(new Intent(this, BridgeService.class));
        showStatus();
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(requestCode, permissions, results);
        if (missingPermissions().length == 0) {
            start();
        } else {
            status.setText("Bluetooth (Yakındaki cihazlar) izni olmadan çalışamaz. "
                    + "Ayarlar > Uygulamalar > X4 Köprü > İzinler.");
        }
    }

    private void stop() {
        Prefs.setEnabled(this, false);
        stopService(new Intent(this, BridgeService.class));
        showStatus();
    }

    private void refresh() {
        if (!Prefs.enabled(this)) {
            start();
            return;
        }
        Intent i = new Intent(this, BridgeService.class).setAction(BridgeService.ACTION_REFRESH);
        startForegroundService(i);
    }

    private void askBatteryExemption() {
        try {
            Intent i = new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS);
            i.setData(Uri.parse("package:" + getPackageName()));
            startActivity(i);
        } catch (Exception e) {
            startActivity(new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS));
        }
    }
}
