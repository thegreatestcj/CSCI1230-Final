#!/usr/bin/env python3
"""Runs the GPU ray tracer over a matrix of scenes and settings.

    python tests/run_rt_tests.py                 # every suite
    python tests/run_rt_tests.py features scale  # chosen suites
    python tests/run_rt_tests.py --validation    # with the Vulkan validation layers
    python tests/run_rt_tests.py scale --report timings   # separate report file

Each case starts the app with --frames N, which renders N frames, writes a
screenshot and a stats file, and exits. Results go to tests/out/<suite>/ and are
summarised in tests/out/results.md and results.csv.
"""

import argparse
import csv
import hashlib
import json
import math
import os
import subprocess
import sys
import time
from pathlib import Path

try:
    from PIL import Image, ImageChops, ImageDraw, ImageStat
except ImportError:
    Image = None

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "bin"
EXE = BIN / ("vulkan_engine.exe" if os.name == "nt" else "vulkan_engine")
OUT = ROOT / "tests" / "out"


def case(name, scene="cornell", size=0, frames=128, res=(960, 540), renderer="rt", then=None, hold=None, look=None,
         camera=None, expect=None, **settings):
    return dict(name=name, scene=scene, size=size, frames=frames, res=res, renderer=renderer, then=then, hold=hold, look=look,
                camera=camera, expect=expect, settings=settings)


# Sponza is downloaded by tests/fetch_assets.py; its cases are skipped while it is missing.
SPONZA = (ROOT / "assets" / "sponza" / "Sponza.gltf").exists()
SPONZA_LOOK = dict(ambient=0.3, ao=4, ao_radius=2, soft=1)
PLANT_VIEW = (-4.2, 1.1, 1.0, -8, 60)


# One feature changed at a time against the same scene, so each image pair shows one effect.
FEATURES = [
    case("base"),
    case("shadows_off", shadows=0),
    case("shadows_soft", soft=1, shadow_samples=4),
    case("shadows_soft_large_light", soft=1, shadow_samples=4, light_radius=3),
    case("reflections_off", reflections=0),
    case("refraction_off", refraction=0),
    case("bounces_0", bounces=0),
    case("bounces_1", bounces=1),
    case("bounces_2", bounces=2),
    case("bounces_8", bounces=8),
    case("ambient_no_ao", ambient=0.25),
    case("ambient_ao", ambient=0.25, ao=8, ao_radius=2),
    case("base_no_sky", sky=0),
    case("gi_on", frames=512, gi=1, sky=0),
    case("gi_with_sky", frames=512, gi=1),
    case("dof_off", scene="grid", size=400),
    case("dof_near_focus", scene="grid", size=400, aperture=0.25, focus=12),
    case("dof_far_focus", scene="grid", size=400, aperture=0.25, focus=30),
    case("aa_off", res=(320, 180), aa=0),
    case("aa_on", res=(320, 180), aa=1),
    case("view_normals", frames=16, debug=1),
    case("view_base_color", frames=16, debug=2),
    case("view_depth", frames=16, debug=3),
    case("view_ao", debug=4, ao=8, ao_radius=2),
    case("exposure_half", exposure=0.5),
    case("tonemap_off", tonemap=0),
]

# Different kinds of content: primitives, loaded models, textures, light types, motion.
SCENES = [
    case("cornell"),
    case("shapes", scene="shapes"),
    case("shapes_soft", scene="shapes", soft=1, shadow_samples=4),
    case("lights_1", scene="lights", size=1),
    case("lights_4", scene="lights", size=4),
    case("lights_16", scene="lights", size=16),
    case("lights_64", scene="lights", size=64),
    case("structure", scene="structure"),
    case("structure_soft_ao", scene="structure", soft=1, shadow_samples=2, ao=4, ao_radius=3, ambient=0.15),
    case("house_gltf", scene="gltf:../assets/house.glb"),
    case("basicmesh_gltf", scene="gltf:../assets/basicmesh.glb"),
    case("animated_t30", scene="animated", frames=30, spp=8),
    case("animated_t90", scene="animated", frames=90, spp=8),
    case("animated_100_objects", scene="animated", size=100, frames=60, spp=8),
    case("sponza", scene="sponza", **SPONZA_LOOK),
    case("sponza_upper_floor", scene="sponza", camera=(-9.0, 5.6, -0.4, -8, 90), **SPONZA_LOOK),
    case("sponza_one_frame", scene="sponza", frames=16, accumulate=0, spp=4, **SPONZA_LOOK),
    case("sponza_cutouts_on", scene="sponza", camera=PLANT_VIEW, **SPONZA_LOOK),
    case("sponza_cutouts_off", scene="sponza", camera=PLANT_VIEW, cutouts=0, **SPONZA_LOOK),
]

