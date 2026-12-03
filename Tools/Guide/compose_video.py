"""Composes the narrated video guide (run: python -I Tools/Guide/compose_video.py).

Inputs: Tools/Guide/video_script.json (narration, overlays), Saved/VideoGuide/timing.json and audio/<id>.wav
(Tools/Guide/make_narration.ps1), Saved/VideoGuide/frames/<id>/*.png (the RUE.Runtime.VideoTour capture).
Output: Docs/Guide/RealisticUniverseExplorer_VideoGuide.mp4 (H.264 + AAC, 1280 x 820 at the script's fps:
the 1280 x 720 app frame above a 100 px caption band) and a matching .srt subtitle file.

Overlays: highlighted boxes (the rest of the frame dimmed, an amber outline and label), 'Press ...' key
badges, text typed into the search box, subtitles split into short cues, chapter names, title and
reference cards. Requires Pillow, NumPy and ffmpeg on PATH.
"""
import json
import math
import re
import subprocess
import sys
import wave
from pathlib import Path

import numpy
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "Tools" / "Guide" / "video_script.json"
WORK = ROOT / "Saved" / "VideoGuide"
OUT_DIR = ROOT / "Docs" / "Guide"
OUT_VIDEO = OUT_DIR / "RealisticUniverseExplorer_VideoGuide.mp4"
OUT_SRT = OUT_DIR / "RealisticUniverseExplorer_VideoGuide.srt"
# Animated preview for the repository README (GitHub plays GIFs inline, not videos): short clips of the finished
# video, as (chapter id, seconds into the chapter, length in seconds). --preview-only rebuilds just this file.
OUT_PREVIEW = OUT_DIR / "RealisticUniverseExplorer_VideoGuide_preview.gif"
PREVIEW = [("title", 2.0, 2.5), ("fly_mars", 0.9, 3.5), ("fly_saturn", 0.5, 3.0), ("system_map", 1.3, 2.5),
           ("ship_enter", 3.3, 3.5), ("landing", 0.7, 4.0), ("free_walk", 4.7, 4.0), ("galaxy_map", 2.0, 3.5)]
PREVIEW_WIDTH, PREVIEW_FPS = 640, 10
W, H, BAND = 1280, 720, 100  # two 24 px subtitle lines under the chapter row (80 px clipped the second line)
AMBER = (255, 196, 61)
INK = (14, 18, 32)
NAVY = (9, 14, 28)
SAMPLE_RATE = 22050
FONT_DIR = Path("C:/Windows/Fonts")

CHAPTERS = {
    "title": "Welcome", "start": "Starting the program", "ui_top": "The screen", "ui_left": "The screen", "ui_right": "The screen",
    "ui_bottom": "The screen", "select_mars": "Visiting a planet", "fly_mars": "Visiting a planet", "orbit_mars": "Looking around",
    "time_fast": "Controlling time", "search_saturn": "Searching", "fly_saturn": "Searching", "system_map": "The system map",
    "moon_go": "Flying the spaceship", "ship_enter": "Flying the spaceship", "landing": "Landing", "landed_crew": "Landing",
    "free_walk": "Walking around", "save": "Bookmarks and saving", "galaxy_map": "The galaxy", "back_home": "The galaxy",
    "settings": "Settings", "end": "Quick reference",
}

REFERENCE = [
    ("Look and move", [("Left click", "select"), ("Double click or F", "fly to it"), ("Right mouse + drag", "look around"),
                        ("Mouse wheel", "zoom"), ("Esc", "deselect"), ("M", "system map"), ("N", "galaxy map"),
                        ("Home", "back to the Solar System"), ("Tab", "orbit or free camera"), ("H", "hide the interface")]),
    ("Time and spaceship", [("Space", "pause / play"), (",  and  .", "slower / faster"), ("R", "reverse time"),
                             ("V", "take the ship / step out"), ("W A S D", "fly or move"), ("Q / E", "down / up"),
                             ("Left Shift", "faster"), ("J", "land / lift off"), ("G", "visit a nearby star"),
                             ("B,  F5,  F9,  F10", "bookmark, save, load, settings")]),
]


