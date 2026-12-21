package net.potatosheesh.policeai;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.content.DialogInterface;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.Looper;
import android.speech.tts.TextToSpeech;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.SeekBar;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Movable Police AI controls injected through AML.
 * Button positions and voice preference are saved independently on the device.
 */
public final class PoliceAIOverlay {
    private static native void onPoliceAction(int action);

    private static final String PREFS = "police_ai_overlay_layout";
    private static final String EDIT_KEY = "edit_mode";
    private static final String VOICE_KEY = "voice_enabled";
    private static final String VOICE_VOLUME_KEY = "voice_volume";

    private static final String[] LABELS = {
        "POLICE AI", "STOP AI", "CALL BACKUP", "JOIN TEAM",
        "LEAVE TEAM", "PATROL", "FOLLOW PARTNER", "HOLD POSITION",
        "INVESTIGATE", "PURSUIT", "ARREST", "RADIO",
        "VOICE ON/OFF", "RIDE ALONG", "EXIT VEHICLE",
        "GREET PARTNER", "OFFICER CHAT", "GUARD AREA", "VOICE VOLUME", "TRAFFIC CONTROL", "DISPATCH CRUISER", "DISMISS CRUISER", "VEHICLE PURSUIT", "EDIT BUTTONS"
    };

    private FrameLayout root;
    private Button editButton;
    private boolean editMode;
    private boolean voiceEnabled = true;
    private float voiceVolume = 0.82f;
    private boolean ttsReady;
    private final List<String> pendingSpeeches = new ArrayList<String>();
    private TextToSpeech textToSpeech;
    private final List<Button> controls = new ArrayList<Button>();

    public PoliceAIOverlay() {
    }

    public void attach(final Activity activity) {
        if (activity == null) return;
        if (Looper.myLooper() == Looper.getMainLooper()) {
            install(activity);
        } else {
            activity.runOnUiThread(new Runnable() {
                @Override public void run() {
                    install(activity);
                }
            });
        }
    }

    private int dp(Activity activity, int value) {
        return (int) (value * activity.getResources().getDisplayMetrics().density + 0.5f);
    }