# Timings against object count, mesh count, resolution and ray budget.
SCALE = (
    [case(f"grid_{n}", scene="grid", size=n, frames=64, res=(1280, 720)) for n in (100, 1000, 10000, 100000)]
    + [case(f"unique_{n}", scene="unique", size=n, frames=64, res=(1280, 720)) for n in (64, 256, 1024, 4096)]
    + [case(f"res_{w}x{h}", frames=64, res=(w, h)) for w, h in ((640, 360), (1280, 720), (1920, 1080))]
    + [case(f"perf_bounces_{n}", frames=64, res=(1280, 720), bounces=n) for n in (0, 1, 2, 4, 8)]
    + [case(f"perf_spp_{n}", frames=64, res=(1280, 720), spp=n) for n in (1, 2, 4, 8)]
    + [case(f"perf_lights_{n}", scene="lights", size=n, frames=64, res=(1280, 720)) for n in (1, 16, 64, 256)]
    + [case("perf_structure", scene="structure", frames=64, res=(1280, 720)),
       case("perf_animated_tlas_rebuild", scene="animated", size=1000, frames=64, res=(1280, 720)),
       case("perf_sponza", scene="sponza", frames=64, res=(1280, 720)),
       case("perf_sponza_clip_settings", scene="sponza", frames=64, res=(1280, 720), accumulate=0, spp=4, **SPONZA_LOOK)]
)

EDGE = [
    case("empty_scene", scene="empty", frames=16),
    case("switch_scene", scene="cornell", then="shapes", frames=64),
    case("switch_to_empty", scene="grid", then="empty", frames=32),
    case("switch_from_empty", scene="empty", then="structure", frames=32),
    case("single_object", scene="grid", size=1, frames=16),
    case("too_many_lights", scene="lights", size=300, frames=16),
    case("tiny_image", frames=16, res=(16, 16)),
    case("tall_image", frames=16, res=(400, 800)),
    case("odd_size_image", frames=16, res=(1001, 701)),
    case("one_frame", frames=1),
    case("no_accumulation", frames=16, accumulate=0),
    case("everything_on", frames=64, soft=1, shadow_samples=4, ao=4, gi=1, aperture=0.1, focus=11, spp=2),
]

# Random sampling: equal runs must match exactly, more frames must lower the error.
STOCHASTIC = (
    [case("repeat_a", frames=32, gi=1), case("repeat_b", frames=32, gi=1)]
    + [case("frame_9", frames=9, gi=1, accumulate=0), case("frame_10", frames=10, gi=1, accumulate=0)]
    + [case(f"converge_{n}", frames=n, gi=1) for n in (1, 4, 16, 64, 256)]
    + [case("converge_reference", frames=2048, gi=1)]
)

# Keyboard and mouse: keys are held for the whole run, so the camera must end where
# speed x time puts it, at any frame rate. "move" is the expected direction times the
# speed factor; mouse drags are in pixels (0.005 rad each).
FAST = dict(frames=3000, res=(160, 90), accumulate=0)
SLOW = dict(frames=40, res=(1280, 720), spp=8, gi=1, ao=8, soft=1, shadow_samples=4)
DIAGONAL = math.sqrt(0.5)
INPUT = [
    case("no_input", expect=dict(move=(0, 0, 0)), **FAST),
    case("forward_high_fps", hold="w", expect=dict(move=(0, 0, -1)), **FAST),
    case("forward_low_fps", hold="w", expect=dict(move=(0, 0, -1)), **SLOW),
    case("forward_forward_pass", hold="w", renderer="forward", expect=dict(move=(0, 0, -1)), frames=3000, res=(160, 90)),
    case("back", hold="s", expect=dict(move=(0, 0, 1)), **FAST),
    case("left", hold="a", expect=dict(move=(-1, 0, 0)), **FAST),
    case("right", hold="d", expect=dict(move=(1, 0, 0)), **FAST),
    case("up_e", hold="e", expect=dict(move=(0, 1, 0)), **FAST),
    case("up_space", hold="space", expect=dict(move=(0, 1, 0)), **FAST),
    case("down_q", hold="q", expect=dict(move=(0, -1, 0)), **FAST),
    case("sprint", hold="w,shift", expect=dict(move=(0, 0, -4)), **FAST),
    case("diagonal_same_speed", hold="w,d", expect=dict(move=(DIAGONAL, 0, -DIAGONAL)), **FAST),
    case("opposite_keys_cancel", hold="w,s", expect=dict(move=(0, 0, 0)), **FAST),
    case("look_right", look=(200, 0), expect=dict(move=(0, 0, 0), yaw=1.0, pitch=0.0), **FAST),
    case("look_up_limit", look=(0, -100000), expect=dict(move=(0, 0, 0), yaw=0.0, pitch=math.radians(89)), **FAST),
    case("look_down_limit", look=(0, 100000), expect=dict(move=(0, 0, 0), yaw=0.0, pitch=-math.radians(89)), **FAST),
    case("turn_right_then_forward", hold="w", look=(314, 0), expect=dict(move=(math.sin(1.57), 0, -math.cos(1.57)), yaw=1.57), **FAST),
    case("look_up_then_forward", hold="w", look=(0, -100), expect=dict(move=(0, math.sin(0.5), -math.cos(0.5)), pitch=0.5), **FAST),
]
CAMERA_START = {"cornell": (0.0, 5.0, 13.0)}

