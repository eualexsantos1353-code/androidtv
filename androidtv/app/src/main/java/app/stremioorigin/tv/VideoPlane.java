package app.stremioorigin.tv;

import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.SurfaceView;
import android.view.ViewGroup;
import android.widget.FrameLayout;

import androidx.annotation.OptIn;
import androidx.media3.common.C;
import androidx.media3.common.ColorInfo;
import androidx.media3.common.Format;
import androidx.media3.common.MediaItem;
import androidx.media3.common.MimeTypes;
import androidx.media3.common.PlaybackException;
import androidx.media3.common.Player;
import androidx.media3.common.TrackSelectionOverride;
import androidx.media3.common.Tracks;
import androidx.media3.common.VideoSize;
import androidx.media3.common.text.CueGroup;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.datasource.DefaultDataSource;
import androidx.media3.datasource.DefaultHttpDataSource;
import androidx.media3.exoplayer.DefaultLoadControl;
import androidx.media3.exoplayer.DefaultRenderersFactory;
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory;
import androidx.media3.exoplayer.source.MediaSource;
import androidx.media3.exoplayer.source.MergingMediaSource;
import androidx.media3.exoplayer.trackselection.DefaultTrackSelector;
import androidx.media3.extractor.DefaultExtractorsFactory;
import androidx.media3.ui.SubtitleView;

import java.util.ArrayList;
import java.util.List;

/* The video plane under the app (core/video.h on Android TV): Media3's ExoPlayer on a SurfaceView behind SDL's
   transparent drawing, as LG's video plane sits under the app there. The box's own decoders take the picture (Dolby
   Vision, HDR10/HDR10+, HLG where it has them; a Dolby Vision file with an HDR10 or SDR base plays on that base where
   the box has no Dolby Vision decoder); the sound is passed through to the TV or receiver (Dolby Digital (Plus), DTS,
   TrueHD) when the output takes it, and decoded in the app (FFmpeg) when it does not. Subtitles inside the file are
   drawn by Media3's subtitle view; the app draws every other subtitle itself. The native side reads poll() once a frame. */
@OptIn(markerClass = UnstableApi.class)
public final class VideoPlane {
    private static ExoPlayer player;
    private static DefaultTrackSelector selector;
    private static FrameLayout box;      /* clips the picture to its window (a crop shows part of a larger picture) */
    private static SurfaceView view;
    private static SubtitleView subs;
    /* Multi-screen: a second decoder on its own surface, the right half; the first one takes the left half. The sound is on one of them. */
    private static ExoPlayer player2; private static FrameLayout box2; private static SurfaceView view2;
    private static boolean split; private static int audioSel; private static volatile int vw2, vh2;
    private static final Handler ui = new Handler(Looper.getMainLooper());
    /* for the native side: 0 idle, 1 loading, 2 playing, 3 paused, 4 buffering, 5 ended, 6 error (VidState) */
    private static volatile long state, pos, dur, buf, vw, vh, firstFrame, hasMedia, seeking, fpsm, unsup, changed;
    private static volatile String error = "", hdr = "";
    private static volatile String audioLines = "", textLines = "";
    private static volatile int audioCur = -1;
    private static float[] place = { 0, 0, 1, 1, 0, 0, 1, 1 };
    private static boolean wantPlay = true, live;
    private static int volTarget = 100;
    private static volatile int dtsMode, builtDts = -1;   /* 0 auto, 1 convert, 2 off */
    public static void setDts(int m) { dtsMode = m; run(() -> { if (player != null && builtDts != dtsMode) { release(); } }); }

    private static void run(Runnable r) { if (Looper.myLooper() == Looper.getMainLooper()) r.run(); else ui.post(r); }

    /* the viewer's colour and brightness (video_atv.c sends them): white and black until then */
    private static int subFg = android.graphics.Color.WHITE, subEdge = android.graphics.Color.BLACK;
    private static androidx.media3.ui.CaptionStyleCompat subStyleOf(int fg, int edge) {
        return new androidx.media3.ui.CaptionStyleCompat(fg, android.graphics.Color.TRANSPARENT, android.graphics.Color.TRANSPARENT,
            androidx.media3.ui.CaptionStyleCompat.EDGE_TYPE_OUTLINE, edge, null); }
    private static float subUp = 0.09f;   /* the lines' height over the bottom (the viewer's Position) */
    public static void subStyle(final int fg, final int edge, final int posPct) { run(() -> { subFg = fg; subEdge = edge; subUp = posPct / 100f;
        if (subs != null) { subs.setStyle(subStyleOf(fg, edge)); subs.setBottomPaddingFraction(subUp); } }); }

    /* the lines Media3 reads itself. The view is hidden while it has none: a shown full-screen view that draws makes the
       window count as drawn everywhere, and Android then blends the whole window over the app's picture every frame
       (one full screen of composition for nothing: on a box drawing it in software, a large part of each frame) */
    private static void cues(java.util.List<androidx.media3.common.text.Cue> c) {
        if (subs == null) return; subs.setCues(c);
        int v = c == null || c.isEmpty() ? android.view.View.INVISIBLE : android.view.View.VISIBLE; if (subs.getVisibility() != v) subs.setVisibility(v); }

