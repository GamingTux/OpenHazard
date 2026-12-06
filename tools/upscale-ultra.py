#!/usr/bin/env python3
"""
OpenHazard Maximum-Quality Transformer Texture Upscaler
=======================================================
Uses state-of-the-art Transformer Super-Resolution via PyTorch + Spandrel
to remaster legally owned Star Trek: Voyager - Elite Force retail textures
(pak0.pk3 .. pak3.pk3) with maximum fidelity and zero hallucinated text:

  - World / Sci-Fi Architecture / Borg / LCARS / UI:
      4xNomos8kHAT-L_otf (Hybrid Attention Transformer Large)
  - Characters / Faces / Uniforms / Weapons / Models:
      4xNomos8kDAT       (Dual Aggregation Transformer)

Quality features:
  - Seamless cyclic wrap-padding for tiling world textures (zero tile seams)
  - Alpha color-bleeding before RGB upscaling (zero dark halos around grates)
  - Clean high-precision separate alpha upscaling (preserves Borg floor grates)
  - Overlap-tiled inference with smooth cosine feathering (zero tile seams, low RAM)
  - Optional Test-Time Augmentation (--tta 1 | 4 | 8 dihedral averaging)
  - Scale modes: --scale 2 (supersampled 2x), --scale 4 (native 4x), or
    --hero-4x (native 4x for weapons/faces/LCARS + supersampled 2x for world)
  - Content-addressed resumable cache (~/.cache/openhazard-ultra/) + periodic
    atomic .pk3 checkpoints + Pi 5 thermal guard (--max-temp)
  - Optional automatic chaining into ASTC KTX1 packing & _nh normal-map rebuild

No retail game assets are distributed with this tool; it reads exclusively from
your own local baseEF/*.pk3 installation.
"""

import argparse
import gc
import glob
import hashlib
import io
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import urllib.request
import zipfile
from collections import defaultdict
from pathlib import Path

import numpy as np
from PIL import Image

try:
    import torch
    import spandrel
except ImportError as exc:
    sys.exit(
        f"Missing ML dependency ({exc}). Run once first:\n"
        f"  bash tools/setup-ultra-upscaler.sh\n"
        f"Then launch with:\n"
        f"  ~/.venv-openhazard-upscale/bin/python tools/upscale-ultra.py --help"
    )

# ---------------------------------------------------------------------------
# Model Registry (verified Hugging Face .safetensors + GitHub .pth fallbacks)
# ---------------------------------------------------------------------------
MODEL_SPECS = {
    "hat": {
        "name": "4xNomos8kHAT-L_otf",
        "filename": "4xNomos8kHAT-L_otf.safetensors",
        "urls": [
            "https://huggingface.co/Phips/4xNomos8kHAT-L_otf/resolve/main/4xNomos8kHAT-L_otf.safetensors",
            "https://github.com/Phhofm/models/releases/download/4xNomos8kHAT-L_otf/4xNomos8kHAT-L_otf.pth",
        ],
    },
    "dat": {
        "name": "4xNomos8kDAT",
        "filename": "4xNomos8kDAT.safetensors",
        "urls": [
            "https://huggingface.co/Phips/4xNomos8kDAT/resolve/main/4xNomos8kDAT.safetensors",
            "https://github.com/Phhofm/models/releases/download/4xNomos8kDAT/4xNomos8kDAT.pth",
        ],
    },
}

DEFAULT_DATA_DIR = Path.home() / ".local/share/openhazard/baseEF"
DEFAULT_CACHE_DIR = Path.home() / ".cache/openhazard-ultra"
DEFAULT_MODELS_DIR = DEFAULT_CACHE_DIR / "models"

# Non-game / editor / skybox-procedural textures to leave untouched
SKIP_PREFIXES = (
    "textures/common/",
    "textures/editor/",
    "textures/system/",
    "textures/skies/",
)

# Organic / character / weapon / prop models -> DAT (natural skin, cloth, metal)
DAT_PREFIXES = (
    "models/players/",
    "models/players2/",
    "models/boltons/",
    "models/weapons2/",
    "models/powerups/",
    "models/flags/",
    "models/mapobjects/",
    "levelshots/",
)

# Hero assets eligible for native 4x in --hero-4x mode (seen very close up)
HERO_4X_PREFIXES = (
    "models/players/",
    "models/players2/",
    "models/weapons2/",
    "menu/",
    "gfx/2d/",
    "gfx/interface/",
    "icons/",
)
HERO_4X_TOKENS = (
    "lcars", "console", "monitor", "screen", "display",
    "sign", "poster", "portrait", "plaque", "logo", "emblem", "panel",
    "tactical", "controlpn",
)

# Non-tiling assets (do NOT wrap-pad cyclically!)
NON_TILING_PREFIXES = (
    "models/", "menu/", "gfx/", "levelshots/", "icons/", "env/", "sprites/",
)
NON_TILING_TOKENS = (
    "/hud/", "/menu/", "/decals/", "/effects/", "/sprites/", "/sky",
    "sign", "poster", "door", "window", "screen", "panel", "console",
    "lcars", "monitor", "display", "face", "head", "skin", "hand",
    "eye", "hair", "suit", "phaser", "rifle", "weapon", "borg_head",
    "alcove", "logo", "emblem", "banner",
)


