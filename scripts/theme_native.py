"""Factory-size artwork in ordinary SD releases, split below the 16 KiB member cap."""
from functools import lru_cache
import zlib

if __package__:
    from . import theme_assets as images
else:
    import theme_assets as images


WIDTH, HEIGHT, TILE_HEIGHT = 243, 160, 20
TILES = ("assets/18.bin", *(f"assets/18-{i}.bin" for i in range(1, HEIGHT // TILE_HEIGHT)))
EXTRA = frozenset(TILES[1:])
FULL_BYTES = images.IMAGE.size + 3 * WIDTH * HEIGHT


def _check(blob, w, h):
    if len(blob) != images.IMAGE.size + 3 * w * h or not blob.startswith(images._header(w, h)):
        raise ValueError(f"Expected {w}x{h} RGB565A8 image")


def set_logo(data, blob):
    """Split RGB and alpha planes separately so decoding never needs the full logo."""
    _check(blob, WIDTH, HEIGHT)
    rgb = images.IMAGE.size
    alpha = rgb + 2 * WIDTH * HEIGHT
    pixels = WIDTH * TILE_HEIGHT
    header = images._header(WIDTH, TILE_HEIGHT)
    for name in TILES:
        data[name] = header + blob[rgb:rgb+2*pixels] + blob[alpha:alpha+pixels]
        rgb += 2 * pixels
        alpha += pixels


def asset_index(data):
    """ID 18 authenticates the ordered tile files, including each LVGL header."""
    rows = bytearray()
    for i, (w, h) in enumerate(images.SD_GEOMETRY, 1):
        if i == images.LOGO_ID:
            for name in TILES:
                _check(data.get(name, b""), WIDTH, TILE_HEIGHT)
            w, h = WIDTH, HEIGHT
            blob = b"".join(data[name] for name in TILES)
        else:
            blob = data.get(f"assets/{i}.bin", b"")
            _check(blob, w, h)
        rows.extend(images._record(i, w, h, blob))
    return images.INDEX.pack(*images.INDEX_FIELDS, zlib.crc32(rows)) + rows


@lru_cache(maxsize=1)
def _originals():
    data = {}
    for i, name in enumerate(images.ASSET_NAMES, 1):
        w, h, pixels = images._source(name)
        image = images._header(w, h) + pixels
        if i == images.LOGO_ID:
            set_logo(data, image)
        else:
            data[f"assets/{i}.bin"] = image
    data["assets.index"] = asset_index(data)
    return tuple(data.items())


def assets():
    return dict(_originals())