def font(size, bold=False):
    for name in (("segoeuib.ttf" if bold else "segoeui.ttf"), "arialbd.ttf" if bold else "arial.ttf"):
        path = FONT_DIR / name
        if path.is_file():
            return ImageFont.truetype(str(path), size)
    return ImageFont.load_default()


F_SUB = font(24)
F_CHAPTER = font(15, bold=True)
F_LABEL = font(17, bold=True)
F_KEY = font(20, bold=True)
F_TYPE = font(13)
F_TITLE = font(58, bold=True)
F_TITLE2 = font(26)
F_REF_HEAD = font(24, bold=True)
F_REF_KEY = font(19, bold=True)
F_REF_TEXT = font(19)


def wrap(draw, text, fnt, width):
    words, lines, line = text.split(), [], ""
    for word in words:
        trial = (line + " " + word).strip()
        if draw.textlength(trial, font=fnt) <= width:
            line = trial
        else:
            lines.append(line)
            line = word
    if line:
        lines.append(line)
    return lines


def cues(text, measure):
    """Splits narration into cues of at most two subtitle lines (sentences, then clauses)."""
    pieces = re.split(r"(?<=[.!?])\s+", text.strip())
    out = []
    for piece in pieces:
        if len(wrap(measure, piece, F_SUB, W - 80)) <= 2:
            out.append(piece)
            continue
        parts, current = re.split(r"(?<=[,:;])\s+", piece), ""
        for part in parts:
            trial = (current + " " + part).strip()
            if current and len(wrap(measure, trial, F_SUB, W - 80)) > 2:
                out.append(current)
                current = part
            else:
                current = trial
        if current:
            out.append(current)
    return out


def rounded(draw, box, radius, **kwargs):
    draw.rounded_rectangle(box, radius=radius, **kwargs)


def overlay(frame, segment, progress):
    """Draws highlights, key badges and typing onto a 1280 x 720 RGB frame (progress 0..1 through the segment)."""
    image = frame.convert("RGBA")
    # A highlight may carry a time window (fractions of the segment): one thing at a time, in step with the narration.
    highlights = [h[:5] for h in (segment.get("highlights") or []) if len(h) < 7 or h[5] <= progress < h[6] or (h[6] >= 1.0 and progress >= h[5])]
    if highlights:
        shade = Image.new("RGBA", image.size, (0, 0, 0, 120))
        mask = Image.new("L", image.size, 255)
        mdraw = ImageDraw.Draw(mask)
        for x0, y0, x1, y1, _ in highlights:
            rounded(mdraw, (x0 - 4, y0 - 4, x1 + 4, y1 + 4), 6, fill=0)
        image = Image.composite(Image.alpha_composite(image, shade), image, mask)
    draw = ImageDraw.Draw(image)
    pulse = 0.5 + 0.5 * math.sin(progress * math.pi * 6.0)
    for x0, y0, x1, y1, label in highlights:
        rounded(draw, (x0 - 4, y0 - 4, x1 + 4, y1 + 4), 6, outline=AMBER + (int(190 + 65 * pulse),), width=3)
        if label:
            width = draw.textlength(label, font=F_LABEL) + 20
            lx = min(max(x0, 8), W - width - 8)
            ly = y1 + 10 if y1 + 44 < H else y0 - 38
            rounded(draw, (lx, ly, lx + width, ly + 28), 8, fill=AMBER + (240,))
            draw.text((lx + 10, ly + 3), label, font=F_LABEL, fill=INK)
    typing = segment.get("type")
    if typing:
        x0, y0, x1, y1 = typing["box"]
        count = int(round(min(1.0, progress / 0.55) * len(typing["text"])))
        draw.rectangle((x0 + 1, y0 + 1, x1 - 1, y1 - 1), fill=(20, 26, 44, 255), outline=AMBER + (255,))
        shown = typing["text"][:count] + ("|" if int(progress * 12) % 2 == 0 else "")
        draw.text((x0 + 6, y0 + 1), shown, font=F_TYPE, fill=(240, 240, 240, 255))
    keys = segment.get("keys") or []
    if keys:
        texts = [("Press  " + k) if len(k) <= 2 or k in ("Enter", "Home", "Space", "F10") else k for k in keys]
        widths = [draw.textlength(t, font=F_KEY) + 24 for t in texts]
        total = sum(widths) + 12 * (len(widths) - 1)
        x = (W - total) / 2
        for text, width in zip(texts, widths):
            rounded(draw, (x, 44, x + width, 80), 10, fill=(14, 18, 32, 225), outline=AMBER + (255,), width=2)
            draw.text((x + 12, 49), text, font=F_KEY, fill=AMBER + (255,))
            x += width + 12
    return image.convert("RGB")


