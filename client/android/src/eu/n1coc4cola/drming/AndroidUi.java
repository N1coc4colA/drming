package eu.n1coc4cola.drming;
import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.os.Build;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.provider.Settings;

/** Bridges Qt UI calls to the Android activity. */
public class AndroidUi {
    /** Associated Android Activity instance. */
    private final Activity mActivity;
    /** Last brightness we got to know about */
    private float lastBrightness = -1.0f;

    /** Creates the Android UI bridge. */
    public AndroidUi(Context context) {
        if (!(context instanceof Activity)) {
            throw new IllegalArgumentException("Context must be an Activity");
        }

        mActivity = (Activity) context;
        mActivity.getWindow().setStatusBarColor(Color.rgb(30, 30, 30));
        attachToWindow(mActivity.getWindow());
    }

    /** Hides system UI and enters immersive full-screen mode. */
    public void enterFullScreen() {
        mActivity.runOnUiThread(() -> {
            Window window = mActivity.getWindow();
            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                WindowInsetsController controller = window.getInsetsController();
                if (controller != null) {
                    controller.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                    controller.hide(
                        WindowInsets.Type.statusBars()
                        | WindowInsets.Type.navigationBars());
                }
            } else {
                View decorView = window.getDecorView();
                decorView.setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
            }
        });
    }

    /** Restores the system UI after immersive mode. */
    public void leaveFullScreen() {
        mActivity.runOnUiThread(() -> {
            Window window = mActivity.getWindow();
            window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                WindowInsetsController controller = window.getInsetsController();
                if (controller != null) {
                    controller.show(
                        WindowInsets.Type.statusBars()
                        | WindowInsets.Type.navigationBars());
                }
            } else {
                window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_VISIBLE);
            }
        });
    }

    public void setBrightness(float brightness) {
        if (brightness > 1.0f) {
            brightness = 1.0f;
        }
        if (brightness < 0.0f) {
            brightness = 0.0f;
        }

        final float clampedBrightness = brightness;
        mActivity.runOnUiThread(() -> {
            Window window = mActivity.getWindow();
            WindowManager.LayoutParams layoutParams = window.getAttributes();
            layoutParams.screenBrightness = clampedBrightness;
            window.setAttributes(layoutParams);
        });
    }

    public float getBrightness() {
        Window window = mActivity.getWindow();
        float brightness = window.getAttributes().screenBrightness;
        if (brightness >= 0.0f) {
            return brightness;
        }

        try {
            int systemBrightness = Settings.System.getInt(
                mActivity.getContentResolver(),
                Settings.System.SCREEN_BRIGHTNESS
            );
            return systemBrightness / 255.0f;
        } catch (Settings.SettingNotFoundException exception) {
            return 0.5f;
        }
    }

    public void attachToWindow(Window window) {
        Window.Callback originalCallback = window.getCallback();

        // Initialize with current brightness
        lastBrightness = window.getAttributes().screenBrightness;

        // Use a custom delegating callback instead of androidx's WindowCallbackWrapper
        // to avoid a dependency on the AppCompat library. Every callback is forwarded
        // to the original callback so default window behavior is preserved; we only
        // intercept onWindowAttributesChanged to detect brightness changes.
        window.setCallback(new DelegatingWindowCallback(originalCallback));
    }

    /**
     * Minimal {@link Window.Callback} implementation that forwards every call to a
     * delegate callback, except for {@link #onWindowAttributesChanged}, where it also
     * checks whether the screen brightness changed and notifies native code.
     *
     * <p>This replaces {@code androidx.appcompat.view.WindowCallbackWrapper} so the
     * class can be used without linking against the AppCompat library.</p>
     */
    private final class DelegatingWindowCallback implements Window.Callback {
        /** The original callback we forward to. */
        private final Window.Callback mDelegate;

        DelegatingWindowCallback(Window.Callback delegate) {
            mDelegate = delegate;
        }

        @Override
        public boolean dispatchKeyEvent(android.view.KeyEvent event) {
            return mDelegate != null && mDelegate.dispatchKeyEvent(event);
        }

        @Override
        public boolean dispatchKeyShortcutEvent(android.view.KeyEvent event) {
            return mDelegate != null && mDelegate.dispatchKeyShortcutEvent(event);
        }

        @Override
        public boolean dispatchTouchEvent(android.view.MotionEvent event) {
            return mDelegate != null && mDelegate.dispatchTouchEvent(event);
        }

        @Override
        public boolean dispatchTrackballEvent(android.view.MotionEvent event) {
            return mDelegate != null && mDelegate.dispatchTrackballEvent(event);
        }

        @Override
        public boolean dispatchGenericMotionEvent(android.view.MotionEvent event) {
            return mDelegate != null && mDelegate.dispatchGenericMotionEvent(event);
        }

        @Override
        public boolean dispatchPopulateAccessibilityEvent(android.view.accessibility.AccessibilityEvent event) {
            return mDelegate != null && mDelegate.dispatchPopulateAccessibilityEvent(event);
        }

        @Override
        public View onCreatePanelView(int featureId) {
            return mDelegate != null ? mDelegate.onCreatePanelView(featureId) : null;
        }

        @Override
        public boolean onCreatePanelMenu(int featureId, android.view.Menu menu) {
            return mDelegate != null && mDelegate.onCreatePanelMenu(featureId, menu);
        }

        @Override
        public boolean onPreparePanel(int featureId, View view, android.view.Menu menu) {
            return mDelegate != null && mDelegate.onPreparePanel(featureId, view, menu);
        }

        @Override
        public boolean onMenuOpened(int featureId, android.view.Menu menu) {
            return mDelegate != null && mDelegate.onMenuOpened(featureId, menu);
        }

        @Override
        public boolean onMenuItemSelected(int featureId, android.view.MenuItem item) {
            return mDelegate != null && mDelegate.onMenuItemSelected(featureId, item);
        }

        @Override
        public void onWindowAttributesChanged(WindowManager.LayoutParams attrs) {
            if (mDelegate != null) {
                mDelegate.onWindowAttributesChanged(attrs);
            }

            // Only trigger native callback if screenBrightness actually changed
            if (attrs.screenBrightness != lastBrightness) {
                lastBrightness = attrs.screenBrightness;
                nativeOnBrightnessChanged(getBrightness());
            }
        }

        @Override
        public void onContentChanged() {
            if (mDelegate != null) {
                mDelegate.onContentChanged();
            }
        }

        @Override
        public void onWindowFocusChanged(boolean hasFocus) {
            if (mDelegate != null) {
                mDelegate.onWindowFocusChanged(hasFocus);
            }
        }

        @Override
        public void onAttachedToWindow() {
            if (mDelegate != null) {
                mDelegate.onAttachedToWindow();
            }
        }

        @Override
        public void onDetachedFromWindow() {
            if (mDelegate != null) {
                mDelegate.onDetachedFromWindow();
            }
        }

        @Override
        public void onPanelClosed(int featureId, android.view.Menu menu) {
            if (mDelegate != null) {
                mDelegate.onPanelClosed(featureId, menu);
            }
        }

        @Override
        public boolean onSearchRequested() {
            return mDelegate != null && mDelegate.onSearchRequested();
        }

        @Override
        public boolean onSearchRequested(android.view.SearchEvent searchEvent) {
            return mDelegate != null && mDelegate.onSearchRequested(searchEvent);
        }

        @Override
        public android.view.ActionMode onWindowStartingActionMode(android.view.ActionMode.Callback callback) {
            return mDelegate != null ? mDelegate.onWindowStartingActionMode(callback) : null;
        }

        @Override
        public android.view.ActionMode onWindowStartingActionMode(android.view.ActionMode.Callback callback, int type) {
            return mDelegate != null ? mDelegate.onWindowStartingActionMode(callback, type) : null;
        }

        @Override
        public void onActionModeStarted(android.view.ActionMode mode) {
            if (mDelegate != null) {
                mDelegate.onActionModeStarted(mode);
            }
        }

        @Override
        public void onActionModeFinished(android.view.ActionMode mode) {
            if (mDelegate != null) {
                mDelegate.onActionModeFinished(mode);
            }
        }
    }

    // Native callbacks (must be registered from C++)
    /** Notifies native code when brightness changes. */
    private static native void nativeOnBrightnessChanged(float brightness);
}
