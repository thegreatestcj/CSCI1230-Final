#!/usr/bin/env python3
"""Downloads test scenes that are not kept in the repository.

    python tests/fetch_assets.py

Sponza (Crytek, CRYENGINE Limited License Agreement) comes from the Khronos
glTF-Sample-Assets repository and goes to assets/sponza (about 51 MB).
"""

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REPO = "https://github.com/KhronosGroup/glTF-Sample-Assets.git"


def fetch_sponza():
    target = ROOT / "assets" / "sponza"
    if (target / "Sponza.gltf").exists():
        print(f"{target} already there")
        return
    with tempfile.TemporaryDirectory() as tmp:
        clone = Path(tmp) / "gsa"
        subprocess.run(["git", "clone", "--quiet", "--depth", "1", "--filter=blob:none", "--sparse", REPO, str(clone)], check=True)
        subprocess.run(["git", "-C", str(clone), "sparse-checkout", "set", "Models/Sponza"], check=True)
        target.mkdir(parents=True, exist_ok=True)
        for f in (clone / "Models" / "Sponza" / "glTF").iterdir():
            shutil.copy2(f, target / f.name)
        shutil.copy2(clone / "Models" / "Sponza" / "LICENSE.md", target / "LICENSE.md")
    print(f"Sponza -> {target}")


if __name__ == "__main__":
    try:
        fetch_sponza()
    except (subprocess.CalledProcessError, FileNotFoundError) as error:
        sys.exit(f"download failed: {error}")
