// Copyright (c) 2026 Skitzelles - part of Game Vault, https://github.com/skitzellez/xbox-game-vault
// PolyForm Noncommercial License 1.0.0: not for sale, and this notice stays in every copy.
// Java Probe checks, one at a time, each logged before and after so a hard crash still shows where it died.
import java.awt.*;
import java.awt.image.BufferedImage;
import java.io.*;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.time.Duration;
import javax.imageio.ImageIO;
import javax.swing.*;

public class Probe {
    static PrintStream log;
    static File dir;

    static void say(String s) {
        log.println(s);
        log.flush();
    }

    interface Step { void run() throws Throwable; }

    static void step(String name, Step s) {
        say("== " + name);
        long t = System.currentTimeMillis();
        try {
            s.run();
            say("   OK (" + (System.currentTimeMillis() - t) + " ms)");
        } catch (Throwable e) {
            say("   FAILED: " + e);
            e.printStackTrace(log);
            log.flush();
        }
    }

    public static void main(String[] args) throws Exception {
        dir = new File(System.getProperty("probe.dir", "."));
        log = new PrintStream(new FileOutputStream(new File(dir, "probe.log")), true, "UTF-8");
        System.setOut(log);
        System.setErr(log);

        step("1 java runs", () -> {
            say("   java " + System.getProperty("java.runtime.version") + " " + System.getProperty("java.vm.name"));
            say("   os " + System.getProperty("os.name") + " " + System.getProperty("os.version"));
            say("   cpus " + Runtime.getRuntime().availableProcessors() + ", max heap "
                + Runtime.getRuntime().maxMemory() / 1048576 + " MB");
        });

        step("2 https: oldschool.runescape.com", () -> https("https://oldschool.runescape.com/"));
        step("2b https: RuneLite bootstrap", () -> https("https://static.runelite.net/bootstrap.json"));

        step("3a draw shapes (Java2D, no text)", () -> {
            BufferedImage img = new BufferedImage(320, 180, BufferedImage.TYPE_INT_RGB);
            Graphics2D g = img.createGraphics();
            g.setPaint(new GradientPaint(0, 0, new Color(20, 40, 90), 320, 180, new Color(90, 160, 255)));
            g.fillRect(0, 0, 320, 180);
            g.setColor(Color.ORANGE);
            g.fillOval(110, 40, 100, 100);
            g.dispose();
            ImageIO.write(img, "png", new File(dir, "3a_shapes.png"));
        });

        step("3b draw text (fonts)", () -> {
            say("   fonts: " + String.join(", ",
                java.util.Arrays.copyOf(GraphicsEnvironment.getLocalGraphicsEnvironment().getAvailableFontFamilyNames(), 8)));
            BufferedImage img = new BufferedImage(480, 120, BufferedImage.TYPE_INT_RGB);
            Graphics2D g = img.createGraphics();
            g.setRenderingHint(RenderingHints.KEY_TEXT_ANTIALIASING, RenderingHints.VALUE_TEXT_ANTIALIAS_ON);
            g.setColor(Color.WHITE);
            g.setFont(new Font(Font.SANS_SERIF, Font.BOLD, 32));
            g.drawString("Java on Xbox", 20, 70);
            g.dispose();
            ImageIO.write(img, "png", new File(dir, "3b_text.png"));
        });

        step("4a AWT window (Frame + Canvas) via Caciocavallo", () -> {
            say("   toolkit " + Toolkit.getDefaultToolkit().getClass().getName());
            say("   screen " + Toolkit.getDefaultToolkit().getScreenSize());
            Frame f = new Frame("OSRS test");
            Canvas c = new Canvas() {
                public void paint(Graphics g) {
                    g.setColor(new Color(60, 50, 30));
                    g.fillRect(0, 0, getWidth(), getHeight());
                    g.setColor(Color.YELLOW);
                    g.setFont(new Font(Font.SERIF, Font.BOLD, 28));
                    g.drawString("AWT Canvas works", 40, 80);
                }
            };
            c.setPreferredSize(new Dimension(765, 503));   // classic OSRS game size
            f.add(c);
            f.pack();
            f.setLocation(20, 20);
            f.setVisible(true);
            Thread.sleep(1500);
            shot("4a_awt.png");
            f.dispose();
        });

        step("4b Swing window (JFrame like RuneLite) via Caciocavallo", () -> {
            final JFrame[] fr = new JFrame[1];
            SwingUtilities.invokeAndWait(() -> {
                JFrame f = new JFrame("RuneLite-style Swing test");
                JPanel p = new JPanel(new BorderLayout());
                p.add(new JLabel("Swing works on Xbox", SwingConstants.CENTER), BorderLayout.CENTER);
                p.add(new JButton("Login"), BorderLayout.SOUTH);
                p.add(new JList<>(new String[]{"World 301", "World 302", "World 308"}), BorderLayout.EAST);
                f.setContentPane(p);
                f.setSize(640, 400);
                f.setLocation(300, 200);
                f.setVisible(true);
                fr[0] = f;
            });
            Thread.sleep(1500);
            shot("4b_swing.png");
            SwingUtilities.invokeAndWait(() -> fr[0].dispose());
        });

        say("ALL STEPS DONE");
        if (Boolean.getBoolean("probe.exit")) System.exit(0);
        step("5 live picture on the TV", Probe::liveScene);
    }

