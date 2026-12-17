"""Flatten the player SVG at build time. Paths use absolute M, L, Q and Z."""
from pathlib import Path
import re
import xml.etree.ElementTree as ET

root = ET.parse("player.svg").getroot()
out = ["#pragma once", "namespace playerSvg {"]
for path in root:
    name = path.get("id")
    tokens = iter(re.findall(r"[A-Za-z]|-?\d+(?:\.\d+)?", path.get("d")))
    paths = []
    for cmd in tokens:
        if cmd == "Z":
            continue
        x, y = float(next(tokens)), float(next(tokens))
        if cmd == "M":
            paths.append([(x,y)])
        elif cmd == "L":
            paths[-1].append((x,y))
        elif cmd == "Q":
            a,b = paths[-1][-1]
            c,d = float(next(tokens)),float(next(tokens))
            for i in range(1,7):
                t = i/6
                u = 1-t
                paths[-1].append((u*u*a+2*u*t*x+t*t*c,u*u*b+2*u*t*y+t*t*d))
        else:
            raise ValueError(cmd)
    if name != "wave":
        out.append(f"inline void {name}(OvPen& pen,float cx,float cy,float size,float flip=1) {{")
    for i,points in enumerate(paths):
        coords = ",".join(f"{v-12:.4f}f" for p in points for v in p)
        if name == "wave":
            out.append("inline constexpr float wave[]={"+coords+"};")
            continue
        n = len(points)
        width = path.get("stroke-width",root.get("stroke-width"))
        out.append("    { constexpr float src[]={"+coords+"};")
        out.append(f"      float pts[{n*2}]; for(int k=0;k<{n*2};k+=2) {{ pts[k]=cx+flip*src[k]*size/24; pts[k+1]=cy+src[k+1]*size/24; }}")
        if path.get("fill"):
            out.append(f"      pen.fill(pts,{n}); }}")
        else:
            out.append(f"      pen.poly(pts,{n},size*{width}/24,false); }}")
    if name != "wave":
        out.append("}")
out.append("}")
target = Path("build/player_svg.hpp")
data = "\n".join(out)+"\n"
if not target.exists() or target.read_text()!=data:
    target.write_text(data)
