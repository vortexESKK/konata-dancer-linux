pkgname=konata-dancer
pkgver=2.0
pkgrel=1
pkgdesc="Konata Desktop Dancer nativo para Wayland"
arch=('x86_64')
license=('custom')
depends=('gtk3' 'libayatana-appindicator')
makedepends=('pkgconf')
options=('!debug')

build() {
    rm -rf "$srcdir/b" && mkdir -p "$srcdir/b"
    cp -r "$startdir"/{konata.c,frames.h,Makefile,konata-dancer.desktop,assets} "$srcdir/b/"
    make -C "$srcdir/b"
}

package() {
    make -C "$srcdir/b" DESTDIR="$pkgdir" PREFIX=/usr install
}
