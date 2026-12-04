"""PNG frames -> mp4:  frames_to_video.py <frames_dir> <out.mp4> [fps]"""
import sys
from pathlib import Path
import cv2

frames = sorted(Path(sys.argv[1]).glob("*.png"))
fps = float(sys.argv[3]) if len(sys.argv) > 3 else 30.0
first = cv2.imread(str(frames[0]))
out = cv2.VideoWriter(sys.argv[2], cv2.VideoWriter_fourcc(*"avc1"), fps, (first.shape[1], first.shape[0]))
for f in frames:
    out.write(cv2.imread(str(f)))
out.release()
print(sys.argv[2], len(frames), "frames")
