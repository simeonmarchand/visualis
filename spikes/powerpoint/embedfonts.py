#!/usr/bin/env python3
"""#516: test decks with an embedded font, and the embedded fonts read back out of a deck.

    embedfonts.py make FONT.ttf OUT.pptx [--format eot|eot21|eot-xor|eot-mtxflag|ttf|none] [--fstype N] [--no-flag]
    embedfonts.py extract DECK.pptx FOLDER

`make` writes a one-slide 16:9 deck with synthetic text in FONT's family and a reference line in
Arial, and embeds FONT the way LibreOffice 26.8 does when it saves a .pptx: `ppt/fonts/font1.fntdata`
(an uncompressed Embedded OpenType file, version 2.2), a font relationship from presentation.xml,
`<p:embeddedFontLst>`, and `embedTrueTypeFonts="1"` on `<p:presentation>`.
`--format eot21` writes EOT version 2.1, `eot-xor` XOR-encrypts the font data, `eot-mtxflag` sets
the MicroType Express flag on data that isn't compressed (a broken font), `ttf` embeds the bare
TrueType file, and `none` embeds nothing (the control deck). `--no-flag` leaves out `embedTrueTypeFonts`. `--fstype` overwrites the font's
OS/2 embedding flags first (0 installable, 2 restricted, 4 preview and print, 8 editable).

`extract` writes each embedded font of a deck to FOLDER as a .ttf and prints its family, style
and embedding flags. It reads uncompressed EOT (plain or XOR-encrypted) and bare
TrueType/OpenType. It skips MTX-compressed EOT and says so.

Needs python-pptx and fontTools (`pip install python-pptx fonttools` in a venv).
"""
import argparse
import io
import re
import struct
import sys
import zipfile
from pathlib import Path

from fontTools.ttLib import TTFont

FONT_REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/font"
EOT_MAGIC = 0x504C
EOT_COMPRESSED = 0x4          # TTEMBED_TTCOMPRESSED: MicroType Express
EOT_XOR = 0x10000000          # TTEMBED_XORENCRYPTDATA: font data XORed with 0x50
EOT_FORMATS = {               # --format: EOT version and flags
    "eot": (0x00020002, 0),
    "eot21": (0x00020001, 0),
    "eot-xor": (0x00020002, EOT_XOR),
    "eot-mtxflag": (0x00020002, EOT_COMPRESSED),   # says MTX but holds plain TrueType: a broken font
}


def fstype_meaning(fs):
    if fs & 0x2 and not fs & 0xC:
        usage = "restricted: may not be embedded"
    elif fs & 0x8:
        usage = "editable"
    elif fs & 0x4:
        usage = "preview and print only"
    else:
        usage = "installable"
    extras = [s for bit, s in ((0x100, "no subsetting"), (0x200, "bitmap only")) if fs & bit]
    return ", ".join([usage, *extras]) + f" (fsType 0x{fs:04x})"


def name_of(font, name_id):
    return font["name"].getDebugName(name_id) or ""


def eot_wrap(ttf_bytes, version=0x00020002, flags=0):
    """An uncompressed Embedded OpenType file (version 0x00020001 or 0x00020002) holding `ttf_bytes`.
    `flags` is written as given; with EOT_XOR the font data is XORed to match."""
    f = TTFont(io.BytesIO(ttf_bytes))
    os2, head = f["OS/2"], f["head"]

    def utf16(s):
        b = s.encode("utf-16-le")
        return struct.pack("<H", len(b)) + b

    header = struct.pack("<II", version, flags)
    header += bytes([os2.panose.bFamilyType, os2.panose.bSerifStyle, os2.panose.bWeight,
                     os2.panose.bProportion, os2.panose.bContrast, os2.panose.bStrokeVariation,
                     os2.panose.bArmStyle, os2.panose.bLetterForm, os2.panose.bMidline,
                     os2.panose.bXHeight])
    header += struct.pack("<BBIHH", 1, 1 if head.macStyle & 2 else 0, os2.usWeightClass, os2.fsType, EOT_MAGIC)
    header += struct.pack("<IIII", os2.ulUnicodeRange1, os2.ulUnicodeRange2, os2.ulUnicodeRange3, os2.ulUnicodeRange4)
    header += struct.pack("<II", os2.ulCodePageRange1, os2.ulCodePageRange2)
    header += struct.pack("<I", head.checkSumAdjustment) + bytes(16)    # + Reserved1-4
    for name_id in (1, 2, 5, 4):    # family, style, version, full name
        header += struct.pack("<H", 0) + utf16(name_of(f, name_id))
    header += struct.pack("<H", 0) + utf16("")    # root string
    if version == 0x00020002:    # root string checksum, EUDC code page, no signature, no EUDC font
        header += struct.pack("<IIHHII", 0, 0, 0, 0, 0, 0)
    data = bytes(b ^ 0x50 for b in ttf_bytes) if flags & EOT_XOR else ttf_bytes
    return struct.pack("<II", 8 + len(header) + len(data), len(data)) + header + data


def eot_unwrap(data):
    """The font inside an EOT file, or (None, reason)."""
    if len(data) < 82:
        return None, "too short for EOT"
    eot_size, font_size, version, flags = struct.unpack_from("<IIII", data, 0)
    magic = struct.unpack_from("<H", data, 34)[0]
    if magic != EOT_MAGIC or eot_size != len(data) or version not in (0x00010000, 0x00020001, 0x00020002):
        return None, "not EOT"
    if flags & EOT_COMPRESSED:
        return None, "EOT with MicroType Express compression (needs an MTX decoder)"
    font = bytearray(data[eot_size - font_size:])   # FontData is last in all three versions
    if flags & EOT_XOR:
        font = bytearray(b ^ 0x50 for b in font)
    return bytes(font), None


