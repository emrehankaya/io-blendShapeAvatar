"""Our own scan of a head put in the form of an Object Capture folder, so that tools/avatar_from_video.py takes it (README, "3B model telefonda: kendi yöntemimiz").

    scan_model.py <frames.pack> <cameras.pack of core/build/cameras_cli> <out folder> <work folder>
"""
import sys, json, subprocess, numpy as np, cv2
from pathlib import Path
sys.path.insert(0,'.'); from avatarproto.pack import read_pack, write_pack
fr,cam,folder,work=sys.argv[1:5]; folder=Path(folder); (folder/'model').mkdir(parents=True,exist_ok=True)
a=read_pack(fr); c=read_pack(cam); f,cx,cy,k1=[float(x) for x in c['lens']]; P=c['pose'].reshape(-1,3,4); names=json.load(open(fr+'.json')); head=c['points']; ce=head[c['points'][:,2]>-9].mean(0)
# how far up the camera looks at the face: the camera's place against the head, template axes
eyes=np.array([-p[:,:3].T@p[:,3] for p in P])
up=np.degrees(np.arcsin((eyes-ce)[:,2]/np.linalg.norm(eyes-ce,axis=1))); print('camera height, degrees:',np.sort(up.round())[:6],np.sort(up.round())[-4:])
ok=np.nonzero((c['placed']>0.5)&(up>-32))[0]; print(len(ok),'frames used')
K=np.array([[f,0,cx],[0,f,cy],[0,0,1]]); D=np.array([k1,0,0,0.]); ims=[cv2.undistort(a['rgb'][i],K,D) for i in ok]; ms=[cv2.undistort(a['mask'][i],K,D) for i in ok]
s=0.5; write_pack(folder/'views.pack',{'rgb':np.stack([cv2.resize(i,None,fx=s,fy=s,interpolation=cv2.INTER_AREA) for i in ims]),'mask':np.stack([cv2.resize(m,None,fx=s,fy=s,interpolation=cv2.INTER_NEAREST) for m in ms]),
  'K':np.tile(np.array([f*s,f*s,(cx+.5)*s-.5,(cy+.5)*s-.5],np.float32),(len(ok),1)),'pose':P[ok].astype(np.float32)})