# ---------------------------------------------------------------------------
# VFS & Elite Force Map/Asset Discovery
# ---------------------------------------------------------------------------
def build_vfs(base_dir: Path):
    pak_paths = sorted(
        p for p in glob.glob(str(base_dir / "*.pk3"))
        if not os.path.basename(p).lower().startswith("zzz_")
    )
    if not pak_paths:
        sys.exit(f"No retail .pk3 files found in {base_dir}")
    handles = {p: zipfile.ZipFile(p, "r") for p in pak_paths}
    vfs = {}
    for p in pak_paths:
        for n in handles[p].namelist():
            if not n.endswith("/"):
                vfs[n.lower()] = (p, n)
    return handles, vfs


def resolve_tex(path: str, vfs: dict):
    p = path.strip().lower().replace("\\", "/")
    if not p or p.startswith("$") or p.startswith("*"):
        return None
    base, ext = os.path.splitext(p)
    cands = [p] if ext else []
    for e in (".tga", ".jpg", ".jpeg", ".png"):
        cands.append(base + e)
    for c in cands:
        if c in vfs:
            return c
    return None


def collect_map_textures(map_name: str, handles: dict, vfs: dict) -> set:
    shaders = {}
    for nl, (p, rn) in vfs.items():
        if nl.startswith("scripts/") and nl.endswith(".shader"):
            txt = handles[p].read(rn).decode("latin1", errors="ignore")
            txt = re.sub(r"//.*", "", txt)
            cur = None
            depth = 0
            for line in txt.splitlines():
                s = line.strip()
                if not s:
                    continue
                if depth == 0 and s != "{" and not s.startswith("}"):
                    cur = s.lower().split()[0]
                    shaders.setdefault(cur, set())
                depth += s.count("{") - s.count("}")
                if cur and depth >= 1:
                    m = re.match(r"^(?:map|clampmap|animmap|qer_editorimage)\s+(.*)", s, re.I)
                    if m:
                        toks = m.group(1).split()
                        if s.lower().startswith("animmap"):
                            toks = toks[1:]
                        for t in toks:
                            r = resolve_tex(t, vfs)
                            if r:
                                shaders[cur].add(r)
                    m2 = re.match(r"^skyparms\s+(\S+)", s, re.I)
                    if m2 and m2.group(1) != "-":
                        for suf in ("_ft", "_bk", "_lf", "_rt", "_up", "_dn"):
                            r = resolve_tex(m2.group(1) + suf, vfs)
                            if r:
                                shaders[cur].add(r)

    bsp_key = f"maps/{map_name.lower()}.bsp"
    if bsp_key not in vfs:
        sys.exit(f"Map not found in VFS: {bsp_key}")
    p, rn = vfs[bsp_key]
    bsp = handles[p].read(rn)
    ent_ofs, ent_len = struct.unpack_from("<ii", bsp, 8 + 0 * 8)
    sh_ofs, sh_len = struct.unpack_from("<ii", bsp, 8 + 1 * 8)

    found = set()
    for i in range(sh_len // 72):
        name = bsp[sh_ofs + i * 72 : sh_ofs + i * 72 + 64].split(b"\x00", 1)[0].decode("latin1").lower()
        if name in shaders:
            found |= shaders[name]
        r = resolve_tex(name, vfs)
        if r:
            found.add(r)

    ents = bsp[ent_ofs : ent_ofs + ent_len].decode("latin1", errors="ignore")
    md3s = set(re.findall(r'"model2?"\s+"([^"]+\.md3)"', ents, re.I))
    npcs = set(m.lower() for m in re.findall(r'"classname"\s+"npc_([^"]+)"', ents, re.I))
    npc_types = set(m.lower() for m in re.findall(r'"npc_type"\s+"([^"]+)"', ents, re.I))

    model_prefixes = [
        "models/players/munro", "models/players/foster", "models/players/telsia",
        "models/players/biessman", "models/players/chelot", "models/players/chang",
        "models/players/jurot", "models/players/borg", "models/players/hazard",
        "models/players/kenn", "models/players/odell", "models/players/starfleet",
        "models/weapons2/phaser", "models/weapons2/prifle", "models/weapons2/imod",
        "models/weapons2/tricorder", "models/weapons2/borg",
    ]
    for npc in (npcs | npc_types):
        model_prefixes.append(f"models/players/{npc}")
    for m in md3s:
        d = os.path.dirname(m.lower().replace("\\", "/"))
        if d:
            model_prefixes.append(d + "/")

    for nl, (pp, rr) in vfs.items():
        if any(nl.startswith(pref) for pref in model_prefixes):
            if nl.endswith((".tga", ".jpg", ".jpeg", ".png")):
                found.add(nl)
            elif nl.endswith(".skin"):
                stxt = handles[pp].read(rr).decode("latin1", errors="ignore")
                for line in stxt.splitlines():
                    if "," in line:
                        t = line.split(",", 1)[1].strip()
                        if t.lower() in shaders:
                            found |= shaders[t.lower()]
                        r = resolve_tex(t, vfs)
                        if r:
                            found.add(r)

    for extra in (f"levelshots/{map_name.lower()}.jpg", f"levelshots/{map_name.lower()}.tga"):
        if extra in vfs:
            found.add(extra)

    return {t for t in found if not t.startswith(SKIP_PREFIXES)}


def choose_model_key(rel_lower: str, single_model: str) -> str:
    if single_model in ("hat", "dat"):
        return single_model
    if rel_lower.startswith(DAT_PREFIXES):
        return "dat"
    return "hat"


def choose_target_scale(rel_lower: str, w: int, h: int, base_scale: int, hero_4x: bool) -> int:
    if not hero_4x:
        scale = base_scale
    else:
        is_hero = rel_lower.startswith(HERO_4X_PREFIXES) or any(tok in rel_lower for tok in HERO_4X_TOKENS)
        scale = 4 if is_hero else base_scale
    # Cap output dimension at 2048px so VRAM & ASTC mipmap budgets stay sane on Pi 5
    while scale > 1 and max(w, h) * scale > 2048:
        scale //= 2
    return max(1, scale)


def is_tiling_world_tex(rel_lower: str, w: int, h: int, has_alpha: bool) -> bool:
    if has_alpha or w < 64 or h < 64:
        return False
    if rel_lower.startswith(NON_TILING_PREFIXES):
        return False
    if any(k in rel_lower for k in NON_TILING_TOKENS):
        return False
    return True


def cache_key(rel_lower: str, model_key: str, tta: int) -> str:
    tag = f"{MODEL_SPECS[model_key]['name']}|tta{tta}|{rel_lower}"
    return hashlib.sha1(tag.encode("utf-8")).hexdigest()[:16]


def read_cpu_temp() -> float:
    try:
        return int(Path("/sys/class/thermal/thermal_zone0/temp").read_text().strip()) / 1000.0
    except Exception:
        return -1.0


# ---------------------------------------------------------------------------
# Model Download & Loader (Spandrel)
# ---------------------------------------------------------------------------
def ensure_model_file(model_key: str, models_dir: Path) -> Path:
    spec = MODEL_SPECS[model_key]
    models_dir.mkdir(parents=True, exist_ok=True)
    # Reuse either .safetensors or .pth if already downloaded
    for url in spec["urls"]:
        fname = os.path.basename(url)
        existing = models_dir / fname
        if existing.exists() and existing.stat().st_size > 10_000_000:
            return existing

    last_err = None
    for url in spec["urls"]:
        fname = os.path.basename(url)
        dst = models_dir / fname
        tmp = models_dir / (fname + ".part")
        print(f"[DOWNLOAD] {spec['name']} <- {url}", flush=True)
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "OpenHazard-UltraUpscaler/1.0"})
            with urllib.request.urlopen(req, timeout=60) as resp, open(tmp, "wb") as fout:
                total = int(resp.headers.get("Content-Length", "0") or "0")
                done = 0
                t0 = time.time()
                while True:
                    chunk = resp.read(1024 * 1024)
                    if not chunk:
                        break
                    fout.write(chunk)
                    done += len(chunk)
                    if total > 0:
                        pct = done * 100.0 / total
                        mb = done / 1048576.0
                        tot_mb = total / 1048576.0
                        rate = mb / max(0.1, time.time() - t0)
                        print(f"\r  {mb:6.1f} / {tot_mb:6.1f} MiB ({pct:5.1f}%) @ {rate:4.1f} MiB/s", end="", flush=True)
                print("", flush=True)
            if tmp.stat().st_size < 10_000_000:
                raise RuntimeError(f"Downloaded file suspiciously small ({tmp.stat().st_size} bytes)")
            os.replace(tmp, dst)
            return dst
        except Exception as exc:
            last_err = exc
            tmp.unlink(missing_ok=True)
            print(f"[WARN] Download failed from {url}: {exc}", flush=True)

    sys.exit(f"Failed to download {spec['name']}: {last_err}")