def band(cue_text, chapter, index, count, progress_total):
    image = Image.new("RGB", (W, BAND), NAVY)
    draw = ImageDraw.Draw(image)
    draw.text((16, 5), f"{chapter}", font=F_CHAPTER, fill=AMBER)
    step = f"{index} / {count}"
    draw.text((W - 16 - draw.textlength(step, font=F_CHAPTER), 5), step, font=F_CHAPTER, fill=(150, 160, 185))
    lines = wrap(draw, cue_text, F_SUB, W - 80) if cue_text else []
    y = 27 if len(lines) == 2 else 42
    for line in lines[:2]:
        draw.text(((W - draw.textlength(line, font=F_SUB)) / 2, y), line, font=F_SUB, fill=(245, 245, 250))
        y += 30
    draw.rectangle((0, BAND - 3, int(W * progress_total), BAND), fill=AMBER)
    return image


def stars(size, seed):
    rng = numpy.random.default_rng(seed)
    image = Image.new("RGB", size, (4, 6, 14))
    draw = ImageDraw.Draw(image)
    for _ in range(700):
        x, y = rng.uniform(0, size[0]), rng.uniform(0, size[1])
        b = int(rng.uniform(60, 255))
        r = rng.choice([0.6, 0.8, 1.2])
        draw.ellipse((x - r, y - r, x + r, y + r), fill=(b, b, min(255, b + 20)))
    return image


def title_card(background):
    image = background.filter(ImageFilter.GaussianBlur(6)).point(lambda v: int(v * 0.45)) if background else stars((W, H), 1)
    draw = ImageDraw.Draw(image)
    text = "Realistic Universe Explorer"
    draw.text(((W - draw.textlength(text, font=F_TITLE)) / 2, 250), text, font=F_TITLE, fill=(255, 255, 255))
    sub = "Video guide: how to use the program"
    draw.text(((W - draw.textlength(sub, font=F_TITLE2)) / 2, 335), sub, font=F_TITLE2, fill=AMBER)
    return image


def reference_card(background):
    image = background.filter(ImageFilter.GaussianBlur(8)).point(lambda v: int(v * 0.3)) if background else stars((W, H), 2)
    draw = ImageDraw.Draw(image)
    head = "Quick reference: keys and mouse"
    draw.text(((W - draw.textlength(head, font=F_TITLE2)) / 2, 40), head, font=F_TITLE2, fill=AMBER)
    for column, (name, rows) in enumerate(REFERENCE):
        x = 90 + column * 580
        draw.text((x, 105), name, font=F_REF_HEAD, fill=(255, 255, 255))
        y = 150
        for key, action in rows:
            width = draw.textlength(key, font=F_REF_KEY) + 20
            rounded(draw, (x, y, x + width, y + 32), 7, fill=(20, 28, 50), outline=AMBER, width=2)
            draw.text((x + 10, y + 4), key, font=F_REF_KEY, fill=AMBER)
            draw.text((x + width + 14, y + 4), action, font=F_REF_TEXT, fill=(235, 238, 245))
            y += 46  # ten rows end above the footer
    foot = "More shortcuts are listed at the bottom of the screen.  Have fun exploring!"
    draw.text(((W - draw.textlength(foot, font=F_REF_TEXT)) / 2, 640), foot, font=F_REF_TEXT, fill=(190, 198, 215))
    return image


def read_wav(path):
    with wave.open(str(path), "rb") as handle:
        if handle.getframerate() != SAMPLE_RATE or handle.getsampwidth() != 2 or handle.getnchannels() != 1:
            raise SystemExit(f"{path}: expected {SAMPLE_RATE} Hz 16-bit mono")
        return numpy.frombuffer(handle.readframes(handle.getnframes()), dtype=numpy.int16)


def srt_time(seconds):
    ms = int(round(seconds * 1000))
    return f"{ms // 3600000:02d}:{ms // 60000 % 60:02d}:{ms // 1000 % 60:02d},{ms % 1000:03d}"


