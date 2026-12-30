#!/usr/bin/env python3
"""Render real Spaced GTK themes; layout-test asserts widget geometry, never vision."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess

LAYOUTS = {
    "spaced-clear": "default", "linux-dark": "default", "linux-light": "default",
    "macos": "macos", "win311": "win311", "winxp": "winxp", "win7": "win7",
    "win7-aero-dark": "win7", "ubuntu": "ubuntu", "mint": "mint",
    "win11-light": "win11", "win11-dark": "win11", "geoworks": "geoworks",
    "android": "android", "hyprland": "default", "hyprspaced": "default",
    "based-spaced": "default",
}


def item_contrast(png, rect, scale):
    """The gap between the darkest and lightest tenth of the item's pixels."""
    from PIL import Image
    x, y, w, h = (int(v * scale) for v in rect)
    with Image.open(png) as image:
        values = sorted(image.convert("L").crop((x, y, x + w, y + h)).getdata())
    tenth = max(1, len(values) // 10)
    return sum(values[-tenth:]) // tenth - sum(values[:tenth]) // tenth


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--overlays", type=Path, required=True)
    parser.add_argument("--build", type=Path, default=Path("build"))
    parser.add_argument("--output", type=Path, default=Path("docs/screenshots/619"))
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    overlays, build, output = args.overlays.resolve(), args.build.resolve(), args.output.resolve()
    themes = json.loads((overlays / "usr/share/spaced-themes/themes.json").read_text())["themes"]
    assert {t["id"] for t in themes} == set(LAYOUTS), "Update layout mapping for changed theme catalog"
    reports = []
    # The originals at the resolutions people run them at: a 1366x768 laptop,
    # 1080p, 1440p, and 4K at 2x (spaced#619: accurate at every resolution).
    for scale, screen, directory in [(1, "1920x1080x24", output), (2, "3840x2160x24", output / "4k"),
                                     (1, "1366x768x24", output / "768"), (1, "2560x1440x24", output / "1440")]:
        directory.mkdir(parents=True, exist_ok=True)
        for theme in themes:
            theme_id = theme["id"]
            css = overlays / "usr/share/themes" / theme["gtk_theme"] / "gtk-3.0/gtk.css"
            assert css.is_file(), css
            png = directory / f"{theme_id}.png"
            env = dict(os.environ, BRISK_SCHEMA=str(root / "data/com.solus-project.brisk-menu.gschema.xml"),
                       BRISK_OVERLAYS=str(overlays), BRISK_RENDER_THEME=theme["gtk_theme"],
                       BRISK_RENDER_DARK=str(int(theme["dark"])), BRISK_PANEL_POSITION=theme["panel_position"],
                       BRISK_PANEL_SIZE=str(theme["panel_size"]), GDK_SCALE=str(scale), GDK_DPI_SCALE="1",
                       SCREEN=screen, G_DEBUG="fatal-criticals")
            result = subprocess.run([str(root / "tests/under-xvfb.sh"), "--dbus", "--",
                                     str(root / "tests/layout-menu.sh"), str(build / "src/test/layout-test"),
                                     LAYOUTS[theme_id], str(png)], env=env, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=45)
            (directory / f"{theme_id}.log").write_text(result.stdout)
            if result.returncode:
                raise RuntimeError(f"{theme_id} scale {scale}: {result.stdout}")
            report = json.loads(Path(str(png) + ".json").read_text())
            assert report["gtk_theme"] == theme["gtk_theme"]
            assert report["scale"] == scale
            assert report["visible_apps"] == 12
            assert report["layout"] == ("classic" if LAYOUTS[theme_id] == "default" else LAYOUTS[theme_id])
            with png.open("rb") as image:
                header = image.read(24)
            assert header[:8] == b"\x89PNG\r\n\x1a\n"
            pixels = struct.unpack(">II", header[16:24])
            assert pixels == tuple(size * scale for size in report["window"][2:]), (pixels, report)
            # The first app must really be drawn: size checks alone passed menus
            # whose names and icons were white on white (Claude's review, #619).
            spread = item_contrast(png, report["first_app"], scale)
            assert spread >= 40, f"{theme_id} scale {scale}: first app is not visible (contrast {spread})"
            reports.append(dict(theme_id=theme_id, gtk_theme=theme["gtk_theme"], layout=LAYOUTS[theme_id],
                                scale=scale, panel_position=theme["panel_position"], panel_size=theme["panel_size"],
                                pixels=pixels, css_sha256=hashlib.sha256(css.read_bytes()).hexdigest(),
                                geometry=str(png.relative_to(output)) + ".json", checks="passed"))
            print(f"PASS {theme_id} scale={scale} pixels={pixels}", flush=True)
    (output / "manifest.json").write_text(json.dumps(reports, indent=2) + "\n")


if __name__ == "__main__":
    main()
