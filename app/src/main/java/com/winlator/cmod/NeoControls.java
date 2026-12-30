package com.winlator.cmod;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.os.FileObserver;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;

import com.winlator.cmod.xserver.Pointer;
import com.winlator.cmod.xserver.XKeycode;
import com.winlator.cmod.xserver.XServer;
import java.util.ArrayList;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import static com.winlator.cmod.xserver.XKeycode.*;
import static com.winlator.cmod.xserver.Pointer.Button.*;

/** A pointer owns its action from down to up. Camera drags never trigger buttons. */
final class NeoControls extends View {
    private static final int MINT=0xff8affbb, WHITE=0xfff1fff8;
    private static final Object SKIP = new Object(), MORE = new Object(), HIDE = new Object();
    private static final XKeycode[] MOVE={KEY_W,KEY_S,KEY_A,KEY_D};
    private static final XKeycode[] NAV={KEY_UP,KEY_DOWN,KEY_LEFT,KEY_RIGHT};
    private static final class Pad {
        final String text;
        final Object action;
        final float x,y,r;
        final boolean extra;
        int fingers;
        Pad(String label,Object binding,float cx,float cy,float radius,boolean extra) {
            text=label; action=binding; x=cx; y=cy; r=radius; this.extra=extra;
        }
    }
    private final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final ArrayList<Pad> buttons=new ArrayList<>();
    private final SparseArray<Pad> held=new SparseArray<>();
    private final XServer x;
    private final float opacity;
    private int camera=-1, stick=-1, directions;
    private float scale=1, sx,sy, dx,dy, lastX,lastY;
    private boolean expanded, hidden, movie, skipHeld;
    private final File movieState;
    private final FileObserver movieObserver;
    private final Runnable releaseSkip = () -> {
        if (skipHeld) key(KEY_ENTER,false);
        skipHeld=false;
    };

    NeoControls(XServerDisplayActivity host, XServer x) {
        super(host);
        this.x=x;
        movieState=new File(host.getFilesDir(),"games/Neo/scripts/neo-movie.state");
        movieObserver=new FileObserver(movieState.getParent(),FileObserver.CLOSE_WRITE) {
            @Override public void onEvent(int event,String path) {
                if(movieState.getName().equals(path)) post(NeoControls.this::syncMovie);
            }
        };
        opacity = new float[]{.84f,.52f,1f}[host.getSharedPreferences("neo",0).getInt("opacity",0)];
        p.setTextAlign(Paint.Align.CENTER);
        p.setTypeface(Typeface.create("sans-serif-condensed",Typeface.BOLD));
        setLayoutParams(new android.widget.FrameLayout.LayoutParams(-1,-1));
        setFocusable(false);
        setAlpha(opacity);
        setContentDescription("Сенсорное управление");
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        movieObserver.startWatching();
        syncMovie();
    }

    private void syncMovie() {
        boolean playing=false;
        try(FileInputStream in=new FileInputStream(movieState)) { playing=in.read()=='1'; }
        catch(IOException ignored) { /* Default to game controls. */ }
        if (movie!=playing) {
            releaseAll();
            movie=playing;
            invalidate();
        }
    }

    private void add(String label,Object binding,float cx,float cy,float r) {
        buttons.add(new Pad(label,binding,cx,cy,r,false));
    }
    private void extra(String label,Object binding,float cx,float cy) {
        buttons.add(new Pad(label,binding,cx,cy,23,true));
    }

    @Override protected void onSizeChanged(int width,int height,int oldW,int oldH) {
        releaseAll();
        scale=Math.min(height/420f,width/720f);
        float w=width/scale, h=height/scale;
        buttons.clear();
        sx=109; sy=h-104;
        add("II",KEY_ESC,47,42,23);
        add("OK",KEY_ENTER,103,42,23);
        add("···",MORE,159,42,23);
        add("◉",HIDE,w-44,42,21);
        add("ПРОПУСК",SKIP,w-112,42,30);
        add("ФОКУС",KEY_SHIFT_L,86,sy-120,33);
        add("ОТНЯТЬ",KEY_Q,160,sy-105,27);
        add("ДЕЙСТ.",KEY_TAB,w-64,h-239,29);
        add("ОРУЖ.",KEY_F,w-139,h-229,27);
        add("СПЕЦ.",BUTTON_RIGHT,w-86,h-164,35);
        add("УКЛОН",KEY_CTRL_L,w-161,h-144,32);
        add("УДАР",BUTTON_LEFT,w-78,h-76,43);
        add("ПРЫЖОК",KEY_SPACE,w-171,h-65,36);
        extra("3  ‹",KEY_3,219,42);
        extra("4  ›",KEY_4,273,42);
        extra("СМЕНА",KEY_2,327,42);
        extra("БРОС.",KEY_T,381,42);
        extra("КОД",KEY_C,435,42);
        extra("−",BUTTON_SCROLL_DOWN,489,42);
        extra("+",BUTTON_SCROLL_UP,543,42);
        extra("СБРОС",KEY_KP_MULTIPLY,597,42);
    }

    private boolean visible(Pad a) {
        if (a.action==HIDE) return true;
        if (hidden) return false;
        if (movie) return a.action==SKIP;
        return a.action!=SKIP && (!a.extra || expanded);
    }

    private void circle(Canvas c,float cx,float cy,float r,int fill,int border,float line) {
        p.setStyle(Paint.Style.FILL);
        p.setColor(fill);
        c.drawCircle(cx,cy,r,p);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(line);
        p.setColor(border);
        c.drawCircle(cx,cy,r,p);
        p.setStyle(Paint.Style.FILL);
    }

