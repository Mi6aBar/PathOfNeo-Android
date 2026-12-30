package com.winlator.cmod;

import android.content.res.AssetManager;
import com.github.luben.zstd.ZstdInputStream;
import org.apache.commons.compress.archivers.tar.TarArchiveEntry;
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.SequenceInputStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;
import java.security.DigestInputStream;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Properties;
import java.util.function.IntConsumer;

// The small APK still uses the external installer. Both formats share a save directory.
final class NeoBundle {
    private static final String DIR = "neo-data/";
    private static final String INDEX = DIR+"game.properties";
    private static final long RESERVE = 3_000_000_000L; // Wine, file-system overhead and shader cache

    static boolean available(AssetManager assets) {
        try (InputStream ignored=assets.open(INDEX)) { return true; }
        catch (IOException absent) { return false; }
    }

    static boolean ready(File game) {
        return new File(game,"Matrix3.exe").isFile() && new File(game,"MatrixConfig.INI").isFile()
                && new File(game,"Levels").isDirectory();
    }

    private static InputStream parts(AssetManager assets,int count) throws IOException {
        if (count < 1 || count > 64) throw new IOException("Invalid part count");
        ArrayList<InputStream> inputs = new ArrayList<>();
        try {
            for (int i=0;i<count;i++)
                inputs.add(assets.open(DIR+i+".zst",AssetManager.ACCESS_STREAMING));
            return new SequenceInputStream(Collections.enumeration(inputs));
        } catch (IOException e) {
            for (InputStream input : inputs) input.close();
            throw e;
        }
    }

    // Commons Compress skips the padding after each entry. Hash those bytes too.
    private static final class VerifiedStream extends DigestInputStream {
        private final byte[] padding = new byte[8192];
        VerifiedStream(InputStream stream,MessageDigest digest) { super(stream,digest); }
        @Override public long skip(long n) throws IOException {
            long total=0;
            while (total<n) {
                int read=read(padding,0,(int)Math.min(padding.length,n-total));
                if (read<=0) break;
                total+=read;
            }
            return total;
        }
    }

    // Only the private staging directory belongs to this installer. Do not follow links.
    private static void discardStage(File file) throws IOException {
        if (Files.isDirectory(file.toPath(),LinkOption.NOFOLLOW_LINKS)) {
            File[] files=file.listFiles();
            if (files==null) throw new IOException("Cannot inspect staging directory");
            for (File child:files) discardStage(child);
        }
        Files.deleteIfExists(file.toPath());
    }

    static synchronized void unpack(AssetManager assets,File game,IntConsumer progress) throws Exception {
        if (ready(game)) return;
        if (Files.exists(game.toPath(),LinkOption.NOFOLLOW_LINKS))
            throw new IOException("Existing game directory is incomplete");
        File parent=game.getParentFile();
        Files.createDirectories(parent.toPath());
        File stage=new File(parent,".neo-unpack-v1");
        discardStage(stage);
        Properties index=new Properties();
        try (InputStream in=assets.open(INDEX)) { index.load(in); }
        long total=Long.parseLong(index.getProperty("bytes"));
        int count=Integer.parseInt(index.getProperty("entries"));
        int chunks=Integer.parseInt(index.getProperty("parts"));
        if (total<=0 || total>16_000_000_000L || count<=0) throw new IOException("Invalid index");
        if (parent.getUsableSpace()<total+RESERVE) throw new NoSpace();
        Path root=Files.createDirectory(stage.toPath());
        MessageDigest sha=MessageDigest.getInstance("SHA-256");
        long done=0;
        int seen=0, last=-1;
        byte[] buffer=new byte[256*1024];
        try {
            try (InputStream raw=parts(assets,chunks);
                 ZstdInputStream zstd=new ZstdInputStream(raw);
                 InputStream verified=new BufferedInputStream(new VerifiedStream(zstd,sha),256*1024);
                 TarArchiveInputStream tar=new TarArchiveInputStream(verified)) {
                TarArchiveEntry item;
                while ((item=tar.getNextTarEntry())!=null) {
                    Path path=root.resolve(item.getName()).normalize();
                    if (++seen>count || path.equals(root) || !path.startsWith(root) ||
                            item.isSymbolicLink() || item.isLink() || !item.isCheckSumOK())
                        throw new IOException("Invalid archive entry");
                    if (item.isDirectory()) { Files.createDirectories(path); continue; }
                    if (!item.isFile() || item.getSize()<0 || item.getSize()>total-done)
                        throw new IOException("Invalid game file");
                    Files.createDirectories(path.getParent());
                    try (OutputStream out=Files.newOutputStream(path,StandardOpenOption.CREATE_NEW,
                                                               StandardOpenOption.WRITE)) {
                        int n;
                        while ((n=tar.read(buffer))!=-1) {
                            out.write(buffer,0,n);
                            done+=n;
                            int percent=(int)(done*99/total);
                            if (percent!=last) { last=percent; progress.accept(percent); }
                        }
                    }
                }
                while (verified.read(buffer)!=-1) {} // Include any final tar block padding.
            }
            StringBuilder digest=new StringBuilder();
            for (byte b : sha.digest()) digest.append(Integer.toHexString((b&255)+256).substring(1));
            if (done!=total || seen!=count || !digest.toString().equals(index.getProperty("sha256"))
                    || !ready(stage)) throw new IOException("Game archive verification failed");
            Files.createDirectories(root.resolve("saved"));
            Files.createDirectories(root.resolve("SAVES"));
            if (game.exists()) throw new IOException("Game installed by another process");
            Files.move(root,game.toPath(),StandardCopyOption.ATOMIC_MOVE);
            progress.accept(100);
        } finally {
            if (stage.exists()) discardStage(stage);
        }
    }

    static final class NoSpace extends IOException {}
}
