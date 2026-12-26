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


# Toolbox and structure tree share these glyphs. See control_icon in design.cpp.
icons.update(
    {
        0xE640: ("controlBorder", frame(3, 3, 21, 21, 3)),
        0xE641: (
            "controlCanvas",
            stroke((4, 9), (4, 4), (9, 4))
            | stroke((15, 20), (20, 20), (20, 15))
            | stroke((5, 19), (7, 13), (17, 3), (21, 7), (11, 17), (5, 19)),
        ),
        0xE642: (
            "controlGrid",
            frame(3, 3, 21, 21) | stroke((3, 11), (21, 11)) | stroke((11, 3), (11, 21)),
        ),
        0xE643: (
            "controlPanel",
            stroke((2, 8), (12, 3), (22, 8), (12, 13), (2, 8))
            | stroke((3, 12), (12, 17), (21, 12))
            | stroke((3, 16), (12, 21), (21, 16)),
        ),
        0xE644: ("controlRow", frame(2, 5, 8, 19, 1) | frame(12, 5, 22, 19, 1)),
        0xE645: (
            "controlButton",
            stroke(
                (9, 17), (4, 17), (2, 15), (2, 6), (4, 4), (20, 4), (22, 6), (22, 12)
            )
            | Polygon([(11, 9), (21, 15), (16, 16), (14, 21)])
            | stroke((16, 16), (20, 21)),
        ),
        0xE646: (
            "controlFlyout",
            frame(2, 5, 22, 19, 2)
            | stroke((6, 12), (10, 12))
            | stroke((14, 10), (17, 14), (20, 10)),
        ),
        0xE647: (
            "controlLink",
            arc(8, 16, 5, 45, 225)
            | stroke((4.5, 12.5), (7, 10))
            | stroke((11.5, 19.5), (14, 17))
            | arc(16, 8, 5, 225, 405)
            | stroke((12.5, 4.5), (10, 7))
            | stroke((19.5, 11.5), (17, 14))
            | stroke((8, 16), (16, 8)),
        ),
        0xE648: ("controlRadio", arc(12, 12, 9, 0, 360) | Point(12, 12).buffer(4)),
        0xE649: (
            "controlRepeat",
            arc(12, 12, 8, 5, 150)
            | arc(12, 12, 8, 185, 330)
            | stroke((14, 9), (20, 9), (20, 3))
            | stroke((4, 21), (4, 15), (10, 15)),
        ),
        0xE64A: (
            "controlSplit",
            frame(2, 5, 22, 19)
            | stroke((12, 5), (12, 19))
            | stroke((15, 11), (17, 14), (19, 11)),
        ),
        0xE64B: (
            "controlToggle",
            frame(2, 6, 22, 18, 5.9) | Point(15.7, 12).buffer(3.2),
        ),
        0xE64C: (
            "controlSegment",
            frame(2, 6, 22, 18) | box(2, 6, 9, 18) | stroke((15, 6), (15, 18)),
        ),
        0xE64D: (
            "controlCheck",
            frame(3, 3, 21, 21) | stroke((7, 12), (11, 16), (17, 8)),
        ),
        0xE64E: (
            "controlText",
            stroke((4, 7), (4, 4), (20, 4), (20, 7))
            | stroke((12, 4), (12, 20))
            | stroke((8, 20), (16, 20)),
        ),
        0xE64F: (
            "controlEntry",
            frame(2, 6, 22, 18)
            | stroke((6, 3), (10, 3))
            | stroke((8, 3), (8, 21))
            | stroke((6, 21), (10, 21)),
        ),
        0xE650: (
            "controlParagraph",
            stroke((3, 5), (21, 5))
            | stroke((3, 10), (17, 10))
            | stroke((3, 15), (21, 15))
            | stroke((3, 20), (14, 20)),
        ),
        0xE651: (
            "controlNumber",
            stroke((10, 3), (6, 21))
            | stroke((18, 3), (14, 21))
            | stroke((4, 9), (21, 9))
            | stroke((3, 15), (20, 15)),
        ),
        0xE652: (
            "controlPassword",
            frame(4, 10, 20, 21)
            | arc(12, 8, 5, 180, 360)
            | stroke((7, 8), (7, 10))
            | stroke((17, 8), (17, 10))
            | stroke((12, 14), (12, 17)),
        ),
        0xE653: (
            "controlSlider",
            stroke((2, 12), (7, 12))
            | arc(11, 12, 4, 0, 360)
            | stroke((15, 12), (22, 12)),
        ),
        0xE654: (
            "controlRange",
            stroke((2, 12), (22, 12)) | frame(5, 7, 8, 17, 1) | frame(16, 7, 19, 17, 1),
        ),
        0xE655: (
            "controlImage",
            frame(2, 4, 22, 20)
            | Point(8, 9).buffer(2)
            | stroke((3, 17), (8, 13), (11, 16), (16, 10), (22, 16)),
        ),
        0xE656: (
            "controlStar",
            Polygon(
                [
                    (12, 2),
                    (15, 8),
                    (22, 9),
                    (17, 14),
                    (18, 21),
                    (12, 18),
                    (6, 21),
                    (7, 14),
                    (2, 9),
                    (9, 8),
                ]
            ).boundary.buffer(1),
        ),
        0xE657: (
            "controlCalendar",
            frame(3, 5, 21, 21)
            | stroke((3, 10), (21, 10))
            | stroke((8, 3), (8, 7))
            | stroke((16, 3), (16, 7))
            | box(7, 13, 11, 17),
        ),
        0xE658: (
            "controlClock",
            arc(12, 12, 9, 0, 360) | stroke((12, 6), (12, 12), (16, 14)),
        ),
        0xE659: (
            "controlColor",
            stroke((12, 2), (5, 12))
            | stroke((12, 2), (19, 12))
            | arc(12, 14, 7, 345, 555)
            | stroke((12, 17), (14, 16)),
        ),
        0xE65A: (
            "controlList",
            union_all(
                [Point(4, y).buffer(1.5) | stroke((9, y), (21, y)) for y in (5, 12, 19)]
            ),
        ),
        0xE65B: (
            "controlTable",
            frame(2, 4, 22, 20)
            | stroke((2, 9), (22, 9))
            | stroke((2, 14), (22, 14))
            | stroke((9, 4), (9, 20)),
        ),
        0xE65C: (
            "controlTree",
            frame(2, 2, 8, 8, 1)
            | stroke((5, 8), (5, 19), (12, 19))
            | stroke((5, 12), (12, 12))
            | box(12, 10, 21, 14)
            | box(12, 17, 21, 21),
        ),
        0xE65D: (
            "controlChart",
            stroke((3, 3), (3, 21), (22, 21))
            | stroke((7, 15), (12, 10), (15, 13), (21, 5)),
        ),
        0xE65E: (
            "controlPie",
            arc(11, 13, 9, 0, 270)
            | stroke((11, 4), (11, 13), (20, 13))
            | stroke((15, 2), (15, 9), (22, 9))
            | arc(15, 9, 7, 270, 360),
        ),
        0xE65F: (
            "controlPulse",
            stroke((2, 12), (6, 12), (9, 4), (14, 20), (17, 12), (22, 12)),
        ),
        0xE660: (
            "controlGauge",
            arc(12, 14, 9, 150, 390)
            | stroke((12, 14), (17, 8))
            | Point(12, 14).buffer(2),
        ),
        0xE661: ("controlProgress", frame(2, 8, 22, 16, 3) | box(3, 9, 13, 15)),
        0xE662: ("controlRing", arc(12, 12, 9, -60, 210)),
        0xE663: (
            "controlPopup",
            stroke(
                (3, 4), (21, 4), (21, 16), (12, 16), (6, 21), (6, 16), (3, 16), (3, 4)
            )
            | stroke((8, 10), (16, 10)),
        ),
        0xE664: (
            "controlTabs",
            frame(2, 4, 22, 20) | stroke((2, 10), (22, 10)) | stroke((10, 4), (10, 10)),
        ),
        0xE665: (
            "controlDock",
            frame(2, 4, 22, 20) | stroke((9, 4), (9, 20)) | stroke((9, 14), (22, 14)),
        ),
        0xE666: ("controlExpand", stroke((5, 9), (12, 16), (19, 9))),
        0xE667: (
            "controlScroll",
            frame(3, 3, 21, 21) | stroke((16, 4), (16, 20)) | stroke((19, 7), (19, 12)),
        ),
        0xE668: (
            "controlNodes",
            stroke((6, 6), (18, 18))
            | stroke((6, 6), (6, 18), (18, 18))
            | Point(6, 6).buffer(3.5)
            | Point(18, 18).buffer(3.5)
            | Point(6, 18).buffer(3.5),
        ),
        0xE669: ("controlUser", arc(12, 8, 5, 0, 360) | arc(12, 21, 8, 180, 360)),
        0xE66A: ("controlFolder", icons[0xE60E][1]),
        0xE66B: (
            "controlForm",
            stroke((2, 7), (7, 7))
            | stroke((2, 17), (7, 17))
            | frame(11, 3, 22, 10, 1)
            | frame(11, 14, 22, 21, 1),
        ),
        0xE66C: ("controlActions", frame(2, 7, 10, 17, 1) | frame(14, 7, 22, 17, 1)),
        0xE66D: (
            "controlCard",
            frame(2, 4, 22, 20) | stroke((6, 9), (12, 9)) | stroke((6, 14), (18, 14)),
        ),
        0xE66E: (
            "controlWrap",
            stroke((2, 5), (21, 5))
            | stroke((2, 11), (17, 11))
            | arc(17, 15, 4, 270, 450)
            | stroke((17, 19), (9, 19))
            | stroke((12, 16), (9, 19), (12, 22)),
        ),
        0xE66F: (
            "controlSteps",
            stroke((4, 12), (20, 12))
            | union_all([Point(x, 12).buffer(2.8) for x in (4, 12, 20)]),
        ),
        0xE670: (
            "controlKeyboard",
            frame(2, 5, 22, 19)
            | stroke((8, 15), (16, 15))
            | union_all([Point(x, 10).buffer(1.4) for x in (6, 10, 14, 18)]),
        ),
        0xE671: (
            "controlTag",
            stroke((3, 3), (12, 3), (22, 13), (13, 22), (3, 12), (3, 3))
            | Point(8, 8).buffer(1.8),
        ),
        0xE672: ("controlSeparator", stroke((3, 12), (21, 12))),
        0xE673: (
            "controlWindow",
            frame(2, 3, 22, 21) | stroke((2, 8), (22, 8)) | Point(6, 5.5).buffer(1.2),
        ),
    }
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
