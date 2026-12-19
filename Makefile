CC ?= gcc
CFLAGS ?= -O3 -Wall -Wextra -flto
LDFLAGS ?=

PKG_CFLAGS = $(shell pkg-config --cflags gtk+-3.0 poppler-glib) $(shell pkg-config --cflags ddjvuapi libarchive 2>/dev/null)
PKG_LIBS = $(shell pkg-config --libs gtk+-3.0 poppler-glib) -ldl -lm

ALL_CFLAGS = $(CFLAGS) $(PKG_CFLAGS)
ALL_LDFLAGS = $(LDFLAGS) $(PKG_LIBS)

TARGET = featherpdf
SRC = src/main.c src/ui.c src/doc_view.c src/render_cache.c src/session.c \
      src/callbacks.c src/doc.c src/doc_pdf.c src/doc_djvu.c src/doc_cbz.c
BUILD_DIR = build
DIST_NAME = $(TARGET)-v$(VERSION)-linux-$(shell uname -m)
BUNDLE_DJVU ?= 0

PREFIX ?= /usr/local
BINDIR = $(PREFIX)/bin
DATADIR = $(PREFIX)/share
DESKTOPDIR = $(DATADIR)/applications
ICONDIR = $(DATADIR)/icons/hicolor/scalable/apps

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(ALL_CFLAGS) -o $(TARGET) $(SRC) $(ALL_LDFLAGS)

install: $(TARGET)
	install -D -m 0755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)
	install -D -m 0644 featherpdf.desktop $(DESTDIR)$(DESKTOPDIR)/featherpdf.desktop
	install -D -m 0644 featherpdf.svg $(DESTDIR)$(ICONDIR)/featherpdf.svg

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)
	rm -f $(DESTDIR)$(DESKTOPDIR)/featherpdf.desktop
	rm -f $(DESTDIR)$(ICONDIR)/featherpdf.svg

install-user: $(TARGET)
	./install.sh

uninstall-user:
	./uninstall.sh

# Портативный релизный архив: make dist VERSION=1.0.1 [BUNDLE_DJVU=1]
dist: $(TARGET)
	@test -n "$(VERSION)" || { echo "Укажите версию: make dist VERSION=1.0.1"; exit 1; }
	@test ! -e "$(DIST_NAME).tar.gz" || { echo "$(DIST_NAME).tar.gz уже существует"; exit 1; }
	rm -rf $(BUILD_DIR)/dist
	mkdir -p $(BUILD_DIR)/dist/$(TARGET)
	install -m 0755 $(TARGET) $(BUILD_DIR)/dist/$(TARGET)/$(TARGET)
	strip --strip-unneeded $(BUILD_DIR)/dist/$(TARGET)/$(TARGET) 2>/dev/null || true
	install -m 0755 install.sh uninstall.sh $(BUILD_DIR)/dist/$(TARGET)/
	install -m 0644 featherpdf.desktop featherpdf.svg $(BUILD_DIR)/dist/$(TARGET)/
	for f in README.md LICENSE; do [ -f "$$f" ] && install -m 0644 "$$f" $(BUILD_DIR)/dist/$(TARGET)/ || true; done
ifeq ($(BUNDLE_DJVU),1)
	@djvu_so="$$(ldconfig -p 2>/dev/null | awk '/libdjvulibre\.so\.21 /{print $$NF; exit}')"; \
	if [ -z "$$djvu_so" ] || [ ! -f "$$djvu_so" ]; then \
		echo "Ошибка: libdjvulibre.so.21 не найдена в системе" >&2; exit 1; \
	fi; \
	mkdir -p $(BUILD_DIR)/dist/$(TARGET)/lib; \
	install -m 0644 "$$djvu_so" $(BUILD_DIR)/dist/$(TARGET)/lib/libdjvulibre.so.21
endif
	tar -C $(BUILD_DIR)/dist -czf "$(DIST_NAME).tar.gz" $(TARGET)
	rm -rf $(BUILD_DIR)/dist
	@echo "Создан архив $(DIST_NAME).tar.gz"

clean:
	rm -rf $(BUILD_DIR) $(TARGET)

.PHONY: all install uninstall install-user uninstall-user dist clean
