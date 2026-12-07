// Copyright (c) 2026 Skitzelles - part of Game Vault, https://github.com/skitzellez/xbox-game-vault
// Added to Caciocavallo (GPLv2 + Classpath Exception) for the Xbox build.
//
// LiveGraphics: a Graphics2D for a heavyweight Canvas that never goes stale. Cacio's normal Graphics bakes the
// canvas' screen position in when it is made; programs that keep one Graphics forever (the OSRS client does)
// then keep drawing at an old spot after the window or the canvas moves. This one only remembers the drawing
// state (transform, clip, colour, font, paint, stroke, composite, hints) and, for every drawing call, asks the
// peer for a fresh Graphics at the canvas' current position, applies the state, draws, and disposes it.
package com.github.caciocavallosilano.cacio.peer;

import java.awt.*;
import java.awt.font.FontRenderContext;
import java.awt.font.GlyphVector;
import java.awt.geom.AffineTransform;
import java.awt.geom.Area;
import java.awt.geom.NoninvertibleTransformException;
import java.awt.image.BufferedImage;
import java.awt.image.BufferedImageOp;
import java.awt.image.ImageObserver;
import java.awt.image.RenderedImage;
import java.awt.image.renderable.RenderableImage;
import java.text.AttributedCharacterIterator;
import java.util.Map;

class LiveGraphics extends Graphics2D {

    private final CacioCanvasPeer peer;
    private AffineTransform tx = new AffineTransform();
    private Shape clip;               // in canvas space (identity transform), null = whole canvas
    private Color color;
    private Paint paint;
    private Font font;
    private Color background;
    private Composite composite;
    private Stroke stroke;
    private RenderingHints hints;
    private Color xor;                // null = paint mode

    LiveGraphics(CacioCanvasPeer p) {
        peer = p;
        Graphics2D g = p.freshGraphics();
        try {
            color = g.getColor();
            paint = g.getPaint();
            font = g.getFont();
            background = g.getBackground();
            composite = g.getComposite();
            stroke = g.getStroke();
            hints = (RenderingHints) g.getRenderingHints().clone();
        } finally {
            g.dispose();
        }
    }

    private LiveGraphics(LiveGraphics o) {
        peer = o.peer;
        tx = new AffineTransform(o.tx);
        clip = o.clip;
        color = o.color;
        paint = o.paint;
        font = o.font;
        background = o.background;
        composite = o.composite;
        stroke = o.stroke;
        hints = (RenderingHints) o.hints.clone();
        xor = o.xor;
    }

    // a fresh Graphics at the canvas' current position, with our state applied
    private Graphics2D g() {
        Graphics2D g = peer.freshGraphics();
        g.setRenderingHints(hints);
        if (clip != null) g.setClip(clip);
        g.setTransform(tx);
        g.setComposite(composite);
        g.setPaint(paint);
        if (paint == color) g.setColor(color);
        g.setFont(font);
        g.setBackground(background);
        g.setStroke(stroke);
        if (xor != null) g.setXORMode(xor);
        return g;
    }

    private Shape toCanvas(Shape s) {
        return s == null ? null : tx.createTransformedShape(s);
    }

    private Shape toUser(Shape s) {
        if (s == null) return null;
        try {
            return tx.createInverse().createTransformedShape(s);
        } catch (NoninvertibleTransformException e) {
            return null;
        }
    }