    // filled in by the Xbox host (RegisterNatives): copies one 1280x720 ARGB frame to the TV
    static native void present(int[] argb, int w, int h);
    // filled in by the Xbox host: queued input events as {type, a, b} triples, returns ints written
    static native int input(int[] out);

    static volatile String lastInput = "none yet";
    static int mx = 640, my = 360;

    // Interactive test scene: both windows stay open, input from pad/mouse/keyboard is replayed with Robot,
    // a pointer is drawn on top, and the virtual screen goes to the TV ~30 times a second.
    static void liveScene() throws Throwable {
        final JLabel clock = new JLabel("", SwingConstants.CENTER);
        final long start = System.currentTimeMillis();
        final int[] ticks = {0};
        final java.util.List<Point> dots = new java.util.ArrayList<>();
        Frame awt = new Frame("AWT Canvas (how the OSRS game screen draws)");
        Canvas c = new Canvas() {
            public void paint(Graphics g) {
                int t = ticks[0];
                g.setColor(new Color(60, 50, 30));
                g.fillRect(0, 0, getWidth(), getHeight());
                g.setColor(Color.ORANGE);
                g.fillOval(40 + (t * 6) % (getWidth() - 120), 200, 50, 50);
                g.setColor(Color.YELLOW);
                g.setFont(new Font(Font.SERIF, Font.BOLD, 30));
                g.drawString("Java on Xbox Series X", 30, 50);
                g.setFont(new Font(Font.SANS_SERIF, Font.PLAIN, 18));
                g.drawString("Click here to drop dots. Last input: " + lastInput, 30, 85);
                g.setColor(Color.CYAN);
                synchronized (dots) { for (Point d : dots) g.fillOval(d.x - 6, d.y - 6, 12, 12); }
            }
            public void update(Graphics g) { paint(g); }
        };
        c.addMouseListener(new java.awt.event.MouseAdapter() {
            public void mousePressed(java.awt.event.MouseEvent e) {
                synchronized (dots) { dots.add(e.getPoint()); if (dots.size() > 40) dots.remove(0); }
                lastInput = (e.getButton() == 3 ? "right" : "left") + " click at " + e.getX() + "," + e.getY();
            }
        });
        c.addKeyListener(new java.awt.event.KeyAdapter() {
            public void keyPressed(java.awt.event.KeyEvent e) { lastInput = "key " + java.awt.event.KeyEvent.getKeyText(e.getKeyCode()); }
        });
        c.setPreferredSize(new Dimension(600, 300));
        awt.add(c);
        awt.pack();
        awt.setLocation(30, 30);
        awt.setVisible(true);

        SwingUtilities.invokeAndWait(() -> {
            JFrame f = new JFrame("Swing (how RuneLite draws)");
            JPanel p = new JPanel(new BorderLayout(8, 8));
            JPanel mid = new JPanel(new GridLayout(3, 1, 6, 6));
            clock.setFont(clock.getFont().deriveFont(Font.BOLD, 20f));
            mid.add(clock);
            JTextField field = new JTextField("Type here with a USB keyboard");
            mid.add(field);
            final int[] clicks = {0};
            JButton btn = new JButton("Login (clicked 0 times)");
            btn.addActionListener(e -> btn.setText("Login (clicked " + (++clicks[0]) + " times)"));
            mid.add(btn);
            p.add(mid, BorderLayout.CENTER);
            String[] worlds = new String[40];
            for (int i = 0; i < worlds.length; i++) worlds[i] = "World " + (301 + i);
            JList<String> list = new JList<>(worlds);
            p.add(new JScrollPane(list), BorderLayout.EAST);
            p.setBorder(BorderFactory.createEmptyBorder(8, 8, 8, 8));
            f.setContentPane(p);
            f.setSize(600, 320);
            f.setLocation(650, 370);
            f.setVisible(true);
        });

        Robot robot = new Robot();
        Rectangle all = new Rectangle(Toolkit.getDefaultToolkit().getScreenSize());
        int[] px = new int[all.width * all.height];
        int[] ev = new int[3 * 256];
        robot.mouseMove(mx, my);
        say("   presenting " + all.width + "x" + all.height + " with input");
        while (true) {
            long now = System.currentTimeMillis();
            int n = input(ev);
            for (int i = 0; i + 2 < n; i += 3) {
                try { replay(robot, ev[i], ev[i + 1], ev[i + 2]); } catch (Throwable e) { say("   input error " + e); }
            }
            ticks[0]++;
            final String text = "Live for " + (now - start) / 1000 + " s";
            SwingUtilities.invokeLater(() -> clock.setText(text));
            c.repaint();
            BufferedImage img = robot.createScreenCapture(all);
            drawPointer(img.createGraphics(), mx, my);
            img.getRGB(0, 0, all.width, all.height, px, 0, all.width);
            present(px, all.width, all.height);
            long left = 33 - (System.currentTimeMillis() - now);
            if (left > 0) Thread.sleep(left);
        }
    }