SUITES = {"features": FEATURES, "scenes": SCENES, "scale": SCALE, "edge": EDGE, "stochastic": STOCHASTIC, "input": INPUT}


def run_case(suite, c, validation, timeout):
    out_dir = OUT / suite
    out_dir.mkdir(parents=True, exist_ok=True)
    png = out_dir / f"{c['name']}.png"
    stats_file = out_dir / f"{c['name']}.json"
    log = out_dir / f"{c['name']}.log"
    for f in (png, stats_file):
        f.unlink(missing_ok=True)

    cmd = [str(EXE), "--scene", c["scene"], "--size", str(c["size"]), "--renderer", c["renderer"],
           "--frames", str(c["frames"]), "--width", str(c["res"][0]), "--height", str(c["res"][1]),
           "--hidden", "--screenshot", str(png), "--stats", str(stats_file)]
    for key, value in c["settings"].items():
        cmd += ["--set", f"{key}={value}"]
    if c["then"]:
        cmd += ["--then", c["then"]]
    if c["hold"]:
        cmd += ["--hold", c["hold"]]
    if c["look"]:
        cmd += ["--look", f"{c['look'][0]},{c['look'][1]}"]
    if c["camera"]:
        cmd += ["--camera", ",".join(str(v) for v in c["camera"])]
    if validation:
        cmd.append("--validation")

    env = dict(os.environ, VK_KHRONOS_VALIDATION_DUPLICATE_MESSAGE_LIMIT="1000", VK_LAYER_DUPLICATE_MESSAGE_LIMIT="1000")
    flags = subprocess.BELOW_NORMAL_PRIORITY_CLASS if os.name == "nt" else 0
    started = time.time()
    try:
        proc = subprocess.run(cmd, cwd=BIN, env=env, capture_output=True, text=True, errors="replace",
                              timeout=timeout, creationflags=flags)
        output, code = proc.stdout + proc.stderr, proc.returncode
    except subprocess.TimeoutExpired as e:
        output, code = (e.stdout or "") + "\nTIMEOUT", -1
    log.write_text(output, errors="replace")

    result = dict(c, suite=suite, exit_code=code, seconds=round(time.time() - started, 1),
                  validation_errors=output.count("ERROR: Validation") if validation else None, problems=[])
    if code != 0:
        result["problems"].append(f"exit code {code}")
    if validation and result["validation_errors"]:
        result["problems"].append(f"{result['validation_errors']} validation errors")

    if stats_file.exists():
        result["stats"] = json.loads(stats_file.read_text())
        got = (result["stats"]["width"], result["stats"]["height"])
        if got != tuple(c["res"]):
            result["problems"].append(f"rendered at {got[0]}x{got[1]}")
    else:
        result["stats"] = {}
        result["problems"].append("no stats file")

    if png.exists():
        result["png"] = png
        result["sha1"] = hashlib.sha1(png.read_bytes()).hexdigest()
        if Image is not None:
            extrema = Image.open(png).convert("L").getextrema()
            if extrema[0] == extrema[1] and (c["then"] or c["scene"]) != "empty":
                result["problems"].append("image is one flat colour")
    else:
        result["problems"].append("no screenshot")
    return result


def rmse(a, b):
    diff = ImageChops.difference(Image.open(a).convert("RGB"), Image.open(b).convert("RGB"))
    return sum(v for v in ImageStat.Stat(diff).rms) / 3.0


