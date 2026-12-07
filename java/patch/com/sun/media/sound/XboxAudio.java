// Copyright (c) 2026 Skitzelles - part of Game Vault, https://github.com/skitzellez/xbox-game-vault
// Added to OpenJDK's java.desktop (GPLv2 + Classpath Exception) for the Xbox build.
//
// XboxAudio: a javax.sound mixer with one SourceDataLine that hands 16-bit PCM to the host app, which plays it
// through XAudio2. The Xbox app container has no DirectSound/WinMM, so Java's own mixer finds no device.
// The natives are registered by the host (JavaProbe.exe) with RegisterNatives; on a PC they are missing and
// enabled() turns the mixer off.
package com.sun.media.sound;

import javax.sound.sampled.AudioFormat;
import javax.sound.sampled.Control;
import javax.sound.sampled.DataLine;
import javax.sound.sampled.Line;
import javax.sound.sampled.LineUnavailableException;
import javax.sound.sampled.Mixer;
import javax.sound.sampled.SourceDataLine;
import javax.sound.sampled.spi.MixerProvider;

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

    static final Mixer.Info MIXER_INFO = new Mixer.Info("Xbox Audio", "Game Vault", "XAudio2 output", "1.0") { };

    public static final class Provider extends MixerProvider {
        @Override public Mixer.Info[] getMixerInfo() { return new Mixer.Info[] { MIXER_INFO }; }
        @Override public Mixer getMixer(Mixer.Info info) {
            if (info == null || info == MIXER_INFO) return XMixer.INSTANCE;
            throw new IllegalArgumentException("not the Xbox mixer: " + info);
        }
    }

    static final class XMixer extends AbstractMixer {
        static final XMixer INSTANCE = new XMixer();
        private XLine line;   // the host plays one stream at a time

        private XMixer() {
            super(MIXER_INFO, null, new Line.Info[] { LINE_INFO }, new Line.Info[0]);
        }

        @Override public synchronized Line getLine(Line.Info info) throws LineUnavailableException {
            if (!info.matches(LINE_INFO)) throw new IllegalArgumentException("unsupported line " + info);
            if (line != null && line.isOpen()) throw new LineUnavailableException("the Xbox audio line is in use");
            AudioFormat f = FORMATS[1];
            int size = 16384;
            if (info instanceof DataLine.Info) {
                DataLine.Info d = (DataLine.Info) info;
                for (AudioFormat a : d.getFormats()) if (a.getChannels() == 1 || a.getChannels() == 2) { f = a; break; }
                if (d.getMaxBufferSize() > 0) size = d.getMaxBufferSize();
            }
            line = new XLine(this, f, size);
            return line;
        }

        @Override public int getMaxLines(Line.Info info) { return info.matches(LINE_INFO) ? javax.sound.sampled.AudioSystem.NOT_SPECIFIED : 0; }
        @Override protected void implOpen() { }
        @Override protected void implStart() { }
        @Override protected void implStop() { }
        @Override protected void implClose() { }
    }

    static final class XLine extends AbstractDataLine implements SourceDataLine {
        private volatile boolean flushed;

        XLine(XMixer m, AudioFormat f, int size) {
            super(LINE_INFO, m, null, f, size);
        }

        @Override void implOpen(AudioFormat f, int size) throws LineUnavailableException {
            if (f.getSampleSizeInBits() != 16 || f.isBigEndian()
                    || !AudioFormat.Encoding.PCM_SIGNED.equals(f.getEncoding())
                    || (f.getChannels() != 1 && f.getChannels() != 2))
                throw new LineUnavailableException("Xbox audio plays 16-bit little-endian PCM only, not " + f);
            int frame = f.getFrameSize();
            if (size <= 0) size = (int) (f.getSampleRate() * frame / 5);   // 200 ms
            size -= size % frame;
            if (nOpen((int) f.getSampleRate(), f.getChannels(), size) != 1) throw new LineUnavailableException("XAudio2 did not open");
            this.format = f;
            this.bufferSize = size;
        }

        @Override void implClose() { nClose(); }
        @Override void implStart() { nRun(true); setActive(true); setStarted(true); }
        @Override void implStop() { nRun(false); setActive(false); setStarted(false); }

        @Override public int write(byte[] b, int off, int len) {
            if (len % format.getFrameSize() != 0) throw new IllegalArgumentException("not whole frames: " + len);
            int done = 0;
            flushed = false;
            while (done < len && isOpen() && !flushed) {
                int n = nWrite(b, off + done, len - done);
                done += n;
                if (n == 0) {
                    if (!isStartedRunning()) break;     // a stopped line does not drain: don't wait forever
                    try { Thread.sleep(2); } catch (InterruptedException e) { break; }
                }
            }
            return done;
        }

        @Override public int available() { return isOpen() ? Math.max(0, bufferSize - nQueued()) : 0; }

        @Override public void drain() {
            while (isOpen() && isStartedRunning() && nQueued() > 0) {
                try { Thread.sleep(2); } catch (InterruptedException e) { return; }
            }
        }

        @Override public void flush() { if (isOpen()) { flushed = true; nFlush(); } }

        @Override public long getLongFramePosition() {
            return isOpen() ? nPlayed() / format.getFrameSize() : 0;
        }

    }
}
