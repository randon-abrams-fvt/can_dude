# Bundled UI font

`RobotoMonoNerdFontMono-Regular.ttf` is included unchanged from
[Nerd Fonts 3.4.0](https://github.com/ryanoasis/nerd-fonts/tree/fa7b859994228a9c8759f99c55a8d31ee92a1b5e/patched-fonts/RobotoMono/Regular).
The Mono variant keeps patched icon advances monospaced.

Retain `LICENSE-RobotoMono.txt` (the upstream font's Apache 2.0 license) and
`LICENSE-NerdFonts.txt` (Nerd Fonts licensing notices) when redistributing.
The font also retains its embedded attribution metadata.

Windows builds embed the font using a compiled resource. The UI loads the
Latin glyph range it currently uses rather than rasterizing every patched
icon. Future icon use should add the specific required glyph ranges.
