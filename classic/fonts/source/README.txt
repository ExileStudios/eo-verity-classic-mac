Corresponding source of MS_Sans_Serif-*.eofont (GNU LGPL 2.1 or later: ../LICENSE-Wine-fonts.txt)

From Debian's wine 9.0~repack-4 source package (snapshot.debian.org: wine_9.0~repack.orig.tar.xz, SHA-256
b956a23e00a5083f46c5c5ce0fbb3428460548a55ec1414cc20c6c21c7c8d0a7, and wine_9.0~repack-4.debian.tar.xz, SHA-256
aeca4b78be3e8e6d36799172d45f99fe5f22f76c9527857bfafad0c57c3dd53d), unchanged:

  ms_sans_serif.sfd     Wine's fonts/ms_sans_serif.sfd (a FontForge bitmap font; its UComments name the .fon files
                        built from it: sserife.fon is "-d 129 13,1252,5 16,1252,7 20,1252,8")
  debian-fstype.patch   Debian's patch debian/patches/fixes/fstype.patch, applied before the build (it sets
                        FSType: 0 in ms_sans_serif.sfd, among other fonts)
  genttf.ff             Wine's fonts/genttf.ff: FontForge turns the .sfd into a bitmap-only TrueType file
  sfnt2fon.c            Wine's tools/sfnt2fon/sfnt2fon.c, with sfnt2fon-Makefile.in: turns that file into
                        sserife.fon (sfnt2fon -q -o sserife.fon ms_sans_serif.ttf -d 129 13,1252,5 16,1252,7
                        20,1252,8)
  Wine-LICENSE          Wine's LICENSE
  Wine-AUTHORS          Wine's AUTHORS, the copyright holders

The rest of Wine's build (configure, tools/makedep.c, include/) is in the same source package.

EO Verity's conversion from sserife.fon to the .eofont files (MIT, the EO Verity licence):

  verity-Fonts.cpp      tools/release/Fonts.cpp: renames the face, runs the drawing program, writes these files
  verity-FontGen.cpp    client/tools/fontgen/FontGen.cpp: the drawing program (Windows GDI)
