// qDonkey: the system's share chooser for platform::shareFile / shareText (Platform.cpp).
package org.emuleqt.qdonkey;

import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.util.Log;

import androidx.core.content.FileProvider;

import java.io.File;

public final class Share {
    private Share() {}

    /// mime empty: what is text, else the path of a file the FileProvider covers
    public static boolean send(Context context, String what, String mime) {
        try {
            Intent send = new Intent(Intent.ACTION_SEND);
            if (mime.isEmpty()) {
                send.setType("text/plain");
                send.putExtra(Intent.EXTRA_TEXT, what);
            } else {
                Uri uri = FileProvider.getUriForFile(context, context.getPackageName() + ".qtprovider", new File(what));
                send.setType(mime);
                send.putExtra(Intent.EXTRA_STREAM, uri);
                send.setClipData(ClipData.newRawUri("", uri));   // the chooser's preview may read it too
                send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            }
            Intent chooser = Intent.createChooser(send, null);
            chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_GRANT_READ_URI_PERMISSION);
            context.startActivity(chooser);
            return true;
        } catch (Exception e) {
            Log.w("qDonkey", "share: " + e);
            return false;
        }
    }
}
