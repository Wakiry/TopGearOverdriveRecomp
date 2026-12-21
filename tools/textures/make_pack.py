"""Fabrique un pack de textures RT64 a partir des textures extraites par le jeu.

1. Extraire :  TopGearOverdriveRecomp.exe --dump-textures <dump>       (jouer les pistes voulues)
2. Fabriquer : py tools/textures/make_pack.py <dump> <pack> [--upscaler <realesrgan-ncnn-vulkan.exe>]
3. Utiliser :  TopGearOverdriveRecomp.exe --texture-pack <pack>        (ou copier le pack dans userdata/textures/)

Sans --upscaler, l'agrandissement est un simple filtre Lanczos (essai de la chaine, sans IA).
Les images produites derivent de la ROM : ne pas les publier ni les committer. Necessite Pillow et numpy.
"""
import argparse
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

SCALE = 4
FAITHFUL_PASSES = 2
PAD = 8          # bord ajoute avant agrandissement, retire ensuite (raccords)
MIN_AI_AREA = 1024     # en dessous (32x32), l'IA deforme l'image (billes du plan devenues carrees) : Lanczos
MAX_MIP_ERROR = 8      # ecart moyen (0-255) entre un niveau de mipmap et la moyenne 2x2 du niveau superieur
MAX_EDGE_ERROR = 8     # ecart moyen entre les bords de deux tuiles voisines
EDGE_AMBIGUITY = 0.7   # le meilleur voisin doit etre nettement meilleur que le deuxieme
MAX_WRAP_STEP = 1.8    # ecart entre bords opposes, rapporte au plus grand ecart entre rangees voisines
DUMP_NAME = re.compile(r"^([0-9a-f]{16})\.v(\d+)\.png$")


def is_generated_every_frame(width, height):
    """Bandes de l'animation d'intro Snowblind (320x12 et 320x6), uniques a chaque image."""
    return width == 320 and height <= 12


def wrap_mode(flags):
    """G_TX_MIRROR = 1, G_TX_CLAMP = 2."""
    return "clamp" if flags & 2 else "mirror" if flags & 1 else "wrap"


def source_index(i, size, mode):
    if mode == "wrap":
        return i % size
    if mode == "mirror":
        i %= 2 * size
        return i if i < size else 2 * size - 1 - i
    return min(max(i, 0), size - 1)


def alpha_modes(alpha, mode_s, mode_t):
    """Un sprite declare en repetition ne se repete pas toujours a l'ecran : prolonger sa transparence avec le bord
    oppose laisserait un trait pale du cote vide (fleche du compteur). Repetition ecartee si un seul des deux bords est
    vide, ou s'ils different nettement plus que les rangees voisines de l'image (fleche : 1,9 fois ; eau : 1,8 au plus)."""
    def mode(current, a):
        if current != "wrap" or len(a) < 2:
            return current
        first, last = a[0], a[-1]
        one_empty = (first.max() == 0) != (last.max() == 0)
        return "clamp" if one_empty or np.abs(first - last).mean() > MAX_WRAP_STEP * np.abs(np.diff(a, axis=0)).mean(1).max() else current

    a = np.asarray(alpha).astype(np.float32)
    return mode(mode_s, a.T), mode(mode_t, a)


def pad(image, mode_s, mode_t, left=None, right=None, top=None, bottom=None):
    """Prolonge l'image comme la console le ferait, ou avec les tuiles voisines quand elles sont connues."""
    src = np.asarray(image)
    h, w = src.shape[:2]
    ys = [source_index(y - PAD, h, mode_t) for y in range(h + 2 * PAD)]
    xs = [source_index(x - PAD, w, mode_s) for x in range(w + 2 * PAD)]
    out = src[np.ix_(ys, xs)].copy()
    inner_y, inner_x = slice(PAD, PAD + h), slice(PAD, PAD + w)
    if left is not None:
        out[inner_y, :PAD] = np.asarray(left)[:, -PAD:]
    if right is not None:
        out[inner_y, PAD + w:] = np.asarray(right)[:, :PAD]
    if top is not None:
        out[:PAD, inner_x] = np.asarray(top)[-PAD:]
    if bottom is not None:
        out[PAD + h:, inner_x] = np.asarray(bottom)[:PAD]
    return Image.fromarray(out)