    private void install(final Activity activity) {
        if (root != null && root.getParent() != null) return;

        root = new FrameLayout(activity);
        root.setClipChildren(false);
        root.setClipToPadding(false);
        root.setClickable(false);
        root.setFocusable(false);

        SharedPreferences prefs = activity.getSharedPreferences(PREFS, Activity.MODE_PRIVATE);
        editMode = prefs.getBoolean(EDIT_KEY, false);
        voiceEnabled = prefs.getBoolean(VOICE_KEY, true);
        voiceVolume = prefs.getInt(VOICE_VOLUME_KEY, 82) / 100.0f;
        initializeVoice(activity);

        for (int i = 0; i < LABELS.length - 1; i++) {
            final int action = i;
            final Button button = makeButton(activity, LABELS[i]);
            controls.add(button);
            if (i == 12) button.setText(voiceEnabled ? "VOICE ON" : "VOICE OFF");
            FrameLayout.LayoutParams params = defaultParams(activity, i);
            String key = "button_" + i;
            if (prefs.contains(key + "_x") && prefs.contains(key + "_y")) {
                params.gravity = Gravity.TOP | Gravity.LEFT;
                params.leftMargin = clamp(prefs.getInt(key + "_x", params.leftMargin), 0,
                        Math.max(0, activity.getResources().getDisplayMetrics().widthPixels - dp(activity, 124)));
                params.topMargin = clamp(prefs.getInt(key + "_y", params.topMargin), 0,
                        Math.max(0, activity.getResources().getDisplayMetrics().heightPixels - dp(activity, 48)));
            }
            button.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View view) {
                    if (!editMode) {
                        if (action == 18) showVoiceVolumeDialog(activity);
                        else onPoliceAction(action);
                    }
                }
            });
            installDrag(activity, button, i);
            root.addView(button, params);
        }

        editButton = makeButton(activity, LABELS[LABELS.length - 1]);
        editButton.setText(editMode ? "DONE EDITING" : "EDIT BUTTONS");
        FrameLayout.LayoutParams editParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(activity, 42),
                Gravity.BOTTOM | Gravity.RIGHT);
        editParams.rightMargin = dp(activity, 12);
        editParams.bottomMargin = dp(activity, 18);
        editButton.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View view) {
                editMode = !editMode;
                activity.getSharedPreferences(PREFS, Activity.MODE_PRIVATE)
                        .edit().putBoolean(EDIT_KEY, editMode).apply();
                editButton.setText(editMode ? "DONE EDITING" : "EDIT BUTTONS");
            }
        });
        root.addView(editButton, editParams);
        installDrag(activity, editButton, LABELS.length - 1);
        editButton.bringToFront();

        activity.addContentView(root, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
    }

    private void initializeVoice(final Activity activity) {
        if (textToSpeech != null) return;
        textToSpeech = new TextToSpeech(activity.getApplicationContext(), new TextToSpeech.OnInitListener() {
            @Override public void onInit(int status) {
                if (status == TextToSpeech.SUCCESS && textToSpeech != null) {
                    int language = textToSpeech.setLanguage(Locale.US);
                    ttsReady = language != TextToSpeech.LANG_MISSING_DATA
                            && language != TextToSpeech.LANG_NOT_SUPPORTED;
                    textToSpeech.setSpeechRate(0.94f);
                    textToSpeech.setPitch(0.84f);
                    if (ttsReady && voiceEnabled) {
                        for (String line : pendingSpeeches) speakNow(line);
                        pendingSpeeches.clear();
                    }
                }
            }
        });
    }

    private void speakNow(String line) {
        if (textToSpeech == null || !ttsReady || !voiceEnabled || line == null || line.length() == 0) return;
        Bundle parameters = new Bundle();
        parameters.putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, voiceVolume);
        textToSpeech.speak(line, TextToSpeech.QUEUE_ADD, parameters,
                "police_ai_" + System.nanoTime());
    }

    public void speakLine(final String line) {
        if (!voiceEnabled || line == null || line.length() == 0) return;
        if (ttsReady) {
            speakNow(line);
        } else {
            pendingSpeeches.add(line);
        }
    }

    private void showVoiceVolumeDialog(final Activity activity) {
        final SeekBar volume = new SeekBar(activity);
        volume.setMax(100);
        volume.setProgress(Math.round(voiceVolume * 100.0f));
        int padding = dp(activity, 18);
        FrameLayout container = new FrameLayout(activity);
        container.setPadding(padding, padding, padding, padding);
        container.addView(volume, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        new AlertDialog.Builder(activity)
                .setTitle("Police voice volume")
                .setView(container)
                .setPositiveButton("Save", new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface dialog, int which) {
                        voiceVolume = volume.getProgress() / 100.0f;
                        activity.getSharedPreferences(PREFS, Activity.MODE_PRIVATE)
                                .edit().putInt(VOICE_VOLUME_KEY, volume.getProgress()).apply();
                    }
                })
                .setNegativeButton("Cancel", null)
                .show();
    }

    public boolean isVoiceEnabled() {
        return voiceEnabled;
    }

    public void setVoiceEnabled(final boolean enabled) {
        voiceEnabled = enabled;
        if (root != null && root.getContext() != null) {
            root.getContext().getSharedPreferences(PREFS, Activity.MODE_PRIVATE)
                    .edit().putBoolean(VOICE_KEY, enabled).apply();
        }
        if (!enabled) {
            pendingSpeeches.clear();
            if (textToSpeech != null) textToSpeech.stop();
        } else if (ttsReady && !pendingSpeeches.isEmpty()) {
            for (String line : pendingSpeeches) speakNow(line);
            pendingSpeeches.clear();
        }
        if (controls.size() > 12) {
            controls.get(12).setText(enabled ? "VOICE ON" : "VOICE OFF");
        }
    }

    private int clamp(int value, int min, int max) {
        return Math.max(min, Math.min(max, value));
    }

    private FrameLayout.LayoutParams defaultParams(Activity activity, int index) {
        int width = activity.getResources().getDisplayMetrics().widthPixels;
        int columns = width < dp(activity, 430) ? 2 : 3;
        int column = index % columns;
        int row = index / columns;
        FrameLayout.LayoutParams params = new FrameLayout.LayoutParams(
                dp(activity, 116), dp(activity, 42), Gravity.TOP | Gravity.RIGHT);
        params.rightMargin = dp(activity, 12 + column * 120);
        params.topMargin = dp(activity, 88 + row * 46);
        return params;
    }

    private void installDrag(final Activity activity, final Button button, final int index) {
        button.setOnTouchListener(new View.OnTouchListener() {
            private float downRawX;
            private float downRawY;
            private int startLeft;
            private int startTop;
            private boolean moved;

            @Override public boolean onTouch(View view, MotionEvent event) {
                if (!editMode) return false;
                FrameLayout.LayoutParams params = (FrameLayout.LayoutParams) button.getLayoutParams();
                switch (event.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        downRawX = event.getRawX();
                        downRawY = event.getRawY();
                        startLeft = button.getLeft();
                        startTop = button.getTop();
                        moved = false;
                        return true;
                    case MotionEvent.ACTION_MOVE:
                        float dx = event.getRawX() - downRawX;
                        float dy = event.getRawY() - downRawY;
                        if (Math.abs(dx) + Math.abs(dy) > dp(activity, 4)) moved = true;
                        if (moved) {
                            params.gravity = Gravity.TOP | Gravity.LEFT;
                            params.leftMargin = clamp(startLeft + (int) dx, 0,
                                    Math.max(0, root.getWidth() - button.getWidth()));
                            params.topMargin = clamp(startTop + (int) dy, 0,
                                    Math.max(0, root.getHeight() - button.getHeight()));
                            button.setLayoutParams(params);
                        }
                        return true;
                    case MotionEvent.ACTION_UP:
                        if (moved) {
                            activity.getSharedPreferences(PREFS, Activity.MODE_PRIVATE).edit()
                                    .putInt("button_" + index + "_x", params.leftMargin)
                                    .putInt("button_" + index + "_y", params.topMargin).apply();
                        } else {
                            button.performClick();
                        }
                        return true;
                    case MotionEvent.ACTION_CANCEL:
                        return true;
                    default:
                        return true;
                }
            }
        });
    }

    private Button makeButton(Activity activity, String text) {
        Button button = new Button(activity);
        button.setText(text);
        button.setTextSize(10.5f);
        button.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        button.setTextColor(Color.WHITE);
        button.setBackgroundColor(Color.rgb(34, 48, 62));
        button.setAllCaps(false);
        button.setMinWidth(dp(activity, 90));
        button.setMinimumWidth(dp(activity, 90));
        button.setPadding(dp(activity, 6), 0, dp(activity, 6), 0);
        return button;
    }

    public void detach(final Activity activity) {
        if (activity == null) return;
        activity.runOnUiThread(new Runnable() {
            @Override public void run() {
                if (root != null && root.getParent() instanceof ViewGroup) {
                    ((ViewGroup) root.getParent()).removeView(root);
                }
                if (textToSpeech != null) {
                    textToSpeech.stop();
                    textToSpeech.shutdown();
                    textToSpeech = null;
                }
                pendingSpeeches.clear();
                root = null;
                editButton = null;
                controls.clear();
            }
        });
    }
}