print(subprocess.run(['core/build/scan_cli',str(folder/'views.pack'),str(folder/'mesh.pack'),'5','3','5','2','170','0'],capture_output=True,text=True).stdout.strip())
m=read_pack(folder/'mesh.pack'); v=m['positions'].astype(float); n=m['normals'].astype(float); t=m['triangles'].reshape(-1,3).astype(int)
# a texture: two triangles to a small square of the picture; each from the views that see it most squarely, weighed by squareness, at full size
T=4096; cells=(len(t)+1)//2; per=int(np.ceil(np.sqrt(cells))); q=T//per; print(len(t),'triangles,',q,'px a square')
pad=1.0; uv=np.zeros((len(t),3,2)); k=np.arange(len(t)); col=(k//2)%per; row=(k//2)//per; o=np.stack([col*q,row*q],1).astype(float); e=q-1-pad
even=k%2==0; L=np.array([[pad,pad],[e-1.5,pad],[pad,e-1.5]]); U=np.array([[e,e],[pad+1.5,e],[e,pad+1.5]])
uv[even]=o[even][:,None]+L; uv[~even]=o[~even][:,None]+U
yy,xx=np.mgrid[0:q,0:q]; tex=np.full((T,T,3),0,np.uint8)
local=np.stack([xx.ravel(),yy.ravel()],1).astype(float); lower=(local.sum(1)<q-1+0)
def bary(C,p):
    M=np.array([[C[1][0]-C[0][0],C[2][0]-C[0][0]],[C[1][1]-C[0][1],C[2][1]-C[0][1]]]); w=np.linalg.solve(M,(p-C[0]).T).T; return np.column_stack([1-w.sum(1),w])
BL,BU=bary(L,local),bary(U,local)
E=np.array([-P[i][:,:3].T@P[i][:,3] for i in ok]); full=[i.astype(np.float32) for i in ims]
dep=[]                                                    # each view's depth of the mesh, for what is hidden
sys.path.insert(0,'tools')
from avatarproto.render import DrawItem, render, Camera
from hair_from_capture import pose_camera
H,WW=ims[0].shape[:2]
for i in ok:
    M=np.eye(4); M[:3]=P[i]; cw=np.linalg.inv(M)
    r=render([DrawItem(positions=v[t].astype(np.float32),normals=n[t].astype(np.float32),uvs=np.zeros((len(t),3,2),np.float32),tri_ids=np.arange(len(t),dtype=np.float32))],pose_camera(cw,f/2,cx/2,cy/2,WW//2,H//2,.05,3,True),ambient=1.0)
    d=(r.position@P[i][2,:3]+P[i][2,3]); dep.append(np.where(r.mask,d,0).astype(np.float32))
tc=v[t].mean(1); tn=np.cross(v[t[:,1]]-v[t[:,0]],v[t[:,2]]-v[t[:,0]]); tn/=np.linalg.norm(tn,axis=1,keepdims=True)+1e-12
score=np.zeros((len(ok),len(t)),np.float32)
for j,i in enumerate(ok):
    d=E[j]-tc; face=(d/np.linalg.norm(d,axis=1,keepdims=True)*tn).sum(1); z=tc@P[i][2,:3]+P[i][2,3]; x=f*(tc@P[i][0,:3]+P[i][0,3])/z+cx; y=f*(tc@P[i][1,:3]+P[i][1,3])/z+cy
    xi=np.clip((x/2).astype(int),0,WW//2-1); yi=np.clip((y/2).astype(int),0,H//2-1); vis=(dep[j][yi,xi]>0)&(abs(dep[j][yi,xi]-z)<0.004)&(x>4)&(y>4)&(x<WW-5)&(y<H-5)&(ms[j][np.clip(y.astype(int),0,H-1),np.clip(x.astype(int),0,WW-1)]>127)
    score[j]=np.where(vis,np.clip(face,0,1),0)
# spread each view's score over the surface so that neighbours choose alike
from scipy.sparse import coo_matrix
ed=np.sort(np.concatenate([t[:,[0,1]],t[:,[1,2]],t[:,[2,0]]]),1); tri=np.tile(np.arange(len(t)),3); oo=np.lexsort((ed[:,1],ed[:,0])); ed,tri=ed[oo],tri[oo]; same=(ed[1:]==ed[:-1]).all(1); x1,x2=tri[:-1][same],tri[1:][same]
A=coo_matrix((np.ones(2*len(x1),np.float32),(np.r_[x1,x2],np.r_[x2,x1])),shape=(len(t),len(t))).tocsr(); cnt=np.asarray(A.sum(1)).ravel()+1
# the frames' brightness brought to one: each frame's gain (by channel) from the triangles two frames both see squarely
C=np.zeros((len(ok),len(t),3),np.float32)
for j,i in enumerate(ok):
    z=tc@P[i][2,:3]+P[i][2,3]; x=f*(tc@P[i][0,:3]+P[i][0,3])/z+cx; y=f*(tc@P[i][1,:3]+P[i][1,3])/z+cy
    soft=cv2.GaussianBlur(full[j],(0,0),6); C[j]=soft[np.clip(y.astype(int),0,H-1),np.clip(x.astype(int),0,WW-1)]
front=int(np.argmax([score[j].sum() * (1 if (abs(np.degrees(np.arctan2(E[j][0]-ce[0],-(E[j][1]-ce[1]))))<12 and abs(np.degrees(np.arcsin((E[j]-ce)[2]/np.linalg.norm(E[j]-ce))))<18) else .3) for j in range(len(ok))]))
rows,rhs=[],[]
for j in range(len(ok)):
    for q_ in range(j):
        b=(score[j]>.6)&(score[q_]>.6)&(C[j].min(1)>25)&(C[q_].min(1)>25)
        if b.sum()>300:
            r=np.zeros(len(ok)); r[j]=1; r[q_]=-1; k_=min(b.sum(),4000)**.5; rows.append(r*k_); rhs.append(np.median(np.log(C[q_][b])-np.log(C[j][b]),0)*k_)
r=np.zeros(len(ok)); r[front]=1e3; rows.append(r); rhs.append(np.zeros(3)); rows+=list(np.eye(len(ok))*5); rhs+=[np.zeros(3)]*len(ok)
gain=np.exp(np.linalg.lstsq(np.array(rows),np.array(rhs),rcond=None)[0]).astype(np.float32); print('gains %.2f..%.2f, front frame %s'%(gain.min(),gain.max(),names[ok[front]])); full=[np.clip(full[j]*gain[j],0,255) for j in range(len(ok))]
# eyes: only frames in which they are as open as usual
lm=a['landmarks'][ok]; op=lambda l,u,d,x,y:np.linalg.norm(l[:,u]-l[:,d],axis=1)/np.linalg.norm(l[:,x]-l[:,y],axis=1)
o_=(op(lm,159,145,33,133)+op(lm,386,374,362,263))/2; shut=o_<np.percentile(o_,60)
from avatarproto.templates import binding_cache,get_template; from avatarproto.binding import load_or_build_binding
bp=load_or_build_binding(get_template('ict'),binding_cache('ict')).positions(get_template('ict'),head); eyeat=[bp[[33,133]].mean(0),bp[[362,263]].mean(0)]
neareye=np.min([np.linalg.norm(tc-e_,axis=1) for e_ in eyeat],0)<.03
for j in np.nonzero(shut)[0]: score[j][neareye]*=0.05
# on the front of the face the front frame leads: eyes, brows and mouth from one picture
lead=(abs((tc-ce)[:,0])<.055)&(tn[:,1]<-.35); score[front][lead]=np.where(score[front][lead]>.25,1.6,score[front][lead])
w=np.where(score>0.2,score**12,0)
for _ in range(12): w=((A@w.T).T+w)/cnt
w*=score>0.05; w=np.where(w>=0.45*w.max(0,keepdims=True),w,0); W0=w.sum(0); w/=np.maximum(W0,1e-12)
acc=np.zeros((len(t),q*q,3),np.float32) if len(t)*q*q*12<9e9 else None
pos=np.where(even[:,None,None],np.einsum('pk,tkd->tpd',BL,v[t]),0)+np.where(~even[:,None,None],np.einsum('pk,tkd->tpd',BU,v[t]),0) if len(t)*q*q*24<14e9 else None
for j,i in enumerate(ok):
    use=np.nonzero(w[j]>0.01)[0]
    for part in np.array_split(use,max(1,len(use)//15000+1)):
        X=pos[part]; z=X@P[i][2,:3]+P[i][2,3]; x=f*(X@P[i][0,:3]+P[i][0,3])/z+cx; y=f*(X@P[i][1,:3]+P[i][1,3])/z+cy
        acc[part]+=w[j,part][:,None,None]*cv2.remap(full[j],x.astype(np.float32),y.astype(np.float32),cv2.INTER_LINEAR,borderMode=cv2.BORDER_REPLICATE).reshape(len(part),q*q,3)
for tri_i in range(len(t)):
    r0,c0=row[tri_i]*q,col[tri_i]*q; mk=(lower if even[tri_i] else ~lower).reshape(q,q); block=tex[r0:r0+q,c0:c0+q]; block[mk]=np.clip(acc[tri_i].reshape(q,q,3)[mk],0,255)
seen=W0>0; print('%.0f%% of the triangles seen'%(100*seen.mean()))
keep=np.nonzero(seen)[0]; t2=t[keep]; used=np.unique(t2); mp=np.full(len(v),-1); mp[used]=np.arange(len(used))
name='own'; cv2.imwrite(str(folder/'model'/'own_tex0.png'),tex[...,::-1])
with open(folder/'model'/'own.obj','w') as h:
    h.write('mtllib own.mtl\n'); h.writelines('v %.6f %.6f %.6f\n'%tuple(p) for p in v[used]); h.writelines('vt %.6f %.6f\n'%((a_+.5)/T,1-(b_+.5)/T) for a_,b_ in uv[keep].reshape(-1,2)); h.write('usemtl m\n')
    h.writelines('f %d/%d %d/%d %d/%d\n'%(mp[x[0]]+1,3*i_+1,mp[x[1]]+1,3*i_+2,mp[x[2]]+1,3*i_+3) for i_,x in enumerate(t2))
open(folder/'model'/'own.mtl','w').write('newmtl m\nmap_Kd own_tex0.png\n')
json.dump({'poses':[{'file':names[i],'matrix':(np.linalg.inv(np.vstack([P[i],[0,0,0,1]]))@np.diag([1,-1,-1,1.])).tolist()} for i in ok]},open(folder/'poses.json','w'))
