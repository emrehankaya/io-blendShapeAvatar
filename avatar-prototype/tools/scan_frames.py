"""The frames our own 3D scan starts from: those with a face, spread over the head's turns, with landmarks and head masks (README, "3B model telefonda: kendi yöntemimiz").

    scan_frames.py <work folder of tools/mac_make_avatar.py> <frames.pack> <how many> <scale>
"""
import sys, json, numpy as np, cv2, glob
sys.path.insert(0,'.'); from avatarproto.pack import write_pack; from avatarproto.landmarks import detect_face
W,out,n,scale=sys.argv[1],sys.argv[2],int(sys.argv[3]),float(sys.argv[4])
info={f['file']:f for f in json.load(open(W+'/frames/frames.json'))['frames']}
import mediapipe as mp
from mediapipe.tasks.python import vision; from mediapipe.tasks.python.core.base_options import BaseOptions
lm=vision.FaceLandmarker.create_from_options(vision.FaceLandmarkerOptions(base_options=BaseOptions(model_asset_path='ios-capture/Resources/face_landmarker.task'),num_faces=1,output_facial_transformation_matrixes=True,min_face_detection_confidence=.3,min_face_presence_confidence=.3))
got=[]
for f in sorted(glob.glob(W+'/frames/f_*.jpg')):
    im=cv2.imread(f)[...,::-1]; r=lm.detect(mp.Image(image_format=mp.ImageFormat.SRGB,data=np.ascontiguousarray(im)))
    if not r.face_landmarks: continue
    m=np.array(r.facial_transformation_matrixes[0])[:3,:3]
    pts=np.array([[p.x*im.shape[1],p.y*im.shape[0]] for p in r.face_landmarks[0]],np.float32)
    got.append((f,m,pts,info[f.split('/')[-1]]['sharpness']))
print(len(got),'frames with a face')
D=np.array([g[1][:,2] for g in got]); pick=[int(np.argmax(D[:,2]))]; d=np.linalg.norm(D-D[pick[0]],axis=1)
while len(pick)<min(n,len(got)): i=int(d.argmax()); pick.append(i); d=np.minimum(d,np.linalg.norm(D-D[i],axis=1))
pick=sorted(pick); ims=[]; ms=[]; ls=[]
for i in pick:
    f,_,pts,_=got[i]; im=cv2.imread(f)[...,::-1]; m=cv2.imread(f.replace('/f_','/masks/f_').replace('.jpg','.png'),0)
    k=cv2.connectedComponentsWithStats((m>127).astype(np.uint8)); m=((k[1]==1+k[2][1:,4].argmax())*255).astype(np.uint8)
    if scale!=1: im=cv2.resize(im,None,fx=scale,fy=scale,interpolation=cv2.INTER_AREA); m=cv2.resize(m,(im.shape[1],im.shape[0]),interpolation=cv2.INTER_NEAREST)
    ims.append(im); ms.append(m); ls.append((pts+.5)*scale-.5)
write_pack(out,{'rgb':np.stack(ims).astype(np.uint8),'mask':np.stack(ms),'landmarks':np.stack(ls).astype(np.float32)})
json.dump([got[i][0].split('/')[-1] for i in pick],open(out+'.json','w'))