def load_spandrel_model(model_path: Path, device: torch.device, dtype: torch.dtype):
    print(f"[MODEL] Loading {model_path.name} on {device} ({dtype})...", flush=True)
    desc = spandrel.ModelLoader(device=device).load_from_file(str(model_path))
    if not isinstance(desc, spandrel.ImageModelDescriptor):
        sys.exit(f"Model {model_path} is not an ImageModelDescriptor")
    desc.model.eval()
    if dtype == torch.float16 and device.type in ("cuda", "mps"):
        desc.model.half()
    elif dtype == torch.bfloat16 and device.type == "cpu":
        desc.model.to(dtype=torch.bfloat16)
    return desc


# ---------------------------------------------------------------------------
# High-Quality Preprocessing (Alpha Color-Bleed + Cyclic Wrap) & Tiled TTA
# ---------------------------------------------------------------------------
def alpha_bleed_rgb(rgba: np.ndarray, iterations: int = 8) -> np.ndarray:
    """Propagates opaque neighbor RGB into fully transparent pixels so AI upscaling
    never introduces black/white halos around grates, glass, or decals."""
    rgb = rgba[..., :3].astype(np.float32)
    mask = (rgba[..., 3] > 8).astype(np.float32)
    if mask.all() or not mask.any():
        return rgb.astype(np.uint8)

    for _ in range(iterations):
        inv = 1.0 - mask
        if not inv.any():
            break
        # 4-neighbor + diagonal weighted average of valid pixels
        acc_rgb = np.zeros_like(rgb)
        acc_w = np.zeros_like(mask)
        for dy, dx, w in (
            (-1, 0, 1.0), (1, 0, 1.0), (0, -1, 1.0), (0, 1, 1.0),
            (-1, -1, 0.7), (-1, 1, 0.7), (1, -1, 0.7), (1, 1, 0.7),
        ):
            src_y = slice(max(0, -dy), rgb.shape[0] - max(0, dy))
            dst_y = slice(max(0, dy), rgb.shape[0] - max(0, -dy))
            src_x = slice(max(0, -dx), rgb.shape[1] - max(0, dx))
            dst_x = slice(max(0, dx), rgb.shape[1] - max(0, -dx))
            mw = mask[src_y, src_x] * w
            acc_rgb[dst_y, dst_x] += rgb[src_y, src_x] * mw[..., None]
            acc_w[dst_y, dst_x] += mw
        fill = (inv > 0.5) & (acc_w > 1e-6)
        if not fill.any():
            break
        rgb[fill] = acc_rgb[fill] / acc_w[fill, None]
        mask[fill] = 1.0

    return np.clip(rgb, 0, 255).astype(np.uint8)