def keep_solid(alpha, original):
    """Une zone entierement transparente (ou opaque) dans l'original, voisins compris, le reste dans le pack : un niveau
    reduit ou un filtre y laisserait des points isoles (tuiles vides des menus). `original` garde son bord de PAD."""
    a = np.asarray(original)
    shifts = [(y, x) for y in (-1, 0, 1) for x in (-1, 0, 1)]
    around = np.stack([np.roll(a, shift, (0, 1)) for shift in shifts])[:, PAD:-PAD, PAD:-PAD]
    empty, full = (np.kron(m, np.ones((SCALE, SCALE), bool)) for m in (around.max(0) == 0, around.min(0) == 255))
    result = np.asarray(alpha).copy()
    result[empty], result[full] = 0, 255
    return Image.fromarray(result)


def find_mip_parents(pixels):
    """Chaque niveau de mipmap a sa propre empreinte : retrouve par le contenu le niveau deux fois plus grand."""
    by_size = {}
    for name, a in pixels.items():
        by_size.setdefault(a.shape[:2], []).append(name)
    parents = {}
    for (h, w), names in by_size.items():
        larger = by_size.get((2 * h, 2 * w))
        if not larger:
            continue
        halves = np.stack([half(pixels[n]) for n in larger])
        for name in names:
            errors = np.abs(halves - pixels[name]).mean((1, 2, 3))
            best = int(errors.argmin())
            if errors[best] < MAX_MIP_ERROR:
                parents[name] = larger[best]
    return parents


def half(a):
    return (a[::2, ::2] + a[1::2, ::2] + a[::2, 1::2] + a[1::2, 1::2]) / 4


def find_neighbours(pixels, clamped, axis):
    """Tuiles d'une meme grande image (menus, ciels) : {tuile: suivante}, a droite (axis=1) ou dessous (axis=0).
    Seules les paires reciproques et sans ambiguite sont gardees."""
    names = [n for n in clamped if pixels[n].shape[axis] >= 2 * PAD]
    first = {n: np.take(pixels[n], 0, axis) for n in names}
    last = {n: np.take(pixels[n], -1, axis) for n in names}

    by_length = {}
    for n in names:
        by_length.setdefault(len(first[n]), []).append(n)

    def closest(edges, others):
        found = dict.fromkeys(names)
        for group in by_length.values():
            stack = np.stack([others[n] for n in group])
            for i, n in enumerate(group):
                if len(group) < 2 or edges[n].std(0).max() < 4:
                    continue  # bord uni : rien a reconnaitre
                errors = np.abs(stack - edges[n]).mean((1, 2))
                errors[i] = np.inf
                order = np.argsort(errors, kind="stable")[:2]
                if errors[order[0]] <= MAX_EDGE_ERROR and errors[order[0]] <= EDGE_AMBIGUITY * errors[order[1]]:
                    found[n] = group[order[0]]
        return found

    following, previous = closest(last, first), closest(first, last)
    return {n: m for n, m in following.items() if m and previous[m] == n}


def hash_indices(tmem, tile, width, height):
    """Empreinte des pixels sans la palette (FNV-1a), identique a TextureRecolor::hashIndices du fork RT64."""
    row = max((width << tile["siz"]) >> 1, 1)
    data = bytearray(width.to_bytes(2, "little") + height.to_bytes(2, "little") + bytes([tile["siz"]]))
    for y in range(height):
        start = tile["tmem"] * 8 + y * tile["line"] * 8
        data += bytes(tmem[(start + x ^ (4 if y & 1 else 0)) & 0x7FF] for x in range(row))
    value = 0xCBF29CE484222325
    for byte in data:
        value = (value ^ byte) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return f"{value:016x}"