    // ---- drawing: each call uses a fresh Graphics ----
    @Override public void draw(Shape s) { Graphics2D g = g(); try { g.draw(s); } finally { g.dispose(); } }
    @Override public void fill(Shape s) { Graphics2D g = g(); try { g.fill(s); } finally { g.dispose(); } }
    @Override public boolean drawImage(Image img, AffineTransform xform, ImageObserver obs) { Graphics2D g = g(); try { return g.drawImage(img, xform, obs); } finally { g.dispose(); } }
    @Override public void drawImage(BufferedImage img, BufferedImageOp op, int x, int y) { Graphics2D g = g(); try { g.drawImage(img, op, x, y); } finally { g.dispose(); } }
    @Override public void drawRenderedImage(RenderedImage img, AffineTransform xform) { Graphics2D g = g(); try { g.drawRenderedImage(img, xform); } finally { g.dispose(); } }
    @Override public void drawRenderableImage(RenderableImage img, AffineTransform xform) { Graphics2D g = g(); try { g.drawRenderableImage(img, xform); } finally { g.dispose(); } }
    @Override public void drawString(String s, int x, int y) { Graphics2D g = g(); try { g.drawString(s, x, y); } finally { g.dispose(); } }
    @Override public void drawString(String s, float x, float y) { Graphics2D g = g(); try { g.drawString(s, x, y); } finally { g.dispose(); } }
    @Override public void drawString(AttributedCharacterIterator it, int x, int y) { Graphics2D g = g(); try { g.drawString(it, x, y); } finally { g.dispose(); } }
    @Override public void drawString(AttributedCharacterIterator it, float x, float y) { Graphics2D g = g(); try { g.drawString(it, x, y); } finally { g.dispose(); } }
    @Override public void drawGlyphVector(GlyphVector gv, float x, float y) { Graphics2D g = g(); try { g.drawGlyphVector(gv, x, y); } finally { g.dispose(); } }
    @Override public void copyArea(int x, int y, int w, int h, int dx, int dy) { Graphics2D g = g(); try { g.copyArea(x, y, w, h, dx, dy); } finally { g.dispose(); } }
    @Override public void drawLine(int x1, int y1, int x2, int y2) { Graphics2D g = g(); try { g.drawLine(x1, y1, x2, y2); } finally { g.dispose(); } }
    @Override public void fillRect(int x, int y, int w, int h) { Graphics2D g = g(); try { g.fillRect(x, y, w, h); } finally { g.dispose(); } }
    @Override public void clearRect(int x, int y, int w, int h) { Graphics2D g = g(); try { g.clearRect(x, y, w, h); } finally { g.dispose(); } }
    @Override public void drawRoundRect(int x, int y, int w, int h, int aw, int ah) { Graphics2D g = g(); try { g.drawRoundRect(x, y, w, h, aw, ah); } finally { g.dispose(); } }
    @Override public void fillRoundRect(int x, int y, int w, int h, int aw, int ah) { Graphics2D g = g(); try { g.fillRoundRect(x, y, w, h, aw, ah); } finally { g.dispose(); } }
    @Override public void drawOval(int x, int y, int w, int h) { Graphics2D g = g(); try { g.drawOval(x, y, w, h); } finally { g.dispose(); } }
    @Override public void fillOval(int x, int y, int w, int h) { Graphics2D g = g(); try { g.fillOval(x, y, w, h); } finally { g.dispose(); } }
    @Override public void drawArc(int x, int y, int w, int h, int sa, int aa) { Graphics2D g = g(); try { g.drawArc(x, y, w, h, sa, aa); } finally { g.dispose(); } }
    @Override public void fillArc(int x, int y, int w, int h, int sa, int aa) { Graphics2D g = g(); try { g.fillArc(x, y, w, h, sa, aa); } finally { g.dispose(); } }
    @Override public void drawPolyline(int[] xs, int[] ys, int n) { Graphics2D g = g(); try { g.drawPolyline(xs, ys, n); } finally { g.dispose(); } }
    @Override public void drawPolygon(int[] xs, int[] ys, int n) { Graphics2D g = g(); try { g.drawPolygon(xs, ys, n); } finally { g.dispose(); } }
    @Override public void fillPolygon(int[] xs, int[] ys, int n) { Graphics2D g = g(); try { g.fillPolygon(xs, ys, n); } finally { g.dispose(); } }
    @Override public boolean drawImage(Image img, int x, int y, ImageObserver o) { Graphics2D g = g(); try { return g.drawImage(img, x, y, o); } finally { g.dispose(); } }
    @Override public boolean drawImage(Image img, int x, int y, int w, int h, ImageObserver o) { Graphics2D g = g(); try { return g.drawImage(img, x, y, w, h, o); } finally { g.dispose(); } }
    @Override public boolean drawImage(Image img, int x, int y, Color bg, ImageObserver o) { Graphics2D g = g(); try { return g.drawImage(img, x, y, bg, o); } finally { g.dispose(); } }
    @Override public boolean drawImage(Image img, int x, int y, int w, int h, Color bg, ImageObserver o) { Graphics2D g = g(); try { return g.drawImage(img, x, y, w, h, bg, o); } finally { g.dispose(); } }
    @Override public boolean drawImage(Image img, int dx1, int dy1, int dx2, int dy2, int sx1, int sy1, int sx2, int sy2, ImageObserver o) { Graphics2D g = g(); try { return g.drawImage(img, dx1, dy1, dx2, dy2, sx1, sy1, sx2, sy2, o); } finally { g.dispose(); } }
    @Override public boolean drawImage(Image img, int dx1, int dy1, int dx2, int dy2, int sx1, int sy1, int sx2, int sy2, Color bg, ImageObserver o) { Graphics2D g = g(); try { return g.drawImage(img, dx1, dy1, dx2, dy2, sx1, sy1, sx2, sy2, bg, o); } finally { g.dispose(); } }

