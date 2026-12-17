package app.stremioorigin.tv;

import androidx.annotation.OptIn;
import androidx.media3.common.C;
import androidx.media3.common.audio.AudioProcessor;
import androidx.media3.common.audio.BaseAudioProcessor;
import androidx.media3.common.util.UnstableApi;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/* The sound decoded here (16-bit PCM), shaped on its way to the TV: night mode (a compressor: the quiet lines up, the loud
   bangs down) and a volume boost, both under a soft limiter so nothing clips. Sound passed through as Dolby / DTS to the
   TV or a receiver is not touched (it is never decoded here). (The idea of NuvioTV's NightModeAudioProcessor and GainAudioProcessor.) */
@OptIn(markerClass = UnstableApi.class)
public final class AudioFx extends BaseAudioProcessor {
    static volatile boolean night;
    static volatile float gain = 1f;
    static volatile boolean stereo; /* etapa-109: 5.1 / 7.1 folded into 2 channels, the voice kept up front (read when the sound is set up: from the next title, or a seek) */
    private float env; private int inCh = 2; private boolean mix;

    @Override protected AudioFormat onConfigure(AudioFormat in) throws UnhandledAudioFormatException {
        if (in.encoding != C.ENCODING_PCM_16BIT) return AudioFormat.NOT_SET; /* (anything else goes by untouched) */
        inCh = Math.max(1, in.channelCount); mix = stereo && inCh > 2;
        if (mix) { MainActivity.log("[audio] " + inCh + " channels folded to stereo"); return new AudioFormat(in.sampleRate, 2, C.ENCODING_PCM_16BIT); }
        return in;
    }
    @Override public void queueInput(ByteBuffer in) {
        int n = in.remaining(); if (n == 0) return;
        if (mix) { downmix(in); return; }
        ByteBuffer out = replaceOutputBuffer(n);
        boolean nm = night; float g0 = gain;
        if (!nm && g0 == 1f) { out.put(in); out.flip(); return; }
        in.order(ByteOrder.nativeOrder()); out.order(ByteOrder.nativeOrder());
        int ch = Math.max(1, inputAudioFormat.channelCount), sr = Math.max(8000, inputAudioFormat.sampleRate);
        float atk = 1f - (float) Math.exp(-1.0 / (0.005 * sr)), rel = 1f - (float) Math.exp(-1.0 / (0.25 * sr));
        final float th = -28f, ratio = 4f, makeup = 10f;
        float[] fr = new float[ch];
        while (in.remaining() >= 2 * ch) {
            float peak = 0;
            for (int c = 0; c < ch; c++) { fr[c] = in.getShort() / 32768f; float a = Math.abs(fr[c]); if (a > peak) peak = a; }
            float g = g0;
            if (nm) {
                env += (peak > env ? atk : rel) * (peak - env);
                float db = 20f * (float) Math.log10(env + 1e-6f), red = db > th ? (th + (db - th) / ratio) - db : 0f;
                g *= (float) Math.pow(10, (red + makeup) / 20f);
            }
            for (int c = 0; c < ch; c++) {
                float x = fr[c] * g, a = Math.abs(x);
                if (a > 0.9f) { a = 0.9f + 0.1f * (float) Math.tanh((a - 0.9f) / 0.1f); x = x < 0 ? -a : a; } /* soft limiter */
                out.putShort((short) Math.max(-32768, Math.min(32767, Math.round(x * 32767f))));
            }
        }
        while (in.hasRemaining()) out.put(in.get()); /* (a cut frame: as it came) */
        out.flip();
    }
    /* 5.1 order FL FR C LFE SL SR (7.1: + BL BR): the centre (the voices) at -3 dB in both plus a lift, the surrounds
       at -6 dB, the LFE a little, then levelled; night mode and the boost after it, under the same soft limiter */
    private void downmix(ByteBuffer in) {
        int ch = inCh, frames = in.remaining() / (2 * ch); ByteBuffer out = replaceOutputBuffer(frames * 4);
        in.order(ByteOrder.nativeOrder()); out.order(ByteOrder.nativeOrder());
        boolean nm = night; float g0 = gain; int sr = Math.max(8000, inputAudioFormat.sampleRate);
        float atk = 1f - (float) Math.exp(-1.0 / (0.005 * sr)), rel = 1f - (float) Math.exp(-1.0 / (0.25 * sr));
        float[] f = new float[ch];
        for (int k = 0; k < frames; k++) {
            for (int c = 0; c < ch; c++) f[c] = in.getShort() / 32768f;
            float fl = f[0], fr = ch > 1 ? f[1] : f[0], cc = ch > 2 ? f[2] : 0, lfe = ch > 3 ? f[3] : 0;
            float sl = ch > 4 ? f[4] : 0, srr = ch > 5 ? f[5] : 0, bl = ch > 6 ? f[6] : 0, br = ch > 7 ? f[7] : 0;
            float l = fl + 0.85f * cc + 0.5f * (sl + bl) + 0.25f * lfe, r = fr + 0.85f * cc + 0.5f * (srr + br) + 0.25f * lfe;
            l *= 0.55f; r *= 0.55f;
            float g = g0;
            if (nm) { float peak = Math.max(Math.abs(l), Math.abs(r)); env += (peak > env ? atk : rel) * (peak - env);
                float db = 20f * (float) Math.log10(env + 1e-6f), red = db > -28f ? (-28f + (db + 28f) / 4f) - db : 0f; g *= (float) Math.pow(10, (red + 10f) / 20f); }
            out.putShort(lim(l * g)); out.putShort(lim(r * g));
        }
        in.position(in.limit()); out.flip();
    }
    private static short lim(float x) { float a = Math.abs(x); if (a > 0.9f) { a = 0.9f + 0.1f * (float) Math.tanh((a - 0.9f) / 0.1f); x = x < 0 ? -a : a; } return (short) Math.max(-32768, Math.min(32767, Math.round(x * 32767f))); }
    @Override protected void onFlush() { env = 0; }
    @Override protected void onReset() { env = 0; }
}
