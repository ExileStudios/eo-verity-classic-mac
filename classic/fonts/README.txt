The fonts EO Verity's page draws its text with

The original client drew its text with Windows' MS Sans Serif and Arial, which may not be redistributed. These
.eofont files hold the same faces, drawn by Windows' GDI as the original drew them, from freely licensed fonts. The
.eofont format is glyph bitmaps: for each of the 256 Windows-1252 characters, its pixels, its advance and its offset,
and the face's cell (height, ascent, underline). No font program is in this folder.

MS_Sans_Serif-*.eofont
  Made from Wine's MS Sans Serif replacement, sserife.fon, as built by Debian (fonts-wine 9.0~repack-4) from Wine
  9.0's fonts/ms_sans_serif.sfd. Copyright (C) 2004 Huw D M Davies, Dmitry Timoshkov, and the Wine project authors
  (source/Wine-AUTHORS). GNU Lesser General Public License 2.1 or later (LICENSE-Wine-fonts.txt). The corresponding
  source is in source/ (source/README.txt says how it builds).
  Changed by EO Verity on 2026-11-27 (each release build repeats the same steps, tools/release/Fonts.cpp):
  1. In sserife.fon, the face name "MS Sans Serif" was replaced by "VS Sans Serif" in every place it appears (the
     font directory, each of the three strikes and the module description), so that Windows draws this font and not
     an installed MS Sans Serif. Nothing else in the file was changed.
  2. That font was drawn by Windows' GDI (CreateFont, non-antialiased, 96 dpi) at every size from 7 to 20 points,
     regular and bold (bold being GDI's own emboldening of the regular strikes), into .eofont glyph bitmaps for
     Windows-1252 characters 0-255.
  3. Each .eofont records the face name "MS Sans Serif", the name the client asks for, and is named after it.

Arial-*.eofont
  Made from Liberation Sans 2.1.5, LiberationSans-Regular.ttf and LiberationSans-Bold.ttf, as packaged by Debian
  (fonts-liberation 1:2.1.5-3). Digitized data copyright (c) 2010 Google Corporation with Reserved Font Arimo, Tinos
  and Cousine; copyright (c) 2012 Red Hat, Inc. with Reserved Font Name Liberation. SIL Open Font License 1.1
  (LICENSE-Liberation.txt). Source: https://github.com/liberationfonts/liberation-fonts (tag 2.1.5).
  Changed by EO Verity on 2026-11-27 (each release build repeats the same steps, tools/release/Fonts.cpp):
  1. The two fonts were drawn by Windows' GDI (CreateFont, non-antialiased, 96 dpi) at every size from 7 to 20
     points, regular and bold, into .eofont glyph bitmaps for Windows-1252 characters 0-255. The font files
     themselves were not changed.
  2. Each face was then moved into Arial's cell at its size: the glyphs' rows were shifted so their baseline sits at
     Arial's ascent, and the cell's height, ascent, underline row and underline thickness were set to Arial's (as
     Windows reports them for Arial at that size). The glyphs' shapes, advances and left offsets were not changed.
  3. Each .eofont records the face name "Arial", the name the client asks for, and is named after it; none uses the
     Reserved Font Names.

The asset step (verity-assets) copies these files into the site's assets/verity/fonts/.