def input_checks(results, notes):
    """Compares where the camera ended with where the held keys should have taken it."""
    for r in results:
        e, s = r.get("expect"), r["stats"]
        if not e or "camera" not in s:
            continue
        start = CAMERA_START[r["scene"]]
        held = s["elapsed_s"] - s["clamped_s"]
        moved = [s["camera"][i] - start[i] for i in range(3)]
        want = [m * s["camera_speed"] * held for m in e["move"]]
        distance, want_distance = math.dist(moved, (0, 0, 0)), math.dist(want, (0, 0, 0))
        off = math.dist(moved, want)
        fps = r["frames"] / s["elapsed_s"]
        notes.append(f"{r['name']}: {fps:.0f} frames/s, moved {distance:.2f} units in {held:.2f} s = {distance / held:.2f} units/s "
                     f"(expected {want_distance / held:.2f}), {off:.3f} units from the expected place")
        if off > 0.03 * want_distance + 0.02:
            r["problems"].append(f"camera ended {off:.2f} units from the expected place")
        for angle in ("yaw", "pitch"):
            if angle in e and abs(s[f"camera_{angle}"] - e[angle]) > 1e-3:
                r["problems"].append(f"{angle} {s[f'camera_{angle}']:.3f}, expected {e[angle]:.3f}")


def cross_checks(results):
    """Checks that compare several cases with each other."""
    by_name = {(r["suite"], r["name"]): r for r in results}
    notes = []

    def get(suite, name):
        r = by_name.get((suite, name))
        return r if r and "png" in r else None

    a, b = get("stochastic", "repeat_a"), get("stochastic", "repeat_b")
    if a and b:
        same = a["sha1"] == b["sha1"]
        notes.append(f"repeat run identical: {'yes' if same else 'NO'}")
        if not same:
            b["problems"].append("differs from an identical run")

    a, b = get("stochastic", "frame_9"), get("stochastic", "frame_10")
    if a and b:
        differs = a["sha1"] != b["sha1"]
        notes.append(f"consecutive unaccumulated frames use different samples: {'yes' if differs else 'NO'}")
        if not differs:
            b["problems"].append("same noise in two different frames")

    ref = get("stochastic", "converge_reference")
    if ref and Image is not None:
        previous = None
        for n in (1, 4, 16, 64, 256):
            r = get("stochastic", f"converge_{n}")
            if not r:
                continue
            r["rmse"] = rmse(r["png"], ref["png"])
            notes.append(f"error against 2048-frame reference after {n} frames: {r['rmse']:.2f} / 255")
            if previous is not None and r["rmse"] >= previous:
                r["problems"].append("error did not go down with more frames")
            previous = r["rmse"]

    pairs = [("features", "base", "shadows_off"), ("features", "base", "reflections_off"), ("features", "base", "refraction_off"),
             ("features", "base", "shadows_soft"), ("features", "bounces_0", "bounces_2"), ("features", "ambient_no_ao", "ambient_ao"),
             ("features", "base_no_sky", "gi_on"), ("features", "dof_off", "dof_near_focus"), ("features", "dof_near_focus", "dof_far_focus"),
             ("features", "aa_off", "aa_on"), ("scenes", "animated_t30", "animated_t90"),
             ("scenes", "sponza_cutouts_off", "sponza_cutouts_on")]
    if Image is not None:
        for suite, first, second in pairs:
            a, b = get(suite, first), get(suite, second)
            if a and b:
                d = rmse(a["png"], b["png"])
                notes.append(f"{first} vs {second}: image difference {d:.2f} / 255")
                if d < 0.05:
                    b["problems"].append(f"no visible change against {first}")
    input_checks(results, notes)
    return notes