def write_preview(plan):
    """Cuts the PREVIEW clips out of the finished MP4 into a palette GIF (ffmpeg palettegen / paletteuse)."""
    starts = {segment["id"]: (start, duration) for segment, _, start, duration, _, _ in plan}
    chains, labels = [], []
    for index, (chapter, offset, length) in enumerate(PREVIEW):
        start, duration = starts[chapter]
        begin = start + min(offset, max(duration - length, 0.0))
        chains.append(f"[0:v]trim=start={begin:.3f}:end={begin + length:.3f},setpts=PTS-STARTPTS[c{index}]")
        labels.append(f"[c{index}]")
    graph = (";".join(chains) + ";" + "".join(labels) + f"concat=n={len(PREVIEW)}:v=1:a=0,fps={PREVIEW_FPS},"
             f"scale={PREVIEW_WIDTH}:-2:flags=lanczos,split[a][b];[a]palettegen=max_colors=192:stats_mode=diff[p];"
             "[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle")
    command = ["ffmpeg", "-y", "-loglevel", "error", "-i", str(OUT_VIDEO), "-filter_complex", graph, str(OUT_PREVIEW)]
    if subprocess.run(command).returncode != 0:
        raise SystemExit("ffmpeg failed (preview)")
    seconds = sum(length for _, _, length in PREVIEW)
    print(f"Wrote {OUT_PREVIEW.relative_to(ROOT)} ({seconds:.1f} s, {OUT_PREVIEW.stat().st_size / 1e6:.1f} MB)")


