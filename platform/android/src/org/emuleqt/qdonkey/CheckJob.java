// qDonkey: closed-app finish check (docs/app-management.md). A periodic job binds CheckService,
// a Qt service; both run in process ":check" (manifest), so main() there calls done() here
// when FinishCheck is through. Unbinding ends the service, and Qt ends the process.
package org.emuleqt.qdonkey;

import android.app.ActivityManager;
import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.util.Log;

public class CheckJob extends JobService {
    private static final String TAG = "qDonkey";
    private static final int JOB_ID = 4712;
    /// FinishCheck::kTimeoutMs plus room to start Qt
    private static final long LIMIT_MS = 55_000;

    private static CheckJob running;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private JobParameters params;
    private boolean bound;
    private final ServiceConnection conn = new ServiceConnection() {
        @Override public void onServiceConnected(ComponentName name, IBinder service) {}
        @Override public void onServiceDisconnected(ComponentName name) {}
    };

    /// minutes 0: off; JobScheduler runs a periodic job at most every 15 min
    public static void schedule(Context ctx, int minutes) {
        JobScheduler js = (JobScheduler) ctx.getSystemService(Context.JOB_SCHEDULER_SERVICE);
        if (js == null)
            return;
        if (minutes <= 0) {
            js.cancel(JOB_ID);
            return;
        }
        long period = Math.max(15, minutes) * 60_000L;
        JobInfo pending = js.getPendingJob(JOB_ID);
        if (pending != null && pending.getIntervalMillis() == period)
            return;
        JobInfo job = new JobInfo.Builder(JOB_ID, new ComponentName(ctx, CheckJob.class))
                .setPeriodic(period)
                .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY)
                .setPersisted(true)
                .build();
        if (js.schedule(job) != JobScheduler.RESULT_SUCCESS)
            Log.w(TAG, "finish check: job not scheduled");
    }

    /// FinishCheck is through (Qt thread): end the job now, not at the limit
    public static void done() {
        CheckJob job = running;
        Log.i(TAG, "finish check: done, " + (job != null ? "ending the job" : "no job running"));
        if (job != null)
            job.handler.post(job::finish);
    }

    @Override
    public boolean onStartJob(JobParameters p) {
        if (appInFront()) {   // the app links itself and tells finishes
            Log.i(TAG, "finish check: app in front, skipped");
            return false;
        }
        params = p;
        running = this;
        try {
            bound = bindService(new Intent(this, CheckService.class), conn, Context.BIND_AUTO_CREATE);
        } catch (SecurityException e) {
            bound = false;
        }
        if (!bound) {
            Log.w(TAG, "finish check: service not bound");
            return false;
        }
        handler.postDelayed(this::finish, LIMIT_MS);
        return true;
    }

    @Override
    public boolean onStopJob(JobParameters p) {
        unbind();
        return false;
    }

    /// the app's own process is visible: no second link needed
    private boolean appInFront() {
        ActivityManager am = (ActivityManager) getSystemService(Context.ACTIVITY_SERVICE);
        if (am == null || am.getRunningAppProcesses() == null)
            return false;
        for (ActivityManager.RunningAppProcessInfo info : am.getRunningAppProcesses())
            if (info.processName.equals(getPackageName())
                    && info.importance <= ActivityManager.RunningAppProcessInfo.IMPORTANCE_VISIBLE)
                return true;
        return false;
    }

    private void finish() {
        if (params == null)
            return;
        unbind();
        JobParameters p = params;
        params = null;
        if (running == this)
            running = null;
        jobFinished(p, false);
    }

    private void unbind() {
        handler.removeCallbacksAndMessages(null);
        if (bound) {
            bound = false;
            try {
                unbindService(conn);
            } catch (IllegalArgumentException ignored) {
            }
        }
    }
}
