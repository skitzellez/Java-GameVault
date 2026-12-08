// Copyright (c) 2026 Skitzelles - part of Game Vault, https://github.com/skitzellez/xbox-game-vault
// Added to OpenJDK's java.desktop (GPLv2 + Classpath Exception) for the Xbox build.
//
// XboxAudio: a javax.sound mixer whose SourceDataLines play through the host app's XAudio2 voice. The Xbox app
// container has no DirectSound/WinMM, so Java's own mixer finds no device.
// The natives are registered by the host (JavaProbe.exe) with RegisterNatives; on a PC they are missing and
// enabled() turns the mixer off.
//
// 12-08: any number of lines at once, mixed here into the one voice (48 kHz stereo; a line at another rate is
// resampled). Java phone games (FreeJ2ME-Plus) keep a MIDI synthesizer line open all the time and open more for
// tones and sound effects: with one line the synthesizer took it and every other sound failed ("Can not open line").
package com.sun.media.sound;

import javax.sound.sampled.AudioFormat;
import javax.sound.sampled.DataLine;
import javax.sound.sampled.Line;
import javax.sound.sampled.LineUnavailableException;
import javax.sound.sampled.Mixer;
import javax.sound.sampled.SourceDataLine;
import javax.sound.sampled.spi.MixerProvider;
import java.util.concurrent.CopyOnWriteArrayList;

public final class XboxAudio {

    // ---- host natives ----
    static native int nOpen(int rate, int channels, int bufferBytes);   // 1 = ok
    static native int nWrite(byte[] b, int off, int len);              // bytes taken (0 = buffer full)
    static native int nQueued();                                        // bytes not yet heard
    static native long nPlayed();                                       // bytes heard since open
    static native void nRun(boolean run);                               // start / stop
    static native void nFlush();
    static native void nClose();

    private static Boolean ok;

    static synchronized boolean enabled() {
        if (ok == null) {
            boolean r = false;
            if (Boolean.getBoolean("xbox.audio")) {
                if (Boolean.getBoolean("xbox.audio.fake")) r = true;     // PC test: line matching only
                else try { nQueued(); r = true; } catch (UnsatisfiedLinkError e) { System.err.println("xbox audio: natives missing"); }
            }
            ok = r;
        }
        return ok;
    }

    static final AudioFormat[] FORMATS = {
        new AudioFormat(AudioFormat.Encoding.PCM_SIGNED, AudioSystem_NOT_SPECIFIED(), 16, 1, 2, AudioSystem_NOT_SPECIFIED(), false),
        new AudioFormat(AudioFormat.Encoding.PCM_SIGNED, AudioSystem_NOT_SPECIFIED(), 16, 2, 4, AudioSystem_NOT_SPECIFIED(), false),
    };
    private static float AudioSystem_NOT_SPECIFIED() { return javax.sound.sampled.AudioSystem.NOT_SPECIFIED; }

    static final DataLine.Info LINE_INFO = new DataLine.Info(SourceDataLine.class, FORMATS, 512, 1 << 20);

    static final Mixer.Info MIXER_INFO = new Mixer.Info("Xbox Audio", "Game Vault", "XAudio2 output", "1.1") { };

    public static final class Provider extends MixerProvider {
        @Override public Mixer.Info[] getMixerInfo() { return new Mixer.Info[] { MIXER_INFO }; }
        @Override public Mixer getMixer(Mixer.Info info) {
            if (info == null || info == MIXER_INFO) return XMixer.INSTANCE;
            throw new IllegalArgumentException("not the Xbox mixer: " + info);
        }
    }

    // ---- the mix: open lines -> one 48 kHz stereo stream to the host ----
    static final int OUT_RATE = 48000;
    static final int OUT_CHUNK = OUT_RATE / 100;              // frames per mix step (10 ms)
    static final int OUT_AHEAD = OUT_RATE * 4 * 60 / 1000;    // bytes kept queued at the host (60 ms)
    static final CopyOnWriteArrayList<XLine> lines = new CopyOnWriteArrayList<>();
    private static boolean outOpen;
    private static Thread mixThread;

