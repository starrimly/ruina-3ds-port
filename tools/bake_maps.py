from bake_database import bake, BASE, ROOT


if __name__ == "__main__":
    sources = {int(p.stem[3:]): p for p in ROOT.glob("Map*.emu")}
    if len(sources) != 71 or 0xFFFFFFFF in sources:
        raise ValueError("unexpected map IDs")
    sources[0xFFFFFFFF] = ROOT / "RPG_RT.emt"
    bake(BASE / "inspect/ruina.maps", b"RUINMAP", sources)
