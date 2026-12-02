package app.stremioorigin.tv;

import android.media.MediaCodec;
import android.media.MediaCodecList;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/* etapa-101: how far the dubbed file's sound is from the picture's own, found by ear: the music and the effects are the
   same in both (only the voices differ), so the beats of the low end (< 250 Hz) and of the hiss (> 5 kHz) of a stretch of
   the original are looked for in a longer stretch of the dubbed file. The original's own sound is decoded here (never
   played); the answer is the time to add to the picture's moment to find the same moment in the dubbed file. */
final class DubSync {
    static final long FAIL = Long.MIN_VALUE;
    static volatile String why = ""; static volatile float score;
    private static final int FPS = 100; /* 10 ms frames */

    /* the lag in µs (the same sound is `lag` later in the dubbed file), or FAIL (why says why) */
    static long find(String picUrl, String dubUrl, long atUs, long deadlineMs) {
        why = ""; score = 0;
        long aFrom = atUs, aLen = 45_000_000L, search = 40_000_000L;
        long bFrom = Math.max(0, aFrom - search), bLen = aFrom - bFrom + aLen + search;
        float[][] a = envelope(picUrl, false, aFrom, aLen, deadlineMs); if (a == null) { why = "original: " + why; return FAIL; }
        float[][] b = envelope(dubUrl, true, bFrom, bLen, deadlineMs); if (b == null) { why = "dubbed: " + why; return FAIL; }
        float[] la = onsets(a[0]), ha = onsets(a[1]), lb = onsets(b[0]), hb = onsets(b[1]);
        int na = la.length, nb = lb.length; if (na < FPS * 20 || nb < na + FPS) { why = "too little sound (" + na + "/" + nb + ")"; return FAIL; }
        int lags = nb - na + 1; float[] c = new float[lags];
        double ea = dot(la, 0, la, 0, na) + dot(ha, 0, ha, 0, na); if (ea <= 0) { why = "silent"; return FAIL; }
        /* the dubbed stretch's energy under the window, kept as it slides */
        double eb = 0; for (int i = 0; i < na; i++) eb += lb[i] * lb[i] + hb[i] * hb[i];
        for (int j = 0; j < lags; j++) {
            if (System.currentTimeMillis() > deadlineMs) { why = "took too long"; return FAIL; }
            double s = dot(la, 0, lb, j, na) + dot(ha, 0, hb, j, na);
            c[j] = eb > 0 ? (float) (s / Math.sqrt(ea * eb)) : 0;
            if (j + na < nb) eb += lb[j + na] * lb[j + na] + hb[j + na] * hb[j + na] - lb[j] * lb[j] - hb[j] * hb[j];
        }
        int best = 0; for (int j = 1; j < lags; j++) if (c[j] > c[best]) best = j;
        float second = 0; for (int j = 0; j < lags; j++) if (Math.abs(j - best) > FPS / 2 && c[j] > second) second = c[j];
        double frac = 0; if (best > 0 && best < lags - 1) { double y0 = c[best - 1], y1 = c[best], y2 = c[best + 1], den = y0 - 2 * y1 + y2; if (den < 0) frac = 0.5 * (y0 - y2) / den; } /* (between two frames) */
        long lag = bFrom + (long) ((best + frac) * (1_000_000L / FPS)) - aFrom; score = c[best];
        MainActivity.log("[dub-sync] best " + String.format(java.util.Locale.ROOT, "%.3f", c[best]) + " at " + lag / 1000 + " ms, next " + String.format(java.util.Locale.ROOT, "%.3f", second));
        if (c[best] < 0.18f || c[best] < second * 1.2f) { why = String.format(java.util.Locale.ROOT, "no clear match (%.2f vs %.2f)", c[best], second); return FAIL; }
        return lag;
    }

    private static double dot(float[] x, int xo, float[] y, int yo, int n) { double s = 0; for (int i = 0; i < n; i++) s += x[xo + i] * y[yo + i]; return s; }
    /* rises of loudness (log energy, half-wave), zero mean and unit spread */
    private static float[] onsets(float[] e) {
        int n = e.length; float[] o = new float[n]; float prev = (float) Math.log(1e-9 + (n > 0 ? e[0] : 0));
        for (int i = 0; i < n; i++) { float l = (float) Math.log(1e-9 + e[i]); float d = l - prev; o[i] = d > 0 ? d : 0; prev = l; }
        double m = 0; for (float v : o) m += v; m /= Math.max(1, n); double sd = 0; for (int i = 0; i < n; i++) { o[i] -= (float) m; sd += o[i] * o[i]; }
        sd = Math.sqrt(sd / Math.max(1, n)); if (sd > 0) for (int i = 0; i < n; i++) o[i] /= (float) sd;
        return o;
    }