def _pad_to_multiple(t: torch.Tensor, mult: int):
    _, _, h, w = t.shape
    pad_h = (mult - h % mult) % mult
    pad_w = (mult - w % mult) % mult
    if pad_h or pad_w:
        mode = "reflect" if (h > pad_h and w > pad_w) else "replicate"
        t = torch.nn.functional.pad(t, (0, pad_w, 0, pad_h), mode=mode)
    return t, h, w


def _run_model_tensor(desc, x: torch.Tensor, tile: int, tile_pad: int, dtype: torch.dtype) -> torch.Tensor:
    scale = desc.scale
    _, _, h, w = x.shape
    # HAT/DAT window sizes are typically 16 (divisible by 16); pad small inputs cleanly
    mult = max(16, getattr(desc.size_requirements, "multiple_of", 16) or 16)

    if max(h, w) <= tile:
        xp, oh, ow = _pad_to_multiple(x, mult)
        with torch.inference_mode():
            out = desc.model(xp.to(dtype=dtype)).float()
        return out[:, :, : oh * scale, : ow * scale]

    # Overlap-tiled inference with smooth linear/cosine blending across overlap margins
    out = torch.zeros((1, 3, h * scale, w * scale), dtype=torch.float32, device=x.device)
    weight = torch.zeros((1, 1, h * scale, w * scale), dtype=torch.float32, device=x.device)

    step = max(32, tile - tile_pad * 2)
    ys = list(range(0, max(1, h - tile + 1), step))
    if ys[-1] + tile < h:
        ys.append(max(0, h - tile))
    xs = list(range(0, max(1, w - tile + 1), step))
    if xs[-1] + tile < w:
        xs.append(max(0, w - tile))

    for y0 in ys:
        y1 = min(h, y0 + tile)
        for x0 in xs:
            x1 = min(w, x0 + tile)
            patch = x[:, :, y0:y1, x0:x1]
            pp, ph, pw = _pad_to_multiple(patch, mult)
            with torch.inference_mode():
                pred = desc.model(pp.to(dtype=dtype)).float()
            pred = pred[:, :, : ph * scale, : pw * scale]

            # Build smooth feathering mask along internal seams
            oh, ow = ph * scale, pw * scale
            wy = torch.ones(oh, dtype=torch.float32, device=x.device)
            wx = torch.ones(ow, dtype=torch.float32, device=x.device)
            feather = min(tile_pad * scale, oh // 3, ow // 3)
            if feather > 1:
                ramp = 0.5 - 0.5 * torch.cos(torch.linspace(0.0, math.pi, feather, device=x.device))
                if y0 > 0:
                    wy[:feather] *= ramp
                if y1 < h:
                    wy[-feather:] *= ramp.flip(0)
                if x0 > 0:
                    wx[:feather] *= ramp
                if x1 < w:
                    wx[-feather:] *= ramp.flip(0)
            w2d = (wy[:, None] * wx[None, :])[None, None, :, :]

            out[:, :, y0 * scale : y1 * scale, x0 * scale : x1 * scale] += pred * w2d
            weight[:, :, y0 * scale : y1 * scale, x0 * scale : x1 * scale] += w2d

    return out / weight.clamp_min(1e-6)


def _dihedral_fwd(t: torch.Tensor, k: int) -> torch.Tensor:
    rot = k & 3
    if rot:
        t = torch.rot90(t, rot, dims=(2, 3))
    if k >= 4:
        t = torch.flip(t, dims=(3,))
    return t


def _dihedral_inv(t: torch.Tensor, k: int) -> torch.Tensor:
    if k >= 4:
        t = torch.flip(t, dims=(3,))
    rot = k & 3
    if rot:
        t = torch.rot90(t, -rot, dims=(2, 3))
    return t


def upscale_rgb_array(
    rgb: np.ndarray,
    desc,
    device: torch.device,
    dtype: torch.dtype,
    tiling: bool,
    wrap_pad: int,
    tile: int,
    tile_pad: int,
    tta: int,
) -> np.ndarray:
    h, w, _ = rgb.shape
    pad = min(wrap_pad, w // 2, h // 2) if (tiling and wrap_pad > 0) else 0
    if pad > 0:
        arr = np.pad(rgb, ((pad, pad), (pad, pad), (0, 0)), mode="wrap")
    else:
        arr = rgb

    inp = torch.from_numpy(arr.astype(np.float32) / 255.0).permute(2, 0, 1).unsqueeze(0).to(device)

    # TTA modes: 1 = standard, 4 = 4 rotations, 8 = full 8-way dihedral average
    ks = [0] if tta <= 1 else ([0, 1, 2, 3] if tta <= 4 else [0, 1, 2, 3, 4, 5, 6, 7])
    acc = None
    for k in ks:
        aug = _dihedral_fwd(inp, k)
        pred = _run_model_tensor(desc, aug, tile=tile, tile_pad=tile_pad, dtype=dtype)
        pred = _dihedral_inv(pred, k)
        acc = pred if acc is None else (acc + pred)
    out = (acc / float(len(ks))).clamp(0.0, 1.0)

    scale = desc.scale
    if pad > 0:
        p = pad * scale
        out = out[:, :, p : p + h * scale, p : p + w * scale]

    out_np = (out.squeeze(0).permute(1, 2, 0).cpu().numpy() * 255.0 + 0.5).astype(np.uint8)
    return out_np


# ---------------------------------------------------------------------------
# PK3 Packing & Side-by-Side Sample Preview
# ---------------------------------------------------------------------------
def pack_pk3(out_pk3: Path, items: list, handles: dict, cache_dir: Path, tta: int):
    tmp = out_pk3.with_suffix(".pk3.tmp")
    count = 0
    by_model = defaultdict(int)
    by_scale = defaultdict(int)

    with zipfile.ZipFile(tmp, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zout:
        for it in items:
            mkey = it["model_key"]
            cpath = cache_dir / mkey / f"{it['key']}.png"
            if not cpath.exists():
                continue
            try:
                up = Image.open(cpath).convert("RGB")
                tw, th = it["w"] * it["scale"], it["h"] * it["scale"]
                if up.size != (tw, th):
                    up = up.resize((tw, th), Image.Resampling.LANCZOS)

                buf = io.BytesIO()
                rn = it["real_name"]
                if rn.lower().endswith(".tga"):
                    if it["has_alpha"]:
                        orig = Image.open(io.BytesIO(handles[it["pak"]].read(rn)))
                        a_up = orig.getchannel("A").resize((tw, th), Image.Resampling.LANCZOS)
                        up = up.convert("RGBA")
                        up.putalpha(a_up)
                    up.save(buf, format="TGA", compression="tga_rle")
                elif rn.lower().endswith(".png"):
                    if it["has_alpha"]:
                        orig = Image.open(io.BytesIO(handles[it["pak"]].read(rn)))
                        a_up = orig.getchannel("A").resize((tw, th), Image.Resampling.LANCZOS)
                        up = up.convert("RGBA")
                        up.putalpha(a_up)
                    up.save(buf, format="PNG")
                else:
                    up.save(buf, format="JPEG", quality=95, subsampling=0)

                zout.writestr(rn, buf.getvalue())
                count += 1
                by_model[MODEL_SPECS[mkey]["name"]] += 1
                by_scale[f"{it['scale']}x"] += 1
            except Exception as exc:
                print(f"[PACK WARN] {it['real_name']}: {exc}", flush=True)

    os.replace(tmp, out_pk3)
    mb = out_pk3.stat().st_size / 1048576.0
    mb_str = ", ".join(f"{m}:{c}" for m, c in sorted(by_model.items()))
    sc_str = ", ".join(f"{s}:{c}" for s, c in sorted(by_scale.items()))
    print(f"[PACKED] {count} Ultra-HD textures ({mb_str} | {sc_str} | TTA {tta}x) -> {out_pk3} ({mb:.1f} MiB)", flush=True)


def run_sample_comparison(handles: dict, vfs: dict, args, device, dtype, models_dir: Path, cache_dir: Path):
    """Upscales 3 representative textures (Borg metal wall, LCARS console, Crew face)
    and writes a side-by-side Original vs Ultra-Transformer comparison image."""
    sample_queries = [
        ("Borg Wall",   ["textures/borg/d_borgwall3.jpg", "textures/borg/borgwall3b.jpg"],
         lambda n: n.startswith("textures/borg/") and n.endswith((".jpg", ".tga")) and "bars" not in n and "glow" not in n),
        ("LCARS Panel", ["textures/voyager/shippanel256_1.jpg", "textures/voyager/tactical2.jpg"],
         lambda n: (n.startswith("textures/voyager/") or "lcars" in n) and any(k in n for k in ("panel", "tactical", "console", "lcars")) and n.endswith((".jpg", ".tga"))),
        ("Crew Face",   ["models/players/munro/munro_face.jpg", "models/players/janeway/janeway_face.jpg"],
         lambda n: n.startswith("models/players/") and "face" in n and n.endswith((".jpg", ".tga"))),
    ]
    chosen = []
    for label, preferred, pred in sample_queries:
        picked = None
        for nl in preferred:
            if nl in vfs:
                picked = nl
                break
        if not picked:
            for nl in sorted(vfs.keys()):
                if pred(nl):
                    p, rn = vfs[nl]
                    with Image.open(io.BytesIO(handles[p].read(rn))) as im:
                        w, h = im.size
                        if 64 <= min(w, h) and max(w, h) <= 512:
                            picked = nl
                            break
        if picked:
            p, rn = vfs[picked]
            with Image.open(io.BytesIO(handles[p].read(rn))) as im:
                w, h = im.size
                chosen.append((label, picked, p, rn, w, h, im.mode in ("RGBA", "LA")))

    if not chosen:
        sys.exit("Could not find sample textures in VFS.")

    loaded = {}
    rows = []
    for label, nl, p, rn, w, h, has_alpha in chosen:
        mkey = choose_model_key(nl, args.single_model)
        if mkey not in loaded:
            mp = ensure_model_file(mkey, models_dir)
            loaded[mkey] = load_spandrel_model(mp, device, dtype)

        raw = handles[p].read(rn)
        im = Image.open(io.BytesIO(raw))
        rgb = alpha_bleed_rgb(np.asarray(im.convert("RGBA"))) if has_alpha else np.asarray(im.convert("RGB"))
        tiling = is_tiling_world_tex(nl, w, h, has_alpha)

        t0 = time.time()
        up4 = upscale_rgb_array(
            rgb, loaded[mkey], device, dtype,
            tiling=tiling, wrap_pad=args.wrap_pad,
            tile=args.tile, tile_pad=args.tile_pad, tta=args.tta,
        )
        dt = time.time() - t0
        print(f"[SAMPLE] {label:12s} | {rn} ({w}x{h} -> {w*4}x{h*4}) | {MODEL_SPECS[mkey]['name']} | {dt:.1f}s", flush=True)

        # Build crisp 512px-tall comparison strip: Left = Retail Nearest, Right = Ultra Transformer 4x
        target_h = 512
        target_w = max(256, int(round(w * (target_h / float(h)))))
        left = Image.fromarray(rgb).resize((target_w, target_h), Image.Resampling.NEAREST)
        right = Image.fromarray(up4).resize((target_w, target_h), Image.Resampling.LANCZOS)
        strip = Image.new("RGB", (target_w * 2 + 8, target_h), (255, 159, 28))
        strip.paste(left, (0, 0))
        strip.paste(right, (target_w + 8, 0))
        rows.append(strip)

    total_w = max(r.width for r in rows)
    total_h = sum(r.height for r in rows) + 8 * (len(rows) - 1)
    canvas = Image.new("RGB", (total_w, total_h), (12, 16, 24))
    y = 0
    for r in rows:
        canvas.paste(r, ((total_w - r.width) // 2, y))
        y += r.height + 8

    out_cmp = cache_dir / "ultra_sample_compare.png"
    cache_dir.mkdir(parents=True, exist_ok=True)
    canvas.save(out_cmp)
    print(f"[SAVED] Side-by-side comparison -> {out_cmp}", flush=True)


# ---------------------------------------------------------------------------
# Main Entry Point
# ---------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(
        description="OpenHazard Maximum-Quality Transformer Upscaler (4xNomos8kHAT-L + 4xNomos8kDAT)"
    )
    scope = ap.add_mutually_exclusive_group(required=True)
    scope.add_argument("--sample", action="store_true", help="Upscale 3 representative textures & save comparison PNG")
    scope.add_argument("--map", help="Upscale textures used by a single BSP map (e.g. borg2)")
    scope.add_argument("--all", action="store_true", help="Upscale all game textures from retail pak0..pak3")

    ap.add_argument("--data-dir", type=Path, default=DEFAULT_DATA_DIR, help="Path to baseEF/ containing retail pak*.pk3")
    ap.add_argument("--cache-dir", type=Path, default=DEFAULT_CACHE_DIR, help="Resumable cache directory")
    ap.add_argument("--models-dir", type=Path, default=DEFAULT_MODELS_DIR, help="Directory for .safetensors/.pth models")
    ap.add_argument("--out-pk3", default="", help="Custom output .pk3 path")

    ap.add_argument("--single-model", choices=["auto", "hat", "dat"], default="auto",
                    help="auto = HAT-L for world/LCARS + DAT for models/faces (recommended)")
    ap.add_argument("--scale", type=int, choices=[2, 4], default=2,
                    help="Output scale (2 = supersampled 2x from 4x AI, 4 = full native 4x)")
    ap.add_argument("--hero-4x", action="store_true",
                    help="Keep native 4x for weapons/faces/LCARS/UI and supersampled 2x for world textures")
    ap.add_argument("--tta", type=int, choices=[1, 4, 8], default=1,
                    help="Test-Time Augmentation passes (1 = fast, 4 = high, 8 = absolute max quality)")
    ap.add_argument("--tile", type=int, default=192, help="Tile size in input pixels (192 fits comfortably in Pi 5 RAM)")
    ap.add_argument("--tile-pad", type=int, default=24, help="Overlap padding per tile (px)")
    ap.add_argument("--wrap-pad", type=int, default=24, help="Seamless cyclic wrap padding for tiling world textures")
    ap.add_argument("--threads", type=int, default=os.cpu_count() or 4, help="CPU threads for PyTorch")
    ap.add_argument("--device", choices=["auto", "cpu", "cuda", "mps"], default="auto")
    ap.add_argument("--fp32", action="store_true", help="Force full FP32 (default uses FP16 on CUDA/MPS, FP32 on CPU)")
    ap.add_argument("--checkpoint-every", type=int, default=50, help="Repack checkpoint .pk3 every N upscaled textures")
    ap.add_argument("--max-temp", type=float, default=78.0, help="Pause briefly if Pi CPU temp exceeds this (°C; 0=off)")
    ap.add_argument("--pack-astc", action="store_true", help="Automatically build Hardware-ASTC KTX1 .pk3 after upscaling")
    ap.add_argument("--gen-normals", action="store_true", help="Automatically rebuild _nh.ktx normal maps after upscaling")
    ap.add_argument("--pack-only", action="store_true", help="Only pack already-cached textures into .pk3")
    args = ap.parse_args()

    # Select compute device & precision safely
    if args.device == "auto":
        if torch.cuda.is_available():
            device = torch.device("cuda")
        elif getattr(torch.backends, "mps", None) and torch.backends.mps.is_available():
            device = torch.device("mps")
        else:
            device = torch.device("cpu")
    else:
        device = torch.device(args.device)

    if device.type == "cpu":
        torch.set_num_threads(max(1, args.threads))
        dtype = torch.float32
    else:
        dtype = torch.float32 if args.fp32 else torch.float16

    handles, vfs = build_vfs(args.data_dir)

    if args.sample:
        run_sample_comparison(handles, vfs, args, device, dtype, args.models_dir, args.cache_dir)
        for z in handles.values():
            z.close()
        return

    scope_label = "all" if args.all else args.map.lower()
    out_pk3 = Path(args.out_pk3) if args.out_pk3 else (
        args.data_dir / f"zzz_openhazard_ultra_{scope_label}.pk3"
    )

    if args.all:
        targets = {
            nl for nl in vfs.keys()
            if nl.endswith((".tga", ".jpg", ".jpeg", ".png")) and not nl.startswith(SKIP_PREFIXES)
        }
    else:
        targets = collect_map_textures(args.map, handles, vfs)

    items = []
    skipped = 0
    for nl in sorted(targets):
        p, rn = vfs[nl]
        try:
            with Image.open(io.BytesIO(handles[p].read(rn))) as im:
                w, h = im.size
                has_alpha = im.mode in ("RGBA", "LA")
            if w < 16 or h < 16 or max(w, h) >= 2048:
                skipped += 1
                continue
            mkey = choose_model_key(nl, args.single_model)
            tscale = choose_target_scale(nl, w, h, args.scale, args.hero_4x)
            items.append({
                "rel_lower": nl,
                "real_name": rn,
                "pak": p,
                "w": w,
                "h": h,
                "has_alpha": has_alpha,
                "tiling": is_tiling_world_tex(nl, w, h, has_alpha),
                "model_key": mkey,
                "scale": tscale,
                "key": cache_key(nl, mkey, args.tta),
            })
        except Exception as exc:
            print(f"[SKIP BAD] {rn}: {exc}", flush=True)

    for mkey in sorted({it["model_key"] for it in items}):
        (args.cache_dir / mkey).mkdir(parents=True, exist_ok=True)

    pending = [it for it in items if not (args.cache_dir / it["model_key"] / f"{it['key']}.png").exists()]
    cached = len(items) - len(pending)

    mode_desc = (
        f"HYBRID ({MODEL_SPECS['hat']['name']} world/LCARS + {MODEL_SPECS['dat']['name']} models/faces)"
        if args.single_model == "auto" else MODEL_SPECS[args.single_model]["name"]
    )
    scale_desc = "hero-4x / world-2x" if args.hero_4x else f"{args.scale}x"
    print(
        f"=== OpenHazard Ultra Transformer Upscaler ({scope_label}) ===\n"
        f"Models  : {mode_desc}\n"
        f"Device  : {device} ({dtype}, threads={args.threads}) | Scale: {scale_desc} | TTA: {args.tta}x\n"
        f"Textures: {len(items)} total ({cached} cached, {len(pending)} pending, {skipped} skipped)\n"
        f"Output  : {out_pk3}",
        flush=True,
    )

    if not args.pack_only and pending:
        pending_by_model = defaultdict(list)
        for it in pending:
            pending_by_model[it["model_key"]].append(it)

        t_start = time.time()
        done_total = 0

        # Process one model at a time so only 1 large Transformer sits in RAM
        for mkey, mitems in pending_by_model.items():
            mpath = ensure_model_file(mkey, args.models_dir)
            desc = load_spandrel_model(mpath, device, dtype)
            t_mdl = time.time()
            mdl_done = 0

            # Process smaller textures first for fast visible progress
            mitems.sort(key=lambda x: x["w"] * x["h"])

            for it in mitems:
                if args.max_temp > 0:
                    temp = read_cpu_temp()
                    while temp >= args.max_temp:
                        print(f"[THERMAL] CPU {temp:.1f}C >= {args.max_temp:.1f}C — cooling 15s...", flush=True)
                        time.sleep(15)
                        temp = read_cpu_temp()

                dst = args.cache_dir / mkey / f"{it['key']}.png"
                tmp_png = dst.with_suffix(".png.tmp")

                t0 = time.time()
                raw = handles[it["pak"]].read(it["real_name"])
                im = Image.open(io.BytesIO(raw))
                rgb = alpha_bleed_rgb(np.asarray(im.convert("RGBA"))) if it["has_alpha"] else np.asarray(im.convert("RGB"))

                up4 = upscale_rgb_array(
                    rgb, desc, device, dtype,
                    tiling=it["tiling"],
                    wrap_pad=args.wrap_pad,
                    tile=args.tile,
                    tile_pad=args.tile_pad,
                    tta=args.tta,
                )

                # Cache full 4x RGB PNG so switching between --scale 2 / --hero-4x / --scale 4 never recomputes!
                Image.fromarray(up4).save(tmp_png, compress_level=3)
                os.replace(tmp_png, dst)

                dt = time.time() - t0
                mdl_done += 1
                done_total += 1
                avg = (time.time() - t_mdl) / mdl_done
                eta_min = max(0, len(mitems) - mdl_done) * avg / 60.0
                temp = read_cpu_temp()
                t_str = f"{temp:.1f}C" if temp > 0 else "n/a"
                print(
                    f"[{time.strftime('%H:%M:%S')}] {mkey.upper()} {mdl_done:4d}/{len(mitems)} "
                    f"({it['w']}x{it['h']}->{it['w']*it['scale']}x{it['h']*it['scale']}) "
                    f"{dt:5.1f}s | avg {avg:5.1f}s | ETA {eta_min:6.1f}m | {t_str} | {it['real_name']}",
                    flush=True,
                )

                if args.checkpoint_every > 0 and (done_total % args.checkpoint_every == 0):
                    pack_pk3(out_pk3, items, handles, args.cache_dir, args.tta)

            del desc
            gc.collect()
            if device.type == "cuda":
                torch.cuda.empty_cache()

        print(f"All pending textures finished in {(time.time() - t_start) / 60.0:.1f} min.", flush=True)

    pack_pk3(out_pk3, items, handles, args.cache_dir, args.tta)
    for z in handles.values():
        z.close()

    # Optional post-pipeline chaining (ASTC KTX1 packing & _nh normal-map generation)
    scratch_dir = Path.home() / ".gemini/antigravity/brain/e4a80ca5-40fa-4b46-8e60-0c1f2c68c4b8/scratch"
    if args.pack_astc:
        astc_script = scratch_dir / "pack_ef_astc.py"
        if astc_script.exists():
            astc_out = out_pk3.with_name(out_pk3.stem + "_astc.pk3")
            print(f"[CHAIN] Packing Hardware-ASTC KTX1 (quality=98 thorough) -> {astc_out}", flush=True)
            subprocess.run(
                [sys.executable, str(astc_script), "--in-pk3", str(out_pk3), "--out-pk3", str(astc_out), "--quality", "98"],
                check=False,
            )
        else:
            print(f"[INFO] pack_ef_astc.py not found at {astc_script}; skipping ASTC packing.", flush=True)

    if args.gen_normals:
        nm_script = scratch_dir / "gen_ef_normals.py"
        if nm_script.exists():
            nm_out = out_pk3.with_name(out_pk3.stem + "_normals.pk3")
            scope_flag = ["--all"] if args.all else ["--map", args.map]
            print(f"[CHAIN] Rebuilding _nh normal/height maps (quality=98) -> {nm_out}", flush=True)
            subprocess.run(
                [sys.executable, str(nm_script), *scope_flag, "--out-pk3", str(nm_out), "--quality", "98"],
                check=False,
            )
        else:
            print(f"[INFO] gen_ef_normals.py not found at {nm_script}; skipping normal map generation.", flush=True)


if __name__ == "__main__":
    main()
