# Executed with the native_gui_automation module shipped with libsimple.
import argparse
import sys

from native_gui_automation import Client, Element


def run(client, steps, timeout):
    (window,) = client.windows()
    scene = window.snapshot()["scene"]
    for index, (kind, key, expected) in enumerate(steps, 1):
        print(f"step {index}: {kind} {key} {expected}", flush=True)

        def observe(sample):
            if sample["scene"] != scene:
                raise RuntimeError("window scene changed")
            matches = [n for n in sample["nodes"] if n["automation_id"] == key]
            if len(matches) > 1:
                raise RuntimeError("ambiguous automation ID")
            if not matches or not matches[0]["visible"]:
                return None
            item = matches[0]
            if kind == "wait_visible":
                return True
            if kind == "assert_toggle":
                return item.get("toggle_state") == expected
            if kind in ("assert_range", "set_range_value"):
                if "RangeValue" not in item["patterns"] or "range" not in item:
                    raise RuntimeError("range value not available")
                if kind == "assert_range":
                    return item["range"]["value"] == float(expected)
                if item["read_only"]:
                    raise RuntimeError("read-only range")
                return Element(window, sample, item) if item["enabled"] else None
            if kind not in ("invoke", "toggle") or kind.title() not in item["patterns"]:
                raise RuntimeError("unsupported action")
            return Element(window, sample, item) if item["enabled"] else None

        try:
            if [w.id for w in client.windows()] != [window.id]:
                raise RuntimeError("window changed or ambiguous")
            target = window.until(observe, timeout=timeout)
            if kind in ("invoke", "toggle", "set_range_value"):
                # Waits are read-only. Never repeat a write, even if its reply is lost.
                receipt = (
                    target.set_value(float(expected))
                    if kind == "set_range_value"
                    else target.perform(kind)
                )
                if (
                    not isinstance(receipt, dict)
                    or not receipt.get("sequence")
                    or receipt.get("node") != target.info["node"]
                    or receipt.get("window") != window.id
                    or receipt.get("scene") != scene
                ):
                    raise RuntimeError("missing or mismatched action receipt")
        except Exception as exc:
            raise RuntimeError(
                f"step {index} failed: {kind} {key} {expected}: {exc}"
            ) from exc


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--devtools")
    parser.add_argument("--timeout", type=float, default=3.0)
    args = parser.parse_args()
    try:
        with Client.connect(APPLICATION, ENDPOINT, devtools=args.devtools) as client:
            run(client, STEPS, args.timeout)
    except Exception as error:
        sys.exit(str(error))
    print(f"passed {len(STEPS)} steps")
