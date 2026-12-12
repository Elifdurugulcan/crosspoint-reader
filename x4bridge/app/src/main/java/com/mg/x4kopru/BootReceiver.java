package com.mg.x4kopru;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/** Starts the bridge again after a phone restart or an app update, if it was on. */
public class BootReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context context, Intent intent) {
        if (!Prefs.enabled(context)) return;
        try {
            context.startForegroundService(new Intent(context, BridgeService.class));
        } catch (Exception ignored) {
            // Android refused a background start; opening the app starts it again.
        }
    }
}
