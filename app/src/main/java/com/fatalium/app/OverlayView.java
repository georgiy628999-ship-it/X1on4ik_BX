package com.fatalium.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.View;

public class OverlayView extends View {

    private final Paint paint = new Paint();
    private float[][] boxes = new float[0][];

    public OverlayView(Context context) {
        super(context);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(4f);
        paint.setColor(Color.RED);
        paint.setAntiAlias(true);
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
            if (b == null || b.length < 5) continue;
            float x = b[0], y = b[1], w = b[2], h = b[3];
            canvas.drawRect(x, y, x + w, y + h, paint);
            paint.setColor(Color.WHITE);
            paint.setTextSize(28f);
            canvas.drawText("ENEMY", x, y - 8, paint);
            paint.setColor(Color.RED);
            canvas.drawLine(x, y, x + w, y + h, paint);
            canvas.drawLine(x + w, y, x, y + h, paint);
        }
    }
}
