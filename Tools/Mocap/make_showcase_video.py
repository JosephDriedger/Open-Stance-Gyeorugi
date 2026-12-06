"""Record the captured-footwork showcase in the game and encode it as an MP4 with its captions.

    py -I Tools/Mocap/make_showcase_video.py [--record] [--falls] [--match [--split]] [--no-captions] [--out Saved/Videos/Mocap_Showcase.mp4]

--match records os.PlayShowcase match: a real two-fighter match driven by both pads that throws every technique in the
move table at least once, with the footwork, guards, defences and each kind of knockdown, to Saved/Videos/Match_Showcase.mp4
(Tools/Mocap/check_showcase_motion.py then checks it for joints jumping between frames).

--falls records os.PlayShowcase falls instead (head kicks, then a knockdown and get-up on each fighter) to Saved/Videos/Falls_Showcase.mp4.

--record runs the game offscreen (L_TrainingDojang, 1920x1080, a fixed 60 fps with -benchmark, every frame dumped with
-dumpmovie) with `os.PlayShowcase quit`, which plays a match opening and a scripted Chung through the captured clips
and quits when it ends. Without it the last recording is encoded again.

The frames (Saved/Screenshots/WindowsEditor/MovieFrame#####.png) are numbered by engine frame, as is each line of
Saved/Logs/MocapShowcase.log, so the `Showcase caption:` lines give each caption's first frame; the captions are
burnt in at the bottom. Needs imageio-ffmpeg (py -m pip install imageio-ffmpeg).
"""
import argparse
import re
import shutil
import subprocess
from pathlib import Path

import imageio_ffmpeg

ROOT = Path(__file__).resolve().parents[2]
EDITOR = 'C:/UE_5.8.0/Engine/Binaries/Win64/UnrealEditor.exe'
FRAMES = ROOT / 'Saved/Screenshots/WindowsEditor'
LOG = ROOT / 'Saved/Logs/MocapShowcase.log'
FPS = 60


def record(track=''):
    shutil.rmtree(FRAMES, ignore_errors=True)
    # -ResX/-ResY alone are not enough: the saved GameUserSettings (a 1280x720 desired size and sg.ResolutionQuality=0
    # from the options menu) shrank the offscreen viewport to 888x500 and rendered it at the lowest screen percentage,
    # so the recording came out blurred and jagged. The console commands force a full 1920x1080 at 100%.
    cmd = [EDITOR, str(ROOT / 'OpenStance.uproject'), '/Game/Maps/L_TrainingDojang', '-game', '-RenderOffscreen',
           '-ResX=1920', '-ResY=1080', '-windowed', f'-benchmark', f'-fps={FPS}', '-dumpmovie', '-nosound', '-unattended',
           f'-log={LOG.name}',
           ('-ExecCmds=r.setres 1920x1080w,sg.ResolutionQuality 100,r.ScreenPercentage 100,'
            f'os.PlayShowcase {track} quit').replace('  ', ' ')]
    subprocess.run(cmd, timeout=3 * 3600, check=False)   # 1080p frame dumps run ~4 fps: a full match takes ~40 min


def frame_size(png):
    """(width, height) from a PNG's IHDR chunk."""
    with open(png, 'rb') as f:
        head = f.read(24)
    return int.from_bytes(head[16:20], 'big'), int.from_bytes(head[20:24], 'big')


