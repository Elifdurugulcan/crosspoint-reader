package com.mg.x4kopru;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattServer;
import android.bluetooth.BluetoothGattServerCallback;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.le.AdvertiseCallback;
import android.bluetooth.le.AdvertiseData;
import android.bluetooth.le.AdvertiseSettings;
import android.bluetooth.le.BluetoothLeAdvertiser;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.os.ParcelUuid;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.Locale;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

/**
 * Keeps the notes and the sleep picture from the Worker on the phone (mobile
 * data or WiFi) and hands them to the X4 over Bluetooth LE. The X4 is the
 * central: it wakes every few minutes, scans for SERVICE, connects, reads.
 * Protocol (see BleNotes.h in the firmware):
 *   INFO read  -> "n=<notes bytes>\ni=<picture version>\nil=<picture bytes>\nt=<unix time>\n"
 *   CTRL write -> 'N' or 'I' + uint32 LE offset, selects what DATA returns
 *   DATA read  -> next chunk, always shorter than MTU-1 so one read is one packet
 */
public class BridgeService extends Service {
    static final UUID SERVICE = UUID.fromString("a4f50a29-b025-4218-959a-0960eaccc0c6");
    static final UUID INFO = UUID.fromString("e9e33533-8836-4a0b-9b9b-6bb186e06045");
    static final UUID CTRL = UUID.fromString("fbe9c288-8cd0-4a12-a779-0e900e91ea73");
    static final UUID DATA = UUID.fromString("96d91e36-a7c6-4ad4-8209-d136476cf25a");

    static final String ACTION_REFRESH = "com.mg.x4kopru.REFRESH";
    private static final String CHANNEL = "kopru";
    private static final int NOTIFICATION_ID = 1;
    private static final long FETCH_MINUTES = 5;

    private volatile byte[] notes = new byte[0];
    private volatile byte[] picture = new byte[0];
    private volatile String pictureVersion = "";

    private BluetoothManager btManager;
    private BluetoothGattServer server;
    private BluetoothLeAdvertiser advertiser;
    private boolean advertising;
    private ScheduledExecutorService worker;

    /** Per connected X4: negotiated MTU and the item being streamed. */
    private static final class Link {
        int mtu = 23;
        byte[] item = new byte[0];
        int pos;
    }

    private final Map<String, Link> links = new ConcurrentHashMap<>();

