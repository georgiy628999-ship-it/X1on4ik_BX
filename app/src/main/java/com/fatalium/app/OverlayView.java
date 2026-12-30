package com.fatalium.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.View;

public class OverlayView extends View {

    private final Paint boxPaint = new Paint();
    private final Paint textPaint = new Paint();
    private float[][] boxes = new float[0][];

    public OverlayView(Context context) {
        super(context);
        boxPaint.setStyle(Paint.Style.STROKE);
        boxPaint.setStrokeWidth(3f);
        boxPaint.setAntiAlias(true);

        textPaint.setStyle(Paint.Style.FILL);
        textPaint.setTextSize(28f);
        textPaint.setAntiAlias(true);

        setLayerType(LAYER_TYPE_SOFTWARE, null);
    }

    public void setBoxes(float[][] newBoxes) {
        this.boxes = newBoxes;
        postInvalidate();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (boxes == null || boxes.length == 0) return;

        final int cx = getWidth() / 2;
        final int ch = getHeight();

        for (float[] b : boxes) {
            if (b == null || b.length < 6) continue;
            float left = b[0], top = b[1], right = b[2], bottom = b[3];
            int team = (int) b[4];
            float dist = b[5];

            int color = (team == 1) ? Color.rgb(80, 255, 120) : Color.rgb(255, 60, 60);
            boxPaint.setColor(color);
            canvas.drawRect(left, top, right, bottom, boxPaint);

            // линия от низа экрана к цели
            Paint line = new Paint();
            line.setColor(color);
            line.setStrokeWidth(2f);
            line.setAntiAlias(true);
            canvas.drawLine(cx, ch, (left + right) / 2f, bottom, line);

            // дистанция
            String label = String.format("%.0f m", dist);
            textPaint.setColor(Color.WHITE);
            canvas.drawText(label, left, top - 6, textPaint);
        }
    }
}
