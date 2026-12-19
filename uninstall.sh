#!/bin/sh
set -eu

if [ "$(id -u)" -eq 0 ] && [ -n "${SUDO_USER:-}" ]; then
    TARGET_HOME="$(getent passwd "$SUDO_USER" | cut -d: -f6)"
else
    TARGET_HOME="$HOME"
fi

PREFIX="${PREFIX:-$TARGET_HOME/.local}"
BINDIR="$PREFIX/bin"
DATADIR="$PREFIX/share"
DESKTOPDIR="$DATADIR/applications"
ICONDIR="$DATADIR/icons/hicolor/scalable/apps"

rm -f "$BINDIR/featherpdf"
rm -f "$BINDIR/sessions.ini"
rm -f "$BINDIR/lib/libdjvulibre.so.21"
rmdir "$BINDIR/lib" 2>/dev/null || true
rm -f "$DESKTOPDIR/featherpdf.desktop"
rm -f "$ICONDIR/featherpdf.svg"

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$DESKTOPDIR" >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -f -t "$DATADIR/icons/hicolor" >/dev/null 2>&1 || true
fi

echo "FeatherPDF удалён из $BINDIR"