def contact_sheet(suite, results, columns=4, thumb=(480, 270)):
    if Image is None:
        return
    shots = [r for r in results if r["suite"] == suite and "png" in r]
    if not shots:
        return
    rows = (len(shots) + columns - 1) // columns
    label = 18
    sheet = Image.new("RGB", (columns * thumb[0], rows * (thumb[1] + label)), (24, 24, 24))
    draw = ImageDraw.Draw(sheet)
    for i, r in enumerate(shots):
        x, y = (i % columns) * thumb[0], (i // columns) * (thumb[1] + label)
        image = Image.open(r["png"]).convert("RGB")
        image.thumbnail(thumb)
        sheet.paste(image, (x + (thumb[0] - image.width) // 2, y + label))
        draw.text((x + 4, y + 3), r["name"], fill=(235, 235, 235))
    sheet.save(OUT / f"{suite}_sheet.png")


def write_reports(results, notes, validation, report):
    columns = ["suite", "name", "scene", "size", "resolution", "frames", "settings", "instances", "blas_count", "triangles",
               "unique_triangles", "gpu_trace_ms", "gpu_tlas_rebuild_ms", "avg_frame_ms", "blas_build_ms", "tlas_build_ms", "accel_mb",
               "validation_errors", "result"]
    rows = []
    for r in results:
        s = r["stats"]
        rows.append({
            "suite": r["suite"], "name": r["name"], "scene": r["scene"], "size": r["size"],
            "resolution": f"{r['res'][0]}x{r['res'][1]}", "frames": r["frames"],
            "settings": " ".join(f"{k}={v}" for k, v in r["settings"].items()),
            "instances": s.get("instances", ""), "blas_count": s.get("blas_count", ""), "triangles": s.get("triangles", ""),
            "unique_triangles": s.get("unique_triangles", ""), "gpu_trace_ms": s.get("gpu_trace_ms", ""),
            "gpu_tlas_rebuild_ms": s.get("gpu_tlas_rebuild_ms", ""),
            "avg_frame_ms": s.get("avg_frame_ms", ""), "blas_build_ms": s.get("blas_build_ms", ""),
            "tlas_build_ms": s.get("tlas_build_ms", ""), "accel_mb": s.get("accel_mb", ""),
            "validation_errors": "" if r["validation_errors"] is None else r["validation_errors"],
            "result": "pass" if not r["problems"] else "FAIL: " + "; ".join(r["problems"]),
        })

    with open(OUT / f"{report}.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=columns)
        writer.writeheader()
        writer.writerows(rows)

    failed = [r for r in rows if r["result"] != "pass"]
    lines = ["# GPU ray tracing test results", "",
             f"{len(rows) - len(failed)} of {len(rows)} cases pass. Validation layers: {'on' if validation else 'off'}.", ""]
    for suite in SUITES:
        suite_rows = [r for r in rows if r["suite"] == suite]
        if not suite_rows:
            continue
        lines += [f"## {suite}", ""]
        if (OUT / f"{suite}_sheet.png").exists():
            lines += [f"![{suite}]({suite}_sheet.png)", ""]
        lines += ["| case | scene | size | resolution | frames | settings | instances | BLAS | triangles | BLAS build ms | TLAS rebuild ms | GPU trace ms | frame ms | result |",
                  "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
        for r in suite_rows:
            lines.append(f"| {r['name']} | {r['scene']} | {r['size']} | {r['resolution']} | {r['frames']} | {r['settings']} | "
                         f"{r['instances']} | {r['blas_count']} | {r['triangles']} | {r['blas_build_ms']} | {r['gpu_tlas_rebuild_ms']} | "
                         f"{r['gpu_trace_ms']} | {r['avg_frame_ms']} | {r['result']} |")
        lines.append("")
    if notes:
        lines += ["## Checks between cases", ""] + [f"- {n}" for n in notes] + [""]
    (OUT / f"{report}.md").write_text("\n".join(lines))
    return failed


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("suites", nargs="*", choices=[*SUITES, []], help="suites to run (default: all)")
    parser.add_argument("--validation", action="store_true", help="run with the Vulkan validation layers")
    parser.add_argument("--report", default="results", help="base name of the report files in tests/out")
    parser.add_argument("--timeout", type=int, default=300)
    args = parser.parse_args()

    if not EXE.exists():
        sys.exit(f"{EXE} not found: build the project first")

    results = []
    for suite in args.suites or list(SUITES):
        for c in SUITES[suite]:
            if c["scene"] == "sponza" and not SPONZA:
                print(f"[{suite}] {c['name']:<28} skipped: run tests/fetch_assets.py first", flush=True)
                continue
            r = run_case(suite, c, args.validation, args.timeout)
            results.append(r)
            trace = r["stats"].get("gpu_trace_ms", "-")
            print(f"[{suite}] {c['name']:<28} {'ok' if not r['problems'] else 'FAIL ' + '; '.join(r['problems'])}"
                  f"  trace {trace} ms  ({r['seconds']} s)", flush=True)

    notes = cross_checks(results)
    for suite in SUITES:
        contact_sheet(suite, results)
    failed = write_reports(results, notes, args.validation, args.report)
    for n in notes:
        print("  " + n)
    print(f"{len(results) - len(failed)} of {len(results)} cases pass; report in {OUT / (args.report + '.md')}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