    @Override public boolean hit(Rectangle rect, Shape s, boolean onStroke) { Graphics2D g = g(); try { return g.hit(rect, s, onStroke); } finally { g.dispose(); } }
    @Override public GraphicsConfiguration getDeviceConfiguration() { Graphics2D g = peer.freshGraphics(); try { return g.getDeviceConfiguration(); } finally { g.dispose(); } }
    @Override public FontRenderContext getFontRenderContext() { Graphics2D g = g(); try { return g.getFontRenderContext(); } finally { g.dispose(); } }
    @Override public FontMetrics getFontMetrics(Font f) { Graphics2D g = g(); try { return g.getFontMetrics(f); } finally { g.dispose(); } }

    // ---- state: only remembered here ----
    @Override public void setComposite(Composite c) { composite = c; }
    @Override public Composite getComposite() { return composite; }
    @Override public void setPaint(Paint p) { if (p == null) return; paint = p; if (p instanceof Color) color = (Color) p; }
    @Override public Paint getPaint() { return paint; }
    @Override public void setStroke(Stroke s) { stroke = s; }
    @Override public Stroke getStroke() { return stroke; }
    @Override public void setRenderingHint(RenderingHints.Key k, Object v) { hints.put(k, v); }
    @Override public Object getRenderingHint(RenderingHints.Key k) { return hints.get(k); }
    @Override public void setRenderingHints(Map<?, ?> m) { hints = new RenderingHints(null); hints.putAll(m); }
    @Override public void addRenderingHints(Map<?, ?> m) { hints.putAll(m); }
    @Override public RenderingHints getRenderingHints() { return (RenderingHints) hints.clone(); }
    @Override public void translate(int x, int y) { tx.translate(x, y); }
    @Override public void translate(double x, double y) { tx.translate(x, y); }
    @Override public void rotate(double t) { tx.rotate(t); }
    @Override public void rotate(double t, double x, double y) { tx.rotate(t, x, y); }
    @Override public void scale(double sx, double sy) { tx.scale(sx, sy); }
    @Override public void shear(double sx, double sy) { tx.shear(sx, sy); }
    @Override public void transform(AffineTransform t) { tx.concatenate(t); }
    @Override public void setTransform(AffineTransform t) { tx = new AffineTransform(t); }
    @Override public AffineTransform getTransform() { return new AffineTransform(tx); }
    @Override public void setBackground(Color c) { background = c; }
    @Override public Color getBackground() { return background; }
    @Override public Color getColor() { return color; }
    @Override public void setColor(Color c) { if (c == null) return; color = c; paint = c; }
    @Override public void setPaintMode() { xor = null; }
    @Override public void setXORMode(Color c) { xor = c; }
    @Override public Font getFont() { return font; }
    @Override public void setFont(Font f) { if (f != null) font = f; }

    @Override public void clip(Shape s) {
        if (s == null) { clip = null; return; }
        Shape c = toCanvas(s);
        if (clip == null) { clip = c; return; }
        Area a = new Area(clip);
        a.intersect(new Area(c));
        clip = a;
    }
    @Override public void clipRect(int x, int y, int w, int h) { clip(new Rectangle(x, y, w, h)); }
    @Override public void setClip(int x, int y, int w, int h) { setClip(new Rectangle(x, y, w, h)); }
    @Override public void setClip(Shape s) { clip = toCanvas(s); }
    @Override public Shape getClip() { return toUser(clip); }
    @Override public Rectangle getClipBounds() { Shape c = getClip(); return c == null ? null : c.getBounds(); }

    @Override public Graphics create() { return new LiveGraphics(this); }
    @Override public void dispose() { }
}