    private final BroadcastReceiver btState = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            int s = intent.getIntExtra(BluetoothAdapter.EXTRA_STATE, -1);
            if (s == BluetoothAdapter.STATE_ON) startBle();
            if (s == BluetoothAdapter.STATE_TURNING_OFF || s == BluetoothAdapter.STATE_OFF) stopBle();
        }
    };

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onCreate() {
        super.onCreate();
        btManager = (BluetoothManager) getSystemService(BLUETOOTH_SERVICE);
        loadCache();
        startAsForeground();
        registerReceiver(btState, new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED));
        startBle();
        worker = Executors.newSingleThreadScheduledExecutor();
        worker.scheduleWithFixedDelay(this::fetchSafely, 0, FETCH_MINUTES, TimeUnit.MINUTES);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && ACTION_REFRESH.equals(intent.getAction()) && worker != null) {
            worker.execute(this::fetchSafely);
        }
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        try {
            unregisterReceiver(btState);
        } catch (Exception ignored) {
        }
        stopBle();
        if (worker != null) worker.shutdownNow();
        Prefs.status(this, "ble", "Kapalı");
        super.onDestroy();
    }

    // ---- foreground notification ------------------------------------------

    private void startAsForeground() {
        NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        nm.createNotificationChannel(
                new NotificationChannel(CHANNEL, "X4 Köprü", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                PendingIntent.FLAG_IMMUTABLE);
        Notification n = new Notification.Builder(this, CHANNEL)
                .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
                .setContentTitle("X4 Köprü açık")
                .setContentText("Notlar X4'e Bluetooth ile gönderiliyor")
                .setContentIntent(open)
                .setOngoing(true)
                .build();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(NOTIFICATION_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        } else {
            startForeground(NOTIFICATION_ID, n);
        }
    }

    // ---- fetching from the Worker ------------------------------------------

    private void fetchSafely() {
        try {
            fetch();
        } catch (Throwable t) {
            Prefs.status(this, "fetch", "Hata: " + t.getClass().getSimpleName() + " " + now());
        }
    }

    private void fetch() throws Exception {
        String notesUrl = Prefs.notesUrl(this);
        if (notesUrl.isEmpty()) {
            Prefs.status(this, "fetch", "Notlar adresi girilmedi");
            return;
        }
        byte[] newNotes = httpGet(notesUrl, 64 * 1024);
        if (newNotes != null) {
            if (!Arrays.equals(newNotes, notes)) {
                notes = newNotes;
                save("notes.txt", newNotes);
            }
            Prefs.status(this, "fetch", "Notlar alındı " + now() + " (" + newNotes.length + " bayt)");
        } else {
            Prefs.status(this, "fetch", "Notlar alınamadı " + now() + " (internet?)");
        }

        String imageUrl = Prefs.imageUrl(this);
        if (imageUrl.isEmpty()) return;
        byte[] verBytes = httpGet(imageUrl + ".ver", 256);
        if (verBytes == null) return;
        String ver = new String(verBytes, StandardCharsets.UTF_8).trim();
        if (ver.isEmpty() || ver.length() > 100 || ver.contains("\n")) return;
        if (ver.equals(pictureVersion) && picture.length > 0) return;
        byte[] raw = httpGet(imageUrl, 15 * 1024 * 1024);
        if (raw == null) return;
        byte[] panel = PanelImage.convert(raw);
        if (panel == null) {
            Prefs.status(this, "picture", "Resim çözülemedi " + now());
            return;
        }
        picture = panel;
        pictureVersion = ver;
        save("picture.bmp", panel);
        save("picture.ver", ver.getBytes(StandardCharsets.UTF_8));
        Prefs.status(this, "picture", "Yeni resim hazır " + now());
    }

    private static byte[] httpGet(String address, int limit) {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(address).openConnection();
            c.setConnectTimeout(15000);
            c.setReadTimeout(30000);
            c.setRequestProperty("Cache-Control", "no-cache");
            if (c.getResponseCode() != 200) return null;
            try (InputStream in = c.getInputStream()) {
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] buf = new byte[8192];
                int r;
                while ((r = in.read(buf)) > 0) {
                    out.write(buf, 0, r);
                    if (out.size() > limit) return null;
                }
                return out.toByteArray();
            }
        } catch (Exception e) {
            return null;
        } finally {
            if (c != null) c.disconnect();
        }
    }

    private void save(String name, byte[] data) {
        try (FileOutputStream f = new FileOutputStream(new File(getFilesDir(), name))) {
            f.write(data);
        } catch (Exception ignored) {
        }
    }

    private byte[] load(String name) {
        File f = new File(getFilesDir(), name);
        if (!f.exists()) return new byte[0];
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] b = new byte[(int) f.length()];
            int off = 0;
            while (off < b.length) {
                int r = in.read(b, off, b.length - off);
                if (r < 0) break;
                off += r;
            }
            return b;
        } catch (Exception e) {
            return new byte[0];
        }
    }

    private void loadCache() {
        notes = load("notes.txt");
        picture = load("picture.bmp");
        pictureVersion = new String(load("picture.ver"), StandardCharsets.UTF_8).trim();
    }

    private static String now() {
        return new SimpleDateFormat("HH:mm", Locale.getDefault()).format(new Date());
    }

    // ---- Bluetooth LE: GATT server and advertising ---------------------------

    private synchronized void startBle() {
        try {
            BluetoothAdapter adapter = btManager.getAdapter();
            if (adapter == null || !adapter.isEnabled()) {
                Prefs.status(this, "ble", "Bluetooth kapalı");
                return;
            }
            if (server == null) {
                server = btManager.openGattServer(this, callback);
                if (server == null) {
                    Prefs.status(this, "ble", "GATT sunucusu açılamadı");
                    return;
                }
                BluetoothGattService svc = new BluetoothGattService(SERVICE,
                        BluetoothGattService.SERVICE_TYPE_PRIMARY);
                svc.addCharacteristic(new BluetoothGattCharacteristic(INFO,
                        BluetoothGattCharacteristic.PROPERTY_READ, BluetoothGattCharacteristic.PERMISSION_READ));
                svc.addCharacteristic(new BluetoothGattCharacteristic(CTRL,
                        BluetoothGattCharacteristic.PROPERTY_WRITE, BluetoothGattCharacteristic.PERMISSION_WRITE));
                svc.addCharacteristic(new BluetoothGattCharacteristic(DATA,
                        BluetoothGattCharacteristic.PROPERTY_READ, BluetoothGattCharacteristic.PERMISSION_READ));
                server.addService(svc); // advertising starts in onServiceAdded
            } else {
                startAdvertising();
            }
        } catch (SecurityException e) {
            Prefs.status(this, "ble", "Bluetooth izni yok");
        }
    }

    private synchronized void stopBle() {
        try {
            stopAdvertising();
            if (server != null) {
                server.close();
                server = null;
            }
        } catch (SecurityException ignored) {
        }
        links.clear();
    }

    private synchronized void startAdvertising() {
        if (advertising) return;
        try {
            BluetoothAdapter adapter = btManager.getAdapter();
            if (adapter == null || !adapter.isEnabled()) return;
            advertiser = adapter.getBluetoothLeAdvertiser();
            if (advertiser == null) {
                Prefs.status(this, "ble", "Bu telefon yayın yapamıyor");
                return;
            }
            AdvertiseSettings settings = new AdvertiseSettings.Builder()
                    .setAdvertiseMode(AdvertiseSettings.ADVERTISE_MODE_BALANCED)
                    .setTxPowerLevel(AdvertiseSettings.ADVERTISE_TX_POWER_MEDIUM)
                    .setConnectable(true)
                    .setTimeout(0)
                    .build();
            AdvertiseData data = new AdvertiseData.Builder()
                    .addServiceUuid(new ParcelUuid(SERVICE))
                    .setIncludeDeviceName(false)
                    .build();
            advertiser.startAdvertising(settings, data, advertiseCallback);
            advertising = true;
        } catch (SecurityException e) {
            Prefs.status(this, "ble", "Bluetooth izni yok");
        }
    }

    private synchronized void stopAdvertising() {
        try {
            if (advertiser != null && advertising) advertiser.stopAdvertising(advertiseCallback);
        } catch (Exception ignored) {
        }
        advertising = false;
    }

    private final AdvertiseCallback advertiseCallback = new AdvertiseCallback() {
        @Override
        public void onStartSuccess(AdvertiseSettings settingsInEffect) {
            Prefs.status(BridgeService.this, "ble", "Yayında, X4 bekleniyor");
        }

        @Override
        public void onStartFailure(int errorCode) {
            synchronized (BridgeService.this) {
                advertising = false;
            }
            Prefs.status(BridgeService.this, "ble", "Yayın başlamadı (hata " + errorCode + ")");
        }
    };

    private byte[] infoBytes() {
        String s = "n=" + notes.length + "\n"
                + "i=" + pictureVersion + "\n"
                + "il=" + picture.length + "\n"
                + "t=" + (System.currentTimeMillis() / 1000L) + "\n";
        return s.getBytes(StandardCharsets.UTF_8);
    }

    private final BluetoothGattServerCallback callback = new BluetoothGattServerCallback() {
        @Override
        public void onServiceAdded(int status, BluetoothGattService service) {
            if (status == BluetoothGatt.GATT_SUCCESS) startAdvertising();
            else Prefs.status(BridgeService.this, "ble", "Servis eklenemedi (" + status + ")");
        }

        @Override
        public void onConnectionStateChange(BluetoothDevice device, int status, int newState) {
            String key = device.getAddress();
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                links.put(key, new Link());
                Prefs.status(BridgeService.this, "x4", "Bağlandı " + now());
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                links.remove(key);
                // Some phones stop a connectable advertisement once it is used.
                stopAdvertising();
                startAdvertising();
            }
        }

        @Override
        public void onMtuChanged(BluetoothDevice device, int mtu) {
            Link l = links.computeIfAbsent(device.getAddress(), k -> new Link());
            l.mtu = mtu;
        }

        @Override
        public void onCharacteristicReadRequest(BluetoothDevice device, int requestId, int offset,
                                                BluetoothGattCharacteristic ch) {
            try {
                Link l = links.computeIfAbsent(device.getAddress(), k -> new Link());
                byte[] value;
                if (INFO.equals(ch.getUuid())) {
                    byte[] all = infoBytes();
                    value = offset >= all.length ? new byte[0] : Arrays.copyOfRange(all, offset, all.length);
                } else if (DATA.equals(ch.getUuid())) {
                    if (offset > 0) {
                        value = new byte[0]; // long-read continuation: chunk already complete
                    } else {
                        int size = Math.max(1, Math.min(l.mtu - 3, l.item.length - l.pos));
                        if (l.pos >= l.item.length) size = 0;
                        value = Arrays.copyOfRange(l.item, l.pos, l.pos + size);
                        l.pos += size;
                        if (l.pos >= l.item.length && l.item.length > 0) {
                            Prefs.status(BridgeService.this, "x4", "Gönderildi " + now()
                                    + (l.item == picture ? " (resim)" : " (notlar)"));
                        }
                    }
                } else {
                    server.sendResponse(device, requestId, BluetoothGatt.GATT_READ_NOT_PERMITTED, 0, null);
                    return;
                }
                server.sendResponse(device, requestId, BluetoothGatt.GATT_SUCCESS, offset, value);
            } catch (SecurityException ignored) {
            }
        }

        @Override
        public void onCharacteristicWriteRequest(BluetoothDevice device, int requestId,
                                                 BluetoothGattCharacteristic ch, boolean preparedWrite,
                                                 boolean responseNeeded, int offset, byte[] value) {
            try {
                int status = BluetoothGatt.GATT_SUCCESS;
                if (CTRL.equals(ch.getUuid()) && value != null && value.length >= 5) {
                    Link l = links.computeIfAbsent(device.getAddress(), k -> new Link());
                    l.item = value[0] == 'I' ? picture : notes;
                    int off = (value[1] & 0xff) | (value[2] & 0xff) << 8 | (value[3] & 0xff) << 16
                            | (value[4] & 0xff) << 24;
                    l.pos = Math.max(0, Math.min(off, l.item.length));
                } else {
                    status = BluetoothGatt.GATT_WRITE_NOT_PERMITTED;
                }
                if (responseNeeded) server.sendResponse(device, requestId, status, 0, null);
            } catch (SecurityException ignored) {
            }
        }
    };
}
