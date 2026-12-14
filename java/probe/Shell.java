// Copyright (c) 2026 Skitzelles - part of Game Vault, https://github.com/skitzellez/xbox-game-vault
// PolyForm Noncommercial License 1.0.0: not for sale, and this notice stays in every copy.
// Shell: runs any Java desktop program (here the RuneLite launcher) inside the Xbox app.
// A background thread copies Caciocavallo's virtual screen to the TV ~30 times a second, replays
// pad/mouse/keyboard input with java.awt.Robot and draws a pointer. On the PC (shell.pc=true) it saves
// shot.png every few seconds instead, so the same program can be checked without a console.
import java.awt.*;
import java.awt.event.InputEvent;
import java.awt.event.KeyEvent;
import java.awt.image.BufferedImage;
import java.io.*;
import java.lang.reflect.Method;
import javax.imageio.ImageIO;

public class Shell {
    static native void present(int[] argb, int w, int h);
    static native int input(int[] out);

    static int mx = 640, my = 360;          // pointer in TV space
    static volatile Rectangle view;         // game area on Cacio's screen (what fills the TV), null = whole screen
    static volatile Canvas game;            // the game's canvas, gets keyboard focus for arrow keys
    static Rectangle dst = new Rectangle(0, 0, 1280, 720);   // where the view lands on the TV
    static BufferedImage tv = new BufferedImage(1280, 720, BufferedImage.TYPE_INT_RGB);
    static PrintStream log;
    static volatile boolean dojaQuit;          // a DoJa game asked to quit (seen in its log line)
    static boolean j2me;                    // a Java phone game: FreeJ2ME-Plus runs it, the pad presses phone keys

