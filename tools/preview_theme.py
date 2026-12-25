"""Render the pages declared by a shared Studio theme with design data only."""

import argparse
import json
from pathlib import Path
import subprocess


def local(root, name):
    path = root / name
    if Path(name).is_absolute() or not path.is_file() or path.resolve() != path:
        raise ValueError(f"缺失或越界的资源 {name}")
    return path


def render(studio, theme, output):
    theme = theme.resolve()
    root = theme.parent
    data = json.loads(theme.read_text())
    output.mkdir(parents=True, exist_ok=False)
    issues = []
    samples = 0
    for key, name in data.get("assets", {}).items():
        try:
            local(root, name)
        except ValueError as exc:
            issues.append({"file": theme.name, "key": key, "error": str(exc)})
    for i, page in enumerate(data["pages"]):
        plan = local(root, page).with_suffix(".preview.json")
        profile = json.loads(local(root, str(plan.relative_to(root))).read_text())
        if (
            plan.parent / profile["page"] != root / page
            or plan.parent / profile["theme"] != theme
        ):
            raise ValueError(f"预览入口或主题不一致 {page}")
        modes = ("sample", "empty") if "items" in profile["sample"] else ("sample",)
        for scenario in modes:
            target = output / f"{i}-{scenario}"
            command = [
                studio,
                "--preview",
                plan,
                "--snapshot",
                target,
                "--snapshot-only",
            ]
            if scenario == "empty":
                command.append("--empty-list")
            result = subprocess.run(
                command, text=True, stderr=subprocess.PIPE, timeout=60
            )
            if result.returncode:
                issues.append(
                    {"page": page, "scenario": scenario, "error": result.stderr.strip()}
                )
                continue
            report = json.loads((target / "report.json").read_text())
            for sample in report["samples"]:
                samples += 1
                for problem in sample["diagnostics"]:
                    issues.append(
                        dict(
                            problem,
                            page=page,
                            scenario=scenario,
                            preset=sample["preset"],
                        )
                    )
                for check in sample["checks"]:
                    if check["kind"] in ("review", "overflow"):
                        issues.append(
                            dict(
                                check,
                                page=page,
                                scenario=scenario,
                                preset=sample["preset"],
                            )
                        )
    summary = {"samples": samples, "issues": issues}
    (output / "summary.json").write_text(
        json.dumps(summary, ensure_ascii=False, indent=2) + "\n"
    )
    return summary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("studio", type=Path)
    parser.add_argument("theme", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    result = render(args.studio, args.theme, args.output)
    print(f"{result['samples']} 个画面，{len(result['issues'])} 项待检查")
    if any("error" in issue for issue in result["issues"]):
        raise SystemExit(1)