    @Override protected void onDraw(Canvas c) {
        c.scale(scale,scale);
        if (!hidden && !movie) {
            circle(c,sx,sy,68,0x65102018,0x9ca3c7b3,1.3f);
            for (int i=0;i<4;i++) {
                p.setColor(0xa6c8efda);
                c.drawRoundRect(sx-3,sy-60,sx+3,sy-51,2,2,p);
                c.rotate(90,sx,sy);
            }
            circle(c,sx+dx,sy+dy,30,stick<0?0x99547864:0xc951ac78,MINT,1.5f);
        }
        for (Pad a:buttons) {
            if (!visible(a)) continue;
            boolean main=a.action==BUTTON_LEFT || a.action==KEY_SHIFT_L;
            boolean active=a.fingers>0 || (a.action==MORE && expanded);
            circle(c,a.x,a.y,a.r,active?0xde8affbb:main?0x98304b3c:0x87111f18,
                    active?WHITE:main?MINT:0xb8c3dace,main?1.8f:1.15f);
            p.setColor(active?0xff042112:main?MINT:WHITE);
            p.setTextSize(a.text.length()<=2?17:a.r>=40?16:a.r<26?11:13);
            float maxWidth=a.r*1.72f;
            float length=p.measureText(a.text);
            if(length>maxWidth) p.setTextSize(p.getTextSize()*maxWidth/length);
            c.drawText(a.text,a.x,a.y-(p.ascent()+p.descent())*.5f,p);
        }
    }

    private void key(XKeycode code,boolean down) {
        if(down) x.injectKeyPress(code); else x.injectKeyRelease(code);
    }
    private void action(Pad a, boolean down) {
        if (a.action==SKIP) {
            // Louie's InputSelect needs to see Enter for at least one 30 Hz tick.
            if (down && movie && !skipHeld) {
                skipHeld=true;
                key(KEY_ENTER,true);
                postDelayed(releaseSkip,150);
            }
        } else if(a.action instanceof XKeycode) key((XKeycode)a.action,down);
        else if(a.action instanceof Pointer.Button) {
            Pointer.Button b=(Pointer.Button)a.action;
            if(down) x.injectPointerButtonPress(b); else x.injectPointerButtonRelease(b);
        } else if(a.action==MORE && down) expanded=!expanded;
        else if(a.action==HIDE && down) hidden=!hidden;
    }

    private void moveStick(float ax,float ay) {
        float length=(float)Math.hypot(ax,ay);
        float ratio=Math.max(1,length/42);
        dx=ax/ratio; dy=ay/ratio;
        float dead=Math.max(12f,.385f*length);
        int next=(ay < -dead?1:0)|(ay > dead?2:0)|(ax < -dead?4:0)|(ax > dead?8:0);
        for(int i=0;i<4;i++) {
            int mask=1<<i;
            if(((next^directions)&mask)==0) continue;
            boolean pressed=(next&mask)!=0;
            key(MOVE[i],pressed);
            key(NAV[i],pressed);
        }
        directions=next;
        invalidate();
    }

    private void down(int id,float px,float py) {
        for(Pad a:buttons) {
            if(visible(a) && Math.hypot(px-a.x,py-a.y)<=a.r+3) {
                held.put(id,a);
                if(a.fingers++==0) action(a,true);
                invalidate();
                return;
            }
        }
        if(movie) return;
        if(!hidden && stick<0 && Math.hypot(px-sx,py-sy)<92) {
            stick=id;
            moveStick(px-sx,py-sy);
        } else if(camera<0) {
            camera=id;
            lastX=px; lastY=py;
        }
    }

    private void up(int id) {
        if(id==stick) {stick=-1; moveStick(0,0);}
        if(id==camera) camera=-1;
        Pad a=held.get(id);
        if(a!=null) {
            held.remove(id);
            if(--a.fingers==0) action(a,false);
            invalidate();
        }
    }

    private void releaseAll() {
        removeCallbacks(releaseSkip);
        releaseSkip.run();
        while(held.size()>0) up(held.keyAt(0));
        if(stick>=0) up(stick);
        if(camera>=0) up(camera);
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        int i=event.getActionIndex();
        switch(event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                getParent().requestDisallowInterceptTouchEvent(true);
                releaseAll();

                // fall through
            case MotionEvent.ACTION_POINTER_DOWN:
                down(event.getPointerId(i),event.getX(i)/scale,event.getY(i)/scale);
                break;
            case MotionEvent.ACTION_MOVE:
                int s=event.findPointerIndex(stick);
                if(s>=0) moveStick(event.getX(s)/scale-sx,event.getY(s)/scale-sy);
                int k=event.findPointerIndex(camera);
                if(k>=0) {
                    int mx=Math.round((event.getX(k)/scale-lastX)*1.75f);
                    int my=Math.round((event.getY(k)/scale-lastY)*1.75f);
                    if(mx!=0 || my!=0) x.injectPointerMoveDelta(mx,my);
                    lastX+=mx/1.75f; lastY+=my/1.75f;
                }
                break;
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_UP:
                up(event.getPointerId(i));
                break;
            case MotionEvent.ACTION_CANCEL: releaseAll(); break;
        }
        return true;
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if(!focus) releaseAll();
    }
    @Override protected void onDetachedFromWindow() {
        movieObserver.stopWatching();
        releaseAll();
        super.onDetachedFromWindow();
    }
}

