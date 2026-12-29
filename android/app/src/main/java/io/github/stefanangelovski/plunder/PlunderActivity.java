package io.github.stefanangelovski.plunder;

import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.UiModeManager;
import android.content.res.Configuration;
import android.view.InputDevice;
import android.graphics.Color;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.webkit.CookieManager;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebChromeClient;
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

    /** The downloads notification was tapped: show the Downloads screen. */
    private static native void nativeOpenDownloads();

    /** The Guide / Home button of a controller was pressed: opens the app's menu. */
    private static native void nativeGuide();
    static final String EXTRA_OPEN_DOWNLOADS = "openDownloads";
    private static boolean askedNotifications = false;

    /** Result of verifyInBrowser: the site's cookies ("PHPSESSID=…; …"), or "" if closed before the check passed. */
    private static native void nativeVerified(String cookies);

    /** Result of passHostCheck: the web view's cookies and exact User-Agent, or "" and "" if closed before the check passed. */
    private static native void nativeHostChecked(String cookies, String userAgent);
    /** Result of passSiteCheck (a whole site behind the check, 1337x): like nativeHostChecked. */
    private static native void nativeSiteChecked(String cookies, String userAgent);

    /** The text box over a field (showTextField) changed: its whole text (src/platform/PlatformTextField.cpp). */
    private static native void nativeTextChanged(String text);

    /** The text box is done: Enter / Search on its keyboard, or Back. */
    private static native void nativeTextDone();

    private FrameLayout introView;
    private LinearLayout verifyView;
    private WebView verifyWeb;
    private ViewGroup trailerView;
    private WebView trailerWeb;
    private android.view.View trailerFull;                 // the player in fullscreen
    private WebChromeClient.CustomViewCallback trailerFullDone;
    private boolean verifyDone;
    /** true = a file host's Cloudflare check (passHostCheck) rather than Vimm's. */
    private boolean verifyHost;
    /** With verifyHost: a whole site's check (passSiteCheck) and the bar's text; else FuckingFast's. */
    private boolean verifySite;
    private String verifyTitle = "";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // SDL's surface keeps the focus; after key or D-pad input Android outlines the
        // focused view, a coloured frame round the whole screen. The app draws its own focus.
        if (mSurface != null) mSurface.setDefaultFocusHighlightEnabled(false);
        // The saved Screen rotation, before the first frame (native code sets it again later).
        if (!isTv()) {
            String r = savedRotation();
            setRequestedOrientation(r.equals("portrait") ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
                    : r.equals("auto") ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_FULL_USER
                    : android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        }
        if (savedInstanceState == null) playIntro();
        requestFilesAccess();
        handleOpenDownloads(getIntent());
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        handleOpenDownloads(intent);
    }

    private void handleOpenDownloads(Intent intent) {
        if (intent == null || !intent.getBooleanExtra(EXTRA_OPEN_DOWNLOADS, false)) return;
        intent.removeExtra(EXTRA_OPEN_DOWNLOADS);
        try {
            nativeOpenDownloads();
        } catch (UnsatisfiedLinkError e) {
            Log.w(TAG, "native library not loaded yet", e);
        }
    }

    /**
     * Downloads changed (native code, any thread): with games downloading, a
     * foreground service keeps the app alive in the background and shows their
     * progress; with none it stops, leaving `text` ("Downloads finished") if any.
     */
    public static boolean downloadsChanged(int active, int percent, String text) {
        Context context = getContext();
        if (context == null) return false;
        try {
            NotificationManager nm = context.getSystemService(NotificationManager.class);
            if (active > 0) {
                askForNotifications();
                if (DownloadService.running) {
                    if (nm != null) nm.notify(DownloadService.ONGOING_ID, DownloadService.progress(context, percent, text));
                } else {
                    Intent intent = new Intent(context, DownloadService.class);
                    intent.putExtra(DownloadService.EXTRA_PERCENT, percent);
                    intent.putExtra(DownloadService.EXTRA_TEXT, text);
                    context.startForegroundService(intent);
                }
            } else {
                context.stopService(new Intent(context, DownloadService.class));
                if (nm != null && text != null && !text.isEmpty())
                    nm.notify(DownloadService.FINISHED_ID, DownloadService.finished(context, text));
            }
            return true;
        } catch (Exception e) {
            Log.e(TAG, "downloadsChanged failed", e);
            return false;
        }
    }

    /** Android 13+: notifications need the user's OK; asked once, the first time a download starts. */
    private static void askForNotifications() {
        if (askedNotifications || Build.VERSION.SDK_INT < 33) return;
        askedNotifications = true;
        Context context = getContext();
        if (!(context instanceof android.app.Activity)) return;
        android.app.Activity activity = (android.app.Activity) context;
        if (activity.checkSelfPermission("android.permission.POST_NOTIFICATIONS") == android.content.pm.PackageManager.PERMISSION_GRANTED) return;
        activity.runOnUiThread(() -> activity.requestPermissions(new String[] {"android.permission.POST_NOTIFICATIONS"}, 4202));
    }

    /**
     * The intro video (res/raw/intro, from src/videos/Intro.mp4) over the app while
     * it starts, like launch.sh does on the handhelds. Skipped with any button or a
     * tap, ends after at most 10 s, and is off when "Disable Intro" is set or the
     * app starts in portrait (the video is landscape).
     */
    private void playIntro() {
        if (introDisabled() || savedRotation().equals("portrait")) return;
        if (getResources().getConfiguration().orientation == Configuration.ORIENTATION_PORTRAIT) return;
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

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        // Turned upright while the intro plays (Screen rotation Auto): the video is landscape, stop it.
        if (newConfig.orientation == Configuration.ORIENTATION_PORTRAIT) endIntro();
    }

    private void endIntro() {
        if (introView == null) return;
        ViewGroup parent = (ViewGroup) introView.getParent();
        if (parent != null) parent.removeView(introView);
        introView = null;
    }

    /** The app's config.json, or an empty object. */
    private JSONObject readConfig() {
        try {
            File config = new File(getFilesDir(), "config.json");
            if (!config.exists()) return new JSONObject();
            String text = new String(Files.readAllBytes(config.toPath()), StandardCharsets.UTF_8);
            return new JSONObject(text);
        } catch (Exception e) {
            return new JSONObject();
        }
    }

    /** "disable_intro": true in the app's config.json (Settings > Disable Intro). */
    private boolean introDisabled() {
        return readConfig().optBoolean("disable_intro", false);
    }

    /**
     * Settings > Screen rotation: "landscape", "auto" or "portrait", read like ui::Prefs::Load:
     * "screen_rotation", else the older "rotation" key when it says "portrait", else landscape.
     */
    private String savedRotation() {
        JSONObject cfg = readConfig();
        String r = cfg.optString("screen_rotation", "");
        if (r.equals("landscape") || r.equals("auto") || r.equals("portrait")) return r;
        return cfg.optString("rotation", "").equals("portrait") ? "portrait" : "landscape";
    }

    // While the intro plays, buttons skip it instead of reaching the app.
    // While the check page is open, keys go to it; Back goes back in it, then closes it.
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (introView != null) {
            if (event.getAction() == KeyEvent.ACTION_UP) endIntro();
            return true;
        }
        if (trailerView != null) {
            int key = event.getKeyCode();
            // Volume keys work as everywhere else.
            if (key == KeyEvent.KEYCODE_VOLUME_UP || key == KeyEvent.KEYCODE_VOLUME_DOWN || key == KeyEvent.KEYCODE_VOLUME_MUTE)
                return super.dispatchKeyEvent(event);
            // A button only counts once it was pressed here: the press that opened the trailer lets
            // go here too (with A/B swapped, that release is "B" and would close it at once).
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                if (event.getRepeatCount() == 0) keysDownHere.add(key);
            } else if (event.getAction() == KeyEvent.ACTION_UP && !keysDownHere.remove(key)) {
                return true;
            }
            if (stageOpen) {   // the download screen: Y mutes, B / Back closes, the rest does nothing
                if (key == KEY_Y && event.getAction() == KeyEvent.ACTION_UP && trailerWeb != null)
                    trailerWeb.evaluateJavascript("toggleMute()", null);
                if ((key == KeyEvent.KEYCODE_BACK || key == KEY_B || key == KeyEvent.KEYCODE_ESCAPE)
                        && event.getAction() == KeyEvent.ACTION_UP) endTrailer();
                return true;
            }
            if (key == KeyEvent.KEYCODE_BACK || key == KEY_B || key == KeyEvent.KEYCODE_ESCAPE) {
                if (event.getAction() == KeyEvent.ACTION_UP) {
                    if (trailerFull != null && trailerFullDone != null) trailerFullDone.onCustomViewHidden();
                    else endTrailer();
                }
                return true;
            }
            // A / Start / Enter: play or pause (a controller can't tap the player's play button).
            if (key == KEY_A || key == KeyEvent.KEYCODE_BUTTON_START || key == KeyEvent.KEYCODE_DPAD_CENTER
                    || key == KeyEvent.KEYCODE_ENTER || key == KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE || key == KeyEvent.KEYCODE_SPACE) {
                if (event.getAction() == KeyEvent.ACTION_UP && trailerWeb != null)
                    trailerWeb.evaluateJavascript("window.togglePlay&&togglePlay()", null);
                return true;
            }
            return trailerView.dispatchKeyEvent(event);
        }
        if (verifyView != null) {
            int key = event.getKeyCode();
            if (key == KeyEvent.KEYCODE_BACK || key == KEY_B || key == KeyEvent.KEYCODE_ESCAPE) {
                if (event.getAction() == KeyEvent.ACTION_UP) {
                    if (verifyWeb != null && verifyWeb.canGoBack()) verifyWeb.goBack();
                    else endVerify("");
                }
                return true;
            }
            return verifyView.dispatchKeyEvent(event);
        }
        if (textField != null && fromController(event)) {
            // The text box has focus, so Android would give it the D-pad and buttons: a controller's
            // keys go to SDL as they do without it (the box keeps the touch keyboard's keys).
            if (event.getKeyCode() != KeyEvent.KEYCODE_BUTTON_MODE)
                return SDLActivity.handleKeyEvent(null, event.getKeyCode(), event, null);
        }
        if (event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_MODE) {
            // Logged so `adb logcat -s Plunder` shows whether the button reaches the app at all.
            Log.d(TAG, "KEYCODE_BUTTON_MODE action=" + event.getAction() + " repeat=" + event.getRepeatCount()
                    + " device=" + event.getDeviceId());
            // SDL may not report it as a Guide button, so the press goes to native code (Platform::TakeGuideRequest)
            // and SDL never sees it: no double press if SDL would have delivered it.
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
                try { nativeGuide(); } catch (UnsatisfiedLinkError e) { Log.w(TAG, "native library not loaded yet", e); }
            }
            return true;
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
        activity.runOnUiThread(() -> activity.showVerify(url, false));
        return true;
    }

    /**
     * A file host's Cloudflare check (FuckingFast), passed by the user in a web view over
     * the app. Passed once the page has a title that isn't "Just a moment"; then the web
     * view's cookies and exact User-Agent go to native code (nativeHostChecked) and the
     * view closes. Closed before that: nativeHostChecked("", "").
     */
    public static boolean passHostCheck(String url) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return false;
        activity.runOnUiThread(() -> activity.showVerify(url, true));
        return true;
    }

    /**
     * A site whose every page is behind a Cloudflare check (1337x): the same web view as
     * passHostCheck, with the given bar text; the result goes to nativeSiteChecked.
     */
    public static boolean passSiteCheck(String url, String barTitle) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return false;
        activity.runOnUiThread(() -> activity.showVerify(url, true, true, barTitle));
        return true;
    }

    private void showVerify(String url, boolean host) {
        showVerify(url, host, false, "");
    }

    private void showVerify(String url, boolean host, boolean site, String barTitle) {
        if (verifyView != null) endVerify("");   // reports the old check closed, in its own mode
        verifyHost = host;
        verifySite = site;
        verifyTitle = barTitle == null ? "" : barTitle;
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
        title.setText(verifySite ? verifyTitle
                : verifyHost ? "Checking FuckingFast \u2014 this usually passes by itself"
                : "Pass the check, then Plunder continues on its own");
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
                if (verifyHost) {
                    // Past the check: the page has a title that isn't Cloudflare's.
                    view.evaluateJavascript("document.title.length > 0 && document.title.indexOf('Just a moment') < 0", result -> {
                        if (!"true".equals(result) || verifyView == null) return;
                        String cookies = CookieManager.getInstance().getCookie(pageUrl);
                        endVerify(cookies == null ? "" : cookies, view.getSettings().getUserAgentString());
                    });
                    return;
                }
                // Past the check: the game page with its download form.
                view.evaluateJavascript("document.getElementById('dl-form') !== null", result -> {
                    if (!"true".equals(result) || verifyView == null) return;
                    String cookies = CookieManager.getInstance().getCookie(pageUrl);
                    endVerify(cookies == null ? "" : cookies);
                });
            }
        });
        if (verifyHost) {
            // Ad pop-ups ("first click opens ads") are refused.
            settings.setSupportMultipleWindows(true);
            verifyWeb.setWebChromeClient(new WebChromeClient() {
                @Override
                public boolean onCreateWindow(WebView v, boolean dialog, boolean user, android.os.Message msg) {
                    return false;
                }
            });
        }
        verifyView.addView(verifyWeb, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        addContentView(verifyView, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        verifyWeb.requestFocus();
        verifyWeb.loadUrl(url);
    }

    /** The device is an Android TV (UI_MODE_TYPE_TELEVISION). Called from native code (Platform::IsTv). */
    public static boolean isTv() {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return false;
        UiModeManager ui = (UiModeManager) activity.getSystemService(Context.UI_MODE_SERVICE);
        return ui != null && ui.getCurrentModeType() == Configuration.UI_MODE_TYPE_TELEVISION;
    }

    /**
     * The orientation to allow, from native code (Platform::SetRotation): 0 = follow the device
     * (any, as the user's rotation lock allows), 1 = landscape, 2 = portrait.
     */
    public static void setOrientation(final int mode) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return;
        final int requested = mode == 1 ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                : mode == 2 ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
                : android.content.pm.ActivityInfo.SCREEN_ORIENTATION_FULL_USER;
        activity.runOnUiThread(() -> activity.setRequestedOrientation(requested));
    }

    /**
     * The Guide menu opens with a swipe from the left edge; gesture navigation would swallow it
     * (back gesture). Exclude a strip along the left edge: 16 layout units wide (the menu's edge
     * zone, ui::InEdgeZone), centred vertically and at most 200 dp tall (the system's limit).
     * Called from native code whenever the layout's scale changes.
     */
    public static void setEdgeExclusion(final float pxPerUnit) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null || Build.VERSION.SDK_INT < 29) return;
        activity.runOnUiThread(() -> activity.applyEdgeExclusion(pxPerUnit));
    }

    private float edgeUnitPx = 0;

    private void applyEdgeExclusion(float pxPerUnit) {
        if (pxPerUnit > 0) edgeUnitPx = pxPerUnit;
        final android.view.View root = getWindow().getDecorView();
        if (Build.VERSION.SDK_INT < 29 || edgeUnitPx <= 0) return;
        if (!edgeLayoutHooked) {   // keep the strip right when the window changes size (rotation)
            edgeLayoutHooked = true;
            root.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> applyEdgeExclusion(0));
        }
        final int width = Math.round(16 * edgeUnitPx);
        final int height = Math.min(root.getHeight(), Math.round(200 * getResources().getDisplayMetrics().density));
        final int top = Math.max(0, (root.getHeight() - height) / 2);
        root.setSystemGestureExclusionRects(java.util.Collections.singletonList(new android.graphics.Rect(0, top, width, top + height)));
    }

    private boolean edgeLayoutHooked;

    /** The device has its own gamepad: a gamepad input device that isn't external (API 29+; else false). */
    public static boolean hasBuiltInGamepad() {
        if (Build.VERSION.SDK_INT < 29) return false;
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            if ((d.getSources() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD && !d.isExternal()) return true;
        }
        return false;
    }

    // ---- A trailer inside a game card (the grid's Wide covers) ----------------------------------
    // ---- The text box ---------------------------------------------------------------------------
    // A real EditText over the field Plunder draws, while it is typed into (search): letters show
    // as typed, long-press selects, copy and paste, the keyboard's suggestions. See
    // src/app/screenListing/OnscreenKeyboard.cpp (drawNativeField). See-through: Plunder's field
    // (its frame and icon) shows around the text.
    private android.widget.EditText textField;
    private boolean textFieldSetting;   // setText from native code: not an edit to send back
    private android.graphics.Typeface textFont;

    private static boolean fromController(KeyEvent event) {
        int source = event.getSource();
        return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
            || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
            || KeyEvent.isGamepadButton(event.getKeyCode());
    }

    public static void showTextField(int x, int y, int w, int h, String text, boolean setText, int textPx, int color, int accent,
                                     String hint, int hintColor) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return;
        activity.runOnUiThread(() -> activity.openTextField(x, y, w, h, text, setText, textPx, color, accent, hint, hintColor));
    }

    public static void focusTextField() {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return;
        activity.runOnUiThread(() -> { if (activity.textField != null) activity.showKeyboardFor(activity.textField); });
    }

    public static void hideTextField() {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return;
        activity.runOnUiThread(activity::closeTextField);
    }

    private void showKeyboardFor(android.view.View v) {
        v.requestFocus();
        android.view.inputmethod.InputMethodManager imm =
            (android.view.inputmethod.InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) v.post(() -> imm.showSoftInput(v, android.view.inputmethod.InputMethodManager.SHOW_IMPLICIT));
    }

    private void openTextField(int x, int y, int w, int h, String text, boolean setText, int textPx, int color, int accent,
                               String hint, int hintColor) {
        if (w <= 0 || h <= 0) return;
        boolean opening = textField == null;
        if (opening) {
            android.widget.EditText field = new android.widget.EditText(this) {
                @Override
                public boolean onKeyPreIme(int keyCode, KeyEvent event) {
                    // Back while typing: done (the keyboard hides with the box).
                    if (keyCode == KeyEvent.KEYCODE_BACK && event.getAction() == KeyEvent.ACTION_UP) {
                        try { nativeTextDone(); } catch (UnsatisfiedLinkError e) { Log.w(TAG, "native library not loaded yet", e); }
                        return true;
                    }
                    return super.onKeyPreIme(keyCode, event);
                }
            };
            field.setBackground(null);
            field.setPadding(0, 0, 0, 0);
            field.setSingleLine(true);
            field.setGravity(android.view.Gravity.CENTER_VERTICAL | android.view.Gravity.START);
            field.setInputType(android.text.InputType.TYPE_CLASS_TEXT);
            // No full-screen typing panel in landscape: the box stays in Plunder's field.
            field.setImeOptions(android.view.inputmethod.EditorInfo.IME_ACTION_SEARCH
                    | android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI
                    | android.view.inputmethod.EditorInfo.IME_FLAG_NO_FULLSCREEN);
            try {
                if (textFont == null) textFont = android.graphics.Typeface.createFromAsset(getAssets(), "res/PlusJakartaSans-Medium.ttf");
                field.setTypeface(textFont);
            } catch (RuntimeException e) {
                Log.w(TAG, "text box font", e);
            }
            field.setOnEditorActionListener((v, actionId, event) -> {
                try { nativeTextDone(); } catch (UnsatisfiedLinkError e) { Log.w(TAG, "native library not loaded yet", e); }
                return true;
            });
            field.addTextChangedListener(new android.text.TextWatcher() {
                @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
                @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
                @Override
                public void afterTextChanged(android.text.Editable s) {
                    if (textFieldSetting) return;
                    try { nativeTextChanged(s.toString()); } catch (UnsatisfiedLinkError e) { Log.w(TAG, "native library not loaded yet", e); }
                }
            });
            textField = field;
        }
        textField.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, textPx);
        textField.setTextColor(color);
        textField.setHint(hint);                 // Plunder's own hint isn't drawn under the box
        textField.setHintTextColor(hintColor);
        textField.setHighlightColor((accent & 0x00FFFFFF) | 0x66000000);   // the selection: the accent, see-through
        if (Build.VERSION.SDK_INT >= 29) {
            android.graphics.drawable.GradientDrawable caret = new android.graphics.drawable.GradientDrawable();
            caret.setColor(accent);
            caret.setSize(Math.max(2, textPx / 12), textPx);
            textField.setTextCursorDrawable(caret);
            textField.setTextSelectHandle(tinted(textField.getTextSelectHandle(), accent));
            textField.setTextSelectHandleLeft(tinted(textField.getTextSelectHandleLeft(), accent));
            textField.setTextSelectHandleRight(tinted(textField.getTextSelectHandleRight(), accent));
        }
        if (setText && !text.equals(textField.getText().toString())) {
            textFieldSetting = true;
            textField.setText(text);
            textField.setSelection(textField.getText().length());
            textFieldSetting = false;
        }
        FrameLayout.LayoutParams at = new FrameLayout.LayoutParams(w, h, android.view.Gravity.TOP | android.view.Gravity.START);
        at.leftMargin = x;
        at.topMargin = y;
        if (opening) {
            addContentView(textField, at);
            textField.setSelection(textField.getText().length());
            showKeyboardFor(textField);
        } else {
            textField.setLayoutParams(at);
        }
    }

    private static android.graphics.drawable.Drawable tinted(android.graphics.drawable.Drawable d, int color) {
        if (d == null) return null;
        d = d.mutate();
        d.setTint(color);
        return d;
    }

    private void closeTextField() {
        if (textField == null) return;
        android.view.inputmethod.InputMethodManager imm =
            (android.view.inputmethod.InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) imm.hideSoftInputFromWindow(textField.getWindowToken(), 0);
        ViewGroup parent = (ViewGroup) textField.getParent();
        if (parent != null) parent.removeView(textField);
        textField = null;
        if (mSurface != null) mSurface.requestFocus();   // SDL gets the keys again
    }

    // A muted, looping player in a rounded box over the SDL surface at a pixel rect. It never takes
    // focus and passes every touch through to SDL, so the controller and the grid keep working.
    // The box stays invisible until the video plays, so the card's art shows until then.
    private FrameLayout inlineBox;
    private WebView inlineWeb;
    private int inlineSerial;

    public static void showInlineTrailer(int x, int y, int w, int h, int radius, String url, String youtubeId) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return;
        activity.runOnUiThread(() -> activity.openInlineTrailer(x, y, w, h, radius, url, youtubeId));
    }

    public static void hideInlineTrailer() {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return;
        activity.runOnUiThread(activity::closeInlineTrailer);
    }

    private void openInlineTrailer(int x, int y, int w, int h, int radius, String url, String youtubeId) {
        closeInlineTrailer();
        if (w <= 0 || h <= 0) return;
        final int serial = ++inlineSerial;
        FrameLayout box = new FrameLayout(this) {
            @Override
            public boolean dispatchTouchEvent(MotionEvent ev) { return false; }   // SDL gets every touch
        };
        box.setBackgroundColor(Color.BLACK);
        box.setFocusable(false);
        box.setFocusableInTouchMode(false);
        box.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
        box.setImportantForAccessibility(android.view.View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
        box.setAlpha(0f);
        final float r = radius;
        box.setOutlineProvider(new android.view.ViewOutlineProvider() {
            @Override
            public void getOutline(android.view.View v, android.graphics.Outline o) { o.setRoundRect(0, 0, v.getWidth(), v.getHeight(), r); }
        });
        box.setClipToOutline(true);
        WebView web = new WebView(this);
        web.setBackgroundColor(Color.BLACK);
        web.setFocusable(false);
        web.setFocusableInTouchMode(false);
        web.setClickable(false);
        web.setLongClickable(false);
        web.setHapticFeedbackEnabled(false);
        WebSettings settings = web.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        settings.setMediaPlaybackRequiresUserGesture(false);
        web.setWebViewClient(new WebViewClient());
        web.setWebChromeClient(new WebChromeClient());
        web.addJavascriptInterface(new Object() {
            @android.webkit.JavascriptInterface
            public void playing() {   // the video runs: fade the box in over the art
                runOnUiThread(() -> { if (serial == inlineSerial && inlineBox != null) inlineBox.animate().alpha(1f).setDuration(250).start(); });
            }
        }, "plunderInline");
        box.addView(web, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        FrameLayout.LayoutParams at = new FrameLayout.LayoutParams(w, h, android.view.Gravity.TOP | android.view.Gravity.START);
        at.leftMargin = x;
        at.topMargin = y;
        addContentView(box, at);
        inlineBox = box;
        inlineWeb = web;

        String style = "<style>html,body{margin:0;width:100%;height:100%;overflow:hidden;background:#000}"
                     + "iframe,video{position:fixed;left:0;top:0;width:100vw;height:100vh;border:0;display:block;"
                     + "object-fit:cover;background:#000;pointer-events:none}"
                     // A YouTube frame letterboxes inside itself: on a card of any shape it covers the card.
                     + "iframe{left:50%;top:50%;width:max(100vw,177.78vh);height:max(100vh,56.25vw);transform:translate(-50%,-50%)}</style>";
        String body;
        if (youtubeId != null && !youtubeId.isEmpty()) {
            String id = android.net.Uri.encode(youtubeId);
            body = "<iframe id=\"yt\" src=\"https://www.youtube.com/embed/" + id
                 + "?autoplay=1&mute=1&loop=1&playlist=" + id + "&controls=0&disablekb=1&fs=0&modestbranding=1&playsinline=1&rel=0&enablejsapi=1\""
                 + " allow=\"autoplay; encrypted-media\"></iframe>"
                 + "<script>window.onYouTubeIframeAPIReady=function(){var p=new YT.Player('yt',{events:{"
                 + "onReady:function(e){e.target.mute();e.target.playVideo();},"
                 + "onStateChange:function(e){if(e.data!==1)return;if(!window.half){window.half=1;"
                 + "if(e.target.getDuration()>0){e.target.seekTo(e.target.getDuration()/2,true);return;}}plunderInline.playing();}}});};</script>"
                 + "<script src=\"https://www.youtube.com/iframe_api\"></script>";
        } else if (url.contains(".m3u8")) {
            String js = org.json.JSONObject.quote(url);
            body = "<video id=\"v\" muted loop autoplay playsinline></video>"
                 + "<script src=\"https://cdn.jsdelivr.net/npm/hls.js@1/dist/hls.min.js\"></script>"
                 + "<script>var v=document.getElementById('v'),u=" + js + ";v.muted=true;"
                 + "v.addEventListener('loadedmetadata',function(){if(!v.half&&isFinite(v.duration)&&v.duration>0){v.half=1;v.currentTime=v.duration/2;}});"
                 + "v.addEventListener('playing',function(){plunderInline.playing();});"
                 + "if(window.Hls&&Hls.isSupported()){var h=new Hls({capLevelToPlayerSize:true});h.loadSource(u);h.attachMedia(v);"
                 + "h.on(Hls.Events.MANIFEST_PARSED,function(){v.play();});}else{v.src=u;}</script>";
        } else {
            body = "<video id=\"v\" src=\"" + android.text.TextUtils.htmlEncode(url) + "\" muted loop autoplay playsinline></video>"
                 + "<script>var v=document.getElementById('v');v.muted=true;"
                 + "v.addEventListener('loadedmetadata',function(){if(!v.half&&isFinite(v.duration)&&v.duration>0){v.half=1;v.currentTime=v.duration/2;}});"
                 + "v.addEventListener('playing',function(){plunderInline.playing();});</script>";
        }
        web.loadDataWithBaseURL("https://stefanangelovski.github.io/Plunder/",
                "<!DOCTYPE html><html><head><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                + style + "</head><body>" + body + "</body></html>", "text/html", "utf-8", null);
    }

    private void closeInlineTrailer() {
        inlineSerial++;
        if (inlineBox == null) return;
        ViewGroup parent = (ViewGroup) inlineBox.getParent();
        if (parent != null) parent.removeView(inlineBox);
        if (inlineWeb != null) {
            inlineWeb.loadUrl("about:blank");   // stops the media at once
            inlineWeb.onPause();
            inlineWeb.destroy();
        }
        inlineBox = null;
        inlineWeb = null;
    }

    /**
     * A game's trailer over the app: YouTube's embed player (in a page with a real
     * https address, which YouTube needs) or a video file in an HTML video element.
     * Back or Close returns to Plunder.
     */
    public static boolean playTrailer(String url, String youtubeId) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return false;
        activity.runOnUiThread(() -> activity.showTrailer(url, youtubeId));
        return true;
    }

    private void showTrailer(String url, String youtubeId) {
        closeInlineTrailer();
        endTrailer();
        // The whole screen: the player fills it, a small Close button floats on top.
        android.widget.FrameLayout frame = new android.widget.FrameLayout(this);
        frame.setBackgroundColor(Color.BLACK);
        trailerView = frame;
        trailerWeb = new WebView(this);
        trailerWeb.setBackgroundColor(Color.BLACK);
        WebSettings settings = trailerWeb.getSettings();
        settings.setJavaScriptEnabled(true);   // the YouTube player is a script
        settings.setDomStorageEnabled(true);
        settings.setMediaPlaybackRequiresUserGesture(false);
        trailerWeb.setWebViewClient(new WebViewClient());
        trailerWeb.setWebChromeClient(new WebChromeClient() {
            @Override
            public void onShowCustomView(android.view.View view, CustomViewCallback callback) {
                if (trailerFull != null) { callback.onCustomViewHidden(); return; }
                trailerFull = view;
                trailerFullDone = callback;
                view.setBackgroundColor(Color.BLACK);
                addContentView(view, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            }

            @Override
            public void onHideCustomView() {
                if (trailerFull == null) return;
                ViewGroup parent = (ViewGroup) trailerFull.getParent();
                if (parent != null) parent.removeView(trailerFull);
                trailerFull = null;
                trailerFullDone = null;
            }
        });
        frame.addView(trailerWeb, new android.widget.FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        // Close: a dark rounded button like Plunder's own, readable over any video.
        float dp = getResources().getDisplayMetrics().density;
        TextView close = new TextView(this);
        close.setText("\u2715  Close");
        close.setTextColor(Color.WHITE);
        close.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 16);
        close.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        close.setPadding((int) (18 * dp), (int) (10 * dp), (int) (18 * dp), (int) (10 * dp));
        android.graphics.drawable.GradientDrawable pill = new android.graphics.drawable.GradientDrawable();
        pill.setColor(0xB3101C20);
        pill.setCornerRadius(24 * dp);
        pill.setStroke((int) Math.max(1, dp), 0x66FFFFFF);
        close.setBackground(pill);
        close.setOnClickListener(v -> endTrailer());
        int margin = (int) (16 * dp);
        android.widget.FrameLayout.LayoutParams closeAt = new android.widget.FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP | android.view.Gravity.END);
        closeAt.setMargins(margin, margin, margin, margin);
        frame.addView(close, closeAt);
        addContentView(trailerView, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        trailerWeb.requestFocus();

        // The player covers the page's whole viewport whatever the page's own layout does.
        String style = "<style>html,body{margin:0;width:100%;height:100%;overflow:hidden;background:#000}"
                     + "iframe,video{position:fixed;left:0;top:0;width:100vw;height:100vh;border:0;display:block;"
                     + "object-fit:contain;background:#000}</style>";
        String body;
        if (youtubeId != null && !youtubeId.isEmpty()) {
            // The IFrame API: it starts the video, and lets a controller play / pause it.
            body = "<iframe id=\"yt\" src=\"https://www.youtube.com/embed/" + android.net.Uri.encode(youtubeId)
                 + "?autoplay=1&playsinline=1&rel=0&enablejsapi=1\" allow=\"autoplay; encrypted-media; fullscreen\" allowfullscreen></iframe>"
                 + "<script>var p=null;window.onYouTubeIframeAPIReady=function(){p=new YT.Player('yt',{events:{"
                 + "onReady:function(e){e.target.playVideo();}}});};"
                 + "window.togglePlay=function(){if(!p||!p.getPlayerState)return;"
                 + "if(p.getPlayerState()===1)p.pauseVideo();else p.playVideo();};</script>"
                 + "<script src=\"https://www.youtube.com/iframe_api\"></script>";
        } else if (url.contains(".m3u8")) {
            // HLS (Steam trailers): hls.js where the WebView has Media Source, else native playback.
            String js = org.json.JSONObject.quote(url);
            body = "<video id=\"v\" controls controlslist=\"nofullscreen\" autoplay playsinline></video>"
                 + "<script src=\"https://cdn.jsdelivr.net/npm/hls.js@1/dist/hls.min.js\"></script>"
                 + "<script>var v=document.getElementById('v'),u=" + js + ";"
                 // Start at the best quality (Steam offers up to 1080p); drop only if the connection can't keep up.
                 + "if(window.Hls&&Hls.isSupported()){var h=new Hls({abrEwmaDefaultEstimate:12e6,abrEwmaDefaultEstimateMax:12e6,"
                 + "capLevelToPlayerSize:false});h.loadSource(u);h.attachMedia(v);"
                 + "h.on(Hls.Events.MANIFEST_PARSED,function(){var top=h.levels.length-1;h.startLevel=top;h.nextLevel=top;v.play();});}"
                 + "else{v.src=u;}</script>";
        } else {
            body = "<video src=\"" + android.text.TextUtils.htmlEncode(url) + "\" controls controlslist=\"nofullscreen\" autoplay playsinline></video>";
        }
        if (!body.contains("togglePlay"))
            body += "<script>window.togglePlay=function(){var v=document.querySelector('video');"
                  + "if(v){if(v.paused)v.play();else v.pause();}};</script>";
        trailerWeb.loadDataWithBaseURL("https://stefanangelovski.github.io/Plunder/",
                "<!DOCTYPE html><html><head><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                + style + "</head><body>" + body + "</body></html>", "text/html", "utf-8", null);
    }

    /**
     * The download screen: the game's trailer (or its art) full screen behind a frosted
     * card with the download's progress (res/download-stage.html). config: JSON with
     * title, logo, youtubeId, video, art, accent, accentInk, touch. Native code sends
     * progress with updateDownloadStage and asks downloadStageOpen whether it's still up.
     */
    private static volatile boolean stageOpen = false;
    // Android names face buttons by their label (ControllerButtons.h): A is the button marked A,
    // whichever side it sits on (right on a Retroid in its own mode, bottom on an Xbox pad).
    private static final int KEY_A = KeyEvent.KEYCODE_BUTTON_A;
    private static final int KEY_B = KeyEvent.KEYCODE_BUTTON_B;
    private static final int KEY_Y = KeyEvent.KEYCODE_BUTTON_Y;
    private final java.util.Set<Integer> keysDownHere = new java.util.HashSet<>();   // pressed while a trailer was up

    public static boolean showDownloadStage(String config) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return false;
        stageOpen = true;
        activity.runOnUiThread(() -> activity.openStage(config));
        return true;
    }

    public static void updateDownloadStage(String state, float progress, String line) {
        final PlunderActivity activity = (PlunderActivity) mSingleton;
        if (activity == null) return;
        final String js = "update(" + org.json.JSONObject.quote(state) + "," + progress + "," + org.json.JSONObject.quote(line) + ")";
        activity.runOnUiThread(() -> {
            if (stageOpen && activity.trailerWeb != null) activity.trailerWeb.evaluateJavascript(js, null);
        });
    }

    public static boolean downloadStageOpen() { return stageOpen; }

    private void openStage(String config) {
        closeInlineTrailer();
        endTrailer();
        stageOpen = true;
        String page;
        try (java.io.InputStream in = getAssets().open("res/download-stage.html")) {
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[16384];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            page = out.toString("UTF-8").replace("__CONFIG__", config);
        } catch (java.io.IOException e) {
            stageOpen = false;
            return;
        }
        android.widget.FrameLayout frame = new android.widget.FrameLayout(this);
        frame.setBackgroundColor(Color.BLACK);
        trailerView = frame;
        trailerWeb = new WebView(this);
        trailerWeb.setBackgroundColor(Color.BLACK);
        WebSettings settings = trailerWeb.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        settings.setMediaPlaybackRequiresUserGesture(false);
        trailerWeb.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, android.webkit.WebResourceRequest request) {
                if ("plunder:close".equals(request.getUrl().toString())) { endTrailer(); return true; }
                return false;
            }

            // "local/<file>": the app's fonts, from res/.
            @Override
            public android.webkit.WebResourceResponse shouldInterceptRequest(WebView view, android.webkit.WebResourceRequest request) {
                String path = request.getUrl().getPath();
                if (path == null || !path.startsWith("/Plunder/local/")) return null;
                String name = path.substring("/Plunder/local/".length());
                if (name.contains("/") || name.contains("..")) return null;
                try {
                    String mime = name.endsWith(".otf") ? "font/otf" : "font/ttf";
                    android.webkit.WebResourceResponse r = new android.webkit.WebResourceResponse(mime, null, getAssets().open("res/" + name));
                    java.util.Map<String, String> headers = new java.util.HashMap<>();
                    headers.put("Access-Control-Allow-Origin", "*");
                    r.setResponseHeaders(headers);
                    return r;
                } catch (java.io.IOException e) {
                    return null;
                }
            }
        });
        trailerWeb.setWebChromeClient(new WebChromeClient());
        frame.addView(trailerWeb, new android.widget.FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        addContentView(trailerView, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        trailerWeb.requestFocus();
        trailerWeb.loadDataWithBaseURL("https://stefanangelovski.github.io/Plunder/", page, "text/html", "utf-8", null);
    }

    // Leaving the app (Home, another app, screen off): the trailer stops playing.
    @Override
    protected void onPause() {
        closeInlineTrailer();   // a card's trailer never plays in the background
        if (trailerWeb != null) {
            trailerWeb.evaluateJavascript("document.querySelectorAll('video').forEach(function(v){v.pause();});", null);
            trailerWeb.onPause();
        }
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (trailerWeb != null) trailerWeb.onResume();   // stays paused: the player's play button resumes it
    }

    private void endTrailer() {
        stageOpen = false;
        keysDownHere.clear();
        if (trailerFull != null) {
            ViewGroup p = (ViewGroup) trailerFull.getParent();
            if (p != null) p.removeView(trailerFull);
            trailerFull = null;
            trailerFullDone = null;
        }
        if (trailerView == null) return;
        ViewGroup parent = (ViewGroup) trailerView.getParent();
        if (parent != null) parent.removeView(trailerView);
        if (trailerWeb != null) trailerWeb.destroy();
        trailerView = null;
        trailerWeb = null;
    }

    private void endVerify(String cookies) {
        endVerify(cookies, "");
    }

    private void endVerify(String cookies, String userAgent) {
        if (verifyView == null) return;
        ViewGroup parent = (ViewGroup) verifyView.getParent();
        if (parent != null) parent.removeView(verifyView);
        if (verifyWeb != null) verifyWeb.destroy();
        verifyView = null;
        verifyWeb = null;
        if (!verifyDone) {
            verifyDone = true;
            if (verifySite) nativeSiteChecked(cookies, userAgent);
            else if (verifyHost) nativeHostChecked(cookies, userAgent);
            else nativeVerified(cookies);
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
