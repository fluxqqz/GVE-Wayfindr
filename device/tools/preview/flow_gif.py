# Turn the frames from flow.exe (out/flow/<ms>.ppm) into one GIF played at 5x speed, then delete the frames.
# usage: python -I flow_gif.py out/flow out/flow.gif
import os, sys
from PIL import Image

src, out = sys.argv[1:3]
SPEED = 5
names = sorted(f for f in os.listdir(src) if f.endswith(".ppm"))
times = [int(f[:-4]) for f in names]
frames, durations = [], []
for i, f in enumerate(names):
    img = Image.open(os.path.join(src, f)).convert("RGB")
    hold = (times[i + 1] - times[i]) if i + 1 < len(times) else 2000
    if frames and img.tobytes() == frames[-1].tobytes():
        durations[-1] += hold  # same picture as before: show the earlier one longer
        continue
    frames.append(img)
    durations.append(hold)
durations = [max(20, round(d / SPEED / 10) * 10) for d in durations]  # GIF delays are in 10 ms steps
frames[0].save(out, save_all=True, append_images=frames[1:], duration=durations, loop=0, optimize=True)
for f in names:
    os.remove(os.path.join(src, f))
print(f"{out}: {len(frames)} frames, {sum(durations) / 1000:.0f} s, {os.path.getsize(out) // 1024} KB")
