<p align="center">
  <img src="featherpdf.svg" alt="FeatherPDF icon" width="84" height="84">
</p>

<h1 align="center">FeatherPDF</h1>

<p align="center">
  A lightweight, fast document viewer for Linux supporting <strong>PDF</strong>, <strong>DjVu</strong>, and <strong>comic book archives (CBZ/CBR)</strong>, built with C, GTK3, and Cairo.
</p>

<p align="center">
  <img src="assets/screenshot.png" alt="FeatherPDF Screenshot" width="900">
</p>

---

## Features

* **Multi-format support**
  * **PDF** (`.pdf`) via `poppler-glib` — crisp vector rendering, text selection, full-text search, Table of Contents (TOC), clickable internal/external links, and printing.
  * **DjVu** (`.djvu`, `.djv`) via `libdjvulibre` *(loaded dynamically at runtime)* — asynchronous page decoding, text-layer search & selection, TOC support, and high-DPI printing.
  * **Comic Books & Image Archives** (`.cbz`, `.cbr`, `.zip`, `.rar`) via `libarchive` *(loaded dynamically at runtime)* — natural filename sorting, streaming decompression, and support for JPEG, PNG, GIF, BMP, and WebP images.
* **Flexible viewing modes**
  * Single page, continuous vertical scroll, and 2-page facing spread.
  * Fit Width, Fit Page, and manual zoom (`0.2x` – `6.0x`) anchored at the cursor or viewport center.
  * 90° clockwise / counter-clockwise page rotation.
  * **Dark mode** (color-inverted page rendering with preserved selection & search highlights).
* **Fast & lightweight**
  * Memory-bounded LRU Cairo surface render cache (`160 MiB` / 32 slots max) with incremental neighbor-page preloading.
  * Asynchronous page-size discovery and chunked background text search to keep the UI responsive on large documents.
  * Optional runtime loading (`dlopen`) for DjVu and archive libraries — FeatherPDF starts even if `libdjvulibre` or `libarchive` are not installed on the system.
* **Sessions & convenience**
  * Welcome screen with recent documents, toolbar recent menu, and drag-and-drop file opening.
  * Automatically remembers last page, zoom, view mode, rotation, dark mode, and TOC sidebar width per document in `$XDG_DATA_HOME/featherpdf/sessions.ini` (defaults to `~/.local/share/featherpdf/sessions.ini`, up to 100 entries).

---

## Quick Start (Prebuilt Release)

No compilation is required — you can download a prebuilt release, extract it, and start using FeatherPDF right away:

