#!/bin/sh
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

if [ "$(id -u)" -eq 0 ] && [ -n "${SUDO_USER:-}" ]; then
    TARGET_USER="$SUDO_USER"
    TARGET_GROUP="$(id -gn "$TARGET_USER")"
    TARGET_HOME="$(getent passwd "$TARGET_USER" | cut -d: -f6)"
else
    TARGET_USER=""
    TARGET_GROUP=""
    TARGET_HOME="$HOME"
fi

PREFIX="${PREFIX:-$TARGET_HOME/.local}"
BINDIR="$PREFIX/bin"
DATADIR="$PREFIX/share"
DESKTOPDIR="$DATADIR/applications"
ICONDIR="$DATADIR/icons/hicolor/scalable/apps"

BIN_SRC="$SCRIPT_DIR/featherpdf"
if [ ! -x "$BIN_SRC" ]; then
    echo "Ошибка: не найден исполняемый файл $BIN_SRC" >&2
    exit 1
fi

mkdir -p "$BINDIR" "$DESKTOPDIR" "$ICONDIR"

install -m 0755 "$BIN_SRC" "$BINDIR/featherpdf"
if [ -d "$SCRIPT_DIR/lib" ]; then
    mkdir -p "$BINDIR/lib"
    cp -a "$SCRIPT_DIR/lib/." "$BINDIR/lib/"
fi
if [ -f "$SCRIPT_DIR/featherpdf.svg" ]; then
    install -m 0644 "$SCRIPT_DIR/featherpdf.svg" "$ICONDIR/featherpdf.svg"
fi
if [ -f "$SCRIPT_DIR/featherpdf.desktop" ]; then
    sed "s|^Exec=.*|Exec=$BINDIR/featherpdf %f|" "$SCRIPT_DIR/featherpdf.desktop" > "$DESKTOPDIR/featherpdf.desktop"
    chmod 0644 "$DESKTOPDIR/featherpdf.desktop"
fi

if [ -n "$TARGET_USER" ]; then
    for d in "$TARGET_HOME/.local" "$PREFIX" "$BINDIR" "$DATADIR" "$DESKTOPDIR" \
             "$DATADIR/icons" "$DATADIR/icons/hicolor" "$DATADIR/icons/hicolor/scalable" "$ICONDIR"; do
        if [ -d "$d" ] && [ "$(stat -c '%u' "$d")" -eq 0 ]; then
            chown "$TARGET_USER:$TARGET_GROUP" "$d"
        fi
    done
    chown "$TARGET_USER:$TARGET_GROUP" "$BINDIR/featherpdf"
    [ -d "$BINDIR/lib" ] && chown -R "$TARGET_USER:$TARGET_GROUP" "$BINDIR/lib"
    [ -f "$ICONDIR/featherpdf.svg" ] && chown "$TARGET_USER:$TARGET_GROUP" "$ICONDIR/featherpdf.svg"
    [ -f "$DESKTOPDIR/featherpdf.desktop" ] && chown "$TARGET_USER:$TARGET_GROUP" "$DESKTOPDIR/featherpdf.desktop"
fi

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$DESKTOPDIR" >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -f -t "$DATADIR/icons/hicolor" >/dev/null 2>&1 || true
fi

echo "FeatherPDF установлен в $BINDIR/featherpdf"
