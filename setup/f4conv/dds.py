"""dds: reads Fallout 4 textures and writes New Vegas ones (DXT1 / DXT5 with a full mip chain).

Reading: Pillow decodes BC1-BC7; the uncompressed DX10 formats F4 uses (B8G8R8A8 87/91, R8G8B8A8 28/29) are read here.
Writing: Pillow encodes one level at a time (DXT1 or DXT5); the levels are joined under one header with the mip count.

F4 -> New Vegas maps:
  diffuse (BC1/BC3/BC7)                              -> DXT1 (opaque) or DXT5 (with alpha)
  normal _n (BC5: X, Y; Z rebuilt) + specular _s (R)  -> DXT5: RGB normal, A specular (New Vegas reads the normal map's
                                                         alpha as the specular mask)
  greyscale-to-palette diffuse + palette             -> the palette's colour at the grey value, baked into the diffuse
"""
import io
import struct

import numpy as np
from PIL import Image

RAW = {87: "BGRA", 88: "BGRA", 91: "BGRA", 28: "RGBA", 29: "RGBA"}


def load(path_or_bytes):
    """The top level as an HxWx4 uint8 array."""
    b = path_or_bytes if isinstance(path_or_bytes, (bytes, bytearray)) else open(path_or_bytes, "rb").read()
    h, w = struct.unpack_from("<II", b, 12)
    fourcc = b[84:88]
    if fourcc == b"DX10":
        fmt = struct.unpack_from("<I", b, 128)[0]
        if fmt in RAW:
            a = np.frombuffer(b[148:148 + w * h * 4], np.uint8).reshape(h, w, 4)
            return a[:, :, [2, 1, 0, 3]].copy() if RAW[fmt] == "BGRA" else a.copy()
    im = Image.open(io.BytesIO(bytes(b)))
    if im.mode == "RGB" and fourcc == b"DX10" and struct.unpack_from("<I", b, 128)[0] in (83, 84):
        a = np.asarray(im).copy()  # BC5: X in R, Y in G, B is 0
        return np.dstack([a, np.full(a.shape[:2], 255, np.uint8)])
    return np.asarray(im.convert("RGBA")).copy()


def save(rgba, path, fmt):
    """Writes HxWx4 uint8 as DXT1 or DXT5 with every mip level down to 1x1."""
    im = Image.fromarray(np.ascontiguousarray(rgba), "RGBA")
    levels = []
    while True:
        b = io.BytesIO()
        (im.convert("RGB") if fmt == "DXT1" else im).save(b, "DDS", pixel_format=fmt)
        levels.append(b.getvalue())
        if im.size == (1, 1):
            break
        im = im.resize((max(1, im.size[0] // 2), max(1, im.size[1] // 2)), Image.LANCZOS)
    head = bytearray(levels[0][:128])
    struct.pack_into("<I", head, 8, struct.unpack_from("<I", head, 8)[0] | 0x20000)  # DDSD_MIPMAPCOUNT
    struct.pack_into("<I", head, 28, len(levels))
    struct.pack_into("<I", head, 108, struct.unpack_from("<I", head, 108)[0] | 0x400008)  # COMPLEX | MIPMAP
    with open(path, "wb") as f:
        f.write(bytes(head))
        for lv in levels:
            f.write(lv[128:])


def normal_from_bc5(nrm):
    """F4's two-channel normal map -> RGB with Z rebuilt."""
    x = nrm[:, :, 0].astype(float) / 127.5 - 1
    y = nrm[:, :, 1].astype(float) / 127.5 - 1
    z = np.sqrt(np.clip(1 - x * x - y * y, 0, 1))
    return np.dstack([nrm[:, :, 0], nrm[:, :, 1], np.round((z + 1) * 127.5).clip(0, 255).astype(np.uint8)])


def fit(a, shape):
    if a.shape[:2] == shape:
        return a
    return np.asarray(Image.fromarray(a).resize((shape[1], shape[0]), Image.LANCZOS))


def fnv_normal(nrm_bc5, spec=None, spec_scale=1.0):
    rgb = normal_from_bc5(nrm_bc5)
    if spec is None:
        alpha = np.full(rgb.shape[:2], 128, np.uint8)
    else:
        s = fit(spec, rgb.shape[:2])
        alpha = (s[:, :, 0].astype(float) * spec_scale).clip(0, 255).astype(np.uint8)
    return np.dstack([rgb, alpha])


def bake_palette(diffuse, palette, row=0):
    """F4's greyscale-to-palette: the colour is the palette's column at the diffuse's grey value."""
    grey = diffuse[:, :, 1].astype(int)
    cols = np.round(grey * (palette.shape[1] - 1) / 255).astype(int)
    out = palette[row][cols][:, :, :3]
    return np.dstack([out, diffuse[:, :, 3]])


# New Vegas's look (7 Dec, the creator: keep the suit in line with the power armor already in New Vegas). The T-60's
# UVs don't fit New Vegas's own power armor textures, so its textures are graded instead: each one's colour statistics
# in CIE Lab moved onto those of a New Vegas texture (Reinhard et al. 2001, colour transfer), keeping F4's detail.

def _srgb_to_lab(rgb):
    c = rgb.astype(float) / 255.0
    c = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    M = np.array([[0.4124, 0.3576, 0.1805], [0.2126, 0.7152, 0.0722], [0.0193, 0.1192, 0.9505]])
    xyz = c @ M.T / np.array([0.95047, 1.0, 1.08883])
    f = np.where(xyz > 0.008856, np.cbrt(xyz), 7.787 * xyz + 16 / 116)
    return np.dstack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])])


def _lab_to_srgb(lab):
    fy = (lab[..., 0] + 16) / 116
    fx, fz = fy + lab[..., 1] / 500, fy - lab[..., 2] / 200
    f = np.dstack([fx, fy, fz])
    xyz = np.where(f > 0.206893, f ** 3, (f - 16 / 116) / 7.787) * np.array([0.95047, 1.0, 1.08883])
    M = np.array([[3.2406, -1.5372, -0.4986], [-0.9689, 1.8758, 0.0415], [0.0557, -0.2040, 1.0570]])
    c = np.clip(xyz @ M.T, 0, 1)
    c = np.where(c <= 0.0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - 0.055)
    return np.round(c * 255).clip(0, 255).astype(np.uint8)


def lab_stats(rgba):
    """Per-channel mean and spread in Lab of a texture's opaque texels."""
    lab = _srgb_to_lab(rgba[:, :, :3])
    m = rgba[:, :, 3] > 127 if rgba.shape[2] > 3 else np.ones(rgba.shape[:2], bool)
    px = lab[m]
    return px.mean(0), px.std(0) + 1e-6


def grade(rgba, target, source=None, strength=(1.0, 1.0, 1.0), max_ratio=1.3):
    """Moves Lab statistics from source ((mean, std); default rgba's own) onto target's, per channel by strength
    (L, a, b). One source for every texture of a suit keeps its parts matching each other; the spread ratio is held
    within 1/max_ratio..max_ratio for lightness, so a flat texture's grime isn't blown up; colour may fade further
    (New Vegas's power armor is nearly grey: the T-45d's colour spread is half the T-60's)."""
    lab = _srgb_to_lab(rgba[:, :, :3])
    mu, sd = source if source is not None else lab_stats(rgba)
    tm, ts = target
    r = np.clip(ts / sd, np.array([1 / max_ratio, 0.25, 0.25]), max_ratio)
    k = np.asarray(strength, float)
    out = lab + k * ((lab - mu) * r + tm - lab)
    return np.dstack([_lab_to_srgb(out), rgba[:, :, 3]])
