package com.winlator.cmod;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.util.Log;
import android.view.Display;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import com.winlator.cmod.container.Container;
import com.winlator.cmod.container.ContainerManager;
import com.winlator.cmod.contents.ContentsManager;
import com.winlator.cmod.core.AppUtils;
import com.winlator.cmod.xenvironment.ImageFs;
import com.winlator.cmod.xenvironment.ImageFsInstaller;

import org.json.JSONObject;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;


final class NeoHome {
    private static final String[] RES = {"1152x528", "1440x660", "1744x800", "1040x480", "800x600"};
    private static final int[] RATES = {30,60,90,120,144,180,185};

    static int limit(Activity host) {
        int value = host.getSharedPreferences("neo",0).getInt("limit",120);
        for (int rate : RATES) if (rate == value) return value;
        return 120;
    }

    private static final int GREEN = 0xff88ffb6, LIGHT = 0xffe6f4ec, GREY = 0xff9cb7ab;
    private static final String WINE = "proton-9.0-arm64ec";
    private final MainActivity host;
    private final File game;
    private final SharedPreferences prefs;
    private TextView status, play;
    private boolean busy;

    NeoHome(MainActivity host) {
        this.host = host;
        game = new File(host.getFilesDir(), "games/Neo");
        prefs = host.getSharedPreferences("neo", 0);
    }

    static int highRefresh(Activity a) {
        Display d = a.getWindowManager().getDefaultDisplay();
        Display.Mode active = d.getMode(), best = null;
        int target = limit(a);
        int penalty = Integer.MAX_VALUE;
        for (Display.Mode m : d.getSupportedModes()) {
            if (m.getPhysicalWidth()!=active.getPhysicalWidth() || m.getPhysicalHeight()!=active.getPhysicalHeight()) continue;
            int hz = Math.round(m.getRefreshRate());
            int score = hz < target ? 10000+target-hz : (hz%target==0 ? 0 : 1000)+hz-target;
            if (score < penalty) { penalty=score; best=m; }
        }
        if (best == null) return Math.round(active.getRefreshRate());
        WindowManager.LayoutParams p = a.getWindow().getAttributes();
        p.preferredDisplayModeId = best.getModeId();
        p.preferredRefreshRate = best.getRefreshRate();
        a.getWindow().setAttributes(p);
        return Math.round(best.getRefreshRate());
    }

