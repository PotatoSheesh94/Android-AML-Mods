package net.potatosheesh.cjai;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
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
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;

/**
 * Small in-game control surface. AML injects this class into the game process.
 */
public final class CJAIOverlay {
    private static native void onAiButtonPressed(boolean enabled);
    private static native void onRideWithGroveButtonPressed(boolean enabled);
    private static native void onCigaretteButtonPressed(boolean enabled);
    private static native void onBeerButtonPressed(boolean enabled);

    private FrameLayout root;
    private Button startButton;
    private Button stopButton;
    private Button rideButton;
    private Button cigaretteButton;
    private Button beerButton;
    private boolean rideWithGroveEnabled;
    private boolean cigaretteEnabled;
    private boolean beerEnabled;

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

        FrameLayout.LayoutParams rideParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                dp(activity, 42),
                Gravity.TOP | Gravity.RIGHT);
        rideParams.topMargin = dp(activity, 186);
        rideParams.rightMargin = dp(activity, 12);

        FrameLayout.LayoutParams cigaretteParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                dp(activity, 42),
                Gravity.TOP | Gravity.RIGHT);
        cigaretteParams.topMargin = dp(activity, 232);
        cigaretteParams.rightMargin = dp(activity, 12);

        FrameLayout.LayoutParams beerParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                dp(activity, 42),
                Gravity.TOP | Gravity.RIGHT);
        beerParams.topMargin = dp(activity, 278);
        beerParams.rightMargin = dp(activity, 12);

        startButton = makeButton(activity, "CJ AI");
        stopButton = makeButton(activity, "STOP AI");
        rideButton = makeButton(activity, "RIDE WITH GROVE: OFF");
        rideButton.setMinWidth(dp(activity, 174));
        rideButton.setMinimumWidth(dp(activity, 174));
        cigaretteButton = makeButton(activity, "CIGAR: OFF");
        beerButton = makeButton(activity, "BEER: OFF");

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

        rideButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                rideWithGroveEnabled = !rideWithGroveEnabled;
                onRideWithGroveButtonPressed(rideWithGroveEnabled);
                rideButton.setText(rideWithGroveEnabled
                        ? "RIDE WITH GROVE: ON"
                        : "RIDE WITH GROVE: OFF");
            }
        });

        cigaretteButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                cigaretteEnabled = !cigaretteEnabled;
                onCigaretteButtonPressed(cigaretteEnabled);
                cigaretteButton.setText(cigaretteEnabled ? "CIGAR: ON" : "CIGAR: OFF");
            }
        });

        beerButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                beerEnabled = !beerEnabled;
                onBeerButtonPressed(beerEnabled);
                beerButton.setText(beerEnabled ? "BEER: ON" : "BEER: OFF");
            }
        });

        root.addView(startButton, startParams);
        root.addView(stopButton, stopParams);
        root.addView(rideButton, rideParams);
        root.addView(cigaretteButton, cigaretteParams);
        root.addView(beerButton, beerParams);

        activity.addContentView(root, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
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
                rideWithGroveEnabled = false;
                cigaretteEnabled = false;
                beerEnabled = false;
            }
        });
    }
}
