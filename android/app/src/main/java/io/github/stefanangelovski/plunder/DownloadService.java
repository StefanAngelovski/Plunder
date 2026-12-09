package io.github.stefanangelovski.plunder;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;

/**
 * Keeps Plunder running while games download with the app in the background:
 * a foreground service showing the downloads' progress. The downloading itself
 * happens in native code (src/downloads); PlunderActivity.downloadsChanged
 * starts, updates and stops this service.
 */
public class DownloadService extends Service {
    static final String CHANNEL = "downloads";
    static final int ONGOING_ID = 7101;
    static final int FINISHED_ID = 7102;
    static final String EXTRA_PERCENT = "percent";
    static final String EXTRA_TEXT = "text";
    static volatile boolean running = false;

    static void createChannel(Context context) {
        NotificationManager nm = context.getSystemService(NotificationManager.class);
        if (nm == null || nm.getNotificationChannel(CHANNEL) != null) return;
        NotificationChannel channel = new NotificationChannel(CHANNEL, "Downloads", NotificationManager.IMPORTANCE_LOW);
        channel.setDescription("Games downloading in the background");
        nm.createNotificationChannel(channel);
    }

    /** Tapping a downloads notification opens Plunder on the Downloads screen. */
    static PendingIntent openDownloads(Context context) {
        Intent intent = new Intent(context, PlunderActivity.class);
        intent.putExtra(PlunderActivity.EXTRA_OPEN_DOWNLOADS, true);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        return PendingIntent.getActivity(context, 0, intent, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
    }

    static Notification progress(Context context, int percent, String text) {
        createChannel(context);
        Notification.Builder b = new Notification.Builder(context, CHANNEL)
            .setSmallIcon(android.R.drawable.stat_sys_download)
            .setContentTitle("Plunder — downloading")
            .setContentText(text)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setContentIntent(openDownloads(context));
        if (percent >= 0) b.setProgress(100, percent, false);
        else b.setProgress(0, 0, true);
        return b.build();
    }

    static Notification finished(Context context, String text) {
        createChannel(context);
        return new Notification.Builder(context, CHANNEL)
            .setSmallIcon(android.R.drawable.stat_sys_download_done)
            .setContentTitle("Plunder")
            .setContentText(text)
            .setAutoCancel(true)
            .setContentIntent(openDownloads(context))
            .build();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        int percent = intent == null ? -1 : intent.getIntExtra(EXTRA_PERCENT, -1);
        String text = intent == null ? "" : intent.getStringExtra(EXTRA_TEXT);
        Notification n = progress(this, percent, text == null ? "" : text);
        if (Build.VERSION.SDK_INT >= 29) startForeground(ONGOING_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        else startForeground(ONGOING_ID, n);
        running = true;
        return START_NOT_STICKY;   // without the app's process there's nothing to keep downloading
    }

    @Override
    public void onDestroy() {
        running = false;
        stopForeground(true);
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) { return null; }
}
