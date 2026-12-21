package net.potatosheesh.cjai;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.provider.MediaStore;
import android.util.Log;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;

/**
 * Small in-game control surface. AML injects this class into the game process.
 */
public final class CJAIOverlay {
    private static native void onAiButtonPressed(boolean enabled);
    private static native void onRideWithGroveButtonPressed(boolean enabled);
    private static native void onCigaretteButtonPressed(boolean enabled);
    private static native void onBeerButtonPressed(boolean enabled);
    private static native void onManualControlButtonPressed(boolean enabled);
    private static native void onGangActionButtonPressed(int action);
    private static native void onGangMovementButtonPressed(int movement);
    private static native void onJoinGroupButtonPressed();
    private static native void onLeaveGroupButtonPressed();

    private FrameLayout root;
    private FrameLayout controlsCanvas;
    private SharedPreferences layoutPreferences;
    private Button editLayoutButton;
    private boolean editLayoutEnabled;
    private int nextButtonIndex;
    private int columns = 1;
    private int buttonWidthDp = 190;
    private int buttonHeightDp = 40;
    private int buttonGapDp = 4;
    private Button startButton;
    private Button stopButton;
    private Button rideButton;
    private Button cigaretteButton;
    private Button beerButton;
    private Button manualControlButton;
    private boolean rideWithGroveEnabled;
    private boolean cigaretteEnabled;
    private boolean beerEnabled;
    private boolean manualControlEnabled = true;

    public CJAIOverlay() {
    }

    /**
     * Creates or reuses Download/cjai.log through MediaStore. This works with
     * Android 10+ scoped storage without requesting broad storage permissions.
     * The detached descriptor is owned by the native logger.
     */
    public static int openLogFile(Activity activity) {
        if (activity == null || Build.VERSION.SDK_INT < 29) {
            return -1;
        }

        ParcelFileDescriptor descriptor = null;
        Cursor cursor = null;
        try {
            ContentResolver resolver = activity.getContentResolver();
            Uri collection = MediaStore.Downloads.EXTERNAL_CONTENT_URI;
            String relativePath = Environment.DIRECTORY_DOWNLOADS + "/";
            String selection = MediaStore.MediaColumns.DISPLAY_NAME + "=? AND "
                    + MediaStore.MediaColumns.RELATIVE_PATH + "=?";
            String[] selectionArgs = new String[] { "cjai.log", relativePath };
            String[] projection = new String[] { MediaStore.MediaColumns._ID };

            Uri logUri = null;
            cursor = resolver.query(collection, projection, selection, selectionArgs, null);
            if (cursor != null && cursor.moveToFirst()) {
                long id = cursor.getLong(0);
                logUri = ContentUris.withAppendedId(collection, id);
            }
            if (cursor != null) {
                cursor.close();
                cursor = null;
            }

            if (logUri == null) {
                ContentValues values = new ContentValues();
                values.put(MediaStore.MediaColumns.DISPLAY_NAME, "cjai.log");
                values.put(MediaStore.MediaColumns.MIME_TYPE, "text/plain");
                values.put(MediaStore.MediaColumns.RELATIVE_PATH, relativePath);
                values.put(MediaStore.MediaColumns.IS_PENDING, 0);
                logUri = resolver.insert(collection, values);
            }

            if (logUri == null) {
                Log.e("CJ AI", "MediaStore could not create Download/cjai.log");
                return -1;
            }

            descriptor = resolver.openFileDescriptor(logUri, "wa");
            if (descriptor == null) {
                Log.e("CJ AI", "MediaStore returned no file descriptor for Download/cjai.log");
                return -1;
            }
            int fd = descriptor.detachFd();
            descriptor = null;
            Log.i("CJ AI", "Runtime log opened at /storage/emulated/0/Download/cjai.log");
            return fd;
        } catch (Throwable error) {
            Log.e("CJ AI", "Could not open Download/cjai.log through MediaStore", error);
            return -1;
        } finally {
            if (cursor != null) {
                cursor.close();
            }
            if (descriptor != null) {
                try {
                    descriptor.close();
                } catch (Exception ignored) {
                }
            }
        }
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

        root = new FrameLayout(activity);
        root.setClipChildren(false);
        root.setClipToPadding(false);
        root.setClickable(false);
        root.setFocusable(false);

        layoutPreferences = activity.getSharedPreferences("cjai_overlay_layout", Activity.MODE_PRIVATE);
        controlsCanvas = new FrameLayout(activity);
        controlsCanvas.setClipChildren(false);
        controlsCanvas.setClipToPadding(false);
        root.addView(controlsCanvas, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));

