#!/usr/bin/env python3
"""Records a short clip of the renderer along a scripted camera move.

    python tests/record_clip.py sponza          # one preset
    python tests/record_clip.py                 # every preset

The app runs hidden with --record: each frame is one frame of the renderer (no
accumulation while the camera moves), written as PNG with time stepped by 1/60 s.
The frames are encoded to tests/out/clips/<name>.mp4 with ffmpeg if it is on the
PATH, otherwise with Blender (set BLENDER to its executable if it is not found).
The stats file next to the clip holds the measured GPU time per frame.
"""

import argparse
import glob
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "bin"
EXE = BIN / ("vulkan_engine.exe" if os.name == "nt" else "vulkan_engine")
OUT = ROOT / "tests" / "out" / "clips"
FPS = 60

# camera: x, y, z, pitch, yaw (degrees). hold: keys held for the whole clip. turn: degrees per second.
CLIPS = {
    "sponza": dict(scene="sponza", seconds=6, camera=(-10.5, 1.7, -1.0, 3, 90), hold="w", speed=2.2, turn=2.5,
                   settings=dict(spp=4, soft=1, ambient=0.3, ao=4, ao_radius=2)),
    "sponza_upper": dict(scene="sponza", seconds=6, camera=(-9.5, 5.8, -0.6, -10, 90), hold="w", speed=1.1, turn=1.5,
                         settings=dict(spp=4, soft=1, ambient=0.3, ao=4, ao_radius=2)),
    "structure": dict(scene="structure", seconds=5, turn=10,
                      settings=dict(spp=4, soft=1, ao=4, ao_radius=2)),
    "shapes": dict(scene="shapes", seconds=5, hold="d", speed=1.5, turn=-9,
                   settings=dict(spp=4, soft=1)),
    "animated": dict(scene="animated", size=200, seconds=5, settings=dict(spp=4, soft=1)),
}


def find_blender():
    if os.environ.get("BLENDER"):
        return os.environ["BLENDER"]
    found = shutil.which("blender")
    if found:
        return found
    candidates = sorted(glob.glob(r"C:\Program Files\Blender Foundation\Blender *\blender.exe"), reverse=True)
    return candidates[0] if candidates else None


def encode(frames_dir, out_file, size):
    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg:
        cmd = [ffmpeg, "-y", "-loglevel", "error", "-framerate", str(FPS), "-start_number", "1",
               "-i", str(frames_dir / "frame_%05d.png"), "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "17", str(out_file)]
    else:
        blender = find_blender()
        if not blender:
            sys.exit("neither ffmpeg nor Blender found: the frames are in " + str(frames_dir))
        cmd = [blender, "-b", "--factory-startup", "--python", str(Path(__file__).with_name("encode_frames_blender.py")),
               "--", str(frames_dir), str(out_file), str(FPS), str(size[0]), str(size[1])]
    result = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    if not out_file.exists():
        sys.exit(f"encoding failed:\n{result.stdout[-2000:]}\n{result.stderr[-2000:]}")


def record(name, size, keep_frames):
    c = CLIPS[name]
    frames_dir = OUT / f"{name}_frames"
    shutil.rmtree(frames_dir, ignore_errors=True)
    frames_dir.mkdir(parents=True)
    stats_file = OUT / f"{name}.json"
    out_file = OUT / f"{name}.mp4"
    out_file.unlink(missing_ok=True)
    stats_file.unlink(missing_ok=True)

    cmd = [str(EXE), "--scene", c["scene"], "--size", str(c.get("size", 0)), "--renderer", "rt", "--hidden",
           "--width", str(size[0]), "--height", str(size[1]), "--frames", str(c["seconds"] * FPS)]
    if "camera" in c:
        cmd += ["--camera", ",".join(str(v) for v in c["camera"])]
    if c.get("hold"):
        cmd += ["--hold", c["hold"]]
    if c.get("speed"):
        cmd += ["--speed", str(c["speed"])]
    if c.get("turn"):
        cmd += ["--turn", str(c["turn"])]
    for key, value in c["settings"].items():
        cmd += ["--set", f"{key}={value}"]

    flags = subprocess.BELOW_NORMAL_PRIORITY_CLASS if os.name == "nt" else 0
    # Timing pass: the same camera path at full speed. Writing a PNG per frame leaves the GPU
    # idle between frames, so times measured while recording are not representative.
    subprocess.run(cmd + ["--fixed-step", "--stats", str(stats_file)], cwd=BIN, capture_output=True, creationflags=flags)
    run = subprocess.run(cmd + ["--record", str(frames_dir)], cwd=BIN, capture_output=True, text=True, errors="replace",
                         creationflags=flags)
    frames = sorted(frames_dir.glob("frame_*.png"))
    if run.returncode != 0 or not frames:
        sys.exit(f"{name}: the app failed (exit code {run.returncode}, {len(frames)} frames)\n{run.stdout[-1500:]}")

    encode(frames_dir, out_file, size)
    stats = json.loads(stats_file.read_text()) if stats_file.exists() else {}
    print(f"{name}: {len(frames)} frames at {size[0]}x{size[1]}, GPU trace {stats.get('gpu_trace_ms', '-')} ms per frame "
          f"(worst {stats.get('gpu_trace_ms_max', '-')}), whole frame {stats.get('avg_frame_ms', '-')} ms "
          f"-> {out_file} ({out_file.stat().st_size / 1e6:.1f} MB)")
    if not keep_frames:
        shutil.rmtree(frames_dir, ignore_errors=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("clips", nargs="*", choices=[*CLIPS, []], help="clips to record (default: all)")
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--keep-frames", action="store_true", help="keep the PNG frames next to the clip")
    args = parser.parse_args()
    if not EXE.exists():
        sys.exit(f"{EXE} not found: build the project first")
    for name in args.clips or list(CLIPS):
        record(name, (args.width, args.height), args.keep_frames)


if __name__ == "__main__":
    main()