def color_contrast(image):
    """Plus les couleurs d'une texture sont distinctes, mieux ses contours guident une recoloration."""
    colors = np.unique(np.asarray(image.convert("RGB")).reshape(-1, 3), axis=0).astype(np.float32)
    if len(colors) < 2:
        return 0.0
    distances = np.sqrt(((colors[:, None] - colors[None]) ** 2).sum(-1))
    np.fill_diagonal(distances, np.inf)
    return float(distances.min(1).sum())


def write_recolor_references(dump, pack, images):
    """Textures a palette : une reference par dessin, que le jeu recolore quand la palette est inconnue (peinture des
    voitures). Demande les fichiers .tmem de l'extraction."""
    tiles = {path.name[:16]: path for path in dump.glob("*.tile.json")}
    best = {}
    for name, image in images.items():
        info = tiles[name]
        tmem = info.with_name(info.name.replace(".tile.json", ".tmem"))
        data = json.loads(info.read_text())
        if data.get("tlut", "None") in (None, "None") or data["tile"]["siz"] > 1 or not tmem.is_file():
            continue
        key = hash_indices(tmem.read_bytes(), data["tile"], *image.size)
        best[key] = max(best.get(key, (-1.0, "")), (color_contrast(image), name))
    (pack / "rt64-recolor.json").write_text(json.dumps(
        {"version": 1, "references": {key: name for key, (_, name) in sorted(best.items())}}, indent=1))
    return len(best)


def lanczos(image):
    return image.resize((image.width * SCALE, image.height * SCALE), Image.LANCZOS)


def make_faithful(big, original, amount):
    """Corrige l'image agrandie pour que, reduite, elle redonne l'originale (couleurs et grain conserves).
    Chaque pixel reste entre le minimum et le maximum de son voisinage 3x3 d'origine (pas de lisere)."""
    size = (original.width * SCALE, original.height * SCALE)
    low = np.asarray(original.filter(ImageFilter.MinFilter(3)).resize(size, Image.BILINEAR)).astype(np.float32)
    high = np.asarray(original.filter(ImageFilter.MaxFilter(3)).resize(size, Image.BILINEAR)).astype(np.float32)
    target = np.asarray(original).astype(np.float32)
    h, w = target.shape[:2]
    result = np.asarray(big).astype(np.float32)
    for _ in range(FAITHFUL_PASSES):
        error = amount * (target - result.reshape(h, SCALE, w, SCALE, 3).mean((1, 3)))
        channels = [Image.fromarray(error[..., c]).resize((w * SCALE, h * SCALE), Image.BICUBIC) for c in range(3)]
        result = np.clip(result + np.stack([np.asarray(c) for c in channels], -1), low, high)
    return Image.fromarray((result + 0.5).astype(np.uint8))


def crop_pad(image):
    p = PAD * SCALE
    return image.crop((p, p, image.width - p, image.height - p))


