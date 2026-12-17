package org.oracles;

import android.app.Presentation;
import android.content.Context;
import android.content.Intent;
import android.graphics.Insets;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.view.WindowInsets;
import android.view.Display;
import android.view.KeyEvent;
import android.view.WindowManager;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.ViewGroup;
import android.view.InputDevice;
import android.widget.FrameLayout;
import org.libsdl.app.SDLSurface;
import org.libsdl.app.SDLActivity;

public class OraclesActivity extends SDLActivity implements DisplayManager.DisplayListener {
    private DisplayManager displays;
    private Presentation presentation;
    private CompanionScreen localCompanion;
    private FrameLayout external;
    private boolean swapScreens;
    private int selectedTab;
    private boolean companionEnabled;

    // SDL's Android picker omits the suggested export filename from its document intent.
    @Override
    public void startActivityForResult(Intent intent, int requestCode) {
        if (Intent.ACTION_CREATE_DOCUMENT.equals(intent.getAction())) {
            String name = nativeGetHint("ORACLES_EXPORT_NAME");
            if (name != null) intent.putExtra(Intent.EXTRA_TITLE, name);
        }
        super.startActivityForResult(intent, requestCode);
    }

    public void setCompanionDisplays(boolean enabled, boolean swapped) {
        runOnUiThread(() -> {
            if (companionEnabled == enabled && swapScreens == swapped) return;
            companionEnabled = enabled;
            swapScreens = swapped;
            updateCompanion();
        });
    }

    private static native void setPictureInsets(int left, int top, int right, int bottom);
    private static native void controllerBack(boolean down);

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        // Some handhelds expose the Linux KEY_BACK key on the gamepad itself.
        // SDL's controller path folds Android Back into View/Select.
        if (!mBrokenLibraries && event.getKeyCode() == KeyEvent.KEYCODE_BACK
                && event.getScanCode() == 158 && event.getDevice() != null
                && event.getDevice().supportsSource(android.view.InputDevice.SOURCE_GAMEPAD)) {
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                if (event.getRepeatCount() == 0) controllerBack(true);
                return true;
            }
            if (event.getAction() == KeyEvent.ACTION_UP) {
                controllerBack(false);
                return true;
            }
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    protected void onStart() {
        super.onStart();
        if (mBrokenLibraries) return;
        displays = getSystemService(DisplayManager.class);
        displays.registerDisplayListener(this, null);
        updateCompanion();
    }

    @Override
    protected void onStop() {
        if (displays != null) displays.unregisterDisplayListener(this);
        displays = null;
        dismissCompanion();
        super.onStop();
    }

    @Override public void onDisplayAdded(int id) { updateCompanion(); }
    @Override public void onDisplayChanged(int id) { updateCompanion(); }
    @Override public void onDisplayRemoved(int id) { updateCompanion(); }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new SDLSurface(context) {
            @Override protected void onAttachedToWindow() {
                super.onAttachedToWindow();
                // SDL uses this display's size, density and refresh rate in surfaceChanged.
                mDisplay = getDisplay();
                requestApplyInsets();
            }

            @Override public WindowInsets onApplyWindowInsets(View view, WindowInsets insets) {
                if (Build.VERSION.SDK_INT >= 30) {
                    // SDL includes the back-gesture strips in its safe area for controls.
                    // They are transparent, so only bars and cutouts constrain the picture.
                    Insets barsAndCutout = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                    setPictureInsets(barsAndCutout.left, barsAndCutout.top, barsAndCutout.right, barsAndCutout.bottom);
                }
                return super.onApplyWindowInsets(view, insets);
            }
        };
    }

    private void dismissCompanion() {
        if (presentation == null) return;
        Presentation old = presentation;
        presentation = null;
        old.setOnDismissListener(null);
        restoreGameSurface();
        old.dismiss();
        external = null;
    }

    private void restoreGameSurface() {
        if (localCompanion == null) return;
        mLayout.removeView(localCompanion);
        localCompanion = null;
        external.removeView(mSurface);
        mLayout.addView(mSurface, 0, new ViewGroup.LayoutParams(-1, -1));
        mSurface.requestFocus();
    }

    private void updateCompanion() {
        if (!companionEnabled || displays == null) {
            dismissCompanion();
            return;
        }
        int activityDisplay = getWindowManager().getDefaultDisplay().getDisplayId();
        for (Display display : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) {
            if (display.getDisplayId() == activityDisplay) continue;
            if (presentation != null && presentation.isShowing()
                    && presentation.getDisplay().getDisplayId() == display.getDisplayId()) {
                if (swapScreens != (localCompanion != null)) routeScreens();
                return;
            }
            dismissCompanion();
            Presentation screen = new Presentation(this, display);
            FrameLayout content = new FrameLayout(screen.getContext());
            screen.setContentView(content);
            screen.getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
            screen.getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
            try {
                screen.show();
            } catch (WindowManager.InvalidDisplayException ignored) {
                continue;
            }
            presentation = screen;
            external = content;
            screen.setOnDismissListener(dialog -> {
                if (presentation == screen) dismissCompanion();
            });
            routeScreens();
            return;
        }
        dismissCompanion();
    }

    private void routeScreens() {
        restoreGameSurface();
        external.removeAllViews();
        CompanionScreen companion = new CompanionScreen(swapScreens ? this : presentation.getContext(),
                selectedTab, selected -> selectedTab = selected, editing -> {
                    if (presentation == null) return;
                    if (localCompanion != null) {
                        localCompanion.setDescendantFocusability(editing
                                ? ViewGroup.FOCUS_AFTER_DESCENDANTS : ViewGroup.FOCUS_BLOCK_DESCENDANTS);
                        if (!editing) localCompanion.requestFocus();
                    } else if (editing) {
                        presentation.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
                    } else {
                        presentation.getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
                    }
                });
        if (swapScreens) {
            localCompanion = companion;
            mLayout.removeView(mSurface);
            external.addView(mSurface);
            mLayout.addView(companion, 0, new ViewGroup.LayoutParams(-1, -1));
            companion.setDefaultFocusHighlightEnabled(false);
            // The activity owns controller focus while the companion's buttons take taps.
            companion.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
            companion.setFocusableInTouchMode(true);
            companion.setOnKeyListener((v, key, event) -> mSurface.onKey(mSurface, key, event));
            companion.setOnGenericMotionListener((v, event) -> event.isFromSource(InputDevice.SOURCE_JOYSTICK)
                    && mSurface.dispatchGenericMotionEvent(event));
            companion.requestFocus();
        } else {
            external.addView(companion);
        }
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    // A key tap's feedback on the game's view (called from C, see src/platform/haptic.c). It follows
    // the system's touch feedback setting, and runs on the UI thread as views expect.
    public static void haptic() {
        final View view = mSurface;
        if (view == null) return;
        view.post(new Runnable() {
            @Override
            public void run() {
                view.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
            }
        });
    }
}
