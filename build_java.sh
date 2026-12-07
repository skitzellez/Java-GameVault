#!/bin/sh
# Compiles probe.jar and desktop-patch.jar (our PlatformGraphicsInfo + Caciocavallo 1.18, GPLv2+CPE) into pkg/app.
set -e
cd "$(dirname "$0")"
J="/c/Program Files/Eclipse Adoptium/jdk-17.0.21.9-hotspot/bin"
C=../dl-cacio
rm -rf out/j && mkdir -p out/j/probe out/j/patch out/j/base
"$J/javac" --release 17 -d out/j/probe java/probe/*.java
(cd out/j/patch && "$J/jar" xf ../../../$C/cacio-shared-1.18.jar com && "$J/jar" xf ../../../$C/cacio-tta-1.18.jar com && rm -rf com/github/caciocavallosilano/cacio/ctc/junit)
# compile AFTER unpacking Cacio so our patched classes replace the originals
"$J/javac" --patch-module "java.desktop=java/patch;$C/cacio-shared-1.18.jar;$C/cacio-tta-1.18.jar" -d out/j/patch java/patch/sun/awt/PlatformGraphicsInfo.java java/patch/com/github/caciocavallosilano/cacio/peer/CacioCanvasPeer.java java/patch/com/github/caciocavallosilano/cacio/peer/LiveGraphics.java java/patch/com/sun/media/sound/JDK13Services.java java/patch/com/sun/media/sound/XboxAudio.java java/patch/com/github/caciocavallosilano/cacio/ctc/CTCRobotPeer.java
"$J/jar" cf pkg/app/probe.jar -C out/j/probe .
"$J/jar" cf pkg/app/desktop-patch.jar -C out/j/patch .
"$J/javac" --patch-module java.base=java/patch-base -d out/j/base java/patch-base/java/io/WinNTFileSystem.java
"$J/jar" cf pkg/app/base-patch.jar -C out/j/base .
ls -la pkg/app
