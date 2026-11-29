package io.github.stefanangelovski.plunder;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.util.Log;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * SDL's activity plus what Plunder needs from Android itself:
 * access to shared storage for ROMs, and installing updates.
 * The static methods are called from native code (src/platform/Platform.cpp).
 */
public class PlunderActivity extends SDLActivity {
    private static final String TAG = "Plunder";
    private static final int PICK_FOLDER = 4201;
    private static String pickKey = "";

    /** Result of pickFolder, handled in src/platform/Platform.cpp. Empty path: canceled or not a local folder. */
    private static native void nativeFolderPicked(String key, String path, boolean canceled);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        requestFilesAccess();
    }

    /** ROMs are saved to a shared folder that emulators can read: needs "All files access". */
    private void requestFilesAccess() {
        if (Build.VERSION.SDK_INT < 30 || Environment.isExternalStorageManager()) return;
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                     Uri.parse("package:" + getPackageName())));
        } catch (Exception e) {
            startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
        }
    }

    /**
     * Opens Android's folder picker. `key` comes back with the result
     * (nativeFolderPicked), so the caller knows what the folder is for.
     */
    public static boolean pickFolder(String key) {
        final SDLActivity activity = (SDLActivity) mSingleton;
        if (activity == null) return false;
        pickKey = key;
        activity.runOnUiThread(() -> {
            try {
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                activity.startActivityForResult(intent, PICK_FOLDER);
            } catch (Exception e) {
                Log.e(TAG, "pickFolder failed", e);
                nativeFolderPicked(pickKey, "", false);
            }
        });
        return true;
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == PICK_FOLDER) {
            if (resultCode != RESULT_OK || data == null || data.getData() == null) {
                nativeFolderPicked(pickKey, "", true);
            } else {
                String path = treeUriToPath(data.getData());
                nativeFolderPicked(pickKey, path == null ? "" : path, false);
            }
            return;
        }
        super.onActivityResult(requestCode, resultCode, data);
    }

    /**
     * A folder chosen in the picker as a file path Plunder can write to (it has
     * All files access): "primary:Games/ROMs" -> /storage/emulated/0/Games/ROMs,
     * "9C33-6BBD:ROMs" -> /storage/9C33-6BBD/ROMs. Null for folders that aren't on
     * the device's storage (cloud drives, ...).
     */
    static String treeUriToPath(Uri uri) {
        if (!"com.android.externalstorage.documents".equals(uri.getAuthority())) return null;
        String docId;
        try {
            docId = DocumentsContract.getTreeDocumentId(uri);
        } catch (Exception e) {
            return null;
        }
        int colon = docId.indexOf(':');
        if (colon < 0) return null;
        String volume = docId.substring(0, colon);
        String relative = docId.substring(colon + 1);
        String base = "primary".equalsIgnoreCase(volume)
            ? Environment.getExternalStorageDirectory().getPath()
            : "/storage/" + volume;
        return relative.isEmpty() ? base : base + "/" + relative;
    }

    /** Opens the system install dialog for a downloaded Plunder.apk. */
    public static boolean installApk(String path) {
        Context context = getContext();
        if (context == null) return false;
        try {
            File apk = new File(path);
            PackageInstaller installer = context.getPackageManager().getPackageInstaller();
            PackageInstaller.SessionParams params =
                new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            int sessionId = installer.createSession(params);
            try (PackageInstaller.Session session = installer.openSession(sessionId);
                 InputStream in = new FileInputStream(apk);
                 OutputStream out = session.openWrite("Plunder.apk", 0, apk.length())) {
                byte[] buffer = new byte[1 << 16];
                int n;
                while ((n = in.read(buffer)) > 0) out.write(buffer, 0, n);
                session.fsync(out);
                out.close();
                Intent intent = new Intent(context, InstallReceiver.class);
                int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
                session.commit(PendingIntent.getBroadcast(context, sessionId, intent, flags).getIntentSender());
            }
            return true;
        } catch (Exception e) {
            Log.e(TAG, "installApk failed", e);
            return false;
        }
    }
}
