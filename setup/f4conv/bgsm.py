"""bgsm: the parts of a Fallout 4 BGSM material the converter needs (its textures and the greyscale-to-palette flag).

Layout of the shared header (versions 1-2, base game), as documented by the modding community:
  'BGSM' u32 version | u32 tile flags | 4 f32 UV offset/scale | f32 alpha | u8 blend + 2 u32 | u8 alpha ref |
  u8 alpha test | 9 u8 (z write, z test, SSR, wet SSR, decal, two sided, decal no fade, non-occluder, refraction) |
  u8 refraction falloff | f32 refraction power | u8 env mapping + f32 mask scale | u8 greyscale to palette |
  then 9 length-prefixed texture paths: diffuse, normal, smooth/spec, greyscale (palette), envmap, glow,
  inner layer, wrinkles, displacement.
"""
import struct


def _string(b, o):
    (n,) = struct.unpack_from("<I", b, o)
    return b[o + 4:o + 4 + n].split(b"\0")[0].decode("cp1252"), o + 4 + n


def read(data):
    if data[:4] != b"BGSM":
        raise ValueError("not a BGSM")
    (ver,) = struct.unpack_from("<I", data, 4)
    o = 8 + 4 + 16 + 4 + 9 + 1 + 1 + 9 + 1 + 4 + 1 + 4
    grey = data[o] != 0
    o += 1
    if ver >= 6:
        o += 1  # mask writes
    tex = []
    for _ in range(9 if ver <= 2 else 10):
        s, o = _string(data, o)
        tex.append(s)
    names = ["diffuse", "normal", "specular", "palette", "envmap", "glow", "inner", "wrinkles", "displacement"]
    return {"version": ver, "greyscale_to_palette": grey, "textures": dict(zip(names, tex))}
