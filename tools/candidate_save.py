"""Publish an explicitly confirmed local candidate using the existing Plan."""

import json
from pathlib import Path
import sys
from authoring import Plan, parse, atomic


def publish(request):
    root = Path(request["root"]).resolve()
    plan = Plan(root)
    plan.before = request["before"]
    plan.after = request["after"]

    facts = {}

    def write(file, before, after):
        report = parse({}, publish=dict(path=str(file), before=before, after=after))
        facts.setdefault(file.relative_to(root).as_posix(), []).append(report)
        return report

    error = None
    try:
        plan.apply(publisher=write)
    except (OSError, ValueError) as failure:
        error = str(failure)
    members = {}
    for name, text in plan.after.items():
        try:
            verified = parse({}, verify=dict(path=str(root / name), text=text))[
                "verified"
            ]
        except (OSError, ValueError):
            verified = False
        history = facts.get(name, [])
        members[name] = dict(
            verified=verified,
            publications=history,
            durable=bool(not error and history and history[-1].get("durable")),
        )
    result = dict(ok=error is None, members=members)
    if error:
        result["error"] = error
    return result


if __name__ == "__main__":
    try:
        result = publish(json.loads(Path(sys.argv[1]).read_text()))
    except (OSError, ValueError) as error:
        result = dict(error=str(error))
    atomic(Path(sys.argv[2]), json.dumps(result, ensure_ascii=False))
    print("candidate-save result recorded")
