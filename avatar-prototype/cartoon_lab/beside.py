import sys; from character import *
sys.path.insert(0,str(ROOT/"tools")); import render_device_avatar as r
a=ROOT/"out/mac_app/avatars/IMG_1183_own_teeth/avatar"; S=(760,860)
def real(yaw,d,ty,w={}):
    t=r.job_text(a,"ofis",S[0],[(yaw,w)],"gercekci").replace(f"size {S[0]} {S[0]}",f"size {S[0]} {S[1]}"); L=t.split("\n"); i=next(k for k,l in enumerate(L) if l.startswith("turn")); L.insert(i,f"camera 85 {d} 2 0 {ty} 0.02")
    (OUT/"b.job").write_text("\n".join(L)); subprocess.run([str(ROOT/"filament_renderer/filament_render"),str(OUT/"b.job"),str(OUT/"b.rgba")],check=True,capture_output=True); return np.fromfile(OUT/"b.rgba",np.uint8).reshape(S[1],S[0],4)[...,:3]
if __name__=="__main__":
    V=[(0,1.25,.015),(35,1.25,.015),(-60,1.25,.015)]; h=Hero(a); px=h.scene("beside").draw(V,S); save(np.concatenate([np.stack([real(*v) for v in V]),px]),"yanyana.jpg",3)
