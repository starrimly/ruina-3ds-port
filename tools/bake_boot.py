"""Bind startup records, common events, and read-only visual metadata to verified page IDs."""

import json
import struct
from hashlib import sha256
from xml.etree import ElementTree as ET
from bake_events import BASE, ROOT, unpack, pack, encode
from audit_choice_labels import groups


def _pack_str(s: str) -> bytes:
    b = (s or "").encode("utf8")
    return struct.pack("<H", len(b)) + b


def build():
    identity = (BASE / "inputs.json").read_bytes()
    manifest = json.loads(identity)
    pages = (BASE / "pages.bin").read_bytes()
    records = unpack(pages, b"RUEVENT", identity)
    ids = json.loads((BASE / "pages.json").read_bytes())

    def load(name):
        raw = (ROOT / name).read_bytes()
        if sha256(raw).hexdigest() != manifest["work/xml/ja/" + name]["sha256"]:
            raise ValueError(name)
        root = ET.fromstring(raw)
        for key, cmds in groups(root, name.split(".")[0]):
            seq = [
                (
                    int(c.findtext("code")),
                    int(c.findtext("indent")),
                    c.findtext("string", ""),
                    tuple(map(int, c.findtext("parameters", "").split())),
                )
                for c in cmds
            ]
            if records[ids[key]] != encode(seq):
                raise ValueError(key)
        return root

    emt_root = load("RPG_RT.emt")
    start = emt_root.find(".//Start")
    m, x, y = [int(start.findtext("party_" + k)) for k in ("map_id", "x", "y")]
    first = load(f"Map{m:04}.emu").find("Map")
    if not (
        0 <= x < int(first.findtext("width")) and 0 <= y < int(first.findtext("height"))
    ):
        raise ValueError("spawn")
    launches = []
    for event in first.iter("Event"):
        for page in reversed(list(event.iter("EventPage"))):
            cond = page.find(".//EventPageCondition")
            flags = {
                f.tag for f in cond.find(".//EventPageCondition_Flags") if f.text == "T"
            }
            if flags - {"variable", "switch_a", "switch_b", "item", "actor"}:
                raise ValueError("unsupported initial trigger")
            if flags - {"variable"} or (
                "variable" in flags and int(cond.findtext("variable_value")) > 0
            ):
                continue
            if page.findtext("trigger") == "3":
                key = f"Map{m:04}.Event[{event.get('id')}].EventPage[{page.get('id')}]"
                launches.append(ids[key])
            break
    if len(launches) != 1:
        raise ValueError(launches)
    db = load("RPG_RT.edb")
    out = {1: struct.pack("<5I", m, x, y, launches[0], __import__("zlib").crc32(pages))}
    for c in db.iter("CommonEvent"):
        key = "RPG_RT.CommonEvent[" + c.get("id") + "]"
        out[10000 + int(c.get("id"))] = struct.pack("<I", ids.get(key, 0))
        out[15000 + int(c.get("id"))] = struct.pack(
            "<4i",
            int(c.findtext("trigger")),
            int(c.findtext("switch_flag") == "T"),
            int(c.findtext("switch_id")),
            ids.get(key, 0),
        )
    for a in db.iter("Actor"):
        aid = int(a.get("id"))
        out[20000 + aid] = a.findtext("name", "").encode()
        level = int(a.findtext("initial_level"))
        stats = [int(node.text.split()[level - 1]) for node in a.find(".//Parameters")]
        equipment = [int(node.text) for node in a.find(".//Equipment")]
        skills = [
            int(n.findtext("skill_id"))
            for n in a.iter("Learning")
            if int(n.findtext("level")) <= level
        ]
        values = [level, 0, stats[0], stats[1], *stats, *equipment, *skills]
        out[40000 + aid] = struct.pack(f"<{len(values)}i", *values)
        curves = [list(map(int, node.text.split())) for node in a.find(".//Parameters")]
        top = int(a.findtext("final_level"))
        learn = [
            (int(n.findtext("level")), int(n.findtext("skill_id")))
            for n in a.iter("Learning")
        ]
        table = [
            int(a.findtext("exp_base")),
            int(a.findtext("exp_inflation")),
            int(a.findtext("exp_correction")),
            top,
            len(learn),
        ]
        for curve in curves:
            table.extend(curve[:top])
        for pair in learn:
            table.extend(pair)
        out[75000 + aid] = struct.pack(f"<{len(table)}i", *table)

        # 210000 + actorId: actor visual metadata
        out[210000 + aid] = (
            struct.pack(
                "<II",
                int(a.findtext("character_index") or 0),
                int(a.findtext("face_index") or 0),
            )
            + _pack_str(a.findtext("character_name") or "")
            + _pack_str(a.findtext("face_name") or "")
        )

    for item in db.iter("Item"):
        out[50000 + int(item.get("id"))] = struct.pack(
            "<6i",
            *(
                int(item.findtext(k))
                for k in (
                    "type",
                    "atk_points1",
                    "def_points1",
                    "spi_points1",
                    "agi_points1",
                    "price",
                )
            ),
        )

    # MapInfo table from RPG_RT.emt for map bgm & battle backdrop inheritance
    map_info_by_id = {}
    for mi in emt_root.findall(".//MapInfo"):
        mid = int(mi.get("id"))
        m_type = int(mi.findtext("music_type") or 0)
        b_type = int(mi.findtext("background_type") or 0)
        music_name = mi.findtext("./music/Music/name") or ""
        bg_name = mi.findtext("background_name") or ""
        map_info_by_id[mid] = {
            "parent": int(mi.findtext("parent_map") or 0),
            "music_type": m_type,
            "music_name": "" if music_name == "(OFF)" else music_name,
            "bg_type": b_type,
            "bg_name": bg_name,
        }

    def resolve_map_music(mid: int) -> str:
        cur = mid
        seen = set()
        while cur in map_info_by_id and cur not in seen:
            seen.add(cur)
            info = map_info_by_id[cur]
            if info["music_type"] == 2:
                return info["music_name"]
            if info["music_type"] == 1:
                return ""
            cur = info["parent"]
        return ""

    def resolve_map_backdrop(mid: int) -> str:
        cur = mid
        seen = set()
        while cur in map_info_by_id and cur not in seen:
            seen.add(cur)
            info = map_info_by_id[cur]
            if info["bg_type"] == 2:
                return info["bg_name"]
            if info["bg_type"] == 1:
                return ""
            cur = info["parent"]
        return ""

    for l in ROOT.glob("Map*.emu"):
        map_id = int(l.stem[3:])
        mp = load(l.name).find("Map")
        out[30000 + map_id] = struct.pack(
            "<II", int(mp.findtext("width")), int(mp.findtext("height"))
        )
        layers = [
            int(k)
            for layer in ("lower_layer", "upper_layer")
            for k in mp.findtext(layer).split()
        ]
        chipset_id = int(mp.findtext("chipset_id"))
        chipset = db.find(".//Chipset[@id='%04d']" % chipset_id)
        out[35000 + map_id] = struct.pack(
            "<162H", *map(int, chipset.findtext("terrain_data").split())
        )
        flags = bytes(
            int(k)
            for layer in ("passable_data_lower", "passable_data_upper")
            for k in chipset.findtext(layer).split()
        )
        if len(flags) != 306:
            raise ValueError(len(flags))
        grid = bytearray(flags + struct.pack(f"<{len(layers)}H", *layers))
        page_visuals = bytearray()
        page_visual_count = 0
        for event in mp.iter("Event"):
            ev_id = int(event.get("id"))
            for page in reversed(list(event.iter("EventPage"))):
                cond = page.find(".//EventPageCondition")
                active = {
                    n.tag
                    for n in cond.find(".//EventPageCondition_Flags")
                    if n.text == "T"
                }
                if active - {
                    "switch_a",
                    "switch_b",
                    "variable",
                    "actor",
                    "item",
                    "timer",
                }:
                    raise ValueError(active)
                key = f"{l.stem}.Event[{event.get('id')}].EventPage[{page.get('id')}]"
                pg_pid = ids.get(key, 0)
                values = [
                    ev_id,
                    int(event.findtext("x")),
                    int(event.findtext("y")),
                    int(page.findtext("trigger")),
                    int(page.findtext("layer")),
                    pg_pid,
                ]
                values.extend(
                    int(cond.findtext(k + "_id")) if k in active else 0
                    for k in ("switch_a", "switch_b", "variable", "actor", "item")
                )
                values.extend(
                    [
                        int(cond.findtext("variable_value")),
                        int(cond.findtext("timer_sec")) if "timer" in active else -1,
                    ]
                )
                grid.extend(struct.pack("<13i", *values))

                # Collect visual sprite info for every EventPage
                cname = page.findtext("character_name") or ""
                cidx = int(page.findtext("character_index") or 0)
                cdir = int(page.findtext("character_direction") or 2)
                cpat = int(page.findtext("character_pattern") or 1)
                trans = 1 if page.findtext("translucent") == "T" else 0
                animation = int(page.findtext("animation_type") or 0)
                # Keep one visual per grid row, including blanks. Multiple pages
                # of the same event can share script ID 0 but show different tiles.
                page_visuals.extend(
                    struct.pack("<IIBBBBi", ev_id, pg_pid, cdir, cpat, trans, animation, cidx)
                    + _pack_str(cname)
                )
                page_visual_count += 1

        out[60000 + map_id] = bytes(grid)
        call_rows = bytearray()
        for event in mp.iter("Event"):
            ev_id = int(event.get("id"))
            for page in event.iter("EventPage"):
                pg_id = int(page.get("id"))
                key = f"{l.stem}.Event[{event.get('id')}].EventPage[{page.get('id')}]"
                call_rows.extend(struct.pack("<3I", ev_id, pg_id, ids.get(key, 0)))
        out[65000 + map_id] = bytes(call_rows)

        # 200000 + mapId: map visual header + event page sprites
        chipset_name = chipset.findtext("chipset_name") or ""
        p_flag = 1 if mp.findtext("parallax_flag") == "T" else 0
        p_name = (mp.findtext("parallax_name") or "") if p_flag else ""
        loop_x = 1 if mp.findtext("parallax_loop_x") == "T" else 0
        loop_y = 1 if mp.findtext("parallax_loop_y") == "T" else 0
        auto_x = 1 if mp.findtext("parallax_auto_loop_x") == "T" else 0
        sx = int(mp.findtext("parallax_sx") or 0)
        auto_y = 1 if mp.findtext("parallax_auto_loop_y") == "T" else 0
        sy = int(mp.findtext("parallax_sy") or 0)
        map_bgm = resolve_map_music(map_id)
        map_bg = resolve_map_backdrop(map_id)

        mvis = bytearray(
            struct.pack(
                "<IBBBBBbbxI",
                chipset_id,
                p_flag,
                loop_x,
                loop_y,
                auto_x,
                auto_y,
                sx,
                sy,
                page_visual_count,
            )
        )
        mvis.extend(_pack_str(chipset_name))
        mvis.extend(_pack_str(p_name))
        mvis.extend(_pack_str(map_bgm))
        mvis.extend(_pack_str(map_bg))
        mvis.extend(page_visuals)
        out[200000 + map_id] = bytes(mvis)

    # 220000 + enemyId: enemy visual metadata
    for enemy in db.iter("Enemy"):
        eid = int(enemy.get("id"))
        out[220000 + eid] = (
            struct.pack("<i", int(enemy.findtext("battler_hue") or 0))
            + _pack_str(enemy.findtext("battler_name") or "")
            + _pack_str(enemy.findtext("name") or "")
        )

    # 230000: System visual & audio metadata
    sys_node = db.find(".//System")
    title_music = sys_node.findtext("./title_music/Music/name") or ""
    battle_music = sys_node.findtext("./battle_music/Music/name") or ""
    out[230000] = (
        _pack_str(sys_node.findtext("title_name") or "")
        + _pack_str(sys_node.findtext("gameover_name") or "")
        + _pack_str(sys_node.findtext("system_name") or "")
        + _pack_str(sys_node.findtext("battletest_background") or "")
        + _pack_str("" if title_music == "(OFF)" else title_music)
        + _pack_str("" if battle_music == "(OFF)" else battle_music)
    )

    # 240000 + mapId: MapInfo display name (from RPG_RT.emt)
    for mi in emt_root.findall(".//MapInfo"):
        mid = int(mi.get("id"))
        out[240000 + mid] = _pack_str(mi.findtext("name") or "")

    # 250000 + itemId: Item name + description
    for item in db.iter("Item"):
        iid = int(item.get("id"))
        out[250000 + iid] = (
            _pack_str(item.findtext("name") or "")
            + _pack_str(item.findtext("description") or "")
        )

    # 260000 + skillId: Skill name + description
    for skill in db.iter("Skill"):
        sid = int(skill.get("id"))
        out[260000 + sid] = (
            _pack_str(skill.findtext("name") or "")
            + _pack_str(skill.findtext("description") or "")
        )

    # 270000 + stateId: State name
    for state in db.iter("State"):
        stid = int(state.get("id"))
        out[270000 + stid] = _pack_str(state.findtext("name") or "")

    # 280000 + actorId: Actor title/class label
    for actor in db.iter("Actor"):
        aid = int(actor.get("id"))
        out[280000 + aid] = _pack_str(actor.findtext("title") or "")

    from bake_battle import add_battles
    add_battles(db, out, ids)
    data = pack(b"RUBOOT", identity, out)
    (BASE / "boot.bin").write_bytes(data)
    (BASE / "identity.bin").write_bytes(sha256(identity).digest())
    print(m, x, y, launches, sha256(data).hexdigest())


if __name__ == "__main__":
    build()