    static synchronized boolean openOut() {
        if (outOpen) return true;
        if (nOpen(OUT_RATE, 2, OUT_RATE * 4 / 5) != 1) return false;   // host ring: 200 ms
        nRun(true);
        outOpen = true;
        mixThread = new Thread(XboxAudio::mixLoop, "xbox-audio-mix");
        mixThread.setDaemon(true);
        mixThread.setPriority(Thread.MAX_PRIORITY);
        mixThread.start();
        return true;
    }

    static void mixLoop() {
        int[] acc = new int[OUT_CHUNK * 2];
        byte[] out = new byte[OUT_CHUNK * 4];
        while (true) {
            try {
                if (nQueued() >= OUT_AHEAD) { Thread.sleep(2); continue; }
                java.util.Arrays.fill(acc, 0);
                for (XLine l : lines) l.mixInto(acc, OUT_CHUNK);
                for (int i = 0; i < acc.length; i++) {
                    int v = acc[i];
                    if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
                    out[2 * i] = (byte) v;
                    out[2 * i + 1] = (byte) (v >> 8);
                }
                int done = 0;
                while (done < out.length) {
                    int n = nWrite(out, done, out.length - done);
                    done += n;
                    if (n == 0) Thread.sleep(1);
                }
            } catch (InterruptedException e) {
                return;
            } catch (Throwable e) {
                System.err.println("xbox audio mix: " + e);
                try { Thread.sleep(10); } catch (InterruptedException ie) { return; }
            }
        }
    }

    static final class XMixer extends AbstractMixer {
        static final XMixer INSTANCE = new XMixer();

        private XMixer() {
            super(MIXER_INFO, null, new Line.Info[] { LINE_INFO }, new Line.Info[0]);
        }

        @Override public synchronized Line getLine(Line.Info info) throws LineUnavailableException {
            if (!info.matches(LINE_INFO)) throw new IllegalArgumentException("unsupported line " + info);
            AudioFormat f = FORMATS[1];
            int size = 16384;
            if (info instanceof DataLine.Info) {
                DataLine.Info d = (DataLine.Info) info;
                for (AudioFormat a : d.getFormats()) if (a.getChannels() == 1 || a.getChannels() == 2) { f = a; break; }
                if (d.getMaxBufferSize() > 0) size = d.getMaxBufferSize();
            }
            return new XLine(this, f, size);
        }

        @Override public int getMaxLines(Line.Info info) { return info.matches(LINE_INFO) ? javax.sound.sampled.AudioSystem.NOT_SPECIFIED : 0; }
        @Override protected void implOpen() { }
        @Override protected void implStart() { }
        @Override protected void implStop() { }
        @Override protected void implClose() { }
    }

    static final class XLine extends AbstractDataLine implements SourceDataLine {
        private byte[] ring = new byte[0];   // this line's bytes in its own format, waiting for the mix
        private int head, count;
        private int frame = 4, channels = 2;
        private double step = 1, frac;       // source frames per output frame, position between two frames
        private long consumed;               // source frames mixed so far (getLongFramePosition)
        private volatile boolean running;
        private volatile boolean flushed;

        XLine(XMixer m, AudioFormat f, int size) {
            super(LINE_INFO, m, null, f, size);
        }

