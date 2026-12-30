package com.winlator.cmod;

import android.app.Instrumentation;
import android.os.Bundle;
import android.util.Log;
import java.io.File;
import java.nio.file.Files;

/** Separate, disposable package. Runs the exact game installer without opening the game. */
public final class PackCheck extends Instrumentation {
    @Override public void onCreate(Bundle args) { super.onCreate(args); start(); }

    @Override public void onStart() {
        Bundle result=new Bundle();
        try {
            android.content.Context c=getTargetContext();
            File game=new File(c.getFilesDir(),"games/Neo");
            if (!c.getPackageName().equals("com.winlator.neo.packcheck") || game.exists())
                throw new IllegalStateException("Expected a fresh test installation");
            long start=android.os.SystemClock.elapsedRealtime();
            if (!NeoBundle.available(c.getAssets())) throw new IllegalStateException("Missing bundle");
            NeoBundle.unpack(c.getAssets(),game,p -> {
                if (p%10==0) Log.i("NeoPackCheck","progress "+p);
            });
            File save=new File(game,"saved/check");
            Files.write(save.toPath(),new byte[]{42});
            NeoBundle.unpack(c.getAssets(),game,p -> { throw new AssertionError("Reinstalled"); });
            if (Files.readAllBytes(save.toPath())[0]!=42 || !NeoBundle.ready(game))
                throw new AssertionError("Save or game check failed");
            result.putString("result","OK: verified archive and retained save in "+(android.os.SystemClock.elapsedRealtime()-start)+" ms");
            finish(-1,result);
        } catch(Throwable e) {
            result.putString("error",Log.getStackTraceString(e));
            finish(0,result);
        }
    }
}