    /* the energy of the low and the high band, per 10 ms, of [fromUs, fromUs + lenUs) of the file's sound */
    private static float[][] envelope(String url, boolean dubbed, long fromUs, long lenUs, long deadlineMs) {
        MediaExtractor ex = new MediaExtractor(); MediaCodec dec = null;
        try {
            ex.setDataSource(url, new java.util.HashMap<String, String>());
            MediaCodecList cl = new MediaCodecList(MediaCodecList.ALL_CODECS);
            int track = -1, ts = -1; MediaFormat tf = null; String codec = null;
            for (int i = 0; i < ex.getTrackCount(); i++) {
                MediaFormat f = ex.getTrackFormat(i); String m = f.getString(MediaFormat.KEY_MIME); if (m == null || !m.startsWith("audio/")) continue;
                String c; try { c = cl.findDecoderForFormat(f); } catch (Exception e) { c = null; } if (c == null) continue;
                String l = f.containsKey(MediaFormat.KEY_LANGUAGE) ? String.valueOf(f.getString(MediaFormat.KEY_LANGUAGE)) : "";
                boolean pt = l.startsWith("pt") || l.startsWith("por");
                int sc = dubbed ? (pt ? 3 : 1) : (pt ? 1 : 2);
                if (sc > ts) { ts = sc; track = i; tf = f; codec = c; }
            }
            if (track < 0) { why = "no sound this TV decodes"; return null; }
            ex.selectTrack(track); ex.seekTo(fromUs, MediaExtractor.SEEK_TO_PREVIOUS_SYNC);
            dec = MediaCodec.createByCodecName(codec); dec.configure(tf, null, null, 0); dec.start();
            int sr = tf.getInteger(MediaFormat.KEY_SAMPLE_RATE), ch = tf.getInteger(MediaFormat.KEY_CHANNEL_COUNT); boolean flt = false;
            int n = (int) (lenUs / (1_000_000L / FPS)); float[] lo = new float[n], hi = new float[n]; int last = -1;
            double lp1 = 0, lp2 = 0; MediaCodec.BufferInfo bi = new MediaCodec.BufferInfo(); boolean inEnd = false;
            for (;;) {
                if (System.currentTimeMillis() > deadlineMs) { why = "took too long"; return null; }
                if (!inEnd) { int ii = dec.dequeueInputBuffer(10_000); if (ii >= 0) { ByteBuffer ib = dec.getInputBuffer(ii); int sz = ex.readSampleData(ib, 0);
                    if (sz < 0 || ex.getSampleTime() > fromUs + lenUs + 1_000_000L) { dec.queueInputBuffer(ii, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); inEnd = true; }
                    else { dec.queueInputBuffer(ii, 0, sz, ex.getSampleTime(), 0); ex.advance(); } } }
                int oi = dec.dequeueOutputBuffer(bi, 10_000);
                if (oi == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) { MediaFormat of = dec.getOutputFormat(); sr = of.getInteger(MediaFormat.KEY_SAMPLE_RATE); ch = of.getInteger(MediaFormat.KEY_CHANNEL_COUNT);
                    flt = of.containsKey(MediaFormat.KEY_PCM_ENCODING) && of.getInteger(MediaFormat.KEY_PCM_ENCODING) == android.media.AudioFormat.ENCODING_PCM_FLOAT; continue; }
                if (oi < 0) continue;
                ByteBuffer ob = dec.getOutputBuffer(oi); ob.order(ByteOrder.nativeOrder()); ob.position(bi.offset); ob.limit(bi.offset + bi.size);
                double a1 = 1 - Math.exp(-2 * Math.PI * 250.0 / sr), a2 = 1 - Math.exp(-2 * Math.PI * 5000.0 / sr);
                int frames = bi.size / ((flt ? 4 : 2) * Math.max(1, ch)); boolean done = false;
                for (int k = 0; k < frames; k++) {
                    double x = 0; for (int c = 0; c < ch; c++) x += flt ? ob.getFloat() : ob.getShort() / 32768.0; x /= Math.max(1, ch);
                    long t = bi.presentationTimeUs + (long) k * 1_000_000L / sr; lp1 += a1 * (x - lp1); lp2 += a2 * (x - lp2);
                    if (t < fromUs) continue; int idx = (int) ((t - fromUs) / (1_000_000L / FPS)); if (idx >= n) { done = true; break; }
                    double h = x - lp2; lo[idx] += (float) (lp1 * lp1); hi[idx] += (float) (h * h); if (idx > last) last = idx;
                }
                dec.releaseOutputBuffer(oi, false);
                if (done || (bi.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) break;
            }
            if (last < 0) { why = "nothing decoded"; return null; }
            if (last + 1 < n) { lo = java.util.Arrays.copyOf(lo, last + 1); hi = java.util.Arrays.copyOf(hi, last + 1); }
            return new float[][] { lo, hi };
        } catch (Throwable e) { why = e.getClass().getSimpleName() + (e.getMessage() != null ? ": " + e.getMessage() : ""); return null; }
        finally { try { if (dec != null) { dec.stop(); dec.release(); } } catch (Throwable e) { } try { ex.release(); } catch (Throwable e) { } }
    }
}