        @Override void implOpen(AudioFormat f, int size) throws LineUnavailableException {
            if (f.getSampleSizeInBits() != 16 || f.isBigEndian()
                    || !AudioFormat.Encoding.PCM_SIGNED.equals(f.getEncoding())
                    || (f.getChannels() != 1 && f.getChannels() != 2))
                throw new LineUnavailableException("Xbox audio plays 16-bit little-endian PCM only, not " + f);
            if (f.getSampleRate() <= 0) f = new AudioFormat(OUT_RATE, 16, f.getChannels(), true, false);
            int fr = f.getFrameSize();
            if (size <= 0) size = (int) (f.getSampleRate() * fr / 5);   // 200 ms
            size = Math.max(size - size % fr, fr * 64);
            if (!openOut()) throw new LineUnavailableException("XAudio2 did not open");
            synchronized (this) {
                ring = new byte[size];
                head = count = 0;
                frame = fr;
                channels = f.getChannels();
                step = f.getSampleRate() / OUT_RATE;
                frac = 0;
                consumed = 0;
            }
            this.format = f;
            this.bufferSize = size;
            lines.add(this);
        }

        @Override void implClose() {
            lines.remove(this);
            running = false;
            synchronized (this) { count = 0; notifyAll(); }
        }
        @Override void implStart() { running = true; setActive(true); setStarted(true); }
        @Override void implStop() { running = false; setActive(false); setStarted(false); synchronized (this) { notifyAll(); } }

        // one 16-bit sample of source frame i (0 = the oldest waiting), channel c
        private int sample(int i, int c) {
            int p = head + i * frame + (channels == 2 ? c * 2 : 0);
            int n = ring.length;
            if (p >= n) p -= n * (p / n);
            int q = p + 1 == n ? 0 : p + 1;
            return (ring[p] & 0xff) | (ring[q] << 8);
        }

        // adds this line's next `frames` output frames (48 kHz stereo) into acc; called by the mix thread only
        synchronized void mixInto(int[] acc, int frames) {
            if (!running || count < frame) return;
            int have = count / frame;
            double pos = frac;
            int o = 0;
            for (; o < frames; o++) {
                int i = (int) pos;
                if (i + 1 >= have) break;   // linear blend needs the next frame too
                double t = pos - i;
                int l0 = sample(i, 0), l1 = sample(i + 1, 0);
                int r0 = channels == 2 ? sample(i, 1) : l0, r1 = channels == 2 ? sample(i + 1, 1) : l1;
                acc[2 * o] += (int) (l0 + (l1 - l0) * t);
                acc[2 * o + 1] += (int) (r0 + (r1 - r0) * t);
                pos += step;
            }
            int used = (int) pos;
            if (o < frames && used + 1 >= have) used = have;   // ran out: what is left was played as well
            if (used > have) used = have;
            frac = pos - (int) pos;
            if (used == have) frac = 0;
            head = (head + used * frame) % ring.length;
            count -= used * frame;
            consumed += used;
            notifyAll();   // room for write()
        }

        @Override public int write(byte[] b, int off, int len) {
            if (len % format.getFrameSize() != 0) throw new IllegalArgumentException("not whole frames: " + len);
            int done = 0;
            flushed = false;
            synchronized (this) {
                while (done < len && isOpen() && !flushed) {
                    int room = ring.length - count;
                    if (room < frame) {
                        if (!running) break;     // a stopped line does not drain: don't wait forever
                        try { wait(20); } catch (InterruptedException e) { break; }
                        continue;
                    }
                    int n = Math.min(len - done, room);
                    n -= n % frame;
                    int tail = (head + count) % ring.length;
                    int first = Math.min(n, ring.length - tail);
                    System.arraycopy(b, off + done, ring, tail, first);
                    if (n > first) System.arraycopy(b, off + done + first, ring, 0, n - first);
                    count += n;
                    done += n;
                }
            }
            return done;
        }

        @Override public synchronized int available() { return isOpen() ? ring.length - count : 0; }

        @Override public void drain() {
            synchronized (this) {
                while (isOpen() && running && count >= frame * 2) {
                    try { wait(20); } catch (InterruptedException e) { return; }
                }
            }
        }

        @Override public void flush() {
            if (!isOpen()) return;
            flushed = true;
            synchronized (this) { head = count = 0; frac = 0; notifyAll(); }
        }

        @Override public synchronized long getLongFramePosition() { return isOpen() ? consumed : 0; }
    }
}