def set_fstype(ttf_bytes, fstype):
    f = TTFont(io.BytesIO(ttf_bytes))
    f["OS/2"].fsType = fstype
    out = io.BytesIO()
    f.save(out)
    return out.getvalue()


def make(font_path, out_path, fmt, fstype, flag):
    from pptx import Presentation
    from pptx.util import Pt, Emu

    ttf = Path(font_path).read_bytes()
    if fstype is not None:
        ttf = set_fstype(ttf, fstype)
    family = name_of(TTFont(io.BytesIO(ttf)), 1)

    prs = Presentation()
    prs.slide_width, prs.slide_height = Emu(12192000), Emu(6858000)
    slide = prs.slides.add_slide(prs.slide_layouts[6])
    for top, face, text in ((Emu(900000), family, f"Embedded {family} 0123"),
                            (Emu(3900000), "Arial", "Reference line in Arial")):
        box = slide.shapes.add_textbox(Emu(600000), top, Emu(11000000), Emu(2400000))
        run = box.text_frame.paragraphs[0].add_run()
        run.text, run.font.name, run.font.size = text, face, Pt(96 if face == family else 40)
    buf = io.BytesIO()
    prs.save(buf)

    with zipfile.ZipFile(buf) as src, zipfile.ZipFile(out_path, "w", zipfile.ZIP_DEFLATED) as dst:
        for item in src.infolist():
            data = src.read(item.filename)
            if fmt != "none":
                if item.filename == "[Content_Types].xml":
                    data = data.replace(b"<Default ", b'<Default Extension="fntdata" ContentType="application/x-fontdata"/><Default ', 1)
                elif item.filename == "ppt/_rels/presentation.xml.rels":
                    data = data.replace(b"</Relationships>",
                                        f'<Relationship Id="rIdFont1" Type="{FONT_REL}" Target="fonts/font1.fntdata"/></Relationships>'.encode())
                elif item.filename == "ppt/presentation.xml":
                    lst = (f'<p:embeddedFontLst><p:embeddedFont><p:font typeface="{family}" pitchFamily="2" charset="0"/>'
                           f'<p:regular r:id="rIdFont1"/></p:embeddedFont></p:embeddedFontLst>')
                    data = re.sub(rb"(<p:notesSz[^>]*/>)", lambda m: m.group(1) + lst.encode(), data, count=1)
                    if flag:    # PowerPoint's "Embed fonts in the file"; LibreOffice skips the list without it
                        data = data.replace(b"<p:presentation ", b'<p:presentation embedTrueTypeFonts="1" ', 1)
                    assert b"embeddedFontLst" in data
            dst.writestr(item, data)
        if fmt != "none":
            dst.writestr("ppt/fonts/font1.fntdata", ttf if fmt == "ttf" else eot_wrap(ttf, *EOT_FORMATS[fmt]))
    print(f"wrote {out_path}: {family}, {fmt}, {fstype_meaning(TTFont(io.BytesIO(ttf))['OS/2'].fsType)}")


def extract(deck, folder):
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(deck) as z:
        pres = z.read("ppt/presentation.xml").decode("utf-8")
        rels = z.read("ppt/_rels/presentation.xml.rels").decode("utf-8")
        targets = {m.group(1): m.group(2) for m in
                   re.finditer(r'<Relationship [^>]*Id="([^"]+)"[^>]*Target="([^"]+)"', rels)}
        for m in re.finditer(r'<p:embeddedFont>(.*?)</p:embeddedFont>', pres, re.S):
            typeface = re.search(r'typeface="([^"]*)"', m.group(1)).group(1)
            for style, rid in re.findall(r'<p:(regular|bold|italic|boldItalic) r:id="([^"]+)"', m.group(1)):
                part = "ppt/" + targets[rid]
                data = z.read(part)
                if data[:4] in (b"\x00\x01\x00\x00", b"OTTO", b"true"):
                    font, why = data, None
                else:
                    font, why = eot_unwrap(data)
                if font is None:
                    print(f"{typeface} {style}: skipped {part}: {why}")
                    continue
                f = TTFont(io.BytesIO(font))
                out = folder / f"{re.sub(r'[^A-Za-z0-9]+', '-', typeface)}-{style}.ttf"
                out.write_bytes(font)
                print(f"{typeface} {style}: {out.name}, family \"{name_of(f, 1)}\" style \"{name_of(f, 2)}\", "
                      f"{fstype_meaning(f['OS/2'].fsType)}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    m = sub.add_parser("make")
    m.add_argument("font")
    m.add_argument("out")
    m.add_argument("--format", choices=(*EOT_FORMATS, "ttf", "none"), default="eot")
    m.add_argument("--fstype", type=lambda s: int(s, 0))
    m.add_argument("--no-flag", action="store_true", help="leave out embedTrueTypeFonts=\"1\"")
    e = sub.add_parser("extract")
    e.add_argument("deck")
    e.add_argument("folder")
    args = ap.parse_args()
    if args.cmd == "make":
        make(args.font, args.out, args.format, args.fstype, not args.no_flag)
    else:
        extract(args.deck, args.folder)


if __name__ == "__main__":
    sys.exit(main())