    public static void main(String[] args) throws Throwable {
        File dir = new File(System.getProperty("probe.dir", "."));
        // the log also watches for a DoJa game's own quit: FreeJ2ME-Plus only logs "I-Appli sent termination
        // request" and draws "APP TERMINATED!" (Mobile.midlet is never set for DoJa), see the TV loop (12-13)
        log = new PrintStream(new FileOutputStream(new File(dir, "shell.log")), true, "UTF-8") {
            @Override public void println(String x) {
                if (x != null && x.contains("I-Appli sent termination request")) dojaQuit = true;
                super.println(x);
            }
        };
        System.setOut(log);
        System.setErr(log);
        boolean pc = Boolean.getBoolean("shell.pc");
        String target = System.getProperty("shell.main", "net.runelite.launcher.Launcher");
        String jar = System.getProperty("shell.jar", "");
        if (!jar.isEmpty()) {   // any desktop .jar: start what its manifest names
            try (java.util.jar.JarFile jf = new java.util.jar.JarFile(jar)) {
                java.util.jar.Manifest mf = jf.getManifest();
                String mc = mf == null ? null : mf.getMainAttributes().getValue("Main-Class");
                String midlet = mf == null ? null : mf.getMainAttributes().getValue("MIDlet-1");
                // a phone game (J2ME: MIDlet-1 and no Main-Class, or the link says so): FreeJ2ME-Plus, appreej2me_plus.jar
                j2me = Boolean.getBoolean("shell.j2me") || (mc == null && midlet != null);
                if (!j2me && mc == null) throw new IllegalStateException("no Main-Class in " + jar + " (not a program jar)");
                target = j2me ? "org.recompile.freej2me.FreeJ2ME" : mc.trim();
            }
        }
        String[] targetArgs = System.getProperty("shell.args", "").isEmpty() ? new String[0]
            : System.getProperty("shell.args").split(" ");
        if (j2me) {
            // FreeJ2ME checks this and starts a second copy of itself without it; Xbox apps can't start one
            // (the host already picked it: Shift_JIS for a DoJa game with its .jam, ISO_8859_1 for J2ME)
            if (!"Shift_JIS".equals(System.getProperty("file.encoding"))) System.setProperty("file.encoding", "ISO_8859_1");
            // A Japanese DoJa / i-mode game (GAME.jar + GAME.jam): FreeJ2ME-Plus finds the .jam only when the path
            // has no space or other URL-unsafe character ("Illegal character in path", PC too, 12-13), so such a game
            // is copied as a pair into the app's own folder (user.dir = LocalState\j2me) and runs from there
            File jam = new File(jar.replaceFirst("(?i)\\.jar$", ".jam"));
            if (jam.isFile() && !jar.matches("[A-Za-z0-9:/\\\\._-]+")) {
                try {
                    String safe = new File(jar).getName().replaceFirst("(?i)\\.jar$", "").replaceAll("[^A-Za-z0-9._-]", "_");
                    File dojaDir = new File(System.getProperty("user.dir"), "doja");
                    dojaDir.mkdirs();
                    File toJar = new File(dojaDir, safe + ".jar"), toJam = new File(dojaDir, safe + ".jam");
                    java.nio.file.Files.copy(new File(jar).toPath(), toJar.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
                    java.nio.file.Files.copy(jam.toPath(), toJam.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
                    log.println("shell: DoJa game copied to " + toJar + " (its path has characters FreeJ2ME can't read)");
                    jar = toJar.getPath();
                } catch (Exception e) { log.println("shell: DoJa copy failed: " + e); }
            }
            // file:///E:/... (FreeJ2ME URL-decodes it; the file:/E:/... form came back "File not found")
            targetArgs = new String[] { new File(jar).toURI().toString().replaceFirst("^file:/+", "file:///") };
        }
        log.println("shell: starting " + target + " " + String.join(" ", targetArgs));

        // RuneLite's Windows-only window helper (rlicn_<arch>.dll) needs a real HWND and crashes under
        // Caciocavallo. Refusing just that one library makes System.load throw; the client catches it and
        // goes on without it, the same as RuneLite on Mac and Linux. Everything else is allowed.
        if (Boolean.getBoolean("shell.runelite")) System.setSecurityManager(new SecurityManager() {
            @Override public void checkPermission(java.security.Permission p) {}
            @Override public void checkPermission(java.security.Permission p, Object ctx) {}
            @Override public void checkLink(String lib) {
                if (lib != null && lib.toLowerCase().contains("rlicn")) {
                    log.println("shell: skipping Windows-only helper " + lib);
                    throw new SecurityException("not available on Xbox: " + lib);
                }
            }
        });

        Thread tv = new Thread(() -> {
            try { screenLoop(dir, pc); } catch (Throwable e) { log.println("screen loop died: " + e); e.printStackTrace(log); }
        }, "tv-output");
        tv.setDaemon(true);
        tv.start();

        Method m = Class.forName(target).getMethod("main", String[].class);
        m.invoke(null, (Object) targetArgs);
        log.println("shell: " + target + ".main returned (program keeps running on its own threads)");
        // keep this thread alive: the host treats main returning as the end
        Thread.currentThread().join();
    }

    static Robot robot;
    static java.lang.reflect.Field midletField;   // FreeJ2ME's Mobile.midlet: null again once the game has closed
    static boolean midletSeen;

    static void screenLoop(File dir, boolean pc) throws Throwable {
        Robot robot = new Robot();
        Shell.robot = robot;
        // test hooks on the console: LocalState/test.txt line 1 = shell.clicks, line 2 = shell.keys
        File t = new File(dir, "test.txt");
        if (t.exists()) {
            java.util.List<String> l = java.nio.file.Files.readAllLines(t.toPath());
            if (l.size() > 0) System.setProperty("shell.clicks", l.get(0).trim());
            if (l.size() > 1) System.setProperty("shell.keys", l.get(1).trim());
            log.println("shell: test hooks " + l);
        }
        Rectangle all = new Rectangle(Toolkit.getDefaultToolkit().getScreenSize());
        int[] px = new int[all.width * all.height];
        int[] ev = new int[3 * 256];
        long lastShot = 0, frames = 0;
        log.println("shell: screen " + all.width + "x" + all.height + (pc ? " (PC: shot.png)" : " (TV)"));
        while (true) {
            long now = System.currentTimeMillis();
            if (!pc) {
                int n = input(ev);
                for (int i = 0; i + 2 < n; i += 3) {
                    try { replay(robot, ev[i], ev[i + 1], ev[i + 2]); } catch (Throwable e) { log.println("input error " + e); }
                }
            }
            if (frames % 15 == 0) findGame(all);
            Rectangle v = view != null ? view : all;
            BufferedImage img = robot.createScreenCapture(v);
            // full screen: the game area alone, scaled up to fit the TV (shape kept, black bars if needed)
            double sc = Math.min((double) all.width / v.width, (double) all.height / v.height);
            int dw = (int) Math.round(v.width * sc), dh = (int) Math.round(v.height * sc);
            dst = new Rectangle((all.width - dw) / 2, (all.height - dh) / 2, dw, dh);
            Graphics2D tg = tv.createGraphics();
            tg.setColor(Color.BLACK);
            tg.fillRect(0, 0, all.width, all.height);
            tg.setRenderingHint(RenderingHints.KEY_INTERPOLATION, RenderingHints.VALUE_INTERPOLATION_BILINEAR);
            tg.drawImage(img, dst.x, dst.y, dst.width, dst.height, null);
            tg.dispose();
            if (!pc && !j2me) drawPointer(tv.createGraphics(), mx, my);
            if (pc) {
                if (now - lastShot > 3000) {
                    ImageIO.write(tv, "png", new File(dir, "shot.png"));
                    ImageIO.write(robot.createScreenCapture(all), "png", new File(dir, "shot_raw.png"));
                    lastShot = now;
                }
            } else {
                tv.getRGB(0, 0, all.width, all.height, px, 0, all.width);
                present(px, all.width, all.height);
            }
            // live test hook: LocalState/now.txt = "key,downFrames" -> hold that key from now on (file removed)
            if (frames % 30 == 0) {
                File nf = new File(dir, "now.txt");
                if (nf.exists()) {
                    try {
                        String txt = new String(java.nio.file.Files.readAllBytes(nf.toPath())).trim();
                        if (txt.startsWith("T,")) { for (char ch : txt.substring(2).toCharArray()) typeChar(ch); nf.delete(); continue; }
                        if (txt.startsWith("B,")) { for (int i = Integer.parseInt(txt.substring(2)); i > 0; i--) { replay(robot, 5, 8, 0); replay(robot, 6, 8, 0); } nf.delete(); continue; }
                        String[] q = txt.split(",");
                        System.setProperty("shell.keys", q[0] + "," + (frames + 1) + "," + (frames + 1 + Long.parseLong(q[1])));
                    } catch (Exception e) { log.println("now.txt " + e); }
                    nf.delete();
                }
            }
            for (String k : System.getProperty("shell.keys", "").split(";")) {
                String[] q = k.split(",");
                if (q.length == 3 && Long.parseLong(q[1]) == frames) { log.println("shell: scripted key down " + k); replay(robot, 5, Integer.parseInt(q[0]), 0); }
                if (q.length == 3 && Long.parseLong(q[2]) == frames) replay(robot, 6, Integer.parseInt(q[0]), 0);
            }
            if (frames % 30 == 0 && !Boolean.getBoolean("shell.nopin")) pinWindows(all);
            for (String c : System.getProperty("shell.clicks", "").split(";")) {
                String[] cv = c.split(",");
                if (cv.length == 3 && Long.parseLong(cv[2]) == frames) {
                    log.println("shell: scripted click " + c);
                    Point sp = toScreen(Integer.parseInt(cv[0]), Integer.parseInt(cv[1]));
                    robot.mouseMove(sp.x, sp.y);
                    robot.mousePress(InputEvent.BUTTON1_DOWN_MASK);
                    robot.mouseRelease(InputEvent.BUTTON1_DOWN_MASK);
                }
            }
            // a phone game that closed itself (its Exit): FreeJ2ME then only shows "APP TERMINATED!" and stays open;
            // ending here sends the player back to Game Vault (the host's exit hook)
            if (j2me && frames % 15 == 0) {
                try {
                    if (midletField == null) {
                        midletField = Class.forName("org.recompile.mobile.Mobile").getDeclaredField("midlet");
                        midletField.setAccessible(true);
                    }
                    if (dojaQuit) { log.println("shell: the DoJa game closed itself: back to Game Vault"); System.exit(0); }
                    boolean running = midletField.get(null) != null;
                    if (running) midletSeen = true;
                    else if (midletSeen) { log.println("shell: the phone game closed itself: back to Game Vault"); System.exit(0); }
                } catch (Throwable e) { if (frames % 900 == 0) log.println("shell: midlet check " + e); }
            }
            if (frames % 300 == 150 && Boolean.getBoolean("shell.dump")) dumpTree();
            if (++frames % 900 == 1) log.println("shell: frame " + frames);
            long left = 33 - (System.currentTimeMillis() - now);
            if (left > 0) Thread.sleep(left);
        }
    }

    // Cacio draws a heavyweight Canvas inside a frame with the frame's screen position added twice, so the
    // OSRS game area shows up shifted away from where clicks land. Pinning every top-level frame to (0,0)
    // at full screen size makes both line up, and the game fills the TV.
    static void pinWindows(Rectangle all) {
        java.awt.EventQueue.invokeLater(() -> {
            for (Frame f : Frame.getFrames()) {
                if (!f.isVisible()) continue;
                if (f.getX() != 0 || f.getY() != 0) log.println("shell: pinning window '" + f.getTitle() + "' from " + f.getBounds());
                if (f.getX() != 0 || f.getY() != 0 || f.getWidth() != all.width || f.getHeight() != all.height)
                    f.setBounds(0, 0, all.width, all.height);
            }
        });
    }

    // debug: every heavyweight's AWT bounds/screen spot vs. where Cacio's ManagedWindow thinks it is
    static void dumpTree() {
        java.awt.EventQueue.invokeLater(() -> {
            log.println("---- tree ----");
            for (Frame f : Frame.getFrames()) if (f.isVisible()) dump(f, 0);
        });
    }

    static void dump(Component c, int depth) {
        if (!c.isLightweight() || depth < 2) {
            String where = "";
            try { where = " screen=" + c.getLocationOnScreen(); } catch (Throwable e) { where = " screen=?"; }
            String mw = "";
            try {
                Object peer = java.awt.Component.class.getDeclaredMethod("getPeer") == null ? null : null;
            } catch (Throwable e) {}
            try {
                java.lang.reflect.Field pf = Component.class.getDeclaredField("peer");
                pf.setAccessible(true);
                Object peer = pf.get(c);
                if (peer != null) {
                    Class<?> k = peer.getClass();
                    while (k != null && !k.getSimpleName().equals("CacioComponentPeer")) k = k.getSuperclass();
                    if (k != null) {
                        java.lang.reflect.Field wf = k.getDeclaredField("platformWindow");
                        wf.setAccessible(true);
                        Object w = wf.get(peer);
                        java.lang.reflect.Method gb = w.getClass().getMethod("getBounds");
                        java.lang.reflect.Method gl = w.getClass().getMethod("getLocationOnScreen");
                        gb.setAccessible(true);
                        gl.setAccessible(true);
                        java.lang.reflect.Field par = w.getClass().getDeclaredField("parent");
                        par.setAccessible(true);
                        Object pw = par.get(w);
                        mw = " | mw=" + gb.invoke(w) + " mwScreen=" + gl.invoke(w) + " mwParent=" + (pw == null ? "null" : pw.getClass().getSimpleName() + "@" + Integer.toHexString(System.identityHashCode(pw)))
                            + " mwSelf=@" + Integer.toHexString(System.identityHashCode(w));
                    }
                }
            } catch (Throwable e) { mw = " | mw?" + e; }
            String gfx = "";
            if (!c.isLightweight()) {
                try {
                    Graphics2D g = (Graphics2D) c.getGraphics();
                    if (g != null) {
                        gfx = " freshGfx=" + (int) g.getTransform().getTranslateX() + "," + (int) g.getTransform().getTranslateY();
                        g.dispose();
                    }
                } catch (Throwable e) { gfx = " freshGfx?" + e; }
            }
            log.println("  ".repeat(depth) + c.getClass().getName() + " " + c.getBounds() + (c.isLightweight() ? " LW" : " HW") + where + gfx + mw);
        }
        if (c instanceof Container) for (Component k : ((Container) c).getComponents()) dump(k, depth + 1);
    }

    // the biggest showing Canvas is the game (OSRS draws into one Canvas)
    static void findGame(Rectangle all) {
        java.awt.EventQueue.invokeLater(() -> {
            Canvas best = null;
            for (Frame f : Frame.getFrames()) if (f.isShowing()) best = biggest(f, best);
            game = best;
            Component area = best;
            if (j2me) {   // FreeJ2ME's phone screen (FreeJ2ME$LCD, a panel under its menu bar) fills the TV
                area = null;
                for (Frame f : Frame.getFrames()) if (f.isShowing() && area == null) area = findLcd(f);
            }
            if (area != null && area.getWidth() > 200 && area.getHeight() > 150) {
                Point p = area.getLocationOnScreen();
                Rectangle r = new Rectangle(p.x, p.y, area.getWidth(), area.getHeight()).intersection(all);
                if (!r.equals(view)) log.println("shell: game area " + r);
                view = r;
            } else {
                view = null;
            }
        });
    }

    static Component findLcd(Container c) {
        for (Component k : c.getComponents()) {
            if (!k.isShowing()) continue;
            if (k.getClass().getName().endsWith("$LCD")) return k;
            if (k instanceof Container) { Component r = findLcd((Container) k); if (r != null) return r; }
        }
        return null;
    }

    static Canvas biggest(Container c, Canvas best) {
        for (Component k : c.getComponents()) {
            if (!k.isShowing()) continue;
            if (k instanceof Canvas && (best == null || k.getWidth() * k.getHeight() > best.getWidth() * best.getHeight())) best = (Canvas) k;
            if (k instanceof Container) best = biggest((Container) k, best);
        }
        return best;
    }

    // TV pointer -> Cacio screen point inside the game area
    static Point toScreen(int x, int y) {
        Rectangle v = view != null ? view : new Rectangle(0, 0, 1280, 720);
        Rectangle d = dst;
        int cx = v.x + (int) ((long) (Math.max(d.x, Math.min(x, d.x + d.width - 1)) - d.x) * v.width / d.width);
        int cy = v.y + (int) ((long) (Math.max(d.y, Math.min(y, d.y + d.height - 1)) - d.y) * v.height / d.height);
        return new Point(cx, cy);
    }

    // keys only reach the game when its canvas owns the keyboard focus (arrow keys = OSRS camera)
    static void focusGame() {
        Canvas g = game;
        if (g == null || g.isFocusOwner()) return;
        Component owner = KeyboardFocusManager.getCurrentKeyboardFocusManager().getFocusOwner();
        if (owner instanceof javax.swing.text.JTextComponent) return;
        try { java.awt.EventQueue.invokeAndWait(g::requestFocusInWindow); } catch (Exception e) { }
    }

    // a character from the Xbox keyboard: pressed, typed, released, straight to whatever has keyboard focus
    // (the game canvas, or a RuneLite text box), so any letter or symbol works without a keyboard layout
    static void typeChar(char c) {
        if (j2me) {   // FreeJ2ME's keys: the phone's 0-9 on the number pad, * on E, # on R
            int vk = c >= '0' && c <= '9' ? KeyEvent.VK_NUMPAD0 + (c - '0') : c == '*' ? KeyEvent.VK_E : c == '#' ? KeyEvent.VK_R : 0;
            if (vk != 0 && robot != null) { robot.keyPress(vk); robot.keyRelease(vk); }
            return;
        }
        focusGame();
        Component t = KeyboardFocusManager.getCurrentKeyboardFocusManager().getFocusOwner();
        if (t == null) t = game;
        if (t == null) return;
        int code = KeyEvent.getExtendedKeyCodeForChar(c);
        int mods = Character.isUpperCase(c) ? InputEvent.SHIFT_DOWN_MASK : 0;
        long now = System.currentTimeMillis();
        EventQueue q = Toolkit.getDefaultToolkit().getSystemEventQueue();
        q.postEvent(new KeyEvent(t, KeyEvent.KEY_PRESSED, now, mods, code, c));
        q.postEvent(new KeyEvent(t, KeyEvent.KEY_TYPED, now, mods, KeyEvent.VK_UNDEFINED, c));
        q.postEvent(new KeyEvent(t, KeyEvent.KEY_RELEASED, now, mods, code, c));
    }

    // Phone keys from the pad (FreeJ2ME-Plus's own keyboard layout): A / RT = OK (Enter), X / LT = 5,
    // LB = left soft key (Q), RB and B = right soft key (W, most games' Back), D-pad / right stick = arrows
    static void replayPhone(Robot r, int type, int a, int b) {
        switch (type) {
            case 2: r.keyPress(a == 3 ? KeyEvent.VK_NUMPAD5 : KeyEvent.VK_ENTER); break;
            case 3: r.keyRelease(a == 3 ? KeyEvent.VK_NUMPAD5 : KeyEvent.VK_ENTER); break;
            case 4: { int k = a < 0 ? KeyEvent.VK_Q : KeyEvent.VK_W; r.keyPress(k); r.keyRelease(k); break; }
            case 5: r.keyPress(a == 27 ? KeyEvent.VK_W : a); break;
            case 6: r.keyRelease(a == 27 ? KeyEvent.VK_W : a); break;
            case 7: typeChar((char) a); break;
        }
    }

    static void replay(Robot r, int type, int a, int b) {
        if (j2me) { replayPhone(r, type, a, b); return; }
        switch (type) {
            case 1: { mx = a; my = b; Point p = toScreen(a, b); r.mouseMove(p.x, p.y); break; }
            case 2: r.mousePress(a == 3 ? InputEvent.BUTTON3_DOWN_MASK : InputEvent.BUTTON1_DOWN_MASK); break;
            case 3: r.mouseRelease(a == 3 ? InputEvent.BUTTON3_DOWN_MASK : InputEvent.BUTTON1_DOWN_MASK); break;
            case 4: r.mouseWheel(a); break;
            case 7: typeChar((char) a); break;
            case 5: focusGame(); r.keyPress(a); break;
            case 6: r.keyRelease(a); break;
        }
    }

    static void drawPointer(Graphics2D g, int x, int y) {
        g.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);
        int[] xs = {0, 0, 5, 9, 12, 8, 13};
        int[] ys = {0, 18, 14, 22, 20, 13, 13};
        Polygon p = new Polygon();
        for (int i = 0; i < xs.length; i++) p.addPoint(x + xs[i], y + ys[i]);
        g.setColor(Color.WHITE);
        g.fillPolygon(p);
        g.setColor(Color.BLACK);
        g.setStroke(new BasicStroke(1.2f));
        g.drawPolygon(p);
        g.dispose();
    }
}
