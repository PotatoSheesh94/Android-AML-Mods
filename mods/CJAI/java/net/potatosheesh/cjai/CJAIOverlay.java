package net.potatosheesh.cjai;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.Typeface;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;

/**
 * Small in-game control surface. AML injects this class into the game process.
 * The parent does not consume touches outside the two buttons.
 */
public final class CJAIOverlay {
    private static native void onAiButtonPressed(boolean enabled);
    private static native void onManualInputDetected();

    private FrameLayout root;
    private Button startButton;
    private Button stopButton;

    public CJAIOverlay() {
    }

    public void attach(final Activity activity) {
        if (activity == null) {
            return;
        }

        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                install(activity);
            }
        });
    }

    private int dp(Activity activity, int value) {
        return (int) (value * activity.getResources().getDisplayMetrics().density + 0.5f);
    }

    private void install(Activity activity) {
        if (root != null && root.getParent() != null) {
            return;
        }

        // Use dispatchTouchEvent instead of a parent OnTouchListener.
        // The listener was not reliably reached for touches handled by the
        // game's SurfaceView/input hierarchy. Returning false for touches
        // outside the two buttons lets the Activity dispatch them to the game.
        root = new FrameLayout(activity) {
            @Override
            public boolean dispatchTouchEvent(MotionEvent event) {
                if (event.getActionMasked() == MotionEvent.ACTION_DOWN
                        && !isInsideButton(startButton, event)
                        && !isInsideButton(stopButton, event)) {
                    onManualInputDetected();
                    return false;
                }
                return super.dispatchTouchEvent(event);
            }
        };
        root.setClipChildren(false);
        root.setClipToPadding(false);
        root.setClickable(false);
        root.setFocusable(false);

        FrameLayout.LayoutParams startParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                dp(activity, 46),
                Gravity.TOP | Gravity.RIGHT);
        startParams.topMargin = dp(activity, 90);
        startParams.rightMargin = dp(activity, 12);

        FrameLayout.LayoutParams stopParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                dp(activity, 42),
                Gravity.TOP | Gravity.RIGHT);
        stopParams.topMargin = dp(activity, 140);
        stopParams.rightMargin = dp(activity, 12);

        startButton = makeButton(activity, "CJ AI");
        stopButton = makeButton(activity, "STOP AI");

        startButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                onAiButtonPressed(true);
            }
        });

        stopButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                onAiButtonPressed(false);
            }
        });

        root.addView(startButton, startParams);
        root.addView(stopButton, stopParams);

        activity.addContentView(root, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
    }

    private boolean isInsideButton(View button, MotionEvent event) {
        if (button == null || button.getVisibility() != View.VISIBLE) {
            return false;
        }

        int[] location = new int[2];
        button.getLocationOnScreen(location);
        float x = event.getRawX();
        float y = event.getRawY();

        return x >= location[0]
                && x < location[0] + button.getWidth()
                && y >= location[1]
                && y < location[1] + button.getHeight();
    }

    private Button makeButton(Activity activity, String text) {

        Button button = new Button(activity);
        button.setText(text);
        button.setTextSize(12.0f);
        button.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        button.setTextColor(Color.WHITE);
        button.setBackgroundColor(Color.rgb(35, 45, 58));
        button.setAllCaps(false);
        button.setMinWidth(dp(activity, 82));
        button.setMinimumWidth(dp(activity, 82));
        button.setPadding(dp(activity, 10), 0, dp(activity, 10), 0);
        return button;
    }

    public void detach(final Activity activity) {
        if (activity == null) {
            return;
        }

        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (root != null && root.getParent() instanceof ViewGroup) {
                    ((ViewGroup) root.getParent()).removeView(root);
                }
                root = null;
                startButton = null;
                stopButton = null;
            }
        });
    }
}