    private static void ensure() {
        MainActivity a = MainActivity.self; if (a == null || player != null) return;
        ViewGroup root = MainActivity.layout(); if (root == null) return;
        box = new FrameLayout(a); box.setClipChildren(true);
        view = new SurfaceView(a);
        box.addView(view, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT, Gravity.TOP | Gravity.LEFT));
        root.addView(box, 0, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));   /* under SDL's surface */
        subs = new SubtitleView(a);   /* (only while the app is still reading a track itself) drawn like the app's own lines: white, outlined, no box */
        subs.setStyle(subStyleOf(subFg, subEdge));
        subs.setApplyEmbeddedStyles(false); subs.setApplyEmbeddedFontSizes(false); subs.setFractionalTextSize(0.0533f * 1.2f); subs.setBottomPaddingFraction(subUp);
        subs.setVisibility(android.view.View.INVISIBLE);   /* (shown only while it has lines: see cues()) */
        root.addView(subs, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        root.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> { applyPlace(); applyPlace2(); });

        selector = new DefaultTrackSelector(a);
        if (keptParams != null) { selector.setParameters(keptParams); keptParams = null; } /* (the film's own track choices, kept over a release in the background) */
        selector.setParameters(selector.buildUponParameters().setPreferredAudioLanguage(null).setTunnelingEnabled(false)
            .setAllowInvalidateSelectionsOnRendererCapabilitiesChange(true));   /* a receiver switched on mid-film: passthrough taken again */
        /* Settings › Audio › DTS sound: Auto = the box's decoders (or passthrough) first, FFmpeg after; Convert = FFmpeg first
           (always decoded in the app); Off = the box alone */
        DefaultRenderersFactory rf = new DefaultRenderersFactory(a) {
                /* the sound decoded here passes through AudioFx (night mode, volume boost) */
                @Override protected androidx.media3.exoplayer.audio.AudioSink buildAudioSink(android.content.Context c, boolean flt, boolean params) {
                    return new androidx.media3.exoplayer.audio.DefaultAudioSink.Builder(c).setEnableFloatOutput(flt).setEnableAudioTrackPlaybackParams(params)
                        .setAudioProcessors(new androidx.media3.common.audio.AudioProcessor[] { new AudioFx() }).build(); } }
            .setExtensionRendererMode(dtsMode == 1 ? DefaultRenderersFactory.EXTENSION_RENDERER_MODE_PREFER : dtsMode == 2 ? DefaultRenderersFactory.EXTENSION_RENDERER_MODE_OFF : DefaultRenderersFactory.EXTENSION_RENDERER_MODE_ON)
            .setEnableDecoderFallback(true);
        builtDts = dtsMode;
        /* the buffer from the box's memory: a 1 GB box keeps less ahead than a 4 GB one (the torrent engine has its own) */
        long memMb = 0, freeMb = -1; try { android.app.ActivityManager.MemoryInfo mi = new android.app.ActivityManager.MemoryInfo();
            ((android.app.ActivityManager) a.getSystemService(android.content.Context.ACTIVITY_SERVICE)).getMemoryInfo(mi); memMb = mi.totalMem / (1024 * 1024);
            freeMb = (mi.availMem - mi.threshold) / (1024 * 1024); } catch (Throwable e) { }
        /* as much as the box can spare: a remux at 40-60 Mbit/s needs tens of MB to ride out a slow second (12 MB was two
           seconds of it). The size for the box's memory, then no more than what is free now, less the system's own low
           mark and room for the video decoder */
        int tierMb = memMb > 0 && memMb < 1300 ? 64 : memMb < 2600 ? 128 : memMb < 4600 ? 256 : 384;
        int reserveMb = 240;   /* (the player is made once, before the film is known: room for a 4K decoder always) */
        int bufMb = freeMb < 0 ? (memMb > 0 && memMb < 1300 ? 12 : memMb < 2600 ? 32 : 64) : (int) Math.max(12, Math.min(tierMb, freeMb - reserveMb));
        /* etapa-105 (as Stremio Origin 1.2.1): never more than 40 % of the app's Java heap: Media3 keeps the buffer as Java byte
           arrays in that heap, far smaller than the box's RAM; a bigger buffer filled it whole during a 4K remux and the app
           died of OutOfMemoryError (the dubbed join reads two files: the more so) */
        long heapMb = Runtime.getRuntime().maxMemory() / (1024 * 1024); int heapCap = heapMb > 0 ? (int) Math.max(12, heapMb * 2 / 5) : bufMb;
        if (bufMb > heapCap) bufMb = heapCap;
        int bufBytes = bufMb * 1024 * 1024;
        MainActivity.log("[video] player buffer " + bufMb + " MB (" + memMb + " MB of RAM, " + freeMb + " MB free, Java heap " + heapMb + " MB)");
        DefaultLoadControl lc = new DefaultLoadControl.Builder()
            .setBufferDurationsMs(bufMb <= 12 ? 8000 : 15000, bufMb <= 12 ? 20000 : 50000, 1500, 3000).setTargetBufferBytes(bufBytes).setPrioritizeTimeOverSizeThresholds(false).build();
        DefaultHttpDataSource.Factory http = new DefaultHttpDataSource.Factory().setAllowCrossProtocolRedirects(true)
            .setUserAgent("StremioOrigin/1.1 (Android TV)").setConnectTimeoutMs(20000).setReadTimeoutMs(30000);
        DefaultExtractorsFactory ex = new DefaultExtractorsFactory().setConstantBitrateSeekingEnabled(true);
        DefaultMediaSourceFactory msf = new DefaultMediaSourceFactory(new DefaultDataSource.Factory(a, http), new MkvSeekHead.Factory(ex)); /* (Matroska: an index listed in a second SeekHead found too) */
        msfS = msf; /* (the separate picture and sound files of a Piped mirror: the app's own user agent) */
        player = new ExoPlayer.Builder(a, rf).setTrackSelector(selector).setLoadControl(lc).setMediaSourceFactory(msf)
            .setVideoChangeFrameRateStrategy(C.VIDEO_CHANGE_FRAME_RATE_STRATEGY_ONLY_IF_SEAMLESS).build();
        /* what the logs need to tell a stutter's cause: the decoder (a box's own, or software), frames dropped (the decoder or
           the box too slow), and each wait for data once the picture runs (the source too slow) */
        player.addAnalyticsListener(new androidx.media3.exoplayer.analytics.AnalyticsListener() {
            @Override public void onVideoDecoderInitialized(EventTime t, String name, long initializedMs, long initMs) { MainActivity.log("[video] decoder " + name + " (ready in " + initMs + " ms)"); }
            @Override public void onDroppedVideoFrames(EventTime t, int dropped, long elapsedMs) { droppedFilm += dropped; MainActivity.log("[video] " + dropped + " frames dropped in " + elapsedMs + " ms (" + droppedFilm + " this film)"); }
            @Override public void onPlaybackStateChanged(EventTime t, int st) { if (st == androidx.media3.common.Player.STATE_BUFFERING && firstFrame == 1) MainActivity.log("[video] waiting for data at " + (t.currentPlaybackPositionMs / 100) / 10.0 + " s (" + (player != null ? player.getTotalBufferedDuration() : 0) + " ms buffered)"); }
        });
        player.setVideoSurfaceView(view);
        /* a film takes the sound (another app's sound pauses it, a call or the assistant ducks it); headphones or a
           receiver going away pauses it */
        player.setAudioAttributes(new androidx.media3.common.AudioAttributes.Builder().setUsage(C.USAGE_MEDIA).setContentType(C.AUDIO_CONTENT_TYPE_MOVIE).build(), true);
        player.setHandleAudioBecomingNoisy(true);
        player.addListener(new Player.Listener() {
            @Override public void onPlaybackStateChanged(int s) { readState(); }
            @Override public void onIsPlayingChanged(boolean p) { readState(); }
            @Override public void onPlayerError(PlaybackException e) {
                String[] pa = curPa; /* the chosen sound refused: the video's own, then the sound of the ready-made file; the same sharp picture, from where it was */
                if (pa != null && nextSound(pa)) { MainActivity.log("[video] the sound was refused (" + e.getErrorCodeName() + "): trying another, the picture goes on"); return; }
                error = e.getErrorCodeName() + (e.getCause() != null ? ": " + e.getCause().getMessage() : ""); state = 6; changed = 1;
                MainActivity.log("[video] " + error); MainActivity.keepScreen(false); }
            @Override public void onRenderedFirstFrame() { firstFrame = 1; }
            @Override public void onVideoSizeChanged(VideoSize s) { vw = s.width; vh = s.height; applyPlace(); }
            @Override public void onTracksChanged(Tracks t) { if (dubMode && !dubPicked) dubPick(t); readTracks(t); }
            @Override public void onCues(CueGroup g) { cues(g.cues); }
            @Override public void onPositionDiscontinuity(Player.PositionInfo o, Player.PositionInfo n, int reason) { if (reason == Player.DISCONTINUITY_REASON_SEEK) seeking = 1; }
        });
        ui.post(VideoPlane::tick);
    }
    /* the position and the buffer, read on the main thread (the player's thread) ten times a second */
    private static void tick() {
        ExoPlayer p = player; if (p == null) return;
        pos = p.getCurrentPosition(); long d = p.getDuration(); dur = d == C.TIME_UNSET ? 0 : d; buf = p.getBufferedPosition();
        if (seeking == 1 && p.getPlaybackState() == Player.STATE_READY) seeking = 0;
        readState(); ui.postDelayed(VideoPlane::tick, 100);
    }
    private static void readState() {
        ExoPlayer p = player; if (p == null) return;
        if (state == 6) return;
        int s = p.getPlaybackState();
        long st = s == Player.STATE_IDLE ? (hasMedia == 1 ? 1 : 0) : s == Player.STATE_BUFFERING ? (firstFrame == 1 ? 4 : 1) : s == Player.STATE_ENDED ? 5 : p.getPlayWhenReady() ? 2 : 3;
        if (st == 5) MainActivity.keepScreen(false);
        state = st;
    }

    /* ---- tracks: one line per track, "index \t lang \t name \t codec \t channels \t forced" ---- */
    private static final List<Tracks.Group> audioGroups = new ArrayList<>(), textGroups = new ArrayList<>();
    private static final List<Integer> audioIdx = new ArrayList<>(), textIdx = new ArrayList<>();
    private static void readTracks(Tracks t) {
        audioGroups.clear(); textGroups.clear(); audioIdx.clear(); textIdx.clear();
        StringBuilder al = new StringBuilder(), tl = new StringBuilder(); int na = 0, nt = 0, cur = -1; boolean selUnsup = false; String vh0 = hdr;
        for (Tracks.Group g : t.getGroups()) {
            for (int i = 0; i < g.length; i++) {
                Format f = g.getTrackFormat(i);
                if (g.getType() == C.TRACK_TYPE_AUDIO) {
                    audioGroups.add(g); audioIdx.add(i);
                    al.append(na).append('\t').append(nz(f.language)).append('\t').append(audioName(f) + (dubMode && g.getMediaTrackGroup().id != null && g.getMediaTrackGroup().id.startsWith("1:") ? " \u00b7 dublado" : "")).append('\t').append(codec(f)).append('\t').append(f.channelCount > 0 ? f.channelCount : 0).append('\t').append(g.isTrackSupported(i) ? 1 : 0).append('\n');   /* (last: this box plays it, decoded or passed through) */
                    if (g.isTrackSelected(i)) { cur = na; if (!g.isTrackSupported(i)) selUnsup = true; }
                    na++;
                } else if (g.getType() == C.TRACK_TYPE_TEXT) {
                    String m = nz(f.sampleMimeType);   /* broadcast captions carried in the picture (CEA-608/708, live channels' machine captions): never offered, as on the LG TV */
                    if (m.contains("cea-608") || m.contains("cea-708")) continue;
                    textGroups.add(g); textIdx.add(i);
                    tl.append(nt).append('\t').append(nz(f.language)).append('\t').append(nz(f.label)).append('\t').append(nz(f.sampleMimeType)).append('\t').append(0).append('\t').append((f.selectionFlags & C.SELECTION_FLAG_FORCED) != 0 ? 1 : 0).append('\n');
                    nt++;
                } else if (g.getType() == C.TRACK_TYPE_VIDEO && g.isTrackSelected(i)) {
                    hdr = hdrOf(f); fpsm = f.frameRate > 0 ? (long) (f.frameRate * 1000) : 0;
                    matchMode(f.frameRate, f.height);
                }
            }
        }
        audioLines = al.toString(); textLines = tl.toString(); audioCur = cur; unsup = selUnsup ? 1 : 0;
        if (!hdr.equals(vh0) || true) changed = 1;
    }
    private static String nz(String s) { return s == null ? "" : s.replace('\t', ' ').replace('\n', ' '); }
    /* the sound's codec as the app's rules name it ("dts", "truehd", "eac3", "ac3", "aac"...) */
    /* an audio track's name as the LG TV gives it, the line under its language in the tray: "EAC3 5.1 Atmos" */
    private static String audioName(Format f) {
        String c = codec(f).toUpperCase(java.util.Locale.ROOT); int ch = f.channelCount;
        boolean atmos = MimeTypes.AUDIO_E_AC3_JOC.equals(f.sampleMimeType) || (MimeTypes.AUDIO_TRUEHD.equals(f.sampleMimeType) && f.label != null && f.label.toLowerCase(java.util.Locale.ROOT).contains("atmos"));
        return nz(c + (ch == 6 ? " 5.1" : ch == 8 ? " 7.1" : ch == 2 ? " 2.0" : ch == 1 ? " 1.0" : "") + (atmos ? " Atmos" : ""));
    }
    private static String codec(Format f) {
        String m = f.sampleMimeType == null ? "" : f.sampleMimeType;
        switch (m) {
            case MimeTypes.AUDIO_DTS: case MimeTypes.AUDIO_DTS_EXPRESS: return "dts";
            case MimeTypes.AUDIO_DTS_HD: return "dts-hd";
            case MimeTypes.AUDIO_DTS_X: return "dts-x";
            case MimeTypes.AUDIO_TRUEHD: return "truehd";
            case MimeTypes.AUDIO_E_AC3: case MimeTypes.AUDIO_E_AC3_JOC: return "eac3";
            case MimeTypes.AUDIO_AC3: return "ac3";
            case MimeTypes.AUDIO_AC4: return "ac4";
            case MimeTypes.AUDIO_AAC: return "aac";
            case MimeTypes.AUDIO_OPUS: return "opus";
            case MimeTypes.AUDIO_FLAC: return "flac";
            case MimeTypes.AUDIO_MPEG: return "mp3";
            default: return m.startsWith("audio/") ? m.substring(6) : m;
        }
    }
    /* the picture's HDR, as the LG app's player names it */
    private static String hdrOf(Format f) {
        String m = f.sampleMimeType == null ? "" : f.sampleMimeType, c = f.codecs == null ? "" : f.codecs;
        if (MimeTypes.VIDEO_DOLBY_VISION.equals(m) || c.startsWith("dvh") || c.startsWith("dva") || c.startsWith("dav1")) return "DolbyVision";
        ColorInfo ci = f.colorInfo;
        if (ci != null) { if (ci.colorTransfer == C.COLOR_TRANSFER_ST2084) return "HDR10"; if (ci.colorTransfer == C.COLOR_TRANSFER_HLG) return "HLG"; }
        return "none";
    }

    /* ---- calls from the native side (any thread) ---- */
    private static DefaultMediaSourceFactory msfS;
    private static String[] curPa; private static int paStage; /* YouTube's picture and sound as asked for, and whether the video's own sound was already tried */
    /* lines of "picture / sound / agent / own sound / ready-made file / its agent": the next sound to try with the same picture */
    /* lines of "picture / sound / agent / the ready-made file": that file's sound with the same sharp picture, once */
    private static boolean nextSound(String[] pa) {
        if (paStage > 0 || pa.length < 4 || pa[3].isEmpty()) return false; paStage = 1;
        try { DefaultMediaSourceFactory mf = new DefaultMediaSourceFactory(new YtChunked(pa[2])); long at = player.getCurrentPosition();
            DefaultTrackSelector.Parameters keep = selector.getParameters(); /* the sharp picture, never the ready-made file's 360p one */
            selector.setParameters(keep.buildUpon().setForceHighestSupportedBitrate(true));
            player.setMediaSource(new MergingMediaSource(mf.createMediaSource(MediaItem.fromUri(Uri.parse(pa[0]))), mf.createMediaSource(MediaItem.fromUri(Uri.parse(pa[3])))), at); player.prepare(); player.setPlayWhenReady(wantPlay); return true;
        } catch (Exception x) { return false; }
    }
    /* etapa-96: "dub:" + picture + "\n" + dubbed file: the sharp picture of one stream with the Portuguese sound of another.
       Both files are read together (MergingMediaSource); the picture is taken from the first, the sound from the second.
       Their lengths are compared as soon as both are known: more than 3 s apart (another cut, a PAL speed-up) and the
       dubbed file plays alone from that moment, as the two would drift apart */
    private static volatile int dubState; /* 0 no join, 1 joined, 2 the dubbed file alone (another speed), 3 joined but no sound found in the dubbed file, 4 gave up (no picture in 20 s), 10 synced where it plays but the voices will slide (etapa-105) */
    private static boolean dubMode, dubPicked, dubChecked; private static int dubGen; private static String dubB; private static Probe dubPa, dubPb;
    private static volatile int dubDiffS, dubLagMs; private static boolean dubSynced; private static String dubA; private static long dubClipA, dubClipB; /* etapa-103: what is cut from each file's start (µs) */
    public static int dubLag() { return dubLagMs; }
    public static int dubState() { return dubState; }
    public static int dubDiff() { return dubDiffS; }
    @androidx.annotation.OptIn(markerClass = androidx.media3.common.util.UnstableApi.class)
    static final class Probe extends androidx.media3.exoplayer.source.WrappingMediaSource {
        volatile long durUs = C.TIME_UNSET; final int gen;
        Probe(MediaSource m, int g) { super(m); gen = g; }
        @Override protected void onChildSourceInfoRefreshed(androidx.media3.common.Timeline t) {
            if (!t.isEmpty()) { androidx.media3.common.Timeline.Window w = t.getWindow(0, new androidx.media3.common.Timeline.Window()); if (!w.isLive()) durUs = w.durationUs; }
            refreshSourceInfo(t); final int g = gen; ui.post(() -> dubCheck(g)); }
    }
    private static float dubFpsA, dubFpsB;
    /* etapa-100: lengths alone can't tell a speed change from a shorter cut (no end credits, a logo less): the frame
       rates can. Another frame rate (25 against 23.976: the voices drift) drops the join; the same one, or none known
       outside a PAL-like gap, keeps it, and the gap is said (Audio delay fixes a fixed offset) */
    private static void dubCheck(int g) {
        if (g != dubGen || !dubMode || dubChecked || !dubPicked || player == null || dubPa == null || dubPb == null) return;
        long a = dubPa.durUs, b = dubPb.durUs; if (a == C.TIME_UNSET || b == C.TIME_UNSET) return; /* (not both known yet, or a stream with no end) */
        dubChecked = true; long diff = Math.abs(a - b) / 1000;
        dubDiffS = (int) (diff / 1000) * (b > a ? 1 : -1);
        double rel = (double) Math.abs(a - b) / Math.max(a, b);
        boolean fpsKnown = dubFpsA > 0 && dubFpsB > 0, speed = fpsKnown ? Math.abs(dubFpsA / dubFpsB - 1) > 0.01 : rel > 0.039 && rel < 0.044;
        MainActivity.log("[dub] picture " + a / 1000000 + " s @" + dubFpsA + ", dubbed " + b / 1000000 + " s @" + dubFpsB + " (" + diff + " ms apart): " + (speed ? "another speed" : "same speed"));
        if (!speed) { if (diff > 3000 && dubState != 9) { dubState = 5; changed = 1; } dubSyncStart(g); return; }
        long at = player.getCurrentPosition(); dubMode = false; dubState = 2; changed = 1;
        MainActivity.log("[dub] another speed: the dubbed file alone, from " + at / 1000 + " s");
        MediaSource one = new AudioDelay.Source(msfS.createMediaSource(MediaItem.fromUri(Uri.parse(dubB))));
        player.setMediaSource(one, at); player.prepare(); player.setPlayWhenReady(wantPlay); }
    /* the two files with what is cut from each one's start, joined (and the viewer's Audio delay around them) */
    private static MediaSource dubSources(int g) {
        MediaSource ma = msfS.createMediaSource(MediaItem.fromUri(Uri.parse(dubA))), mb = msfS.createMediaSource(MediaItem.fromUri(Uri.parse(dubB)));
        if (dubClipA > 0) ma = new androidx.media3.exoplayer.source.ClippingMediaSource(ma, dubClipA, C.TIME_END_OF_SOURCE);
        if (dubClipB > 0) mb = new androidx.media3.exoplayer.source.ClippingMediaSource(mb, dubClipB, C.TIME_END_OF_SOURCE);
        dubPa = new Probe(ma, g); dubPb = new Probe(mb, g); return new AudioDelay.Source(new MergingMediaSource(true, true, dubPa, dubPb)); }
    /* etapa-101/103: the voices set on the picture by ear (DubSync): two stretches of the film, a minute and a half past
       where it plays and further on; when both agree their mean, else the surer one */
    public static void dubResync() { run(() -> { if (!dubMode || player == null) return; dubSynced = false; dubSyncStart(dubGen); }); }
    private static void dubSyncStart(final int g) {
        if (dubSynced || player == null) return; dubSynced = true;
        final String a = dubA, b = dubB; long d = player.getDuration() + dubClipA / 1000; long p = Math.max(0, player.getCurrentPosition()) + dubClipA / 1000; /* (in the picture file's own time) */
        long at1 = p + 90_000; if (d > 0 && at1 > d - 150_000) at1 = Math.max(60_000, d / 2);
        long at2 = d > 0 ? d * 55 / 100 : -1; if (at2 > 0 && Math.abs(at2 - at1) < 600_000) at2 = d > 0 && at1 < d / 2 ? d * 75 / 100 : d * 30 / 100; if (at2 > 0 && d > 0 && at2 > d - 150_000) at2 = -1;
        final long u1 = at1 * 1000, u2 = at2 * 1000;
        dubState = 6; changed = 1; MainActivity.log("[dub-sync] listening around " + at1 / 1000 + " s" + (at2 > 0 ? " and " + at2 / 1000 + " s" : ""));
        Thread t = new Thread(() -> {
            long end = System.currentTimeMillis() + 150_000;
            long l1 = DubSync.find(a, b, u1, end); float s1 = DubSync.score; String w1 = DubSync.why;
            long l2 = u2 > 0 ? DubSync.find(a, b, u2, end) : DubSync.FAIL; float s2 = DubSync.score;
            long lag; boolean drift = false;
            /* etapa-105: the two stretches both sure and far apart: the voices slide along the film (another speed, or a
               cut in between): the stretch where it plays now is taken, and the app told, so it may try another dub */
            if (l1 != DubSync.FAIL && l2 != DubSync.FAIL && Math.abs(l1 - l2) > 400_000 && s1 > 0.25f && s2 > 0.25f) { drift = true; lag = l1;
                MainActivity.log("[dub-sync] two stretches " + l1 / 1000 + " ms and " + l2 / 1000 + " ms apart: the voices will slide"); }
            else if (l1 != DubSync.FAIL && l2 != DubSync.FAIL) { lag = Math.abs(l1 - l2) <= 250_000 ? (l1 + l2) / 2 : (s1 >= s2 ? l1 : l2);
                MainActivity.log("[dub-sync] two stretches: " + l1 / 1000 + " ms and " + l2 / 1000 + " ms" + (Math.abs(l1 - l2) <= 250_000 ? " (together)" : " (apart: the surer one)")); }
            else lag = l1 != DubSync.FAIL ? l1 : l2;
            if (lag == DubSync.FAIL && DubSync.why.isEmpty()) DubSync.why = w1;
            final long lg = lag; final boolean dr = drift; ui.post(() -> { dubSyncApply(g, lg); if (dr && g == dubGen && dubMode && dubState == 7) { dubState = 10; changed = 1; } }); }, "dub-sync");
        t.setPriority(Thread.MIN_PRIORITY); t.start(); }
    private static void dubSyncApply(int g, long lagUs) {
        if (g != dubGen || !dubMode || player == null) return;
        if (lagUs == DubSync.FAIL) { dubState = 8; changed = 1; MainActivity.log("[dub-sync] not found: " + DubSync.why); return; }
        long cur = dubClipB - dubClipA; dubLagMs = (int) (lagUs / 1000);
        if (Math.abs(lagUs - cur) < 40_000) { dubState = 7; changed = 1; MainActivity.log("[dub-sync] already together (" + dubLagMs + " ms)"); return; }
        long raw = player.getCurrentPosition() + dubClipA / 1000; /* the picture file's own moment */
        dubClipA = lagUs < 0 ? -lagUs : 0; dubClipB = lagUs > 0 ? lagUs : 0; long np = Math.max(0, raw - dubClipA / 1000);
        dubPicked = false; dubChecked = true;
        player.setMediaSource(dubSources(g), np); player.prepare(); player.setPlayWhenReady(wantPlay);
        dubState = 7; changed = 1; MainActivity.log("[dub-sync] the dubbed sound set " + dubLagMs + " ms from the picture"); }
    /* the first time the joined tracks are known: the picture from the first file (its largest), the sound from the second (Portuguese first) */
    private static void dubPick(Tracks t) {
        Tracks.Group ba = null, bv = null; int ai = 0, vi = 0, as = -1, vs = -1;
        for (Tracks.Group g : t.getGroups()) { String id = g.getMediaTrackGroup().id; if (id == null) continue;
            for (int i = 0; i < g.length; i++) { if (!g.isTrackSupported(i)) continue; Format f = g.getTrackFormat(i);
                if (g.getType() == C.TRACK_TYPE_AUDIO && id.startsWith("1:")) { String l = nz(f.language).toLowerCase(java.util.Locale.ROOT); int sc = l.startsWith("pt") || l.startsWith("por") ? 3 : l.isEmpty() || l.equals("und") ? 2 : 1; if (f.channelCount >= 6) sc *= 2; if (sc > as) { as = sc; ba = g; ai = i; } }
                else if (g.getType() == C.TRACK_TYPE_VIDEO && id.startsWith("0:")) { int sc = f.height; if (sc > vs) { vs = sc; bv = g; vi = i; } } } }
        dubFpsA = bv != null && bv.getTrackFormat(vi).frameRate > 0 ? bv.getTrackFormat(vi).frameRate : -1; dubFpsB = -1;
        for (Tracks.Group g : t.getGroups()) { String id = g.getMediaTrackGroup().id; if (id != null && id.startsWith("1:") && g.getType() == C.TRACK_TYPE_VIDEO) for (int i = 0; i < g.length; i++) if (g.getTrackFormat(i).frameRate > 0) dubFpsB = g.getTrackFormat(i).frameRate; }
        if (ba == null) { if (!t.getGroups().isEmpty()) { dubPicked = true; dubState = 3; changed = 1; MainActivity.log("[dub] no sound the TV plays in the dubbed file"); } return; }
        dubPicked = true; if (!dubSynced) { dubState = 1; changed = 1; }
        DefaultTrackSelector.Parameters.Builder pb = selector.buildUponParameters().setOverrideForType(new androidx.media3.common.TrackSelectionOverride(ba.getMediaTrackGroup(), ai));
        if (bv != null) pb.setOverrideForType(new androidx.media3.common.TrackSelectionOverride(bv.getMediaTrackGroup(), vi));
        selector.setParameters(pb); MainActivity.log("[dub] picture from the first stream, sound from the dubbed one (" + nz(ba.getTrackFormat(ai).language) + ")");
        final int g0 = dubGen; ui.post(() -> dubCheck(g0)); } /* (the lengths may already be known) */
    /* what the next load is (video_atv.c, before each load): a film the player opened (1), or the home screen's trailer (0) */
    private static volatile boolean film;
    public static void setFilm(int on) { film = on != 0; }
    public static void load(final String url, final long startMs, final boolean isLive) {
        lastUrl = url; freed = false;
        droppedFilm = 0; state = 1; firstFrame = 0; hasMedia = 1; error = ""; hdr = ""; vw = vh = 0; pos = startMs; dur = 0; buf = 0; unsup = 0; seeking = 0; changed = 1;
        audioLines = ""; textLines = ""; audioCur = -1; wantPlay = true; live = isLive;
        dubGen++; dubMode = false; dubState = 0; dubDiffS = 0; dubLagMs = 0; dubSynced = false; dubPa = dubPb = null;
        MainActivity.keepScreen(true);
        run(() -> {
            ensure(); if (player == null) { state = 6; error = "no player"; return; }
            /* no subtitle of the file's own until the app picks one (a track flagged "default" was shown by itself) */
            DefaultTrackSelector.Parameters.Builder pb = selector.buildUponParameters().clearOverridesOfType(C.TRACK_TYPE_TEXT).setTrackTypeDisabled(C.TRACK_TYPE_TEXT, true).setForceHighestSupportedBitrate(false);
            /* a film's stream with several sizes (HLS, DASH): its largest the decoder plays, not only up to the screen's
               present mode (Media3's default: a box running its menus at 1080p never took a 4K track; the TV's mode then
               follows the film, matchMode). The trailer stays within the screen's mode */
            MainActivity a = MainActivity.self;
            if (film) pb.clearViewportSizeConstraints(); else if (a != null) pb.setViewportSizeToPhysicalDisplaySize(a, true);
            selector.setParameters(pb);
            if (url.startsWith("dub:") && url.indexOf('\n') > 0) { /* etapa-96: a picture and a dubbed sound from two streams */
                String rest = url.substring(4); long kept = Long.MIN_VALUE;
                if (rest.startsWith("@")) { int sc = rest.indexOf(';'); try { kept = Long.parseLong(rest.substring(1, sc)) * 1000; } catch (Exception x) { } rest = rest.substring(sc + 1); } /* etapa-103: the sync kept for this pair */
                String[] pa = rest.split("\n", 2); curPa = null; dubMode = true; dubPicked = false; dubChecked = false; dubB = pa[1]; dubA = pa[0]; dubClipA = dubClipB = 0;
                if (kept != Long.MIN_VALUE) { dubSynced = true; dubLagMs = (int) (kept / 1000); if (kept > 0) dubClipB = kept; else dubClipA = -kept; dubState = 9; changed = 1; }
                MediaSource ms = dubSources(dubGen); /* (the viewer's Audio delay moves the dubbed sound) */
                player.setVolume(volTarget / 100f);
                if (startMs > 0) player.setMediaSource(ms, startMs); else player.setMediaSource(ms);
                player.setPlayWhenReady(true); player.prepare(); cues(java.util.Collections.emptyList());
                MainActivity.log("[dub] joining a picture and a dubbed sound");
                /* etapa-97: no picture in 20 s: the join is dropped, the first stream alone from the same moment */
                final int g = dubGen; final String picUrl = pa[0]; final long from = startMs;
                ui.postDelayed(() -> { if (g != dubGen || !dubMode || firstFrame == 1 || player == null) return;
                    dubMode = false; dubState = 4; changed = 1; MainActivity.log("[dub] no picture after 20 s: the first stream alone");
                    MediaSource one = new AudioDelay.Source(msfS.createMediaSource(MediaItem.fromUri(Uri.parse(picUrl))));
                    if (from > 0) player.setMediaSource(one, from); else player.setMediaSource(one); player.prepare(); player.setPlayWhenReady(wantPlay); }, 20000);
                return;
            }
            if (url.indexOf('\n') > 0) { /* "picture\naudio": YouTube's two files, played together */
                String[] pa = url.split("\n"); curPa = pa; paStage = 0;
                DefaultMediaSourceFactory mf = pa[0].contains("googlevideo.com") ? new DefaultMediaSourceFactory(new YtChunked(pa.length > 2 ? pa[2] : "")) : msfS; /* (YouTube's own files: in pieces, with the user agent of the client that asked) */
                MediaSource ms = new AudioDelay.Source(new MergingMediaSource(mf.createMediaSource(MediaItem.fromUri(Uri.parse(pa[0]))), mf.createMediaSource(MediaItem.fromUri(Uri.parse(pa[1])))));
                player.setVolume(volTarget / 100f);
                if (startMs > 0) player.setMediaSource(ms, startMs); else player.setMediaSource(ms);
                player.setPlayWhenReady(true); player.prepare();
                cues(java.util.Collections.emptyList());
                return;
            }
            curPa = null;
            MediaItem.Builder b = new MediaItem.Builder().setUri(Uri.parse(url));
            if (isLive) b.setLiveConfiguration(new MediaItem.LiveConfiguration.Builder().build());
            player.setVolume(volTarget / 100f);
            MediaSource one = new AudioDelay.Source(msfS.createMediaSource(b.build())); /* (the viewer's Audio delay can move it) */
            if (startMs > 0) player.setMediaSource(one, startMs); else player.setMediaSource(one);
            player.setPlayWhenReady(true); player.prepare();
            cues(java.util.Collections.emptyList());
        });
    }
    /* Night mode and the volume boost (Settings, the player's Audio tray): for the sound decoded here */
    public static void audioStereo(boolean on) { AudioFx.stereo = on; MainActivity.log("[audio] stereo " + (on ? "on" : "off")); } /* etapa-109 */
    public static void audioFx(boolean night, int boostPct) { AudioFx.night = night; AudioFx.gain = 1f + Math.max(0, Math.min(200, boostPct)) / 100f; MainActivity.log("[audio] night mode " + (night ? "on" : "off") + ", boost +" + boostPct + "%"); }
    /* the sound later (+) or sooner (-) than the picture: what is already read moves at once (the playhead read again) */
    private static final Runnable redo = () -> { if (player != null && player.getPlaybackState() != Player.STATE_IDLE) player.seekTo(player.getCurrentPosition()); };
    public static void audioDelay(int ms) { AudioDelay.us = ms * 1000L; MainActivity.log("[audio] delay " + ms + " ms"); ui.removeCallbacks(redo); ui.postDelayed(redo, 500); }
    public static void speed(final float s) { run(() -> { if (player != null) player.setPlaybackParameters(new androidx.media3.common.PlaybackParameters(s)); }); MainActivity.log("[video] speed " + s); }
    public static void unload() {
        state = 0; hasMedia = 0; firstFrame = 0; changed = 1; MainActivity.keepScreen(false); restoreMode();
        run(() -> { if (player != null) { player.stop(); player.clearMediaItems(); } cues(java.util.Collections.emptyList()); });
    }
    public static void play() { wantPlay = true; run(() -> { if (player != null) { if (player.getPlaybackState() == Player.STATE_ENDED) player.seekTo(0); player.play(); } }); }
    public static void pause() { wantPlay = false; run(() -> { if (player != null) player.pause(); }); }
    public static void seek(final long ms) { seeking = 1; pos = ms; run(() -> { if (player != null) player.seekTo(ms); }); }
    /* the volume, reached over easeMs (the trailer's sound fading in and out) */
    public static void volume(final int pct, final int easeMs) {
        volTarget = Math.max(0, Math.min(100, pct));
        run(() -> { if (player == null) return; final float from = player.getVolume(), to = (split && audioSel == 1 ? 0 : volTarget) / 100f; final long t0 = android.os.SystemClock.uptimeMillis();
            if (easeMs <= 0) { player.setVolume(to); return; }
            Runnable step = new Runnable() { public void run() { if (player == null) return; float k = Math.min(1f, (android.os.SystemClock.uptimeMillis() - t0) / (float) easeMs);
                player.setVolume(from + (to - from) * k); if (k < 1f) ui.postDelayed(this, 16); } };
            ui.post(step); });
    }
    public static String tracks(int type) { return type == 1 ? audioLines : textLines; }
    public static int current(int type) { return type == 1 ? audioCur : -1; }
    public static void select(final int type, final int idx) {
        run(() -> {
            if (player == null || selector == null) return;
            int tt = type == 1 ? C.TRACK_TYPE_AUDIO : C.TRACK_TYPE_TEXT;
            List<Tracks.Group> gs = type == 1 ? audioGroups : textGroups; List<Integer> is = type == 1 ? audioIdx : textIdx;
            DefaultTrackSelector.Parameters.Builder p = selector.buildUponParameters().clearOverridesOfType(tt);
            if (idx < 0 || idx >= gs.size()) { if (tt == C.TRACK_TYPE_TEXT) p.setTrackTypeDisabled(tt, true); }
            else { p.setTrackTypeDisabled(tt, false); p.setOverrideForType(new TrackSelectionOverride(gs.get(idx).getMediaTrackGroup(), is.get(idx))); }
            selector.setParameters(p.build());
        });
    }
    /* the picture's place: part (sx, sy, sw, sh) of the decoded frame shown in the rectangle (x, y, w, h), all as
       fractions (of the frame, of the screen); the whole frame in a rectangle is (0, 0, 1, 1, ...) */
    public static void place(float sx, float sy, float sw, float sh, float x, float y, float w, float h) {
        final float[] p = { sx, sy, sw, sh, x, y, w, h }; run(() -> { place = p; applyPlace(); });
    }

    /* ---- Multi-screen ---- */
    private static void ensure2() {
        MainActivity a = MainActivity.self; if (a == null || player2 != null) return; ViewGroup root = MainActivity.layout(); if (root == null) return;
        box2 = new FrameLayout(a); box2.setClipChildren(true); view2 = new SurfaceView(a);
        box2.addView(view2, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT, Gravity.TOP | Gravity.LEFT));
        root.addView(box2, 1, new ViewGroup.LayoutParams(1, 1));   /* (over the first picture's box, under SDL's surface) */
        DefaultHttpDataSource.Factory http = new DefaultHttpDataSource.Factory().setAllowCrossProtocolRedirects(true)
            .setUserAgent("StremioOrigin/1.1 (Android TV)").setConnectTimeoutMs(20000).setReadTimeoutMs(30000);
        player2 = new ExoPlayer.Builder(a).setMediaSourceFactory(new DefaultMediaSourceFactory(new DefaultDataSource.Factory(a, http))).build();
        player2.setVideoSurfaceView(view2);
        player2.setAudioAttributes(new androidx.media3.common.AudioAttributes.Builder().setUsage(C.USAGE_MEDIA).setContentType(C.AUDIO_CONTENT_TYPE_MOVIE).build(), false);   /* (the first screen holds the audio focus) */
        player2.addListener(new Player.Listener() {
            @Override public void onVideoSizeChanged(VideoSize s) { vw2 = s.width; vh2 = s.height; applyPlace2(); }
            @Override public void onPlayerError(PlaybackException e) { MainActivity.log("[video] second screen: " + e.getErrorCodeName()); } });
    }
    public static void load2(final String url) {
        run(() -> { ensure2(); if (player2 == null) return; player2.setMediaItem(androidx.media3.common.MediaItem.fromUri(url)); player2.prepare(); player2.setPlayWhenReady(true); applyAudio(); });
    }
    /* split 1: two screens (the sound on audio 0 / 1); split 0: back to one screen, the second decoder let go */
    public static void layout(final int sp, final int audio) {
        run(() -> { split = sp != 0; audioSel = audio;
            if (!split && player2 != null) { player2.stop(); player2.release(); player2 = null; if (box2 != null) { ViewGroup r = MainActivity.layout(); if (r != null) r.removeView(box2); box2 = null; view2 = null; } }
            applyPlace(); applyPlace2(); applyAudio(); });
    }
    private static void applyAudio() {
        if (player != null) player.setVolume((split && audioSel == 1 ? 0 : volTarget) / 100f);
        if (player2 != null) player2.setVolume(split && audioSel == 1 ? 1f : 0f);
    }
    private static void applyPlace2() {
        ViewGroup root = MainActivity.layout(); if (box2 == null || view2 == null || root == null || !split) return;
        int W = root.getWidth(), H = root.getHeight(); if (W <= 0 || H <= 0) return;
        int bx = W / 2, bw = W - W / 2, bh = H; float ar = vw2 > 0 && vh2 > 0 ? (float) vw2 / vh2 : 16f / 9f; int fw, fh;
        if ((float) bw / bh > ar) { fh = bh; fw = Math.round(bh * ar); } else { fw = bw; fh = Math.round(bw / ar); }
        ViewGroup.LayoutParams bl = box2.getLayoutParams(); box2.setX(bx); box2.setY(0); if (bl.width != bw || bl.height != bh) { bl.width = bw; bl.height = bh; box2.setLayoutParams(bl); }
        FrameLayout.LayoutParams vl = (FrameLayout.LayoutParams) view2.getLayoutParams(); int fx = (bw - fw) / 2, fy = (bh - fh) / 2;
        if (vl.width != fw || vl.height != fh || vl.leftMargin != fx || vl.topMargin != fy) { vl.width = fw; vl.height = fh; vl.leftMargin = fx; vl.topMargin = fy; view2.setLayoutParams(vl); }
    }
    private static void applyPlace() {
        ViewGroup root = MainActivity.layout(); if (box == null || view == null || root == null) return;
        int W = root.getWidth(), H = root.getHeight(); if (W <= 0 || H <= 0) return;
        float[] p = place; if (split) p = new float[] { 0, 0, 1, 1, 0, 0, 0.5f, 1 };   /* two screens: the first one in the left half */
        int bx = Math.round(p[4] * W), by = Math.round(p[5] * H), bw = Math.max(1, Math.round(p[6] * W)), bh = Math.max(1, Math.round(p[7] * H));
        /* the whole frame fitted inside the box (its shape kept); a crop: the frame scaled so its part fills the box */
        int fw, fh, fx, fy;
        if (p[2] >= 0.999f && p[3] >= 0.999f && p[0] <= 0.001f && p[1] <= 0.001f) {
            float ar = vw > 0 && vh > 0 ? (float) vw / vh : 16f / 9f;
            if ((float) bw / bh > ar) { fh = bh; fw = Math.round(bh * ar); } else { fw = bw; fh = Math.round(bw / ar); }
            fx = (bw - fw) / 2; fy = (bh - fh) / 2;
        } else {
            fw = Math.round(bw / p[2]); fh = Math.round(bh / p[3]); fx = -Math.round(p[0] * fw); fy = -Math.round(p[1] * fh);
        }
        ViewGroup.LayoutParams bl = box.getLayoutParams();
        MainActivity.log("[video] place box " + bx + "," + by + " " + bw + "x" + bh + " frame " + fx + "," + fy + " " + fw + "x" + fh + " (root " + W + "x" + H + ", video " + vw + "x" + vh + ")");
        box.setX(bx); box.setY(by); if (bl.width != bw || bl.height != bh) { bl.width = bw; bl.height = bh; box.setLayoutParams(bl); }
        FrameLayout.LayoutParams vl = (FrameLayout.LayoutParams) view.getLayoutParams();
        if (vl.width != fw || vl.height != fh || vl.leftMargin != fx || vl.topMargin != fy) { vl.width = fw; vl.height = fh; vl.leftMargin = fx; vl.topMargin = fy; view.setLayoutParams(vl); }
    }

    /* poll: state, position ms, duration ms, buffered ms, width, height, first frame shown, has media, seeking, fps x1000, sound unsupported, changed */
    public static long[] poll() {
        long c = changed; changed = 0;
        return new long[] { state, pos, dur, buf, vw, vh, firstFrame, hasMedia, seeking, fpsm, unsup, c };
    }
    public static String text(int what) { return what == 0 ? error : hdr; }

    /* ---- the TV's mode follows the film: a 4K film on a box in 1080p goes to the screen's 4K mode (its refresh rate the
       film's or a whole multiple of it when the screen has one, else the rate the box runs at now, else the closest), so
       it is shown in 4K, also when the file does not say its frame rate; a film whose rate the screen's mode does not fit
       goes to a mode of the same size that fits (23.976 at 23.976 / 47.95, 25 at 50, ...). Nothing when the screen
       already fits it or has no such mode. The mode the app found is restored when the film ends. Android 6 and up ---- */
    private static long droppedFilm; /* (frames dropped since this film was loaded: the log) */
    private static int savedMode = -1;
    private static void matchMode(final float fps, final int height) {
        if (android.os.Build.VERSION.SDK_INT < 23 || !film) return; /* (the home screen's trailer never changes the TV's mode) */
        ui.post(() -> {
            MainActivity a = MainActivity.self; if (a == null) return;
            android.view.Display d = a.getWindowManager().getDefaultDisplay(); android.view.Display.Mode cur = d.getMode(), best = null;
            int curH = Math.min(cur.getPhysicalWidth(), cur.getPhysicalHeight()), want = Math.max(curH, height > 1080 ? 2160 : 0);
            boolean known = fps > 1, up = want > curH, locked = false; float curHz = cur.getRefreshRate();
            /* the TV's own "match content frame rate" setting (Android 12 and up): "never" leaves the rate alone (a 4K film
               still goes to the 4K mode, at the box's own rate); "seamless only" changes the rate only where the screen does
               it without going blank (the present mode's alternative rates) */
            float[] seamless = null;
            if (android.os.Build.VERSION.SDK_INT >= 31) try { android.hardware.display.DisplayManager dm = (android.hardware.display.DisplayManager) a.getSystemService(android.content.Context.DISPLAY_SERVICE);
                int pref = dm != null ? dm.getMatchContentFrameRateUserPreference() : android.hardware.display.DisplayManager.MATCH_CONTENT_FRAMERATE_UNKNOWN;
                if (pref == android.hardware.display.DisplayManager.MATCH_CONTENT_FRAMERATE_NEVER) { known = false; locked = true; }
                else if (pref == android.hardware.display.DisplayManager.MATCH_CONTENT_FRAMERATE_SEAMLESSS_ONLY) seamless = cur.getAlternativeRefreshRates(); } catch (Throwable t) { }
            if (!up && (!known || fits(curHz, fps))) return;
            /* a film file (not live, not HLS or DASH: those streams are often 50 or 60 fps when they do not say) */
            String u = lastUrl != null ? lastUrl.toLowerCase(java.util.Locale.ROOT) : "";
            boolean fileFilm = !live && !u.contains(".m3u8") && !u.contains(".mpd") && !u.contains("/hls") && !u.contains("/dash");
            int bestScore = -1;
            for (android.view.Display.Mode m : d.getSupportedModes()) {
                int h = Math.min(m.getPhysicalWidth(), m.getPhysicalHeight()); float hz = m.getRefreshRate();
                if (h != want) continue;
                boolean fit = known && fits(hz, fps);
                if (!up && !fit) continue;   /* (the same size: only for a rate that fits) */
                if (!up && seamless != null && !inRates(seamless, hz)) continue;   /* ("seamless only": a rate the screen changes to without a blank) */
                /* fitting the film first (its lowest multiple); a 4K film whose rate the file does not say: a cinema rate (nearly
                   every such film is 23.976 or 24, and the TV's 4K at 24 needs less of the HDMI link than at 60), unless the TV's
                   setting keeps the rate; then the box's own rate, then the closest to it */
                boolean cinema = up && !known && !locked && fileFilm && hz < 30.5f && (fits(hz, 23.976f) || fits(hz, 24f)); /* (23.976 or 24 Hz itself, never a multiple: a TV with 4K at 60 and 120 kept 60) */
                int score = fit ? 3000 - Math.round(hz) : cinema ? 2500 - Math.round(hz) : Math.abs(hz - curHz) < 0.5f ? 2000 : 1000 - Math.round(Math.abs(hz - curHz) * 10);
                if (score > bestScore) { bestScore = score; best = m; }
            }
            if (best == null || best.getModeId() == cur.getModeId()) return;
            if (savedMode < 0) savedMode = cur.getModeId();
            android.view.WindowManager.LayoutParams lp = a.getWindow().getAttributes(); lp.preferredDisplayModeId = best.getModeId(); a.getWindow().setAttributes(lp);
            MainActivity.log("[video] screen mode " + best.getPhysicalWidth() + "x" + best.getPhysicalHeight() + " @ " + best.getRefreshRate() + " Hz for a " + height + "p film at " + (known ? fps + " fps" : "an unknown frame rate") + " (was " + curH + "p @ " + curHz + " Hz)");
        });
    }
    private static boolean inRates(float[] rates, float hz) { for (float r : rates) if (Math.abs(r - hz) < 0.01f) return true; return false; }
    private static boolean fits(float hz, float fps) { float k = hz / fps; return Math.abs(k - Math.round(k)) < 0.01f && Math.round(k) >= 1; }
    private static void restoreMode() {
        if (savedMode < 0) return; final int id = savedMode; savedMode = -1;
        ui.post(() -> { MainActivity a = MainActivity.self; if (a == null) return; android.view.WindowManager.LayoutParams lp = a.getWindow().getAttributes(); lp.preferredDisplayModeId = id; a.getWindow().setAttributes(lp); });
    }

    /* the activity leaves (Home, another app): the film pauses where it is */
    /* a box with little memory: the player let go while the app is not seen (its decoder and buffers are what Android
       kills the app for in the background; Google's TV memory rule), the film brought back at the same place, paused, with
       its tracks, when the app is seen again. What the app reads (state, place) stays as it was meanwhile */
    private static String lastUrl; private static boolean freed; private static long freedPos; private static DefaultTrackSelector.Parameters keptParams;
    private static boolean smallBox() { try { android.app.ActivityManager.MemoryInfo mi = new android.app.ActivityManager.MemoryInfo(); MainActivity a = MainActivity.self;
            ((android.app.ActivityManager) a.getSystemService(android.content.Context.ACTIVITY_SERVICE)).getMemoryInfo(mi); return mi.totalMem > 0 && mi.totalMem < 2300L * 1024 * 1024; } catch (Throwable t) { return false; } }
    static void onStop() { run(() -> {
        if (player == null || hasMedia != 1 || lastUrl == null || !smallBox()) return;
        freedPos = Math.max(0, player.getCurrentPosition()); keptParams = selector != null ? selector.getParameters() : null; freed = true;
        MainActivity.log("[video] the app is not seen: the player let go (a small box), the film kept at " + freedPos / 1000 + " s");
        player.release(); player = null;
        ViewGroup root = MainActivity.layout(); if (root != null) { if (box != null) root.removeView(box); if (subs != null) root.removeView(subs); } box = null; view = null; subs = null; }); }
    static void onStart() { run(() -> {
        if (!freed || lastUrl == null) return; freed = false; final String u = lastUrl; final long at = freedPos; final boolean lv = live;
        MainActivity.log("[video] the app is seen again: the film loaded back at " + at / 1000 + " s, paused");
        ensure(); if (player == null) return;
        MediaItem.Builder b = new MediaItem.Builder().setUri(Uri.parse(u)); if (lv) b.setLiveConfiguration(new MediaItem.LiveConfiguration.Builder().build());
        player.setVolume(volTarget / 100f); if (at > 0 && !lv) player.setMediaItem(b.build(), at); else player.setMediaItem(b.build());
        wantPlay = false; player.setPlayWhenReady(false); player.prepare(); cues(java.util.Collections.emptyList()); }); }
    static void onPause() { run(() -> { if (player != null && player.isPlaying()) { player.pause(); } }); }
    static void release() { run(() -> { if (player != null) { player.release(); player = null; }
        ViewGroup root = MainActivity.layout(); if (root != null) { if (box != null) root.removeView(box); if (subs != null) root.removeView(subs); } box = null; view = null; subs = null; }); }
}
