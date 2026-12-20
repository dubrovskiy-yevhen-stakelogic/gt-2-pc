package io.github.gt2pc.quest;
import android.app.NativeActivity;
import android.os.Bundle;
import android.media.AudioManager;
import java.io.File;
import java.io.RandomAccessFile;
import java.nio.channels.FileLock;

public final class GT2Activity extends NativeActivity {
    public static volatile int packPercent;
    public static boolean downloadPack(String url, String path, String expected, long size) {
        packPercent = 0;
        try {
            java.net.URL source = new java.net.URL(url);
            for (int redirects = 0; redirects <= 5; redirects++) {
                javax.net.ssl.HttpsURLConnection c = (javax.net.ssl.HttpsURLConnection)source.openConnection();
                c.setConnectTimeout(20000);
                c.setReadTimeout(30000);
                c.setInstanceFollowRedirects(false);
                try {
                    int code = c.getResponseCode();
                    if (code >= 300 && code < 400) {
                        source = new java.net.URL(source, c.getHeaderField("Location"));
                        if (!"https".equals(source.getProtocol())) return false;
                        continue;
                    }
                    if (code != 200) return false;
                    java.security.MessageDigest hash = java.security.MessageDigest.getInstance("SHA-256");
                    long total = 0;
                    try (java.io.InputStream in = c.getInputStream();
                         java.io.FileOutputStream out = new java.io.FileOutputStream(path)) {
                        byte[] buffer = new byte[262144];
                        for (int n; (n = in.read(buffer)) != -1;) {
                            total += n;
                            if (total > size) return false;
                            packPercent = (int)(total * 99 / size);
                            hash.update(buffer, 0, n);
                            out.write(buffer, 0, n);
                        }
                    }
                    return total == size && new java.math.BigInteger(1, hash.digest()).equals(new java.math.BigInteger(expected, 16));
                } finally { c.disconnect(); }
            }
        } catch (Exception e) {
            android.util.Log.e("GT2", "HD pack download failed", e);
        }
        return false;
    }

    private RandomAccessFile saveGuard;
    private FileLock saveLock;
    @Override public void onCreate(Bundle state) {
        try {
            saveGuard = new RandomAccessFile(new File(getFilesDir(), "save-transfer.lock"), "rw");
            saveLock = saveGuard.getChannel().tryLock();
            if (saveLock == null) throw new IllegalStateException("A save transfer is in progress. Try again when it finishes.");
        } catch (Exception e) { throw new IllegalStateException("Cannot lock game saves", e); }
        super.onCreate(state);
        setVolumeControlStream(AudioManager.STREAM_MUSIC);
    }
    public void openRepository(String url) {
        runOnUiThread(() -> {
            try {
                startActivity(new android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse(url)));
            } catch (android.content.ActivityNotFoundException | SecurityException e) {
                android.widget.Toast.makeText(this, url, android.widget.Toast.LENGTH_LONG).show();
            }
        });
    }

    @Override public void onDestroy() {
        super.onDestroy();
        try { if (saveLock != null) saveLock.release(); if (saveGuard != null) saveGuard.close(); }
        catch (Exception ignored) { }
    }
}
