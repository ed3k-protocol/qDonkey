// qDonkey: pictures by the system's decoder (HEIC, WebP, AVIF from Android 12, JPEG, PNG, ...)
// for platform::decodeImage (NativeImage.cpp).
package org.emuleqt.qdonkey;

import android.graphics.Bitmap;
import android.graphics.ImageDecoder;
import android.util.Log;

import java.nio.ByteBuffer;

public final class Pictures {
    private Pictures() {}

    /// {width, height, ARGB...}, upright, at most maxSide long; null: not decoded
    public static int[] decode(byte[] data, int maxSide) {
        try {
            Bitmap b = ImageDecoder.decodeBitmap(ImageDecoder.createSource(ByteBuffer.wrap(data)), (decoder, info, source) -> {
                decoder.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);   // pixels are read below
                int w = info.getSize().getWidth();
                int h = info.getSize().getHeight();
                int longest = Math.max(w, h);
                if (longest > maxSide)
                    decoder.setTargetSize(Math.max(1, (int) ((long) w * maxSide / longest)),
                                          Math.max(1, (int) ((long) h * maxSide / longest)));
            });
            int w = b.getWidth();
            int h = b.getHeight();
            int[] out = new int[2 + w * h];
            out[0] = w;
            out[1] = h;
            b.getPixels(out, 2, w, 0, 0, w, h);
            b.recycle();
            return out;
        } catch (Exception | OutOfMemoryError e) {
            Log.i("qDonkey", "Picture not decoded: " + e);
            return null;
        }
    }
}
