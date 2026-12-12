package com.mg.x4kopru;

import android.content.Context;
import android.content.SharedPreferences;

/** Settings and the status line shared by the screen and the service. */
final class Prefs {
    // The addresses carry the Worker's read key, so they are typed into the app
    // once instead of being written into the (public) source code.
    static final String DEFAULT_NOTES_URL = "";
    static final String DEFAULT_IMAGE_URL = "";

    private Prefs() {}

    static SharedPreferences get(Context c) {
        return c.getSharedPreferences("x4kopru", Context.MODE_PRIVATE);
    }

    static String notesUrl(Context c) {
        return get(c).getString("notesUrl", DEFAULT_NOTES_URL);
    }

    static String imageUrl(Context c) {
        return get(c).getString("imageUrl", DEFAULT_IMAGE_URL);
    }

    static boolean enabled(Context c) {
        return get(c).getBoolean("enabled", false);
    }

    static void setEnabled(Context c, boolean on) {
        get(c).edit().putBoolean("enabled", on).apply();
    }

    static void setUrls(Context c, String notes, String image) {
        get(c).edit().putString("notesUrl", notes.trim()).putString("imageUrl", image.trim()).apply();
    }

    static void status(Context c, String key, String value) {
        get(c).edit().putString("st_" + key, value).apply();
    }

    static String status(Context c, String key) {
        return get(c).getString("st_" + key, "-");
    }
}
