package com.fatalium.app;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

public class MainActivity extends Activity {

    private static final int REQ_OVERLAY = 1001;
    private TextView statusText;

    static {
        System.loadLibrary("x1on4ik");
    }

    private native int nativeStart(String packageName);
    private native void nativeStop();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setPadding(48, 48, 48, 48);

        TextView title = new TextView(this);
        title.setText("X1on4ik_BX — WH Loader");
        title.setTextSize(22f);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        statusText = new TextView(this);
        statusText.setText("Готов к запуску");
        statusText.setTextSize(15f);
        statusText.setGravity(Gravity.CENTER);
        statusText.setPadding(0, 24, 0, 24);
        root.addView(statusText);

        Button startBtn = new Button(this);
        startBtn.setText("СТАРТ");
        startBtn.setOnClickListener(v -> onStartClicked());
        root.addView(startBtn);

        Button stopBtn = new Button(this);
        stopBtn.setText("СТОП");
        stopBtn.setOnClickListener(v -> {
            nativeStop();
            statusText.setText("Остановлено");
        });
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
            if (Settings.canDrawOverlays(this)) {
                startWh();
            } else {
                Toast.makeText(this, "Нет разрешения на оверлей", Toast.LENGTH_SHORT).show();
            }
        }
    }

    private void startWh() {
        int res = nativeStart("com.axlebolt.standoff2");
        if (res == 0) {
            statusText.setText("Инжект запущен. Открой Standoff 2.");
        } else {
            statusText.setText("Ошибка запуска: " + res);
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        nativeStop();
    }
}
