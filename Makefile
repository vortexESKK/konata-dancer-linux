PREFIX ?= /usr/local
PKGS = gtk+-3.0 ayatana-appindicator3-0.1
konata-dancer: konata.c frames.h
	$(CC) -O2 $(CFLAGS) konata.c -o $@ $$(pkg-config --cflags --libs $(PKGS)) $(LDFLAGS)
install: konata-dancer
	install -Dm755 konata-dancer $(DESTDIR)$(PREFIX)/bin/konata-dancer
	install -Dm644 konata-dancer.desktop $(DESTDIR)$(PREFIX)/share/applications/konata-dancer.desktop
	for n in 16 32 48; do install -Dm644 assets/icon-$$n.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${n}x$${n}/apps/konata-dancer.png || exit 1; done
	install -d $(DESTDIR)$(PREFIX)/share/konata-dancer/frames
	install -m644 assets/konata-dancer.png $(DESTDIR)$(PREFIX)/share/konata-dancer/
	install -m644 assets/frames/*.png $(DESTDIR)$(PREFIX)/share/konata-dancer/frames/
clean:
	rm -f konata-dancer
