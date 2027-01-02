// qDonkey: eD2K and magnet links and .torrent / .dlc / .nzb files from other apps. Hands them to the
// one Qt activity, whatever task the other app asked for. An eD2K link goes wrapped: QUrl refuses
// "ed2k://|file|..." and Qt would drop it.
package org.emuleqt.qdonkey;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;

import org.qtproject.qt.android.bindings.QtActivity;

public class LinkActivity extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        final Uri data = getIntent().getData();
        if (data != null && Intent.ACTION_VIEW.equals(getIntent().getAction())) {
            final Intent open = new Intent(Intent.ACTION_VIEW).setClass(this, QtActivity.class);
            open.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP);
            if ("content".equals(data.getScheme())) {
                open.setData(data);
                open.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);   // ours ends with this activity
            } else {
                open.setData(Uri.parse("qdonkey://add?link=" + Uri.encode(data.toString())));
            }
            try {
                startActivity(open);
            } catch (SecurityException e) {
                Log.w("qDonkey", "link: " + e);   // a file the other app did not share with us
            }
        }
        finish();
    }
}
