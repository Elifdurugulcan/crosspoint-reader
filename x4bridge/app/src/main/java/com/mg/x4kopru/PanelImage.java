package com.mg.x4kopru;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;

/**
 * Turns any picture (BMP, PNG, JPG) into what the X4 panel shows natively:
 * 480x800 portrait, cropped to fill, 4 gray levels with Floyd-Steinberg
 * dithering, written as a top-down 2-bit BMP (about 94 KB).
 */
final class PanelImage {
    static final int W = 480;
    static final int H = 800;

    private PanelImage() {}

    static byte[] convert(byte[] source) {
        Bitmap src = BitmapFactory.decodeByteArray(source, 0, source.length);
        if (src == null) return null;
        Bitmap dst = Bitmap.createBitmap(W, H, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(dst);
        canvas.drawColor(Color.WHITE);
        float scale = Math.max((float) W / src.getWidth(), (float) H / src.getHeight());
        int cw = Math.round(W / scale);
        int ch = Math.round(H / scale);
        int cx = (src.getWidth() - cw) / 2;
        int cy = (src.getHeight() - ch) / 2;
        Paint p = new Paint(Paint.FILTER_BITMAP_FLAG);
        canvas.drawBitmap(src, new Rect(cx, cy, cx + cw, cy + ch), new Rect(0, 0, W, H), p);
        src.recycle();

        int[] px = new int[W * H];
        dst.getPixels(px, 0, W, 0, 0, W, H);
        dst.recycle();
        float[] lum = new float[W * H];
        for (int i = 0; i < px.length; i++) {
            int c = px[i];
            lum[i] = 0.299f * Color.red(c) + 0.587f * Color.green(c) + 0.114f * Color.blue(c);
        }

        int rowBytes = (W * 2 + 31) / 32 * 4;
        int dataOffset = 14 + 40 + 16;
        byte[] out = new byte[dataOffset + rowBytes * H];
        writeHeader(out, rowBytes, dataOffset);

        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                int i = y * W + x;
                float v = Math.max(0f, Math.min(255f, lum[i]));
                int level = Math.round(v / 85f);
                float err = v - level * 85f;
                if (x + 1 < W) lum[i + 1] += err * 7 / 16f;
                if (y + 1 < H) {
                    if (x > 0) lum[i + W - 1] += err * 3 / 16f;
                    lum[i + W] += err * 5 / 16f;
                    if (x + 1 < W) lum[i + W + 1] += err * 1 / 16f;
                }
                int pos = dataOffset + y * rowBytes + (x >> 2);
                int shift = 6 - 2 * (x & 3);
                out[pos] |= (byte) (level << shift);
            }
        }
        return out;
    }

    private static void writeHeader(byte[] b, int rowBytes, int dataOffset) {
        int fileSize = b.length;
        b[0] = 'B';
        b[1] = 'M';
        le32(b, 2, fileSize);
        le32(b, 10, dataOffset);
        le32(b, 14, 40);
        le32(b, 18, W);
        le32(b, 22, -H); // top-down rows
        le16(b, 26, 1);
        le16(b, 28, 2); // 2 bits per pixel
        le32(b, 30, 0); // no compression
        le32(b, 34, rowBytes * H);
        le32(b, 38, 2835);
        le32(b, 42, 2835);
        le32(b, 46, 4);
        le32(b, 50, 4);
        int[] grays = {0, 85, 170, 255};
        for (int i = 0; i < 4; i++) {
            int o = 54 + i * 4;
            b[o] = (byte) grays[i];
            b[o + 1] = (byte) grays[i];
            b[o + 2] = (byte) grays[i];
            b[o + 3] = 0;
        }
    }

    private static void le32(byte[] b, int o, int v) {
        b[o] = (byte) v;
        b[o + 1] = (byte) (v >> 8);
        b[o + 2] = (byte) (v >> 16);
        b[o + 3] = (byte) (v >> 24);
    }

    private static void le16(byte[] b, int o, int v) {
        b[o] = (byte) v;
        b[o + 1] = (byte) (v >> 8);
    }
}