        int screenWidthDp = (int) (activity.getResources().getDisplayMetrics().widthPixels /
                activity.getResources().getDisplayMetrics().density);
        columns = screenWidthDp >= 650 ? 3 : (screenWidthDp >= 380 ? 2 : 1);
        buttonWidthDp = columns == 3 ? 150 : (columns == 2 ? 170 : 190);
        buttonHeightDp = columns == 1 ? 34 : 40;
        buttonGapDp = columns == 1 ? 2 : 4;
        nextButtonIndex = 0;

        editLayoutButton = addControlButton(activity, controlsCanvas, "EDIT BUTTONS: OFF",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        setEditLayoutMode(!editLayoutEnabled);
                    }
                });

        addControlButton(activity, controlsCanvas, "CJ AI",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onAiButtonPressed(true);
                    }
                });
        addControlButton(activity, controlsCanvas, "STOP AI",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onAiButtonPressed(false);
                    }
                });
        manualControlButton = addControlButton(activity, controlsCanvas, "MANUAL CONTROL: ON",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        setManualControlMode(!manualControlEnabled);
                    }
                });

        rideButton = addControlButton(activity, controlsCanvas, "RIDE WITH GROVE: OFF",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        rideWithGroveEnabled = !rideWithGroveEnabled;
                        onRideWithGroveButtonPressed(rideWithGroveEnabled);
                        rideButton.setText(rideWithGroveEnabled
                                ? "RIDE WITH GROVE: ON"
                                : "RIDE WITH GROVE: OFF");
                    }
                });
        cigaretteButton = addControlButton(activity, controlsCanvas, "CIGAR: OFF",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        cigaretteEnabled = !cigaretteEnabled;
                        onCigaretteButtonPressed(cigaretteEnabled);
                        cigaretteButton.setText(cigaretteEnabled
                                ? "CIGAR: ON" : "CIGAR: OFF");
                    }
                });
        beerButton = addControlButton(activity, controlsCanvas, "BEER: OFF",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        beerEnabled = !beerEnabled;
                        onBeerButtonPressed(beerEnabled);
                        beerButton.setText(beerEnabled ? "BEER: ON" : "BEER: OFF");
                    }
                });

        addControlButton(activity, controlsCanvas, "WALK",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        setManualControlMode(false);
                        onGangMovementButtonPressed(0);
                    }
                });
        addControlButton(activity, controlsCanvas, "RUN",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        setManualControlMode(false);
                        onGangMovementButtonPressed(1);
                    }
                });
        addControlButton(activity, controlsCanvas, "WANDER",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        setManualControlMode(false);
                        onGangMovementButtonPressed(2);
                    }
                });
        addControlButton(activity, controlsCanvas, "GREET",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onGangActionButtonPressed(1);
                    }
                });
        addControlButton(activity, controlsCanvas, "TALK",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onGangActionButtonPressed(2);
                    }
                });
        addControlButton(activity, controlsCanvas, "GANG SIGNS",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onGangActionButtonPressed(3);
                    }
                });
        addControlButton(activity, controlsCanvas, "SMOKE",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onGangActionButtonPressed(4);
                    }
                });
        addControlButton(activity, controlsCanvas, "DRINK",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onGangActionButtonPressed(5);
                    }
                });
        addControlButton(activity, controlsCanvas, "HANG OUT",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onGangActionButtonPressed(6);
                    }
                });
        addControlButton(activity, controlsCanvas, "JOIN GROVE GROUP",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onJoinGroupButtonPressed();
                    }
                });
        addControlButton(activity, controlsCanvas, "LEAVE GROUP",
                new View.OnClickListener() {
                    @Override
                    public void onClick(View view) {
                        onLeaveGroupButtonPressed();
                    }
                });
        activity.addContentView(root, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
    }

    private void setManualControlMode(boolean enabled) {
        manualControlEnabled = enabled;
        if (manualControlButton != null) {
            manualControlButton.setText(enabled
                    ? "MANUAL CONTROL: ON" : "MANUAL CONTROL: OFF");
        }
        onManualControlButtonPressed(enabled);
    }

    private Button addControlButton(Activity activity, FrameLayout container,
                                    String text, View.OnClickListener listener) {
        Button button = makeButton(activity, text);
        button.setTag("cjai_button_" + text.replaceAll("[^A-Za-z0-9]+", "_"));
        FrameLayout.LayoutParams params = new FrameLayout.LayoutParams(
                dp(activity, buttonWidthDp), dp(activity, buttonHeightDp));
        int index = nextButtonIndex++;
        int defaultColumn = index % columns;
        int defaultRow = index / columns;
        int screenWidthDp = (int) (activity.getResources().getDisplayMetrics().widthPixels /
                activity.getResources().getDisplayMetrics().density);
        int defaultX = Math.max(dp(activity, 4),
                dp(activity, screenWidthDp - ((columns - defaultColumn) * buttonWidthDp +
                        (columns - defaultColumn - 1) * buttonGapDp + 8)));
        int defaultY = dp(activity, (columns == 1 ? 40 : 64) +
                defaultRow * (buttonHeightDp + buttonGapDp));
        String key = String.valueOf(button.getTag());
        int maxX = Math.max(0, activity.getResources().getDisplayMetrics().widthPixels -
                dp(activity, buttonWidthDp));
        int maxY = Math.max(0, activity.getResources().getDisplayMetrics().heightPixels -
                dp(activity, buttonHeightDp));
        int savedX = layoutPreferences != null
                ? layoutPreferences.getInt(key + "_x", defaultX) : defaultX;
        int savedY = layoutPreferences != null
                ? layoutPreferences.getInt(key + "_y", defaultY) : defaultY;
        params.leftMargin = Math.max(0, Math.min(maxX, savedX));
        params.topMargin = Math.max(0, Math.min(maxY, savedY));
        container.addView(button, params);
        button.setOnClickListener(listener);
        button.setOnTouchListener(new View.OnTouchListener() {
            private float downRawX;
            private float downRawY;
            private int startLeft;
            private int startTop;
            private boolean moved;

            @Override
            public boolean onTouch(View view, MotionEvent event) {
                if (!editLayoutEnabled || view == editLayoutButton) {
                    return false;
                }
                FrameLayout.LayoutParams layout =
                        (FrameLayout.LayoutParams) view.getLayoutParams();
                if (event.getAction() == MotionEvent.ACTION_DOWN) {
                    downRawX = event.getRawX();
                    downRawY = event.getRawY();
                    startLeft = layout.leftMargin;
                    startTop = layout.topMargin;
                    moved = false;
                    return true;
                }
                if (event.getAction() == MotionEvent.ACTION_MOVE) {
                    int dx = (int) (event.getRawX() - downRawX);
                    int dy = (int) (event.getRawY() - downRawY);
                    if (Math.abs(dx) + Math.abs(dy) > dp(activity, 3)) {
                        moved = true;
                    }
                    if (moved) {
                        int maxX = Math.max(0, controlsCanvas.getWidth() - view.getWidth());
                        int maxY = Math.max(0, controlsCanvas.getHeight() - view.getHeight());
                        layout.leftMargin = Math.max(0, Math.min(maxX, startLeft + dx));
                        layout.topMargin = Math.max(0, Math.min(maxY, startTop + dy));
                        view.setLayoutParams(layout);
                    }
                    return true;
                }
                if (event.getAction() == MotionEvent.ACTION_UP ||
                        event.getAction() == MotionEvent.ACTION_CANCEL) {
                    if (moved && layoutPreferences != null) {
                        FrameLayout.LayoutParams finalLayout =
                                (FrameLayout.LayoutParams) view.getLayoutParams();
                        layoutPreferences.edit()
                                .putInt(String.valueOf(view.getTag()) + "_x", finalLayout.leftMargin)
                                .putInt(String.valueOf(view.getTag()) + "_y", finalLayout.topMargin)
                                .apply();
                    }
                    return true;
                }
                return true;
            }
        });
        return button;
    }

    private void setEditLayoutMode(boolean enabled) {
        editLayoutEnabled = enabled;
        if (editLayoutButton != null) {
            editLayoutButton.setText(enabled ? "DONE EDITING" : "EDIT BUTTONS: OFF");
            editLayoutButton.bringToFront();
        }
        if (controlsCanvas != null) {
            for (int i = 0; i < controlsCanvas.getChildCount(); i++) {
                View child = controlsCanvas.getChildAt(i);
                if (child != editLayoutButton) {
                    child.setAlpha(enabled ? 0.78f : 1.0f);
                }
            }
        }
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
                rideButton = null;
                cigaretteButton = null;
                beerButton = null;
                manualControlButton = null;
                controlsCanvas = null;
                layoutPreferences = null;
                editLayoutButton = null;
                editLayoutEnabled = false;
                nextButtonIndex = 0;
                rideWithGroveEnabled = false;
                cigaretteEnabled = false;
                beerEnabled = false;
            }
        });
    }
}
