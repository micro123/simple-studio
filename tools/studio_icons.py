"""Regenerate Studio's 24-unit outline icons with uv run tools/studio_icons.py."""
# /// script
# dependencies = ["fonttools==4.69.1", "shapely==2.2.0"]
# ///

import json
from math import cos, radians, sin
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from shapely import LineString, Point, Polygon, box, orient_polygons, union_all
from shapely.affinity import scale


def stroke(*points):
    return LineString(points).buffer(1.12, quad_segs=4)


def frame(x, y, right, bottom, radius=2):
    shape = box(x + radius, y + radius, right - radius, bottom - radius).buffer(radius)
    return shape.boundary.buffer(1.12, quad_segs=4)


def arc(cx, cy, radius, start, end):
    return stroke(
        *[
            (cx + radius * cos(a), cy + radius * sin(a))
            for a in (radians(start + (end - start) * i / 36) for i in range(37))
        ]
    )


undo = (
    stroke((9, 4.5), (3, 10), (9, 15.5))
    | stroke((3, 10), (14, 10))
    | arc(14, 17, 7, -90, 14)
)

# Codepoints are shared with Workbench.gui. Keep the same drawing for a
# command wherever it occurs, including the primary and secondary toolbars.
icons = {
    0xE600: (
        "debug",
        frame(6, 7, 18, 21, 4)
        | arc(12, 7, 3.6, 180, 360)
        | stroke((8, 2), (10, 4))
        | stroke((16, 2), (14, 4))
        | stroke((3, 7), (6, 10))
        | stroke((18, 10), (21, 7))
        | stroke((2, 14), (6, 14))
        | stroke((18, 14), (22, 14))
        | stroke((3, 21), (6.6, 18))
        | stroke((17.4, 18), (21, 21))
        | stroke((12, 15), (12, 20)),
    ),
    0xE601: (
        "test",
        stroke((8, 3), (16, 3))
        | stroke(
            (9, 3),
            (9, 9),
            (3.5, 19),
            (4.5, 21),
            (19.5, 21),
            (20.5, 19),
            (15, 9),
            (15, 3),
        )
        | stroke((7, 13), (17, 13))
        | Point(10, 17).buffer(1.15),
    ),
    0xE602: ("stop", box(5, 5, 19, 19).buffer(1.1)),
    0xE603: ("play", Polygon([(6, 3), (21, 12), (6, 21)]).buffer(0.5)),
    0xE604: (
        "alternate",
        frame(3, 8, 16, 21) | stroke((8, 5), (8, 3), (21, 3), (21, 16), (19, 16)),
    ),
    0xE605: (
        "refresh",
        arc(12, 12, 8.4, 5, 322) | stroke((12.5, 7), (19, 7), (19, 1.8)),
    ),
    0xE606: (
        "back",
        stroke((10, 4.5), (2.5, 12), (10, 19.5)) | stroke((3, 12), (21, 12)),
    ),
    0xE607: (
        "definition",
        stroke((4, 20), (19, 5)) | stroke((8, 5), (19, 5), (19, 16)),
    ),
    0xE608: ("undo", undo),
    0xE609: ("redo", scale(undo, xfact=-1, origin=(12, 12))),
    0xE60A: (
        "save",
        stroke(
            (4, 3),
            (16, 3),
            (21, 8),
            (21, 20),
            (20, 21),
            (4, 21),
            (3, 20),
            (3, 4),
            (4, 3),
        )
        | stroke((8, 3), (8, 9), (15, 9), (15, 3))
        | stroke((7, 21), (7, 14), (17, 14), (17, 21)),
    ),
    0xE60B: ("close", stroke((5, 5), (19, 19)) | stroke((5, 19), (19, 5))),
    0xE60C: ("apply", stroke((3, 12), (9, 18), (21, 5))),
    0xE60D: (
        "discard",
        stroke((3, 6), (21, 6))
        | stroke((9, 6), (9, 3), (15, 3), (15, 6))
        | stroke((5, 6), (6, 21), (18, 21), (19, 6))
        | stroke((10, 10), (10, 17))
        | stroke((14, 10), (14, 17)),
    ),
    0xE60E: (
        "folder",
        stroke((3, 5), (9, 5), (12, 8), (21, 8), (21, 20), (3, 20), (3, 5)),
    ),
    0xE60F: (
        "outline",
        frame(3, 2.5, 10, 8, 1)
        | stroke((6, 8), (6, 19), (11, 19))
        | stroke((6, 13), (11, 13))
        | stroke((15, 13), (21, 13))
        | stroke((15, 19), (21, 19)),
    ),
    0xE610: (
        "properties",
        stroke((3, 7), (7, 7))
        | stroke((13, 7), (21, 7))
        | arc(10, 7, 3, 0, 360)
        | stroke((3, 17), (11, 17))
        | stroke((17, 17), (21, 17))
        | arc(14, 17, 3, 0, 360),
    ),
    0xE611: (
        "file",
        stroke((5, 2), (14, 2), (20, 8), (20, 22), (5, 22), (5, 2))
        | stroke((14, 2), (14, 8), (20, 8))
        | stroke((9, 13), (16, 13))
        | stroke((9, 17), (14, 17)),
    ),
    0xE612: (
        "component",
        stroke((12, 2), (21, 7), (21, 17), (12, 22), (3, 17), (3, 7), (12, 2))
        | stroke((3, 7), (12, 12), (21, 7))
        | stroke((12, 12), (12, 22)),
    ),
    0xE613: (
        "warning",
        stroke((12, 3), (22, 21), (2, 21), (12, 3))
        | stroke((12, 9), (12, 13))
        | Point(12, 17).buffer(1.2),
    ),
    0xE614: (
        "source",
        stroke((7, 6), (2, 12), (7, 18))
        | stroke((17, 6), (22, 12), (17, 18))
        | stroke((14, 3), (10, 21)),
    ),
    0xE615: (
        "reference",
        stroke((4, 4), (4, 11), (6, 13), (20, 13))
        | stroke((14, 7), (20, 13), (14, 19)),
    ),
    0xE616: (
        "target",
        arc(12, 12, 7, 0, 360)
        | stroke((12, 2), (12, 7))
        | stroke((12, 17), (12, 22))
        | stroke((2, 12), (7, 12))
        | stroke((17, 12), (22, 12)),
    ),
}


