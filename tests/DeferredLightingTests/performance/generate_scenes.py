import json
import copy
import random
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "tests/performance/scenes"
OUTPUT.mkdir(parents=True, exist_ok=True)

LIGHT_COUNTS = [1, 8, 16, 32, 64, 128]

# Fixed seed makes the experiment reproducible
rng = random.Random(1230)

# Generate one reusable pool of lights
light_pool = []

for i in range(max(LIGHT_COUNTS)):
    light_pool.append({
        "translate": [
            rng.uniform(-3, 10),
            rng.uniform(2, 7),
            rng.uniform(-3, 10)
        ],
        "lights": [{
            "type": "point",
            "color": [
                rng.uniform(0.05, 0.2),
                rng.uniform(0.05, 0.2),
                rng.uniform(0.05, 0.2)
            ],
            "attenuationCoeff": [1.0, 0.1, 0.02]
        }]
    })


# Remove original lights while preserving geometry
def remove_lights(node):
    if isinstance(node, dict):
        node.pop("lights", None)

        for value in node.values():
            remove_lights(value)

    elif isinstance(node, list):
        for child in node:
            remove_lights(child)


def save_scene(scene, filename):
    path = OUTPUT / filename

    with open(path, "w") as f:
        json.dump(scene, f, indent=2)

    print("Generated:", filename)


# EXPERIMENT A: Fixed chess geometry, variable lights

chess_path = ROOT / "scenefiles/action/required/movement/chess.json"

with open(chess_path) as f:
    chess = json.load(f)

remove_lights(chess)

for count in LIGHT_COUNTS:
    scene = copy.deepcopy(chess)

    scene["groups"] = (
        copy.deepcopy(light_pool[:count])
        + scene["groups"]
    )

    save_scene(scene, f"chess_lights_{count:03d}.json")


# EXPERIMENT B: Controlled overlapping geometry

def create_overdraw_scene(layers, light_count, reverse):
    geometry = []

    for i in range(layers):
        z = -i * 0.25

        geometry.append({
            "translate": [0, 0, z],
            "scale": [12, 12, 0.1],
            "primitives": [{
                "type": "cube",
                "ambient": [0.1, 0.1, 0.1],
                "diffuse": [0.4, 0.5, 0.7],
                "specular": [0.5, 0.5, 0.5],
                "shininess": 30.0
            }]
        })

    # Back-to-front order
    if reverse:
        geometry.reverse()

    return {
        "name": "root",
        "globalData": {
            "ambientCoeff": 0.2,
            "diffuseCoeff": 0.5,
            "specularCoeff": 0.5,
            "transparentCoeff": 0
        },
        "cameraData": {
            "position": [0, 0, 10],
            "up": [0, 1, 0],
            "look": [0, 0, -1],
            "heightAngle": 45
        },
        "groups": (
            copy.deepcopy(light_pool[:light_count])
            + geometry
        )
    }


for layers in [1, 5, 10, 20]:
    for reverse in [False, True]:
        order = "back_to_front" if reverse else "front_to_back"

        scene = create_overdraw_scene(
            layers=layers,
            light_count=128,
            reverse=reverse
        )

        save_scene(
            scene,
            f"overdraw_{layers:02d}_{order}.json"
        )