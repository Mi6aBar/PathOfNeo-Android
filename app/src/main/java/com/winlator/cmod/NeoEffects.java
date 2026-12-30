package com.winlator.cmod;

import android.content.Context;
import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.math.BigInteger;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Locale;

final class NeoEffects {
    private static String hash(byte[] bytes) {
        try {
            byte[] sum = MessageDigest.getInstance("SHA-256").digest(bytes);
            return String.format(Locale.ROOT,"%064x",new BigInteger(1,sum));
        } catch(NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    static void apply(Context context, File game, boolean light) throws IOException {
        File folder = new File(game,"common/Effects");
        int changed = 0, matched = 0;
        try (BufferedReader r = new BufferedReader(new InputStreamReader(
                context.getAssets().open("neo-effects.txt"),StandardCharsets.UTF_8))) {
            for (String line; (line=r.readLine())!=null;) {
                String[] row=line.split("[|]");
                File f=new File(folder,row[0]);
                if (!f.isFile()) continue;
                byte[] data=Files.readAllBytes(f.toPath());
                String digest=hash(data);
                String to=row[light?2:1], from=row[light?1:2];
                if (to.equals(digest)) { matched++; continue; }
                if (!from.equals(digest)) continue; // Leave other editions and user mods alone.
                ByteBuffer buf=ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN);
                for (int i=3;i<row.length;i+=3) {
                    buf.putFloat(Integer.parseInt(row[i]),Float.parseFloat(row[i+(light?2:1)]));
                }
                if (!to.equals(hash(data))) throw new IOException("Unexpected particle data");
                File temp=new File(folder,row[0]+".neo-tmp");
                Files.write(temp.toPath(),data);
                Files.move(temp.toPath(),f.toPath(),StandardCopyOption.ATOMIC_MOVE);
                changed++;
            }
        }
        Log.i("NeoEffects","light="+light+" changed="+changed+" unchanged="+matched);
    }
}