    private void rateSelector(LinearLayout parent) {
        TextView summary = label(parent,"",12,GREY,33);
        LinearLayout row = new LinearLayout(host);
        parent.addView(row,new LinearLayout.LayoutParams(-1,dp(41)));
        Runnable update = () -> {
            int target = limit(host);
            summary.setText("До "+target+" FPS     /     Запрос "+highRefresh(host)+" Гц");
            for (int i=0;i<row.getChildCount();i++) {
                boolean selected = RATES[i]==target;
                TextView t = (TextView)row.getChildAt(i);
                t.setBackground(box(selected ? GREEN : 0xff10241c, selected ? GREEN : 0xff31513e));
                t.setTextColor(selected ? 0xff07130e : LIGHT);
                t.setSelected(selected);
            }
        };
        for (int rate : RATES) {
            TextView t = new TextView(host);
            t.setText(Integer.toString(rate));
            t.setGravity(Gravity.CENTER);
            t.setTypeface(Typeface.DEFAULT_BOLD);
            t.setTextSize(13);
            t.setContentDescription(rate+" FPS");
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0,-1,1);
            if (row.getChildCount()>0) lp.setMarginStart(dp(4));
            row.addView(t,lp);
            t.setOnClickListener(v -> {
                if (busy) return;
                prefs.edit().putInt("limit",rate).apply();
                update.run();
            });
        }
        update.run();
        label(parent,"",1,GREY,8);
    }

    private int dp(int value) { return Math.round(value * host.getResources().getDisplayMetrics().density); }
    private TextView label(LinearLayout parent, String text, int size, int color, int h) {
        TextView t = new TextView(host);
        t.setGravity(Gravity.CENTER_VERTICAL);
        t.setText(text);
        t.setTextSize(size);
        t.setTextColor(color);
        parent.addView(t, new LinearLayout.LayoutParams(-1, dp(h)));
        return t;
    }

    private GradientDrawable box(int bg, int stroke) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(bg);
        g.setCornerRadius(dp(10));
        g.setStroke(dp(1), stroke);
        return g;
    }

    private void choice(LinearLayout parent, String name, String key, String... values) {
        TextView t = label(parent, "", 14, LIGHT, 43);
        t.setBackground(box(0xff10241c, 0xff234335));
        t.setPadding(dp(13), 0, dp(13), 0);
        Runnable update = () -> {
            String value = values[prefs.getInt(key,0)];
            t.setText(name + "    " + value + "   ›");
        };
        update.run();
        t.setOnClickListener(v -> {
            if (busy) return;
            prefs.edit().putInt(key, (prefs.getInt(key, 0)+1)%values.length).apply();
            update.run();
        });
        label(parent, "", 1, GREY, 5);
    }

    void open() {
        AppUtils.hideSystemUI(host);
        highRefresh(host);
        ScrollView scroll = new ScrollView(host);
        scroll.setFillViewport(true);
        scroll.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xff102f20, 0xff07130f, 0xff060b0a}));
        LinearLayout row = new LinearLayout(host);
        row.setPadding(dp(42), dp(14), dp(42), dp(14));
        row.setGravity(Gravity.CENTER_VERTICAL);
        scroll.addView(row);
        LinearLayout left = new LinearLayout(host);
        left.setOrientation(LinearLayout.VERTICAL);
        left.setPadding(0,0,dp(35),0);
        LinearLayout right = new LinearLayout(host);
        right.setOrientation(LinearLayout.VERTICAL);
        row.addView(left, new LinearLayout.LayoutParams(0,-2,1.05f));
        row.addView(right, new LinearLayout.LayoutParams(0,-2,1));
        label(left, "T H E    M A T R I X", 14, GREEN, 30).setTypeface(Typeface.MONOSPACE);
        TextView title = label(left, "PATH OF NEO", 34, LIGHT, 56);
        title.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD));
        status = label(left, "Стик — движение. Свайп — камера и прицеливание.", 13, GREY, 50);
        play = label(left, "ИГРАТЬ   ▶", 17, 0xff07130e, 54);
        play.setGravity(Gravity.CENTER);
        play.setTypeface(Typeface.DEFAULT_BOLD);
        play.setBackground(box(GREEN, GREEN));
        play.setOnClickListener(v -> start());
        rateSelector(left);
        choice(left, "Заставки", "intro", "Пропускать", "Показывать");
        choice(left, "Пыль и обломки", "debris", "Меньше", "Оригинал");
        label(right, "НАСТРОЙКИ", 13, GREEN, 36).setLetterSpacing(.12f);
        choice(right, "Разрешение", "resolution", RES);
        choice(right, "Графика", "quality", "Быстрая", "Средняя", "Высокая");
        choice(right, "Счётчик FPS", "fps", "Вкл.", "Выкл.");
        choice(right, "Кнопки", "opacity", "Обычные", "Прозрачные", "Яркие");
        choice(right, "Звук", "audio", "PulseAudio + OpenAL", "ALSA", "ALSA Reflector", "PulseAudio + Wine");
        choice(right, "Процессор", "engine", "Быстрый", "FEX", "Совместимый");
        choice(right, "DXVK", "dxvk", "2.4.1", "1.10.3");
        host.setContentView(scroll);
        if (!NeoBundle.ready(game)) {
            if (NeoBundle.available(host.getAssets())) {
                status.setText("Игра внутри APK. Для первого запуска нужно ещё 8 ГБ свободного места.");
                play.setText("РАСПАКОВАТЬ И ИГРАТЬ   ▶");
            } else status.setText("Нужны данные игры и Matrix3.exe. Установите их через ADB.");
        }
    }

    private void fail(String text) {
        busy = false;
        play.setText("ПОВТОРИТЬ");
        status.setText(text);
    }

    private void start() {
        if (busy) return;
        if (!NeoBundle.ready(game)) {
            if (!NeoBundle.available(host.getAssets())) return;
            busy=true;
            play.setKeepScreenOn(true);
            play.setText("РАСПАКОВКА   0%");
            status.setText("Установка игры из APK. Оставьте приложение открытым.");
            new Thread(() -> {
                try {
                    NeoBundle.unpack(host.getAssets(), game, percent -> host.runOnUiThread(() ->
                        play.setText(percent==99 ? "ПРОВЕРКА ФАЙЛОВ…" : "РАСПАКОВКА   "+percent+"%")));
                    host.runOnUiThread(() -> {
                        if (host.isFinishing() || host.isDestroyed()) return;
                        play.setKeepScreenOn(false);
                        busy=false;
                        status.setText("Игра распакована. Подготовка первого запуска…");
                        start();
                    });
                } catch (Exception | LinkageError error) {
                    Log.e("Neo","Embedded game installation",error);
                    host.runOnUiThread(() -> {
                        play.setKeepScreenOn(false);
                        fail(error instanceof NeoBundle.NoSpace ? "Освободите 8 ГБ на телефоне и повторите."
                            : game.exists() ? "Обнаружена неполная папка игры. Файлы оставлены без изменений."
                            : "Ошибка распаковки. Проверьте APK и свободное место.");
                    });
                }
            },"NeoInstall").start();
            return;
        }
        busy = true;
        play.setText("ПОДГОТОВКА…");
        ImageFsInstaller.installIfNeeded(host, () -> {
            if (host.isFinishing() || host.isDestroyed()) return;
            ImageFs fs = ImageFs.find(host);
            if (!fs.isValid() || !new File(fs.getRootDir(), "opt/"+WINE+"/bin/wine").exists()) {
                fail("Не удалось установить Wine. Проверьте свободное место и сборку APK.");
                return;
            }
            ContainerManager manager = new ContainerManager(host);
            Container c = manager.getContainerById(1);
            if (c != null) { launch(c); return; }
            ContentsManager cm = new ContentsManager(host);
            cm.syncContents();
            try {
                JSONObject options = new JSONObject().put("wineVersion", WINE)
                        .put("name","Path of Neo").put("wincomponents",Container.DEFAULT_WINCOMPONENTS);
                manager.createContainerAsync(options, cm, this::launch);
            } catch (Exception e) {
                Log.e("Neo","Initialisation", e);
                fail("Не удалось создать окружение игры.");
            }
        });
    }

    // Hide only the publisher logos. Keep story videos, tutorials and menu loops intact.
    private void startupMovies(boolean skip) throws java.io.IOException {
        File movies = new File(game,"Movies");
        for (String file : new String[]{"Atari.sfd", "Shiny.sfd", "WB_Green.sfd", "wb_logo.sfd", "thx_logo.sfd"}) {
            File normal = new File(movies, file);
            File hidden = new File(movies, file+".neo-disabled");
            File from = skip ? normal : hidden;
            File to = skip ? hidden : normal;
            if (from.isFile() && !to.exists()) Files.move(from.toPath(),to.toPath());
        }
    }

    private void launch(Container c) {
        if (host.isFinishing() || host.isDestroyed()) return;
        if (c == null) { fail("Не удалось подготовить окружение Wine."); return; }
        boolean light = prefs.getInt("debris",0)==0;
        new Thread(() -> {
            try {
                NeoEffects.apply(host,game,light);
                if (prefs.getInt("audio",0)==0) {
                    importAsset("neo-audio/dsoal-aldrv.dll",new File(game,"dsoal-aldrv.dll"));
                    importAsset("neo-audio/dsound.dll",new File(game,"dsound.dll"));
                    Files.write(new File(game,"alsoft.ini").toPath(),Arrays.asList(
                            "[general]", "drivers = wasapi,winmm", "channels = stereo", "resampler = linear",
                            "stereo-encoding = basic", "period_size = 512", "periods = 4"));
                }
                host.runOnUiThread(() -> runGame(c));
            } catch (Exception e) {
                Log.e("Neo","Particle settings",e);
                host.runOnUiThread(() -> fail("Не удалось подготовить эффекты и звук."));
            }
        },"NeoEffects").start();
    }

    private void importAsset(String name,File destination) throws java.io.IOException {
        File temp = new File(destination.getParent(),destination.getName()+".neo-tmp");
        try (java.io.InputStream stream = host.getAssets().open(name)) {
            Files.copy(stream,temp.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        }
        Files.move(temp.toPath(),destination.toPath(),java.nio.file.StandardCopyOption.ATOMIC_MOVE);
    }

    private void runGame(Container c) {
        if (host.isFinishing() || host.isDestroyed()) return;
        try {
            startupMovies(prefs.getInt("intro",0)==0);
            boolean wide = new File(game,"dinput8.dll").isFile() &&
                    new File(game,"scripts/TheMatrixPathOfNeo.WidescreenFix.asi").isFile();
            int gameFps = wide ? limit(host) : 30;
            int r = wide ? prefs.getInt("resolution", 0) : 4;
            if (wide) {
                File plugin = new File(game,"scripts/zzz_MatrixSFDFrameRateFix.asi");
                importAsset("neo-timing.asi",plugin);
                Files.write(new File(game,"scripts/neo-movie.state").toPath(),new byte[]{'0'});
                String[] wh = RES[r].split("x");
                Files.write(new File(game,"scripts/TheMatrixPathOfNeo.WidescreenFix.ini").toPath(),
                        Arrays.asList("[MAIN]", "ResX = "+wh[0], "ResY = "+wh[1],
                                "FixHud = 1", "FixFrameRate = 1", "FrameRate = "+gameFps));
            }
            File ini = new File(game,"MatrixConfig.INI");
            String data = new String(Files.readAllBytes(ini.toPath()), StandardCharsets.ISO_8859_1);
            data = data.replaceFirst("(?im)^RESOLUTION[ ]*=[ ]*\\d+", "RESOLUTION =1")
                    .replaceFirst("(?im)^QUALITY[ ]*=[ ]*\\d+", "QUALITY ="+new int[]{2,5,9}[prefs.getInt("quality",0)]);
            data = data.replaceFirst("(?im)^COMPILE_SHADERS[ ]*=[ ]*\\d+", "COMPILE_SHADERS =0");
            Files.write(ini.toPath(),data.getBytes(StandardCharsets.ISO_8859_1));
            String version = prefs.getInt("dxvk",0)==0 ? "2.4.1" : "1.10.3";
            c.setScreenSize(RES[r]);
            c.setDrives("D:"+game.getParent());
            c.setLC_ALL("ru_RU.UTF-8");
            c.setGraphicsDriver("wrapper-v2");
            c.setGraphicsDriverConfig("version=System;blacklistedExtensions=;maxDeviceMemory=0;adrenotoolsTurnip=0;frameSync=Normal");
            c.setDXWrapper("dxvk");
            c.setDXWrapperConfig("version="+version+",framerate="+gameFps+",maxDeviceMemory=0,async=0,asyncCache=0");
            int engine=prefs.getInt("engine",0);
            c.setEmulator(engine==1 ? "FEXCore" : "WowBox64");
            int audio=prefs.getInt("audio",0);
            c.setAudioDriver(new String[]{"pulseaudio","alsa","alsa-reflector","pulseaudio"}[audio]);
            c.setFullscreenStretched(wide && r!=4);
            c.setShowFPS(false);
            c.setBox64Preset("COMPATIBILITY");
            int cores = Runtime.getRuntime().availableProcessors();
            // The PC executable pins its main thread to CPU 0. On this OnePlus the
            // five faster cores are 3..7. Keep Android's scheduler in control within that set.
            boolean pyb = cores == 8 && android.os.Build.VERSION.SDK_INT >= 31
                    && "SM8975".equals(android.os.Build.SOC_MODEL);
            int mask = pyb ? 248 : (1 << Math.min(cores,15)) - 1;
            String affinity = "WINEOVERRIDEAFFINITYMASK="+mask+" ";
            // Retain small blocks and x87 double precision for the game timers.
            // CALLRET on this Wine build can hang the 1.0 executable at startup.
            String cpu = engine==0 ? "BOX64_DYNAREC_SAFEFLAGS=1 BOX64_DYNAREC_FASTNAN=1 "
                    + "BOX64_DYNAREC_FASTROUND=1 BOX64_DYNAREC_STRONGMEM=0 BOX64_DYNAREC_CALLRET=0 " : "";
            String drivers = (wide ? "dinput8=n,b;" : "") + (audio==0 ? "dsound=n,b" : "dsound=b");
            String quiet = BuildConfig.DEBUG ? "" : "BOX64_LOG=0 BOX64_NOBANNER=1 DXVK_LOG_LEVEL=none ";
            c.setEnvVars(affinity + cpu + quiet + "WINEDLLOVERRIDES="+drivers+" "
                    + "PULSE_LATENCY_MSEC=80 WINEESYNC=1 MESA_SHADER_CACHE_DISABLE=false MESA_SHADER_CACHE_MAX_SIZE=512MB MANGOHUD=0 DXVK_HUD="
                    + (prefs.getInt("fps",0)==0 ? "fps" : "0"));
            c.saveData();
            File shortcut = new File(host.getFilesDir(),"Neo.desktop");
            Files.write(shortcut.toPath(), Arrays.asList("[Desktop Entry]", "Name=Path of Neo",
                    "Exec=wine D:/Neo/Matrix3.exe","StartupWMClass=matrix3.exe","[Extra Data]","container_id="+c.id));
            Intent intent = new Intent(host, XServerDisplayActivity.class);
            intent.putExtra("container_id",c.id);
            intent.putExtra("shortcut_path",shortcut.getPath());
            intent.putExtra("shortcut_name","Path of Neo");
            host.startActivity(intent);
            host.finish();
        } catch (Exception e) {
            Log.e("Neo","Game start", e);
            fail("Ошибка запуска. Проверьте файлы игры.");
        }
    }
}