    static void replay(Robot r, int type, int a, int b) {
        switch (type) {
            case 1: mx = a; my = b; r.mouseMove(a, b); break;
            case 2: r.mousePress(a == 3 ? java.awt.event.InputEvent.BUTTON3_DOWN_MASK : java.awt.event.InputEvent.BUTTON1_DOWN_MASK); break;
            case 3: r.mouseRelease(a == 3 ? java.awt.event.InputEvent.BUTTON3_DOWN_MASK : java.awt.event.InputEvent.BUTTON1_DOWN_MASK); break;
            case 4: r.mouseWheel(a); lastInput = "wheel " + a; break;
            case 5: r.keyPress(a); lastInput = "key " + java.awt.event.KeyEvent.getKeyText(a); break;
            case 6: r.keyRelease(a); break;
        }
    }

    // classic arrow pointer, white with a black outline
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

    static void https(String url) throws Exception {
        HttpClient c = HttpClient.newBuilder().connectTimeout(Duration.ofSeconds(15))
            .followRedirects(HttpClient.Redirect.NORMAL).build();
        HttpResponse<String> r = c.send(HttpRequest.newBuilder(URI.create(url)).timeout(Duration.ofSeconds(20)).build(),
            HttpResponse.BodyHandlers.ofString());
        say("   http " + r.statusCode() + ", " + r.body().length() + " chars");
    }

    static void shot(String name) throws Exception {
        Rectangle all = new Rectangle(Toolkit.getDefaultToolkit().getScreenSize());
        BufferedImage img = new Robot().createScreenCapture(all);
        ImageIO.write(img, "png", new File(dir, name));
        say("   saved " + name + " " + img.getWidth() + "x" + img.getHeight());
    }
}
