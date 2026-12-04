package io.github.stefanangelovski.plunder;

import android.app.PendingIntent;
import android.graphics.Color;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.webkit.CookieManager;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.VideoView;

import org.json.JSONObject;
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
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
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

    /** Result of verifyInBrowser: the site's cookies ("PHPSESSID=…; …"), or "" if closed before the check passed. */
    private static native void nativeVerified(String cookies);

    private FrameLayout introView;
    private LinearLayout verifyView;
    private WebView verifyWeb;
    private boolean verifyDone;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (savedInstanceState == null) playIntro();
        requestFilesAccess();
    }

    /**
     * The intro video (res/raw/intro, from src/videos/Intro.mp4) over the app while
     * it starts, like launch.sh does on the handhelds. Skipped with any button or a
     * tap, ends after at most 10 s, and is off when "Disable Intro" is set.
     */
    private void playIntro() {
        if (introDisabled()) return;
        int id = getResources().getIdentifier("intro", "raw", getPackageName());
        if (id == 0) return;
        introView = new FrameLayout(this);
        introView.setBackgroundColor(Color.BLACK);
        VideoView video = new VideoView(this);
        FrameLayout.LayoutParams center = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT, android.view.Gravity.CENTER);
        introView.addView(video, center);
        introView.setOnTouchListener((v, e) -> {
            if (e.getAction() == MotionEvent.ACTION_UP) endIntro();
            return true;
        });
        video.setVideoURI(Uri.parse("android.resource://" + getPackageName() + "/" + id));
        video.setOnCompletionListener(mp -> endIntro());
        video.setOnErrorListener((mp, what, extra) -> { endIntro(); return true; });
        addContentView(introView, new ViewGroup.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        video.start();
        new Handler(Looper.getMainLooper()).postDelayed(this::endIntro, 10000);
    }

    private void endIntro() {
        if (introView == null) return;
        ViewGroup parent = (ViewGroup) introView.getParent();
        if (parent != null) parent.removeView(introView);
        introView = null;
    }

    /** "disable_intro": true in the app's config.json (Settings > Disable Intro). */
    private boolean introDisabled() {
        try {
            File config = new File(getFilesDir(), "config.json");
            if (!config.exists()) return false;
            String text = new String(Files.readAllBytes(config.toPath()), StandardCharsets.UTF_8);
            return new JSONObject(text).optBoolean("disable_intro", false);
        } catch (Exception e) {
            return false;
        }
    }

    // While the intro plays, buttons skip it instead of reaching the app.
    // While the check page is open, keys go to it; Back goes back in it, then closes it.
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (introView != null) {
            if (event.getAction() == KeyEvent.ACTION_UP) endIntro();
            return true;
        }
        if (verifyView != null) {
            int key = event.getKeyCode();
            if (key == KeyEvent.KEYCODE_BACK || key == KeyEvent.KEYCODE_BUTTON_B || key == KeyEvent.KEYCODE_ESCAPE) {
                if (event.getAction() == KeyEvent.ACTION_UP) {
                    if (verifyWeb != null && verifyWeb.canGoBack()) verifyWeb.goBack();
                    else endVerify("");
                }
                return true;
            }
            return verifyView.dispatchKeyEvent(event);
        }
        return super.dispatchKeyEvent(event);
    }

    /**
     * A site's "are you human" check (Vimm's Lair), passed by the user in a web
     * view over the app. Once the page opens past the check (it has the download
     * form), the site's cookies go back to native code (nativeVerified) and the
     * view closes. Plunder itself never solves the check.
     */
    public static boolean verifyInBrowser(String url) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return false;
        activity.runOnUiThread(() -> activity.showVerify(url));
        return true;
    }

    private void showVerify(String url) {
        if (verifyView != null) endVerify("");
        verifyDone = false;
        verifyView = new LinearLayout(this);
        verifyView.setOrientation(LinearLayout.VERTICAL);
        verifyView.setBackgroundColor(Color.BLACK);

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(android.view.Gravity.CENTER_VERTICAL);
        int pad = (int) (8 * getResources().getDisplayMetrics().density);
        bar.setPadding(pad * 2, pad, pad, pad);
        TextView title = new TextView(this);
        title.setText("Pass the check, then Plunder continues on its own");
        title.setTextColor(Color.WHITE);
        bar.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        Button close = new Button(this);
        close.setText("Close");
        close.setOnClickListener(v -> endVerify(""));
        bar.addView(close);
        verifyView.addView(bar);

        verifyWeb = new WebView(this);
        WebSettings settings = verifyWeb.getSettings();
        settings.setJavaScriptEnabled(true);   // the check is a script
        settings.setDomStorageEnabled(true);
        CookieManager.getInstance().setAcceptCookie(true);
        verifyWeb.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView view, String pageUrl) {
                // Past the check: the game page with its download form.
                view.evaluateJavascript("document.getElementById('dl-form') !== null", result -> {
                    if (!"true".equals(result) || verifyView == null) return;
                    String cookies = CookieManager.getInstance().getCookie(pageUrl);
                    endVerify(cookies == null ? "" : cookies);
                });
            }
        });
        verifyView.addView(verifyWeb, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        addContentView(verifyView, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        verifyWeb.requestFocus();
        verifyWeb.loadUrl(url);
    }

    private void endVerify(String cookies) {
        if (verifyView == null) return;
        ViewGroup parent = (ViewGroup) verifyView.getParent();
        if (parent != null) parent.removeView(verifyView);
        if (verifyWeb != null) verifyWeb.destroy();
        verifyView = null;
        verifyWeb = null;
        if (!verifyDone) {
            verifyDone = true;
            nativeVerified(cookies);
        }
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
