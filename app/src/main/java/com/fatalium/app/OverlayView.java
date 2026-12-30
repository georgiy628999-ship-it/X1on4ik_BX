package com.fatalium.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.View;

public class OverlayView extends View {

    private final Paint boxPaint = new Paint();
    private final Paint textPaint = new Paint();
    private final Paint hpPaint = new Paint();
    private float[][] boxes = new float[0][];

    public OverlayView(Context context) {
        super(context);
        boxPaint.setStyle(Paint.Style.STROKE);
        boxPaint.setStrokeWidth(4f);
        boxPaint.setAntiAlias(true);

        textPaint.setStyle(Paint.Style.FILL);
        textPaint.setTextSize(26f);
        textPaint.setAntiAlias(true);

        hpPaint.setStyle(Paint.Style.FILL);
        hpPaint.setAntiAlias(true);

        setLayerType(LAYER_TYPE_SOFTWARE, null);
    }

    public void setBoxes(float[][] newBoxes) {
        this.boxes = newBoxes;
        postInvalidate();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (boxes == null) return;

        for (float[] b : boxes) {
            if (b == null || b.length < 6) continue;
            float left = b[0], top = b[1], right = b[2], bottom = b[3];
            int team = (int) b[4];   // 0 = enemy, 1 = ally
            float dist = b[5];

            // цвет по команде
            int color;
            if (team == 1) color = Color.rgb(80, 255, 120);   // ally — зелёный
            else color = Color.rgb(255, 60, 60);              // enemy — красный

            boxPaint.setColor(color);
            canvas.drawRect(left, top, right, bottom, boxPaint);

            // имя/дистанция (если есть 7-й элемент — имя)
            String label = String.format("%.0f m", dist);
            if (b.length >= 7 && b[6] != 0) label = "enemy " + label;
            textPaint.setColor(Color.WHITE);
            canvas.drawText(label, left, top - 6, textPaint);

            // линия вниз (snapline)
            Paint line = new Paint();
            line.setColor(color);
            line.setStrokeWidth(2f);
            line.setAntiAlias(true);
            canvas.drawLine(canvas.getWidth() / 2f, canvas.getHeight(), (left + right) / 2f, bottom, line);
        }
    }
}