def main():
    preview_only = "--preview-only" in sys.argv[1:]
    script = json.loads(SCRIPT.read_text(encoding="utf-8"))
    timing = {s["id"]: s for s in json.loads((WORK / "timing.json").read_text(encoding="utf-8-sig"))["segments"]}
    fps = int(script["fps"])
    segments = script["segments"]
    measure = ImageDraw.Draw(Image.new("RGB", (8, 8)))

    def frames_of(segment):
        capture = segment["capture"]
        source = capture.split(":", 1)[1] if capture.startswith("reuse:") else segment["id"]
        return sorted((WORK / "frames" / source).glob("*.png")) if capture != "none" else []

    start_frames = sorted((WORK / "frames" / "start").glob("*.png"))
    start_image = Image.open(start_frames[0]).convert("RGB") if start_frames else None

    # Plan: duration of each segment and the narration's start inside it.
    plan, t = [], 0.0
    for segment in segments:
        narration = timing[segment["id"]]["seconds"]
        files = frames_of(segment)
        captured = len(files) / fps if segment["capture"] in ("motion", "timelapse") else 0.0
        lead = 0.4
        tail = 2.0 if segment["id"] == "end" else (1.0 if segment["id"] == "title" else 0.6)
        duration = max(lead + narration + tail, captured)
        plan.append((segment, files, t, duration, lead, narration))
        t += duration
    total = t

    # Audit F124: never encode a guide from an incomplete capture (the encoder would hold the last frame or draw an
    # empty one). Every filmed segment needs 00000.png .. N-1 without gaps; a motion segment films its narration
    # plus 10 frames (RUE.Runtime.VideoTour). Time-lapses end at the touchdown, so only their gaps are checked.
    problems = []
    for segment, files, _, _, _, narration in plan:
        capture = segment["capture"]
        if capture == "none":
            continue
        source = capture.split(":", 1)[1] if capture.startswith("reuse:") else segment["id"]
        names = [f.name for f in files]
        if not names:
            problems.append(f"{segment['id']}: no frames in frames/{source}/")
            continue
        if names != [f"{k:05d}.png" for k in range(len(names))]:
            problems.append(f"{segment['id']}: frames/{source}/ is not 00000.png to {len(names) - 1:05d}.png without gaps")
        wanted = math.ceil(narration * fps) + 10
        if capture == "motion" and len(names) < wanted:
            problems.append(f"{segment['id']}: {len(names)} frames, the narration needs {wanted}")
    if problems:
        raise SystemExit("Incomplete capture; film the tour again (Tools/Guide/README.md step 3):\n  " + "\n  ".join(problems))
    if preview_only:
        if not OUT_VIDEO.is_file():
            raise SystemExit(f"{OUT_VIDEO.relative_to(ROOT)} not found: run without --preview-only first")
        write_preview(plan)
        return 0

    # Audio track.
    audio = numpy.zeros(int(math.ceil(total * SAMPLE_RATE)) + SAMPLE_RATE, dtype=numpy.int32)
    for segment, _, start, _, lead, _ in plan:
        clip = read_wav(WORK / "audio" / f"{segment['id']}.wav").astype(numpy.int32)
        at = int((start + lead) * SAMPLE_RATE)
        audio[at:at + len(clip)] += clip
    audio_path = WORK / "narration_track.wav"
    with wave.open(str(audio_path), "wb") as handle:
        handle.setnchannels(1)
        handle.setsampwidth(2)
        handle.setframerate(SAMPLE_RATE)
        handle.writeframes(numpy.clip(audio, -32768, 32767).astype(numpy.int16).tobytes())

    # Subtitles: cues share the narration time in proportion to their length.
    srt, cue_plan = [], {}
    for segment, _, start, _, lead, narration in plan:
        # "subtitle" overrides the spoken text where it is spelled for the voice (e.g. "dot exe").
        parts = cues(segment.get("subtitle", segment["narration"]), measure)
        weights = [len(p) for p in parts]
        acc, timed = start + lead, []
        for part, weight in zip(parts, weights):
            length = narration * weight / sum(weights)
            timed.append((acc, acc + length, part))
            acc += length
        cue_plan[segment["id"]] = timed
        for begin, end, part in timed:
            srt.append(f"{len(srt) + 1}\n{srt_time(begin)} --> {srt_time(end)}\n{part}\n")
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    OUT_SRT.write_text("\n".join(srt), encoding="utf-8")

    # Video frames piped into ffmpeg.
    command = ["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H + BAND}", "-r", str(fps), "-i", "-",
               "-i", str(audio_path), "-c:v", "libx264", "-preset", "medium", "-crf", "21", "-pix_fmt", "yuv420p",
               "-c:a", "aac", "-b:a", "128k", "-shortest", "-movflags", "+faststart", str(OUT_VIDEO)]
    encoder = subprocess.Popen(command, stdin=subprocess.PIPE)
    count = len(segments)
    written = 0
    cache = {}
    for index, (segment, files, start, duration, lead, narration) in enumerate(plan, start=1):
        frames_here = int(round(duration * fps))
        if segment["id"] == "title":
            base_static = title_card(start_image)
        elif segment["id"] == "end":
            base_static = reference_card(start_image)
        else:
            base_static = None
        for k in range(frames_here):
            now = start + k / fps
            if base_static is not None:
                frame = base_static
            else:
                path = files[min(k, len(files) - 1)] if files else None
                if path is None:
                    frame = Image.new("RGB", (W, H), NAVY)
                else:
                    if path not in cache:
                        cache.clear()
                        cache[path] = Image.open(path).convert("RGB").resize((W, H))
                    frame = cache[path]
                frame = overlay(frame, segment, k / max(frames_here - 1, 1))
            text = next((part for begin, end, part in cue_plan[segment["id"]] if begin <= now < end + 0.25), "")
            canvas = Image.new("RGB", (W, H + BAND), NAVY)
            canvas.paste(frame, (0, 0))
            canvas.paste(band(text, CHAPTERS.get(segment["id"], ""), index, count, now / total), (0, H))
            if k < 6:  # short fade in from black at each chapter
                canvas = Image.blend(Image.new("RGB", canvas.size, (0, 0, 0)), canvas, (k + 1) / 7.0)
            encoder.stdin.write(canvas.tobytes())
            written += 1
        print(f"{index:2d}/{count} {segment['id']:<14} {duration:5.1f} s ({len(files)} captured frames)", flush=True)
    encoder.stdin.close()
    if encoder.wait() != 0:
        raise SystemExit("ffmpeg failed")
    print(f"Wrote {OUT_VIDEO.relative_to(ROOT)} ({written} frames, {total:.1f} s, {OUT_VIDEO.stat().st_size / 1e6:.1f} MB) and {OUT_SRT.relative_to(ROOT)}")
    write_preview(plan)
    return 0


if __name__ == "__main__":
    sys.exit(main())
