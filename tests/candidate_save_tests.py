"""Exercise the local candidate publisher, including retained partial results."""

import os
from pathlib import Path
import sys
import tempfile

build = Path(sys.argv[1]).resolve()
os.environ["STUDIO_BUILD"] = str(build)
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import candidate_save

real_parse = candidate_save.parse
with tempfile.TemporaryDirectory(dir=build) as temp:
    root = Path(temp)
    (root / "Main.gui").write_text("old")
    report = candidate_save.publish(
        dict(
            root=str(root),
            before={"Main.gui": "old", "parts/New.gui": None},
            after={"Main.gui": "new", "parts/New.gui": "created"},
        )
    )
    assert report["ok"] and all(
        member["verified"] and member["durable"]
        for member in report["members"].values()
    ), report
    assert (root / "Main.gui").read_text() == "new"
    assert (root / "parts/New.gui").read_text() == "created"

    report = candidate_save.publish(
        dict(
            root=str(root),
            before={"parts/New.gui": None},
            after={"parts/New.gui": "overwrite"},
        )
    )
    assert (
        not report["ok"] and not report["members"]["parts/New.gui"]["verified"]
    ), report
    assert (root / "parts/New.gui").read_text() == "created"

    def collision(pages, **options):
        publishing = options.get("publish")
        if publishing and publishing["path"].endswith("Second.gui"):
            Path(publishing["path"]).write_text("external")
        return real_parse(pages, **options)

    candidate_save.parse = collision
    report = candidate_save.publish(
        dict(
            root=str(root),
            before={"First.gui": None, "Second.gui": None},
            after={"First.gui": "first", "Second.gui": "second"},
        )
    )
    assert not report["ok"] and report["members"]["First.gui"]["verified"], report
    assert report["members"]["First.gui"]["publications"][0]["published"], report
    assert not report["members"]["First.gui"]["durable"], report
    assert not report["members"]["Second.gui"]["verified"], report
    assert (root / "First.gui").read_text() == "first"
    assert (root / "Second.gui").read_text() == "external"

    def uncertain(pages, **options):
        report = real_parse(pages, **options)
        publishing = options.get("publish")
        if publishing and publishing["path"].endswith("Uncertain.gui"):
            report.update(error="durability not confirmed", durable=False)
        return report

    candidate_save.parse = uncertain
    report = candidate_save.publish(
        dict(
            root=str(root),
            before={"Uncertain.gui": None},
            after={"Uncertain.gui": "kept"},
        )
    )
    assert not report["ok"] and report["members"]["Uncertain.gui"]["verified"], report
    assert not report["members"]["Uncertain.gui"]["durable"], report
    assert (root / "Uncertain.gui").read_text() == "kept"

print(
    "PASS: candidate durable save, nested no-replace creation, collision and retained partial/durability results"
)