1. Download the latest `.tar.gz` archive from the [GitHub Releases](https://github.com/RubyKeeper/featherpdf/releases) page.
2. Extract the archive (using your file manager or from the terminal):

   ```bash
   tar -xzf featherpdf-v*.tar.gz
   cd featherpdf
   ```

3. Run `featherpdf` directly from the extracted folder (by double-clicking it or from the terminal):

   ```bash
   ./featherpdf
   # or open a document directly:
   ./featherpdf [file.pdf|file.djvu|comic.cbz]
   ```

### Optional Desktop Integration

If you also want FeatherPDF in your application menu, file associations, and `~/.local/bin`, run the included script from the extracted folder:

```bash
./install.sh
```

To uninstall later:

```bash
./uninstall.sh
```

> **Note:** FeatherPDF requires GTK 3 (`libgtk-3`) and Poppler GLib (`libpoppler-glib`), which are preinstalled on most Linux desktop systems. Optional runtime libraries (`libdjvulibre`, if not bundled in `lib/`, and `libarchive`) enable DjVu and comic book archive support.

---

## Keyboard & Mouse Shortcuts

### File & Interface

| Shortcut | Action |
| :--- | :--- |
| `Ctrl + O` | Open document |
| `Ctrl + P` | Print document |
| `F5` | Reload current document |
| `F11` | Toggle fullscreen |
| `F12` | Toggle Table of Contents sidebar |
| `Ctrl + Shift + D` | Toggle dark mode |
| `Esc` | Close search bar, clear selection, or unfocus input |

### Navigation & View Modes

| Shortcut | Action |
| :--- | :--- |
| `Left` / `Page Up` / `p` | Previous page (or spread) |
| `Right` / `Page Down` / `n` | Next page (or spread) |
| `Up` / `Down` | Scroll vertically |
| `Home` / `End` | Jump to first / last page |
| `Ctrl + 6` | Single page view |
| `Ctrl + 7` | Continuous scroll view |
| `Ctrl + 8` | Facing (2-page spread) view |
| `Space + Left Drag` / `Middle Drag` | Pan viewport |
| `Mouse Wheel` | Scroll vertically (`Shift + Wheel` scrolls horizontally) |

### Zoom & Rotation

| Shortcut | Action |
| :--- | :--- |
| `+` / `=` / `Ctrl + +` | Zoom in |
| `-` / `Ctrl + -` | Zoom out |
| `Ctrl + Mouse Wheel` | Zoom at cursor position |
| `Ctrl + 2` | Fit page width |
| `Ctrl + 0` | Fit whole page |
| `r` | Rotate 90° clockwise |
| `R` (`Shift + r`) | Rotate 90° counter-clockwise |

### Search & Text

| Shortcut | Action |
| :--- | :--- |
| `Ctrl + F` | Open search bar |
| `Enter` / `F3` | Next search match |
| `Shift + Enter` / `Shift + F3` | Previous search match |
| `Left Drag` | Select text (PDF & DjVu with text layer) |
| `Ctrl + C` | Copy selected text to clipboard |
| `Left Click` on link | Follow internal page link or open `http`/`https`/`mailto` URI |
| Drag & Drop | Drop a supported file onto the window to open it |

---

## Dependencies

### Required (Build & Runtime)
* `gcc` / `make` / `pkg-config`
* **GTK+ 3** (`libgtk-3-dev`)
* **Poppler GLib** (`libpoppler-glib-dev`)

### Optional (DjVu & Comic Archive Support)
* **DjVuLibre** (`libdjvulibre-dev` to build; `libdjvulibre21` at runtime)
* **libarchive** (`libarchive-dev` to build; `libarchive13` at runtime)

On Debian / Ubuntu:

```bash
sudo apt install build-essential pkg-config libgtk-3-dev libpoppler-glib-dev libdjvulibre-dev libarchive-dev
```

On Fedora:

```bash
sudo dnf install gcc make pkgconf-pkg-config gtk3-devel poppler-glib-devel djvulibre-devel libarchive-devel
```

On Arch Linux:

```bash
sudo pacman -S base-devel pkgconf gtk3 poppler-glib djvulibre libarchive
```

---

## Building from Source

If you prefer to compile FeatherPDF yourself instead of using a prebuilt release:

### Build

```bash
git clone https://github.com/RubyKeeper/featherpdf.git
cd featherpdf
make
```

Run directly without installing:

```bash
./featherpdf [file.pdf|file.djvu|comic.cbz]
```

### Install for Current User (`~/.local`)

Installs the binary to `~/.local/bin/featherpdf`, desktop entry, and application icon:

```bash
make install-user
# or
./install.sh
```

To uninstall:

```bash
make uninstall-user
# or
./uninstall.sh
```

### System-Wide Install (`/usr/local`)

```bash
sudo make install
```

To uninstall:

```bash
sudo make uninstall
```

### Portable Release Tarball

Build a distributable `.tar.gz` archive (optionally bundling `libdjvulibre.so.21` into `lib/`):

```bash
make dist VERSION=1.0.0
# or with bundled libdjvulibre:
make dist VERSION=1.0.0 BUNDLE_DJVU=1
```

---

## Project Structure

```text
featherpdf/
├── assets/
│   └── screenshot.png     # Application screenshot
├── src/
│   ├── main.c             # Entry point & application state lifecycle
│   ├── app.h              # Shared state & module declarations
│   ├── ui.c               # GTK3 window, toolbar, welcome screen, TOC sidebar
│   ├── doc_view.c         # Viewport layout, drawing, zoom, rotation, search, printing
│   ├── render_cache.c     # Memory-bounded LRU Cairo surface cache & preloader
│   ├── callbacks.c        # Mouse, keyboard, scroll, and toolbar handlers
│   ├── session.c          # Recent files & per-document session persistence
│   ├── doc.h / doc.c      # Unified DocBackend interface & dynamic library loader
│   ├── doc_pdf.c          # PDF backend (Poppler)
│   ├── doc_djvu.c         # DjVu backend (DjVuLibre via dlopen)
│   └── doc_cbz.c          # CBZ/CBR/ZIP/RAR backend (libarchive via dlopen)
├── featherpdf.desktop     # Desktop entry
├── featherpdf.svg         # Application icon
├── install.sh             # User-local installer
├── uninstall.sh           # User-local uninstaller
├── LICENSE                # Public domain (The Unlicense)
└── Makefile               # Build, install, and release packaging
```

---

## License

This project is released into the public domain under [The Unlicense](LICENSE). Anyone is free to copy, modify, publish, use, compile, sell, or distribute this software for any purpose and by any means.
