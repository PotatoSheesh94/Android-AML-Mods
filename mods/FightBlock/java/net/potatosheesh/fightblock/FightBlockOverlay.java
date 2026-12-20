package net.potatosheesh.fightblock;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.Typeface;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;

public final class FightBlockOverlay {
    private static native void onBlockButtonChanged(boolean pressed);
    private FrameLayout root;
    private Button blockButton;

    public FightBlockOverlay() {}

    public void attach(final Activity activity) {
        if (activity == null) return;
        activity.runOnUiThread(new Runnable() {
            @Override public void run() { install(activity); }
        });
    }

    private int dp(Activity activity, int value) {
        return (int)(value * activity.getResources().getDisplayMetrics().density + 0.5f);
    }

    private void install(Activity activity) {
        if (root != null && root.getParent() != null) return;
        root = new FrameLayout(activity);
        root.setClipChildren(false);
        root.setClipToPadding(false);
        root.setClickable(false);
        root.setFocusable(false);

        blockButton = new Button(activity);
        blockButton.setText("HOLD TO BLOCK");
        blockButton.setTextSize(11.0f);
        blockButton.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        blockButton.setTextColor(Color.WHITE);
        blockButton.setBackgroundColor(Color.rgb(35,45,58));
        blockButton.setAllCaps(false);
        blockButton.setMinWidth(dp(activity,112));
        blockButton.setMinimumWidth(dp(activity,112));
        blockButton.setPadding(dp(activity,8),0,dp(activity,8),0);
        blockButton.setOnTouchListener(new View.OnTouchListener() {
            @Override public boolean onTouch(View view, MotionEvent event) {
                int action=event.getActionMasked();
                if(action==MotionEvent.ACTION_DOWN){
                    onBlockButtonChanged(true);
                    view.setPressed(true);
                    return true;
                }
                if(action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_CANCEL
                        || action==MotionEvent.ACTION_OUTSIDE){
                    onBlockButtonChanged(false);
                    view.setPressed(false);
                    return true;
                }
                return true;
            }
        });

        FrameLayout.LayoutParams params=new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,dp(activity,48),
                Gravity.BOTTOM|Gravity.RIGHT);
        params.bottomMargin=dp(activity,110);
        params.rightMargin=dp(activity,14);
        root.addView(blockButton,params);
        activity.addContentView(root,new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,ViewGroup.LayoutParams.MATCH_PARENT));
    }

    public void detach(final Activity activity) {
        onBlockButtonChanged(false);
        if(activity==null)return;
        activity.runOnUiThread(new Runnable() {
            @Override public void run() {
                if(root!=null && root.getParent() instanceof ViewGroup)
                    ((ViewGroup)root.getParent()).removeView(root);
                root=null;
                blockButton=null;
            }
        });
    }
}
