"""Ce qui concerne tous les scripts : leurs dependances, et le plan (un script sans fonction main)."""
import ast
import re
import shutil
import subprocess
import sys

import pytest

import build_grenoble_circulation as circulation
from conftest import GRID, TOOLS, run_main

PACKAGES = {"PIL": "pillow"}


def test_imports_are_in_requirements():
    declared = {re.split(r"[<>=!~\[ ]", line)[0].lower().replace("-", "_")
                for line in (TOOLS / "requirements.txt").read_text(encoding="utf-8").splitlines()
                if line.strip() and not line.startswith("#")}
    local = {p.stem for p in TOOLS.glob("*.py")} | {"unreal"}       # unreal : fourni par l'editeur
    missing = set()
    for script in TOOLS.glob("*.py"):
        for node in ast.walk(ast.parse(script.read_text(encoding="utf-8"))):
            names = [a.name for a in node.names] if isinstance(node, ast.Import) else \
                [node.module] if isinstance(node, ast.ImportFrom) and node.level == 0 else []
            for top in (n.split(".")[0] for n in names):
                if top not in sys.stdlib_module_names and top not in local and PACKAGES.get(top, top).lower() not in declared:
                    missing.add(f"{top} ({script.name})")
    assert not missing


def test_plan_draws_the_streets_in_place(city, tmp_path):
    Image = pytest.importorskip("PIL.Image")
    tools = tmp_path / "Tools" / "Grenoble"
    data = tmp_path / "Content" / "NossenData" / "Grenoble"
    tools.mkdir(parents=True)
    data.mkdir(parents=True)
    for name in ("build_grenoble.py", "build_grenoble_plan.py"):
        shutil.copy(TOOLS / name, tools)
    shutil.copytree(city, tools / "cache")
    with pytest.MonkeyPatch.context() as mp:
        run_main(circulation, mp, "--cache", city, "--out", data / "grenoble_circulation.json")
    subprocess.run([sys.executable, str(tools / "build_grenoble_plan.py")], check=True, timeout=120)
    plan = Image.open(data / "grenoble_plan.png").convert("RGB")
    assert plan.size == (2048, 2048)
    at = lambda east, north: plan.getpixel((round((east + 3700) * 2048 / 7400), round((3700 - north) * 2048 / 7400)))
    assert min(at(GRID[2], 100)) > 0x60                                 # l'avenue centrale, claire
    assert at(-300, 290)[2] > 0x60 and at(-300, 290)[0] < 0x30          # la riviere, bleue
    assert at(2500, 2500) == (0x0E, 0x1C, 0x2B)                         # le fond
