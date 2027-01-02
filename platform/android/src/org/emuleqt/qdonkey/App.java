// qDonkey: keeps the link that starts the app. Android may recreate the activity while Qt starts
// (new wallpaper colours, font weight; often just after boot). Qt then restarts the whole app,
// with a plain launcher intent: the link was lost. Here the restart carries it along.
package org.emuleqt.qdonkey;

import android.app.Activity;
import android.app.Application;
import android.content.Intent;
import android.os.Bundle;

import org.qtproject.qt.android.bindings.QtActivity;
import org.qtproject.qt.android.bindings.QtApplication;

public class App extends QtApplication implements Application.ActivityLifecycleCallbacks {
    private static volatile boolean linkTaken;
    private boolean created;

    /// Qt has read the start intent (Qt thread): a later restart must not open its link again
    public static void startLinkTaken() {
        linkTaken = true;
    }

    @Override public void onCreate() {
        super.onCreate();
        registerActivityLifecycleCallbacks(this);
    }

    /// Runs in Activity.onCreate, before Qt's own restart
    @Override public void onActivityCreated(Activity activity, Bundle state) {
        if (!(activity instanceof QtActivity))   // LinkActivity
            return;
        final boolean again = created;
        created = true;
        final Intent start = activity.getIntent();
        if (!again || linkTaken || start == null || !Intent.ACTION_VIEW.equals(start.getAction()))
            return;
        final Intent restart = Intent.makeRestartActivityTask(activity.getComponentName());
        restart.setAction(Intent.ACTION_VIEW).setData(start.getData());
        restart.addFlags(start.getFlags() & Intent.FLAG_GRANT_READ_URI_PERMISSION);   // a file
        activity.startActivity(restart);
        activity.finish();
        Runtime.getRuntime().exit(0);
    }

    @Override public void onActivityStarted(Activity activity) {}
    @Override public void onActivityResumed(Activity activity) {}
    @Override public void onActivityPaused(Activity activity) {}
    @Override public void onActivityStopped(Activity activity) {}
    @Override public void onActivitySaveInstanceState(Activity activity, Bundle state) {}
    @Override public void onActivityDestroyed(Activity activity) {}
}
