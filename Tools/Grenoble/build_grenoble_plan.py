"""Raster du plan de Grenoble. Lancer apres build_grenoble_circulation.py (Pillow requis).
Donnees OpenStreetMap via Overture, memes coordonnees et sources que la carte 3D.
"""
from pathlib import Path
import json
import numpy as np
import pyarrow.parquet as pq
import shapely
from PIL import Image, ImageDraw
import build_grenoble as bg

base = Path(__file__).resolve().parent
data = base.parents[1] / "Content/NossenData/Grenoble"
size = 4096
scale = size / 7400
image = Image.new("RGB", (size, size), "#0e1c2b")
draw = ImageDraw.Draw(image)

def pixels(xy):
    return ((xy[:, :2] * [1, -1] + 3700) * scale).round().astype(int).reshape(-1).tolist()

for name, color in [("buildings", "#203044"), ("water", "#105776")]:
    table = pq.read_table(base / "cache" / (name + ".parquet"), columns=["geometry"])
    for g in bg.project_geom(shapely.from_wkb(table["geometry"].to_pylist())):
        for poly in bg.polygons_of(g):
            draw.polygon(pixels(np.asarray(poly.exterior.coords)), fill=color)
            for hole in poly.interiors:
                draw.polygon(pixels(np.asarray(hole.coords)), fill="#0e1c2b")

roads = json.loads((data / "grenoble_circulation.json").read_bytes())["lanes"]
for lane in sorted(roads, key=lambda lane: lane[1]):
    rank = lane[1]
    color, width = (("#42566b", 4) if rank <= 3 else ("#667e92", 6) if rank <= 5 else ("#99b3c1", 8))
    draw.line(pixels(np.array(lane[6:]).reshape(-1, 3) / 10.), fill=color, width=width, joint="curve")
image.resize((2048, 2048), Image.Resampling.LANCZOS).save(data / "grenoble_plan.png")
