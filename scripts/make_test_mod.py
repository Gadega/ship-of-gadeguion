#!/usr/bin/env python3
"""Builds a small SoH-style test mod from the user's own oot.o2r (no game data is shipped).

Usage: scripts/make_test_mod.py <oot.o2r> <out.o2r>

The mod (install as USRDIR/mods/ps3-test-mod.o2r) changes two things you can see:
  1. alt/textures/nintendo_rogo_static/nintendo_rogo_static_Tex_000000
     -> the "Nintendo" text under the N64 logo with inverted brightness (an alt/ file:
        SoH's "alternate assets", on by default).
  2. textures/parameter_static/gHeartFullTex
     -> a 4x HD heart (64x64 RGBA32, texture V1 "load as raw", HByteScale 16, VPixelScale 4)
        with dark horizontal stripes (the HUD tints hearts red, so a colour change wouldn't
        show), replacing the game file directly (not alt/).
Same layout as SoH's resource files: 64-byte OTR header (byte order 0 = little endian,
type, version), then the texture body (LUS TextureFactory V0 / V1).
"""
import struct
import sys
import zipfile

LOGO = "textures/nintendo_rogo_static/nintendo_rogo_static_Tex_000000"
HEART = "textures/parameter_static/gHeartFullTex"
TEX_TYPE = 0x4F544558  # 'OTEX'
RGBA32, IA8 = 1, 8
LOAD_AS_RAW = 1


def header(version):
    h = bytearray(64)
    h[0] = 0  # little endian
    h[1] = 1  # isCustom
    struct.pack_into("<II", h, 4, TEX_TYPE, version)
    return bytes(h)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    src = zipfile.ZipFile(sys.argv[1])
    # 1. inverted logo text (same format as the original: I8, V0)
    logo = bytearray(src.read(LOGO))
    ttype, w, h, size = struct.unpack_from("<IIII", logo, 64)
    body = 64 + 16
    for i in range(size):
        logo[body + i] = 255 - logo[body + i]
    # 2. HD heart: IA8 16x16 -> RGBA32 64x64 (nearest), grayscale, every other 4-row band dark
    heart = src.read(HEART)
    ttype, w, h, size = struct.unpack_from("<IIII", heart, 64)
    assert ttype == IA8 and w == 16 and h == 16, (ttype, w, h)
    pix = heart[64 + 16:64 + 16 + size]
    scale = 4
    hd = bytearray()
    for y in range(h * scale):
        for x in range(w * scale):
            p = pix[(y // scale) * w + (x // scale)]
            i, a = (p >> 4) * 17, (p & 15) * 17
            if (y // 4) % 2 == 1:
                i = 0  # stripe: 4 HD rows (= 1 original row) dark, 4 normal
            hd += bytes((i, i, i, a))
    hw, hh = w * scale, h * scale
    h_byte_scale = (hw * 4) / (w * 1)  # new line bytes / original line bytes (IA8: 1 byte/pixel)
    v_pixel_scale = hh / h
    hd_file = header(1) + struct.pack("<IIIIffI", RGBA32, hw, hh, LOAD_AS_RAW, h_byte_scale, v_pixel_scale, len(hd)) + bytes(hd)
    with zipfile.ZipFile(sys.argv[2], "w", zipfile.ZIP_DEFLATED) as out:
        out.writestr("alt/" + LOGO, bytes(logo))
        out.writestr(HEART, hd_file)
    print("wrote", sys.argv[2], "(alt logo text inverted, 4x HD striped heart)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