def main():
    parser = argparse.ArgumentParser(description="Pack de textures RT64 depuis une extraction du jeu")
    parser.add_argument("dump", type=Path)
    parser.add_argument("pack", type=Path)
    parser.add_argument("--upscaler", type=Path, help="realesrgan-ncnn-vulkan.exe")
    parser.add_argument("--model", default="realesrgan-x4plus")
    parser.add_argument("--strength", type=float, default=0.85,
                        help="part de l'IA dans les couleurs (0 a 1), le reste en Lanczos")
    parser.add_argument("--fidelity", type=float, default=1.0,
                        help="retour a la texture d'origine apres l'IA (0 a 1)")
    parser.add_argument("--fast", action="store_true",
                        help="une seule passe d'IA au lieu de la moyenne de 8 orientations (motifs inventes)")
    args = parser.parse_args()

    textures, versions, skipped = [], set(), 0
    for path in sorted(args.dump.glob("*.png")):
        match = DUMP_NAME.match(path.name)
        if not match:
            continue
        image = Image.open(path).convert("RGBA")
        if is_generated_every_frame(*image.size):
            skipped += 1
            continue
        tile = json.loads(path.with_name(path.name[:-4] + ".tile.json").read_text())["tile"]
        textures.append((match[1], image, wrap_mode(tile["cms"]), wrap_mode(tile["cmt"])))
        versions.add(int(match[2]))
    if not textures:
        sys.exit("Aucune texture trouvee dans " + str(args.dump))
    if len(versions) != 1:
        sys.exit("Extraction melangeant plusieurs versions d'empreintes : " + str(sorted(versions)))

    by_name = {name: (image, ms, mt) for name, image, ms, mt in textures}
    pixels = {name: np.asarray(image).astype(np.float32) for name, image, *_ in textures}
    parents = find_mip_parents(pixels)
    clamped = [name for name, _, ms, mt in textures if ms == mt == "clamp" and name not in parents]
    right, below = find_neighbours(pixels, clamped, 1), find_neighbours(pixels, clamped, 0)
    left, above = {b: a for a, b in right.items()}, {b: a for a, b in below.items()}

    def padded(name, convert, modes=lambda image, ms, mt: (ms, mt)):
        image, ms, mt = by_name[name]
        around = [by_name[d[name]][0] if name in d else None for d in (left, right, above, below)]
        source = convert(image)
        return pad(source, *modes(source, ms, mt), *[n and convert(n) for n in around])

    args.pack.mkdir(parents=True, exist_ok=True)
    results, use_ai = {}, set()
    with tempfile.TemporaryDirectory() as tmp:
        src, dst = Path(tmp) / "in", Path(tmp) / "out"
        src.mkdir()
        dst.mkdir()
        # Couleur gardee telle quelle sous alpha 0 : le jeu l'affiche parfois (cadre du panneau START).
        colors = {name: padded(name, lambda i: i.convert("RGB")) for name in by_name if name not in parents}
        for name, color in colors.items():
            image = by_name[name][0]
            if args.upscaler and image.width * image.height >= MIN_AI_AREA:
                color.save(src / (name + ".png"))
                use_ai.add(name)
        if use_ai:
            subprocess.run([str(args.upscaler.resolve()), "-i", str(src), "-o", str(dst), "-n", args.model,
                            "-s", str(SCALE), "-f", "png"] + ([] if args.fast else ["-x"]), check=True, cwd=args.upscaler.resolve().parent)
            missing = [n for n in use_ai if not (dst / (n + ".png")).is_file()]
            if missing:
                sys.exit(f"L'outil d'agrandissement n'a pas produit {len(missing)} image(s)")
        for name, color in colors.items():
            big = lanczos(color)
            if name in use_ai:
                ai = make_faithful(Image.open(dst / (name + ".png")).convert("RGB"), color, args.fidelity)
                big = Image.blend(big, ai, args.strength)
            result = crop_pad(big)
            result.putalpha(crop_pad(lanczos(padded(name, lambda i: i.getchannel("A"), alpha_modes))))
            results[name] = result

    # Niveaux de mipmaps : reduits depuis le niveau superieur, pour que le motif reste le meme de pres et de loin.
    for name in sorted(parents, key=lambda n: -pixels[n].size):
        smaller = half(np.asarray(results[parents[name]]).astype(np.float32))
        results[name] = Image.fromarray((smaller + 0.5).astype(np.uint8))
    for name, result in results.items():
        result.putalpha(keep_solid(result.getchannel("A"), padded(name, lambda i: i.getchannel("A"), alpha_modes)))
        result.save(args.pack / (name + ".png"))

    database = {
        "configuration": {"autoPath": "rt64", "configurationVersion": 3, "hashVersion": versions.pop(),
                          "defaultOperation": "preload", "defaultShift": "half"},
        "textures": [{"hashes": {"rt64": name}, "path": name + ".png"} for name, *_ in textures],
    }
    (args.pack / "rt64.json").write_text(json.dumps(database, indent=1))
    references = write_recolor_references(args.dump, args.pack, {name: image for name, image, *_ in textures})
    print(f"{references} dessins recolorables")
    print(f"{len(textures)} textures ({len(use_ai)} par IA, {len(parents)} niveaux reduits, "
          f"{len(right) + len(below)} raccords), {skipped} images d'intro ignorees -> {args.pack}")


if __name__ == "__main__":
    main()
