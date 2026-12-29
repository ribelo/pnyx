#!/usr/bin/env bash
# Private until daily-driver sign-off. Run from a checkout with ffmpeg, ffprobe and python3.
set -euo pipefail
umask 077
cd "$(dirname "$0")/.."
out="${MR_ROBOT_SCRATCH:?private scratch directory required}/bleed-m29-launch-pack"
mkdir -p "$out"
if [[ ${1:-} != --assemble ]]; then
    nix develop --accept-flake-config -c bash -lc 'export TMPDIR=/tmp BLOOD_TOOLCHAIN=local && blood check && blood build --opt 3 bleed.main -o "$MR_ROBOT_SCRATCH/bleed-m29-launch-pack/bleed-opt"'
    "$out/bleed-opt" demo --out "$out" --preset visceral --width 1920 --height 1080 --fps 60
fi
export BASE_SHA=$(git rev-parse HEAD)
export SOURCE_SHA=$(cat demo.blood main.blood | sha256sum | cut -d' ' -f1)
cd "$out"
python3 - <<'PY'
import hashlib, json, os, subprocess
from pathlib import Path

def ffmpeg(*args):
    subprocess.run(['ffmpeg', '-v', 'error', '-y', *args], check=True)

def inspect(name, sheet, frames):
    fields = 'stream=codec_name,width,height,pix_fmt,r_frame_rate,avg_frame_rate,nb_read_frames,duration,bit_rate'
    data = subprocess.check_output(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-count_frames',
                                    '-show_entries', fields, '-of', 'json', name])
    v = json.loads(data)['streams'][0]
    count = int(v['nb_read_frames'])
    if not (v['codec_name'] == 'h264' and v['pix_fmt'] == 'yuv420p' and (v['width'], v['height']) == (1920, 1080)
            and v['avg_frame_rate'] == v['r_frame_rate'] == '60/1' and count == frames and count >= 120):
        raise SystemExit(f'{name}: unexpected video stream {v}')
    vf = f"select='eq(n,round(floor(n*12/{count})*{count}/12+{count}/24))',scale=480:270:flags=lanczos,tile=4x3"
    ffmpeg('-i', name, '-vf', vf, '-frames:v', '1', '-q:v', '2', sheet)
    if not Path(sheet).is_file():
        raise SystemExit(f'Missing sheet {sheet}')
    v.update(path=name, frames=count, bytes=Path(name).stat().st_size, sha256=hashlib.sha256(Path(name).read_bytes()).hexdigest())
    print(name, v['width'], v['height'], v['avg_frame_rate'], count, v['duration'], v['bytes'])
    return v

summary = json.loads(Path('demo-summary.json').read_text())
if summary['gpu'] != 'NVIDIA GeForce RTX 5070 Ti' or summary['acts_passed'] != 5 or len(summary['clips']) != 5:
    raise SystemExit('Expected five RTX clips')
acts = [Path(c['path']).name for c in summary['clips']]
sheets = [f'act{i}-sheet.jpg' for i in range(1, 6)] + ['flagship-sheet.jpg']
clips = [inspect(name, sheets[i], summary['clips'][i]['frames']) for i, name in enumerate(acts)]
Path('concat.txt').write_text(''.join(f'file {name}\n' for name in acts))
master = 'bleed-flagship-1080p60.mp4'
ffmpeg('-f', 'concat', '-safe', '0', '-i', 'concat.txt', '-c', 'copy', '-movflags', '+faststart', master)
reel = inspect(master, sheets[-1], sum(c['frames'] for c in clips))
summary['images'] = [Path(p).name for p in summary['images']]
for c in summary['clips']:
    c['path'] = Path(c['path']).name
manifest = dict(private_hold=True, notice='Private until explicit daily-driver sign-off. Do not publish.',
                actors='In-process Wayland clients; World suspension via RPC with a file-backed cgroup fixture.',
                git_sha=os.environ['BASE_SHA'], demo_main_sha256=os.environ['SOURCE_SHA'], gpu=summary['gpu'],
                resolution=[1920, 1080], fps=60, preset=summary['preset'], summary=summary, clips=clips, master=reel,
                keyframes=summary['images'], contact_sheets=sheets)
Path('manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
PY
