// Copyright (c) 2026 Skitzelles - part of Game Vault, https://github.com/skitzellez/xbox-game-vault
// PolyForm Noncommercial License 1.0.0: not for sale, and this notice stays in every copy.
// Replaces OpenJDK's Windows sun.awt.PlatformGraphicsInfo (via --patch-module java.desktop) so AWT/Swing
// draw into Caciocavallo's virtual screen (a BufferedImage) instead of real Win32 windows, which a
// Dev Mode app on the Xbox cannot make.
package sun.awt;

import java.awt.GraphicsEnvironment;
import java.awt.Toolkit;

public class PlatformGraphicsInfo {

    public static GraphicsEnvironment createGE() {
        return com.github.caciocavallosilano.cacio.ctc.CTCGraphicsEnvironment.getInstance();
    }

    public static Toolkit createToolkit() {
        return new com.github.caciocavallosilano.cacio.ctc.CTCToolkit();
    }

    public static boolean getDefaultHeadlessProperty() {
        return false;
    }

    public static String getDefaultHeadlessMessage() {
        return "\nNo virtual screen available.";
    }
}