for code, (name, polygons) in enumerate(
    json.loads(Path(__file__).with_name("workbench_icons.json").read_bytes()), 0xE617
):
    icons[code] = (
        name,
        union_all([Polygon(shell, holes) for shell, *holes in polygons]),
    )


def glyph(shape):
    pen = TTGlyphPen(None)
    shape = orient_polygons(shape.simplify(0.05))
    for part in getattr(shape, "geoms", [shape]):
        for ring in [part.exterior, *part.interiors]:
            points = [
                (round(x * 50), round((24 - y) * 50)) for x, y in ring.coords[:-1]
            ]
            pen.moveTo(points[0])
            for pt in points[1:]:
                pen.lineTo(pt)
            pen.closePath()
    return pen.glyph()


if __name__ == "__main__":
    font = FontBuilder(1200, isTTF=True)
    glyphs = {
        ".notdef": TTGlyphPen(None).glyph(),
        **{name: glyph(shape) for name, shape in icons.values()},
    }
    font.setupGlyphOrder(list(glyphs))
    font.setupCharacterMap({code: name for code, (name, _) in icons.items()})
    font.setupGlyf(glyphs)
    font.setupHorizontalMetrics({name: (1200, g.xMin) for name, g in glyphs.items()})
    font.setupHorizontalHeader(ascent=1200, descent=0)
    font.setupNameTable(
        {
            "familyName": "Studio Icons",
            "styleName": "Regular",
            "psName": "StudioIcons-Regular",
            "fullName": "Studio Icons Regular",
            "uniqueFontIdentifier": "StudioIcons-Regular-1",
        }
    )
    font.setupOS2(
        sTypoAscender=1200, sTypoDescender=0, usWinAscent=1200, usWinDescent=0
    )
    font.setupPost()
    font.font.recalcTimestamp = False
    font.font["head"].created = font.font["head"].modified = 3900000000
    font.save(Path(__file__).resolve().parents[1] / "ui" / "StudioIcons.ttf")
