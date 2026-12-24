"""Run a Studio window probe on private X11 displays with both themes and scale factors."""

import argparse
from pathlib import Path
import subprocess
import sys


def parse_args():
    parser = argparse.ArgumentParser()
    parser.add_argument("studio")
    parser.add_argument("fixture")
    parser.add_argument("output", nargs="?", type=Path)
    parser.add_argument("--matrix", action="store_true")
    parser.add_argument("--light", action="store_true")
    parser.add_argument("--private-dpi", type=int, choices=(96, 192))
    args = parser.parse_args()
    if args.matrix:
        if not args.output:
            parser.error("--matrix requires an output directory")
        for dpi in (96, 192):
            for theme in ("dark", "light"):
                folder = args.output / f"{theme}-{dpi}"
                print(folder, flush=True)
                subprocess.run(
                    [
                        "xvfb-run",
                        "-a",
                        "-s",
                        f"-screen 0 3000x2000x24 -noreset -dpi {dpi}",
                        sys.executable,
                        "-B",
                        sys.argv[0],
                        args.studio,
                        args.fixture,
                        folder,
                        "--private-dpi",
                        str(dpi),
                    ]
                    + (["--light"] if theme == "light" else []),
                    check=True,
                )
        sys.exit(0)
    args.scale = (args.private_dpi or 96) // 96
    if args.private_dpi:
        subprocess.run(
            ["xrdb", "-retain", "-merge"], input=f"Xft.dpi: {args.private_dpi}\n", text=True, check=True
        )
        # Some Xvfb versions start with a smaller RandR output inside the framebuffer.
        subprocess.run(["xdotool", "mousemove", "2999", "1999"], check=True)
        if "x:2999 y:1999 " not in subprocess.check_output(["xdotool", "getmouselocation"], text=True):
            subprocess.run(
                [
                    "xrandr",
                    "--newmode",
                    "studio",
                    "400",
                    "3000",
                    "3064",
                    "3128",
                    "3224",
                    "2000",
                    "2003",
                    "2008",
                    "2080",
                ],
                check=True,
            )
            subprocess.run(["xrandr", "--addmode", "screen", "studio"], check=True)
            subprocess.run(["xrandr", "--output", "screen", "--mode", "studio"], check=True)
    return args
