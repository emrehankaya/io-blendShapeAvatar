"""film.py <avatar folder> <out.mp4> [--still] [<wav>...] (without sounds: two of the app's clips) : the hero speaking, moved by the project's own speech code; the camera swings, the head turns on the neck."""
from beside import *
import json
def speech(wav, fps=30):
    names=(ROOT/"assets/core/render_ict/blendshapes.txt").read_text().split(); out=OUT/"_s.pack"; st=ROOT/"assets/core/render_ict"
    subprocess.run([str(x) for x in (ROOT/"core/build/speech_cli",ROOT/"assets/core/speech_model.pack",wav,st/"blendshapes.txt",out,"-",st/"rig.txt",ROOT/"config/speech_model.txt")],check=True,capture_output=True); p=read_pack(out); out.unlink()
    o=np.argsort(p["control_clip_times"]); T=p["control_clip_times"][o]; t=np.arange(int(T[-1]*fps))/fps; return np.stack([np.interp(t,T,p["control_weights"][o,k]) for k in range(len(names))],1),names
if __name__=="__main__":
    from avatar_video import EXPRESSIONS, swell
    a=[x for x in sys.argv[1:] if x!="--still"]; folder=Path(a[0]); out=Path(a[1]); wavs=[Path(w) for w in a[2:]] or [ROOT/"ios-capture/Resources"/f"{c}.wav" for c in ("03_Chirp3-HD-Sulafat","08_Studio-O")]; W=[]; names=None
    for w in wavs: a,names=speech(w); W.append(a)
    W=np.concatenate(W); n=len(W); t=np.arange(n)/30; col={k:i for i,k in enumerate(names)}
    for s,c,st,g,sh in EXPRESSIONS:
        for k,v in sh.items():
            if k in col: W[:,col[k]]+=v*.9*swell(t,s*n/30,c,st,g)
    W=np.clip(W,0,1); yaw=32*np.sin(2*np.pi*t/9.5); head=np.stack([22*np.sin(2*np.pi*t/7.3+.6),7*np.sin(2*np.pi*t/5.1+1.9),5*np.sin(2*np.pi*t/6.7+.3)],1)
    if "--still" in sys.argv: head*=0
    h=Hero(folder); S=(900,900); snd=out.with_suffix(".wav")
    subprocess.run(["ffmpeg","-y","-loglevel","error"]+[x for w in wavs for x in ("-i",str(w))]+["-filter_complex","".join(f"[{k}:a]" for k in range(len(wavs)))+f"concat=n={len(wavs)}:v=0:a=1",str(snd)],check=True)
    ff=subprocess.Popen(["ffmpeg","-y","-loglevel","error","-f","rawvideo","-pix_fmt","rgb24","-s","900x900","-r","30","-i","-","-i",str(snd),"-c:v","libx264","-pix_fmt","yuv420p","-crf","17","-c:a","aac","-b:a","128k","-shortest",str(out)],stdin=subprocess.PIPE)
    for a in range(0,n,40):
        b=min(a+40,n); P=[{k:float(W[i,col[k]]) for k in names if W[i,col[k]]>1e-4} for i in range(a,b)]
        px=h.scene("film",poses=P,heads=[tuple(head[i]) for i in range(a,b)]).draw([(float(yaw[i]),1.30,.005) for i in range(a,b)],S)
        ff.stdin.write(np.ascontiguousarray(px).tobytes()); print(f"drawn {b} of {n} frames",flush=True)
    ff.stdin.close(); ff.wait(); snd.unlink()