def captions():
    """(engine frame, caption) in order; the log prefix shows the frame counter modulo 1000, so it is unwrapped."""
    out = []
    for line in LOG.read_text(encoding='utf-8', errors='replace').splitlines():
        m = re.match(r'\[[^\]]*\]\[\s*(\d+)\]LogOpenStanceCombat: Display: Showcase caption: (.*)$', line)
        if m:
            out.append((int(m.group(1)), m.group(2).strip()))
        m = re.match(r'\[[^\]]*\]\[\s*(\d+)\]LogOpenStanceCombat: Display: os.PlayShowcase finished', line)
        if m:
            out.append((int(m.group(1)), None))
    base, prev, unwrapped = 0, -1, []
    for f, text in out:
        if f + base < prev:
            base += 1000 * ((prev - f - base) // 1000 + 1)
        prev = f + base
        unwrapped.append((prev, text))
    return unwrapped


def ts(frame):
    s = frame / FPS
    return f'{int(s // 3600)}:{int(s % 3600 // 60):02d}:{s % 60:05.2f}'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--record', action='store_true')
    ap.add_argument('--falls', action='store_true', help='the head kicks and knockdowns track (os.PlayShowcase falls)')
    ap.add_argument('--match', action='store_true', help='a real two-fighter match covering every technique (os.PlayShowcase match)')
    ap.add_argument('--split', action='store_true', help='with --match: played as 1P vs 2P on the split screen')
    ap.add_argument('--out', default=None)
    ap.add_argument('--no-captions', action='store_true',
                    help='encode the clean picture; the .ass is still written, for cutting the footage by caption')
    a = ap.parse_args()
    a.out = a.out or str(ROOT / ('Saved/Videos/Match_Showcase.mp4' if a.match else 'Saved/Videos/Falls_Showcase.mp4' if a.falls
                                 else 'Saved/Videos/Mocap_Showcase.mp4'))
    if a.record:
        record(('match split' if a.split else 'match') if a.match else 'falls' if a.falls else '')
    frames = sorted(FRAMES.glob('MovieFrame*.png'))
    if not frames:
        raise SystemExit('no frames: run with --record')
    size = frame_size(frames[-1])
    if size != (1920, 1080):
        raise SystemExit(f'frames are {size[0]}x{size[1]}, not 1920x1080: the viewport did not take the resolution')
    first = int(frames[0].stem[len('MovieFrame'):])
    caps = captions()
    # the showcase holds its first step until shaders and textures are ready (grey default materials until then): the
    # video starts at its first caption
    if caps and caps[0][0] > first:
        frames = [f for f in frames if int(f.stem[len('MovieFrame'):]) >= caps[0][0]]
        first = caps[0][0]
    ass = ['[Script Info]', 'ScriptType: v4.00+', 'PlayResX: 1920', 'PlayResY: 1080', '',
           '[V4+ Styles]',
           'Format: Name, Fontname, Fontsize, PrimaryColour, OutlineColour, BackColour, Bold, BorderStyle, Outline, Shadow, Alignment, MarginV',
           'Style: Cap,Arial,44,&H00FFFFFF,&H00000000,&H80000000,1,3,8,0,2,60', '',
           '[Events]', 'Format: Layer, Start, End, Style, Text']
    for (f0, text), (f1, _) in zip(caps, caps[1:] + [(first + len(frames), None)]):
        if text:
            ass.append(f'Dialogue: 0,{ts(f0 - first)},{ts(f1 - first)},Cap,{text}')
    sub = ROOT / 'Saved/Videos/Mocap_Showcase.ass'
    sub.parent.mkdir(parents=True, exist_ok=True)
    sub.write_text('\n'.join(ass) + '\n', encoding='utf-8')
    out = Path(a.out)
    # ffmpeg's subtitles filter wants the path with the drive colon escaped
    sub_arg = str(sub).replace('\\', '/').replace(':', r'\:')
    cmd = [imageio_ffmpeg.get_ffmpeg_exe(), '-y', '-framerate', str(FPS), '-start_number', str(first),
           '-i', str(FRAMES / 'MovieFrame%05d.png')] + ([] if a.no_captions else ['-vf', f"subtitles='{sub_arg}'"]) + [
           '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-crf', '18', str(out)]
    subprocess.run(cmd, check=True)
    print(out, len(frames), 'frames', f'{len(frames) / FPS:.1f}s', len([c for c in caps if c[1]]), 'captions')


if __name__ == '__main__':
    main()
