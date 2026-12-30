package com.fatalium.app;

import android.app.Activity;
import android.content.Intent;
import android.graphics.PixelFormat;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

public class MainActivity extends Activity {

    private static final int REQ_OVERLAY = 1001;
    private TextView statusText;
    private CheckBox whCheck;
    private OverlayView overlayView;
    private WindowManager wm;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean running = false;

    static {
        System.loadLibrary("x1on4ik");
    }

    private native int nativeStart(String packageName, String readerPath);
    private native void nativeStop();
    private native float[][] nativeGetEsp();
    private native void nativeSetScreen(float w, float h);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        wm = (WindowManager) getSystemService(WINDOW_SERVICE);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setPadding(48, 48, 48, 48);

        TextView title = new TextView(this);
        title.setText("X1on4ik");
        title.setTextSize(22f);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        statusText = new TextView(this);
        statusText.setText("Готов к запуску");
        statusText.setTextSize(15f);
        statusText.setGravity(Gravity.CENTER);
        statusText.setPadding(0, 24, 0, 24);
        root.addView(statusText);

        whCheck = new CheckBox(this);
        whCheck.setText("WH (ESP)");
        whCheck.setTextSize(16f);
        root.addView(whCheck);

        Button startBtn = new Button(this);
        startBtn.setText("СТАРТ");
        startBtn.setOnClickListener(v -> onStartClicked());
        root.addView(startBtn);

        Button stopBtn = new Button(this);
        stopBtn.setText("СТОП");
        stopBtn.setOnClickListener(v -> stopWh());
        root.addView(stopBtn);

        setContentView(root);
    }

    private void onStartClicked() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M && !Settings.canDrawOverlays(this)) {
            Intent intent = new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                    Uri.parse("package:" + getPackageName()));
            startActivityForResult(intent, REQ_OVERLAY);
            return;
        }
        startWh();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_OVERLAY) {
            if (Settings.canDrawOverlays(this)) startWh();
            else Toast.makeText(this, "Нет разрешения на оверлей", Toast.LENGTH_SHORT).show();
        }
    }

    private void startWh() {
        String readerPath = getApplicationInfo().nativeLibraryDir + "/reader";
        int res = nativeStart("com.axlebolt.standoff2", readerPath);
        if (res != 0) {
            statusText.setText("Ошибка запуска: " + res);
            return;
        }
        statusText.setText("Запуск... Открываю Standoff 2");
        addOverlay();
        running = true;
        handler.post(espTick);
        launchGame();
    }

    private void launchGame() {
        try {
            Intent launch = getPackageManager().getLaunchIntentForPackage("com.axlebolt.standoff2");
            if (launch == null)
                launch = getPackageManager().getLaunchIntentForPackage("com.axlebolt.standoff2.huawei");
            if (launch != null) {
                launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                startActivity(launch);
            } else {
                Toast.makeText(this, "Standoff 2 не установлен", Toast.LENGTH_SHORT).show();
            }
        } catch (Throwable t) {
            Toast.makeText(this, "Ошибка запуска игры: " + t.getMessage(), Toast.LENGTH_SHORT).show();
        }
    }

    private final Runnable espTick = new Runnable() {
        @Override
        public void run() {
            if (!running) return;
            if (overlayView != null) {
                float w = getResources().getDisplayMetrics().widthPixels;
                float h = getResources().getDisplayMetrics().heightPixels;
                nativeSetScreen(w, h);
                if (whCheck.isChecked()) {
                    float[][] boxes = nativeGetEsp();
                    overlayView.setBoxes(boxes);
                } else {
                    overlayView.setBoxes(null);
                }
            }
            handler.postDelayed(this, 33);
        }
    };

    private void addOverlay() {
        if (overlayView != null) return;
        overlayView = new OverlayView(this);
        WindowManager.LayoutParams params = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
                PixelFormat.TRANSLUCENT);
        params.gravity = Gravity.TOP | Gravity.START;
        try {
            wm.addView(overlayView, params);
        } catch (Throwable t) {
            Toast.makeText(this, "Ошибка оверлея: " + t.getMessage(), Toast.LENGTH_LONG).show();
        }
    }

    private void removeOverlay() {
        if (overlayView != null) {
            try { wm.removeView(overlayView); } catch (Throwable ignored) {}
            overlayView = null;
        }
    }

    private void stopWh() {
        running = false;
        handler.removeCallbacks(espTick);
        nativeStop();
        removeOverlay();
        statusText.setText("Остановлено");
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        stopWh();
    }
}
        
