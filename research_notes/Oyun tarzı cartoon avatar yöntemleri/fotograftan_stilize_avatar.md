# From a person's photo (or realistic 3D face) to a recognisable, animatable cartoon 3D avatar: academic and open-source methods, December 2026

Reading notes for the report writer:
- "Verified" = I opened the paper text, the LICENSE file, or the Hugging Face/GitHub record on 15 Dec 2026. Items marked **[S]** come from a search summary only.
- Code, weights and training-data licences are separated. "No LICENSE" means the GitHub API returned none: by default all rights reserved, so not usable.
- Project constraints: creation fully on the phone, commercial use, ICT-FaceKit Light topology with ARKit-named shapes, Filament (meshes).
- Anything under "Inferences" is my judgement, not a sourced fact.

**Bottom line (inference, argued below).** No published method can be dropped in: none combines photo input, cartoon output, fixed-topology mesh with ARKit shapes, phone-side creation and a commercial licence. The literature does agree on a *recipe*, and all of its pieces can be built cleanly:
1. artist-made cartoon base head(s) in the ICT topology plus an artist-made part library (hair, brows, beard, glasses, eyes);
2. a small person-specific geometry offset, mapped per region rather than added raw;
3. discrete parts chosen by a photo-side classifier/retrieval that is trained or tuned across the photo/cartoon gap;
4. blendshapes made **offline** for the cartoon base, by deformation transfer plus artist clean-up.

---

## 1. Photo to parametric cartoon avatar (predicting parameters/parts of an artist-made character system)

### Takeaway
This is the family that shipped products use, and the only one whose output quality is guaranteed by artists. The central result, repeated in three papers, is that a network trained only on avatar renders fails on real photos; the fix is to turn photo and avatar into a common look *during training*, not at run time. None of the key systems has released code, and several big companies hold patents in this area. The on-device model itself can be tiny (SwiftAvatar's is a ResNet-18).

### Cited Findings

**Comparison**

| Method | How the photo/cartoon gap is bridged | Labels needed | Likeness evaluation and result | Speed | Code / licence |
|---|---|---|---|---|---|
| TOS, Wolf et al. 2017 | Unsupervised: generator and parameter network trained jointly, tied through a learned copy of the avatar engine; frozen face-recognition features | None for photos (1M unlabelled faces); random engine renders | Retrieval among 100,001 faces; human vote vs. professionals | not given | No code found |
| F2P, NetEase 2019 | Optimise parameters through a neural copy of the engine; face-recognition loss + face-segmentation loss | None | Visual; semi-realistic characters only | about 1 Hz per later tests | Only the differentiable mesh renderer is public (Apache-2.0) |
| F2P v2, NetEase 2020 | One-pass network trained with the same self-supervised losses | None | — | ~10^3 Hz reported; "three magnitudes faster" than F2P | as above |
| AgileAvatar, ByteDance 2022 | Photo is first stylised by a GAN into the avatar's look, then matched; relaxed one-hot parts, then a search step | None for photos; 100,000 random renders; 21,522 images for the mapper | Crowd attribute check and 1-of-4 matching; close to manual | not given | None found; patented |
| SwiftAvatar, ByteDance 2023 | Two generators share latent codes, producing (avatar parameters, realistic face) pairs; a small network is trained on the pairs | None; 50,000 / 10,000 random avatars | LPIPS to designer-made avatar; 50-person vote | ~10^2 Hz on a V100 | None found |
| EasyCraft, NetEase, CVPR 2025 | Encoder self-supervised on 5.1M faces of many styles incl. engine renders, then frozen; parameter head trained only on renders | None | 50-person study | not read | None found |
| Snapmoji, Snap, WACV 2026 | Photo to Gaussian "primary avatar" by Gaussian domain adaptation, then diffusion restyle | Large Bitmoji set; synthetic, not real, faces | 27-person study vs DATID-3D | 0.9 s creation; 30–40 fps on iPhone 13 Pro | No repository found |

- **TOS.** Emoji parameters are a binary vector of length 813, VR-avatar parameters 354. — [arXiv 1704.05693](https://arxiv.org/html/1704.05693)
- TOS median rank among 100,001 faces: engine-compliant emoji 3,519, versus 16,311 for emoji made by professional annotators (lower is better). In a side-by-side vote by 20 people TOS was picked 39.53 % of the time over the professionals. Applying a network trained only on renders directly to photos collapsed to a few fixed configurations. — [arXiv 1704.05693](https://arxiv.org/html/1704.05693)
- **F2P.** 264 parameters (male) / 310 (female), 208 of them continuous, the rest discrete (hairstyle, brow style, beard style, lipstick) as one-hot vectors; 50 optimisation iterations. — [arXiv 1909.01064](https://arxiv.org/html/1909.01064)
- F2P v2 states it is three orders of magnitude faster and more robust to pose. — [arXiv 2008.07132](https://arxiv.org/html/2008.07132)
- NetEase's public repositories: a PyTorch mesh renderer under Apache-2.0 — [FuxiCV/pt_mesh_renderer](https://github.com/FuxiCV/pt_mesh_renderer); MeInGame (realistic game face *texture*, not cartoon) under MIT code, but its RGB 3D face dataset requires a signed agreement open only to researchers/faculty, and its demo model is trained on CelebA-HQ. — [FuxiCV/MeInGame](https://github.com/FuxiCV/MeInGame)
- **AgileAvatar**, share of crowd answers that the attribute matches the photo (Table 1). 330 opinions per attribute; 990 matching judgements. — [arXiv 2211.07818](https://arxiv.org/html/2211.07818)

| | beard | face shape | brow | hair colour | hair style | skin tone | pick 1 of 4 |
|---|---|---|---|---|---|---|---|
| F2P | 0.36 | 0.46 | 0.22 | 0.21 | 0.12 | 0.36 | 0.67 |
| CNN trained on renders only | 0.17 | 0.54 | 0.22 | 0.46 | 0.30 | 0.50 | 0.57 |
| Stylise photo, then the same CNN | 0.45 | 0.69 | 0.38 | 0.57 | 0.43 | 0.66 | 0.82 |
| AgileAvatar | 0.82 | 0.94 | 0.88 | 0.82 | 0.72 | 0.82 | 0.92 |
| Expert users, by hand | 0.94 | 0.97 | 0.85 | 0.90 | 0.86 | 0.94 | 0.96 |

- AgileAvatar's stated failures: small-area features such as eye colour are ignored by image losses; strong shadows give wrong skin tone; ethnicity is lost because of the *avatar system itself*, also in manual results. Forcing discrete parts during optimisation did not converge, hence relax-then-search. — [arXiv 2211.07818](https://arxiv.org/html/2211.07818)
- **SwiftAvatar**: ResNet-18 at 224x224; one head for all continuous parameters, one head per discrete part; noise-tolerant loss. LPIPS distance to the designer-made avatar (TikTok engine / Alter engine): renders-only baseline 0.5033 / 0.3962, F2P 0.3562 / 0.3040, F2P v2 0.4466 / 0.2825, SwiftAvatar 0.3110 / 0.2405. Human vote: 59.11 % / 63.68 % chose SwiftAvatar. Limits: lighting shifts colours; random parameter sampling makes odd faces and a long tail. — [arXiv 2301.08153](https://arxiv.org/html/2301.08153)
- The "open" Alter engine used there is archived and under a proprietary SDK agreement. — [facemoji/alter-core](https://github.com/facemoji/alter-core)
- **EasyCraft**: about 400 face-shape, 200+ makeup-texture, 100+ makeup-attribute parameters per engine; 200,000 random samples per engine; encoder pre-training took 2 weeks on 8 A100s. Fidelity score 3.97/5 vs 2.24 (F2P) and 1.67 (F2P v2); preferred 87 % / 11 % / 2 %. Its pre-training images include CelebA, CASIA-WebFace, IMDB-WIKI, AffectNet, Danbooru. — [arXiv 2503.01158](https://arxiv.org/html/2503.01158)
- **Snapmoji**: Gaussian splats driven by 16 MediaPipe weights through linear interpolation; 3 MB per avatar; 92 % of 27 people said its avatars resemble the user better than DATID-3D's. — [arXiv 2503.11978](https://arxiv.org/html/2503.11978), [WACV 2026 PDF](https://openaccess.thecvf.com/content/WACV2026/papers/Chen_Snapmoji_Instant_Generation_of_Animatable_Dual-Stylized_Avatars_WACV_2026_paper.pdf)
- **Make-A-Character 2** (2025): a CNN maps the portrait *directly* to one hairstyle of the asset library, skipping intermediate attributes. — [arXiv 2501.07870](https://arxiv.org/html/2501.07870)
- **CartoonAlive** (2025) outputs 2D Live2D models, not 3D. — [arXiv 2507.17327](https://arxiv.org/html/2507.17327)

**Patents found (claim 1 read on Google Patents; legal status there is only an indication)**

| Patent | Owner | What claim 1 covers, in short |
|---|---|---|
| [US12299799B2](https://patents.google.com/patent/US12299799B2/en) | ByteDance / Lemon | Photo, GAN stylised image, first model gives discrete + continuous parameters, second model renders, compare, update the first model |
| [US12260485B2](https://patents.google.com/patent/US12260485B2/en) | ByteDance / Lemon (same title as above) | GAN that turns a photo into a normalised style image, with a W+ prior |
| [US10607065B2](https://patents.google.com/patent/US10607065B2/en) | Adobe | Photo to parameters by a parameter network, refined by comparison with an image-to-style network's avatar |
| [US10339365B2](https://patents.google.com/patent/US10339365B2/en) | Snap | Landmarks; hair colours, hair texture from colour variation, **hair length/volume by comparing the hair region with landmarks**; then stickers sent in a message to a second user |

### Inferences
- **SwiftAvatar's structure suits this project best**: all the heavy work (generators, pairs) is offline; the phone runs one small classifier. Its exact dual generators are not needed. Equivalent today: render our own part library, obtain photo-like counterparts of those renders, train a small head on the pairs.
- The renders-only CNN result (hair style right 30 % of the time) is a direct warning: do not train on cartoon renders alone and expect selfies to work.
- "Expert by hand" reaches 0.86 on hair style and 0.96 on matching. That is the ceiling set by the *part library*, not by the model. A wide, well-drawn library matters more than a better network, and a manual "change my hair/beard" screen recovers most of the remaining error cheaply.
- Evaluation worth copying: (a) attribute yes/no per part, (b) pick the right person from four avatars, (c) distance to an artist-made avatar for the same person. The eight-person set can do (b) immediately.
- Patent risk is real, not theoretical. A direct classifier/retrieval without a render-compare-update loop stays further from the ByteDance and Adobe claims; measuring hair length against landmarks appears as one *element* of Snap's longer messaging claim. This needs a lawyer, not me.

### Gaps
- No arXiv paper named "PASTA" about photo-to-avatar was found by title search; possibly a different name was meant.
- No 2026 paper was found that does photo to artist-made *cartoon* parameters with a game rig and public code.
- Claims were read only for claim 1, US patents only; no European or Turkish counterparts checked.

---

## 2. Geometry stylisation and 3D caricature: who gives a rigged fixed-topology mesh, who gives NeRF/Gaussians?

### Takeaway
Only the surface-deformation and registration line (LeGO, StyleMM, 3D caricature models, "Animatable 3D Cartoon Faces", SOAP) yields meshes; the GAN/diffusion line gives NeRFs or Gaussians and is unsuitable for Filament. Of the mesh methods, every usable repository is AGPL, unlicensed, or tied to FLAME/non-commercial data. The most relevant paper for us is an older one, Zhou et al. 2016, because it needs only a few artist-made real/cartoon pairs in one topology.

### Cited Findings

**Mesh output**

| Method | Input to output | Fixed topology / expressions | Licence and data |
|---|---|---|---|
| Zhou, Tong, Liu, Guo 2016, "3D Cartoon Face Generation by Local Deformation Mapping" **[S]** | Real 3D face to cartoon 3D face, from a *sparse* set of artist-made pairs | Pairs registered to one topology; mapping learned separately per facial region | Microsoft Research page; no code seen |
| LeGO, CVPR 2024 | Any-topology face mesh + **one** style example to stylised mesh | Desired topology; animatable by 3DMM shapes | Code **AGPL-3.0**; trained on FLAME samples |
| StyleMM, Pacific Graphics 2025 | Text style prompt to a whole stylised 3DMM (shape, expression, texture separate) | Dense correspondence kept | Linked StyleMM repo holds only a README and .gitignore; companion EAS repo has no LICENSE; FLAME/LeGO based |
| Animatable 3D Cartoon Faces, 2023 | Portrait, StyleGAN stylised image, mesh fit | 3DMM topology; 46 expression templates carried over by deformation transfer | Paper CC BY 4.0; no code found |
| SOAP, SIGGRAPH 2025 | Single picture of any style to rigged textured head with eyes and teeth | Registered to FLAME by differentiable rendering | No LICENSE file; README shows an "MIT" badge linking nowhere; depends on FLAME |
| Deep Deformable 3D Caricatures, SIGGRAPH 2022 | Latent/label/handle editing of caricature shapes; fits 2D caricatures | Uniform mesh | **AGPL-3.0**; exemptions need a licence from POSTECH; data 3DCaricShop |
| 3DCaricShop, CVPR 2021 | 2,000 artist-made 3D caricatures, 247 celebrities | Re-topologised to one mesh | Repo without LICENSE; built on WebCaricature images |
| Alive Caricature, CVPR 2018 | 2D caricature to 3D, by extrapolated deformation gradients | Template mesh | Base shapes from FaceWarehouse |
| CaricatureFace, 2021 | 2D caricature to 3D; 7,800 caricatures with meshes | Template mesh | No LICENSE |
| 3D-CariGAN, 2020 | **Photo** to 3D caricature in a PCA space of 5,343 meshes | Fixed mesh | No LICENSE; photos from CelebAMask-HQ (non-commercial), caricatures partly from Pinterest |
| Exemplar-based 3D Portrait Stylization (Han et al. 2021) | Photo + one style picture; landmarks translated, then Laplacian deformation of the 3D face, then texture | 3DMM mesh | no repo checked |

- Zhou et al.: nearest real exemplars are found for the input face and the cartoon is built from their cartoon partners plus a learned mapping of local deformations. — [Microsoft Research page](https://www.microsoft.com/en-us/research/?p=342260), [dblp](https://dblp.org/rec/journals/vc/ZhouTLG16) [S]
- LeGO: — [arXiv 2403.15227](https://arxiv.org/html/2403.15227), [project](https://kwanyun.github.io/lego/), [repo, AGPL-3.0](https://github.com/thoyeony/LeGO_3D_Face_Stylization)
- StyleMM excluded eyeballs in training and re-inserted them by socket position and scale; in an A/B test with 15 people the versions with proper eyeballs were strongly preferred (96.67 % on style fidelity). It also reports self-intersections under strong expressions. — [arXiv 2508.11203](https://arxiv.org/html/2508.11203), [repo](https://github.com/minewet/StyleMM), [EAS](https://github.com/kwanyun/EAS)
- Animatable 3D Cartoon Faces: trained on 73,852 cartoon images; 24 s total on Xeon + TITAN RTX. — [arXiv 2307.01468](https://arxiv.org/html/2307.01468)
- SOAP: multi-view diffusion trained on 24K 3D heads, then optimisation of a FLAME mesh. — [arXiv 2505.05022](https://arxiv.org/html/2505.05022), [repo](https://github.com/TingtingLiao/soap)
- Deep Deformable 3D Caricatures. — [arXiv 2207.14593](https://arxiv.org/html/2207.14593), [repo](https://github.com/ycjungSubhuman/DeepDeformable3DCaricatures)
- 3DCaricShop argues that caricature spaces made by *synthetically exaggerating* ordinary faces are "far from sufficient" for the variety artists produce. — [arXiv 2103.08204](https://arxiv.org/html/2103.08204), [repo](https://github.com/qiuyuda/3DCaricShop)
- Alive Caricature: rotation and scale/shear parts of each deformation are weighted separately; weight 2 on an identity basis exaggerates that person. — [arXiv 1803.06802](https://arxiv.org/html/1803.06802)
- CaricatureFace — [repo](https://github.com/Juyong/CaricatureFace). 3D-CariGAN — [arXiv 2003.06841](https://arxiv.org/html/2003.06841), [repo](https://github.com/qq775193759/3D-CariGAN). Han et al. — [arXiv 2104.14559](https://arxiv.org/html/2104.14559)

**NeRF / Gaussian output (not suitable here)**

| Method | Representation | Licence |
|---|---|---|
| DeformToon3D, ICCV 2023 | NeRF GAN with a style deformation field — [arXiv](https://arxiv.org/html/2309.04410) | S-Lab License, **non-commercial** — [repo](https://github.com/junzhezhang/DeformToon3D) |
| StyleAvatar3D, 2023 | EG3D tri-plane GAN — [arXiv](https://arxiv.org/html/2305.19012) | MIT file, but the repo contains only README and images, no code — [repo](https://github.com/icoz69/StyleAvatar3D) |
| Arc2Avatar, CVPR 2025 | Gaussians tied one-to-one to FLAME vertices; realistic, not cartoon — [arXiv](https://arxiv.org/html/2501.05379) | MIT code, expression code still "coming soon"; FLAME and Arc2Face dependencies — [repo](https://github.com/dimgerogiannis/Arc2Avatar) |
| ToonifyGB, 2025 | Gaussian blendshapes from a stylised *video* — [arXiv](https://arxiv.org/html/2505.10072) | not checked |
| CaricatureGS, Jan 2026 | Curvature-driven exaggeration of a FLAME mesh, rendered as Gaussians; needs multi-view video — [arXiv](https://arxiv.org/html/2601.03319) | not checked |
| Toonify3D, SIGGRAPH 2024 **[S]** | StyleGAN faces with regressed normals, full head, GAN-based expression editing — [SIGGRAPH archive](https://history.siggraph.org/?p=164151) | no code or licence found |

**Stylised hair on a mesh head (new, October 2026)**
- HairDeck makes a hairstyle of separate, artist-like hair cards plus spring-bone chains from one picture, exporting GLB/VRM; about 70 cards on average; 1.33 s per image on an RTX A6000; failure rate 3.5 % on rendered test characters and 10 % on in-the-wild images. Trained on 36,440 VRoid hairstyles; **very short hair and realistic alpha-textured cards are outside its training data**. — [arXiv 2610.40599](https://arxiv.org/html/2610.40599)
- Licence: code and checkpoints Apache-2.0; runs on Apple-silicon Macs; needs DINOv3 and SAM 3 (gated, own licences). — [repo](https://github.com/hyz317/HairDeck). Its training set, CHARM, is tagged GPL-3.0. — [CHARM dataset](https://huggingface.co/datasets/hyz317/CHARM)

### Inferences
- The closest published precedent for our situation is Zhou et al.: a handful of artist-sculpted cartoon versions of real faces, all in one topology, mapped region by region. With ICT topology on both sides the hard registration step disappears. It is simple maths and runs on a phone in milliseconds.
- LeGO/StyleMM confirm the same principle with networks, but AGPL plus FLAME make them reading material only.
- The user rejected the first trial because it warped a *realistic* head. 3DCaricShop's remark supports that: exaggerating real faces does not reproduce what an artist draws. The style must come from a sculpted base.
- HairDeck could serve as an **offline** tool on the Mac to draft long/medium cartoon hairstyles for the library (from artist drawings, not from users' photos). Open points: the GPL tag of its training data, DINOv3/SAM terms, and its weakness on short hair, which matters for many men.

### Gaps
- "ToonAvatar" as a photo-to-mesh method, "DeepDeform" and "SMF" were not located or not examined.
- Full text of Zhou et al. 2016 was not read; how many pairs it needs is unknown to me (the abstract only says sparse).
- No CC0 or permissive artist-made cartoon head in ICT topology was found.

---

## 3. Moving expressions from the realistic rig to a stylised head

### Takeaway
With identical topology, classic deformation transfer is enough, runs offline once per base head, and has an MIT implementation; what remains is artist clean-up of eyelids and lips. Neural riggers are now better than plain transfer on unusual faces, but their weights or data are GPL or non-commercial, and they solve a correspondence problem we do not have.

### Cited Findings

| Method | Needs | Result | Code / weights / data licence |
|---|---|---|---|
| Deformation transfer (Sumner & Popović 2004) | Triangle correspondence | Baseline for all others | Independent implementation **MIT** (its sample models are licensed separately) — [mickare](https://github.com/mickare/Deformation-Transfer-for-Triangle-Meshes); older C version has no LICENSE — [Golevka](https://github.com/Golevka/deformation-transfer) |
| Example-based facial rigging (Li, Weise, Pauly 2010) | Generic rig + a few sculpted expressions of the target | Adapts the whole rig to the examples | ARKit-named re-implementation, notebook, **MIT** — [vasiliskatr](https://github.com/vasiliskatr/example_based_facial_rigging_ARkit_blendshapes) |
| Neural Face Rigging, SIGGRAPH 2023 | Any neutral mesh | FACS-like control of unknown meshes | Code **MIT**; trained on ICT + Multiface; **Multiface is CC BY-NC 4.0** — [repo](https://github.com/dafei-qin/NFR_pytorch), [paper](https://arxiv.org/html/2305.08296), [Multiface](https://github.com/facebookresearch/multiface) |
| Neural Face Skinning, Eurographics 2025 | Any neutral mesh | Per-vertex skinning of a global code, driven by ICT coefficients; shown on stylised heads such as Mery | **GPL-3.0**; checkpoint trained on ICT + Multiface — [repo](https://github.com/chacorp/NFS), [paper](https://arxiv.org/html/2505.22416) |
| RigAnyFace, Roblox, NeurIPS 2025 | Neutral mesh, incl. separate eyeballs | Trained on 96 poses (48 FACS + 48 corrective) of artist-made heads | Project page offers paper and video, no code link — [page](https://wenchao-m.github.io/RigAnyFace.github.io/), [paper](https://arxiv.org/html/2511.18601) |
| OmniFaceRig, Meta, SIGGRAPH Asia 2026 | Static character without mouth interior | Up to 155 shapes + fitted teeth, gums, tongue; 20–30 s on an A100 | Only the dataset (1,345 rigged characters) is released, **FAIR Noncommercial Research License** — [repo](https://github.com/facebookresearch/omnifacerig), [page](https://omnifacerig.github.io/) |
| pixiv, Oct 2026: ARKit/MediaPipe shapes for VRoid faces | VRoid face with 11 labelled parts | All 52 shapes; networks total about 30 MB | Paper CC BY-NC-SA; no code found — [arXiv 2610.35076](https://arxiv.org/html/2610.35076) |
| Local-patch retargeting, Jan 2026 | Video of actor + animated stylised rig | Trains per character from video patches | no code seen — [arXiv 2601.08429](https://arxiv.org/html/2601.08429) |
| AU-Blendshape, ICCV 2025 | Identity mesh | Predicts stylised expression bases | Code MIT; data terms not checked — [repo](https://github.com/wslh852/AUBlendNet) |

- **Direct evidence on simply adding the source's offsets.** pixiv compared plain addition of blendshape deltas with learned methods on anime faces, RMSE in mm: plain addition 0.651, NFR 0.728, NFS 0.310, theirs 0.148. When the target's eyes are larger than the source's, **plain addition does not close the eye**, and the mouth opens too far. — [arXiv 2610.35076](https://arxiv.org/html/2610.35076)
- A patent by Marza Animation Planet describes the known weakness of deformation transfer: it ignores contact, so lids may cross or not shut, and dense areas crumple. Its claim 1 covers adding *virtual triangles* to the linear system; Google lists it as active. — [US9202300B2](https://patents.google.com/patent/US9202300B2/en)
- "Animatable 3D Cartoon Faces" uses hand-made expression templates plus deformation transfer for its cartoon rig, i.e. the same route. — [arXiv 2307.01468](https://arxiv.org/html/2307.01468)
- ICT-FaceKit itself: MIT, unchanged since December 2020. — [repo](https://github.com/USC-ICT/ICT-FaceKit)

### Inferences
- Recommended route: sculpt the cartoon neutral in ICT topology; run deformation transfer for all 55 shapes offline; have the artist correct a short list (eyeBlink, eyeSquint, jawOpen, mouthClose, mouthFunnel, mouthPucker, smiles); feed those corrections to an example-based solve so the remaining shapes follow; ship the result as data.
- Because the person offset changes the neutral on the phone, blink and mouth closure must be re-checked per person. The project already forces full blink on enlarged eyes; the same corrective should be kept for the cartoon base.
- If offsets are small (Section 4), the base's blendshape deltas can be reused as they are, perhaps scaled by local lid opening and mouth width. If offsets become large, a sparse deformation-transfer solve with a pre-factored matrix on the phone is feasible in principle (24,947 vertices); not measured.
- Avoid the Marza patent's virtual-triangle trick; use corrective shapes or explicit lid-to-lid constraints instead, after legal review.
- GPL/AGPL tools could be used offline to make drafts (tool output is normally not covered by the tool's copyleft), but NFR/NFS weights carry the Multiface non-commercial question, so MIT deformation transfer is cleaner.

### Gaps
- The original Sumner–Popović and Li–Weise–Pauly papers were not opened; descriptions come from later papers and repositories.
- No measured quality figure exists for deformation transfer from ICT to a cartoon head of the *same* topology.

---

## 4. The "identity offset" idea: cartoon base + scaled, filtered personal difference

### Takeaway
The idea is well founded (it is how caricature has been computed since 1985, and the mesh methods in Section 2 are refinements of it), but the perception literature contradicts the intuition that *exaggerating face shape* improves likeness. For photographs of familiar people, viewers judge neutral or slightly **averaged** shape as the best likeness, while exaggerated **colour/contrast** helps. Likeness is carried mainly by hair, brows, eye and lip features, not by chin, nose size or mouth size.

### Cited Findings

**How strongly to exaggerate (percent = how far each point is moved away from the average face; negative = towards the average)**

| Study | Material | Preferred level |
|---|---|---|
| Rhodes et al. 1987 | Line drawings | +50 % caricatures recognised faster |
| Benson & Perrett 1994 | Line drawings, celebrities | +42 % as best likeness; less for distinctive faces |
| Benson & Perrett 1991 | Photos, celebrities | +4.4 % |
| Benson & Perrett 1994, unpublished result cited there | Photos, personally known | 0 % |
| Lee & Perrett 1997 | Photos, celebrities | shape **-8.2 %**, colour/image **+14.5 %** |
| Kaufmann & Schweinberger 2008 | Photos, shape only | veridical = averaged; caricature rated a *worse* likeness |
| Allen et al. 2009 | Photos of **oneself and close friends**, shape only | **-13.9 %** |
| Hancock & Little | Averaged celebrity photos, shape + colour | **-9.5 %** (n=34) |

- All rows as reviewed or measured in Hancock & Little, who conclude that the caricature advantage for photographic images is weakened and note that averaged versions were also rated more attractive (4.54 vs 4.10 of 7). — [Hancock & Little, PDF read](https://www.storre.stir.ac.uk/bitstream/1893/2732/1/Hancock_Adaptation%20Caricature.pdf)
- They also warn that exaggeration amplifies *every* deviation from the average, including slight head turn and lighting, not just identity. — [same](https://www.storre.stir.ac.uk/bitstream/1893/2732/1/Hancock_Adaptation%20Caricature.pdf)
- Contrary emphasis: the review "Nineteen Results" says caricatured faces support recognition equal to or better than true ones, with small but consistent preferences. — [Sinha et al. 2006, PDF read](https://inc.ucsd.edu/mplab/~marni/Igert/19results_sinha_06.pdf)
- Exaggerated colour/reflectance helps more for learned faces; exaggerated shape helps mainly with unfamiliar faces **[S]**. — [Itz et al. 2014](https://cris-portal.uni-muenster.de/portal/en/publication/22993810), [Itz et al. 2016](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC4762690/)

**Which features carry identity**
- Agreement between observers on 20 features (higher = more useful for telling people apart): lip thickness 0.80, hair colour 0.77, eye colour 0.75, eye shape 0.72, brow thickness 0.71, ear protrusion 0.71, hair length 0.71, skin texture 0.68, forehead height 0.65, eye size 0.65; jaw width 0.58, brow shape 0.58, nose shape 0.56, chin shape 0.54, face proportion 0.53, nose size 0.49, skin colour 0.45, cheek shape 0.41, eye distance 0.37, mouth size 0.34. — [Abudarham & Yovel 2016, PDF read](https://people.socsci.tau.ac.il/mu/galityovel/files/2024/11/Reverseengineetingthefacespace2016.pdf)
- The top five alone (lip thickness, hair colour, eye colour, eye shape, brow thickness) predicted perceived similarity as well as all 20 (r = .62); the five lowest predicted nothing significant. — [same](https://people.socsci.tau.ac.il/mu/galityovel/files/2024/11/Reverseengineetingthefacespace2016.pdf)
- Erasing eyebrows hurt recognition of 50 celebrities more than erasing the eyes. — [Sinha et al. 2006](https://inc.ucsd.edu/mplab/~marni/Igert/19results_sinha_06.pdf), [Sadr et al. 2003](https://pubmed.ncbi.nlm.nih.gov/12729380/)
- People looking at avatars of **themselves** (33 completers): altering chin, jaw, eye, lip and nose shape by 50 % made no significant difference to perceived similarity (3.34 vs 3.18); altering by 100 % did (2.75). Hair was left untouched. — [arXiv 2408.13084](https://arxiv.org/html/2408.13084)
- Crowd ablation in AgileAvatar: a face-recognition loss alone gave the best match in only 9.3 % of votes; overall picture similarity mattered more. — [arXiv 2211.07818](https://arxiv.org/html/2211.07818)

**Does base + offset exist as a working system?**
- Yes in kind: Zhou et al. 2016 (exemplars plus per-region mapped deformation) [S], Alive Caricature (weighted deformation gradients), LeGO (network conditioned on identity code, with interpolation of geometric style). Links in Section 2.

### Inferences
- **Starting values I would test** (guesses to be tuned, not literature numbers):
  - Work in features, not raw vertices: take the person's deviation from the ICT mean in *standard deviations* per feature (face width/length, jaw width, eye tilt and opening, brow height, nose length/width, lip thickness, ear protrusion), then apply the cartoon base's *own* range for that feature.
  - Shape strength about 0.5–1.0 of the normalised deviation, clamped near ±2 standard deviations. Do not start above 1. The base style already supplies the exaggeration.
  - Colour and contrast features (hair colour, brow darkness/thickness, eye colour, lip tone) at 1.1–1.2.
  - Nearly suppress nose surface detail, eye distance, mouth size and skin texture.
- Raw vertex addition carries over scan noise, lid folds and realistic nostril/lip relief, which is exactly the "in-between" look the user rejected. A low-pass filter (first few ICT identity modes, or 10–20 regional handles with smooth weights) is the minimum; a per-region mapping learned from a few artist pairs is the better version.
- Effort should follow the feature table: first hair (silhouette, length, colour), then brows, glasses/beard, eye shape and colour, lips; head shape last.
- The perception data are for realistic 2D images. Whether they carry over to a cartoon head is untested, so an in-house check is needed: strengths 0 / 0.5 / 1 / 1.5 for eight people, "pick the person from four".

### Gaps
- No study was found that measures likeness against exaggeration strength on *cartoon 3D avatars*, nor one testing Memoji/Bitmoji.
- Glasses and beard have no ranking in the Abudarham–Yovel list. One search summary mentions that *removing* glasses hurts recognition more than adding them; the primary paper was not opened.
- PMC refused automated access, so Itz et al. were read only through search summaries.

---

## 5. Predicting attributes from selfies with commercially usable models

### Takeaway
There is no ready, licence-clean classifier for hairstyle, beard, glasses and brow type. The clean route is: measured geometry and colour from the MediaPipe outputs the app already has, plus a small head on a frozen Apache-2.0 image encoder trained on data we own. DINOv2-small (22 M parameters) is the most phone-friendly; SigLIP 2 image encoders are about four times larger but allow text labels. (Hair segmentation, matting and hairstyle datasets are covered in the hair research: `research_notes/Ticari lisanslı 3D saç modelleri/mobil_cizim_ve_fotograftan_ozellik.md`, section 5.)

### Cited Findings

**Encoders**

| Model | Parameters | Weights licence | Commercial use |
|---|---|---|---|
| DINOv2-small | 22.1 M | Apache-2.0 — [HF](https://huggingface.co/facebook/dinov2-small), [repo](https://github.com/facebookresearch/dinov2) | yes |
| SigLIP 2 B/16, image encoder only | 85.8 M | Apache-2.0 — [timm](https://huggingface.co/timm/vit_base_patch16_siglip_gap_224.v2_webli) | yes |
| SigLIP 2 B/16, image + text | 375 M | Apache-2.0 — [HF](https://huggingface.co/google/siglip2-base-patch16-224) | yes |
| OpenCLIP B/32, LAION-2B | 151 M | MIT — [HF](https://huggingface.co/laion/CLIP-ViT-B-32-laion2B-s34B-b79K) | yes |
| TinyCLIP 8M/16, YFCC15M | 23.4 M image + text | MIT — [HF](https://huggingface.co/wkcn/TinyCLIP-ViT-8M-16-Text-3M-YFCC15M) | yes by tag |
| Meta PE-Core T/16 | not listed | Apache-2.0 — [HF](https://huggingface.co/facebook/PE-Core-T16-384) | yes by tag |
| OpenAI CLIP B/32 | — | code MIT; model card puts **any** deployed use out of scope — [model card](https://github.com/openai/CLIP/blob/main/model-card.md) | avoid |
| DINOv3-small | 21.6 M | Custom, gated; royalty-free use and redistribution allowed only under the same agreement, with trade-control and end-use limits — [licence](https://github.com/facebookresearch/dinov3/blob/main/LICENSE.md) | possible after legal review |
| MobileCLIP / MobileCLIP2 | — | **Research only**: excludes "use in any commercial product or service" — [LICENSE_MODELS](https://github.com/apple/ml-mobileclip/blob/main/LICENSE_MODELS) | **no** |
| MetaCLIP B/32 | — | CC BY-NC 4.0 — [HF](https://huggingface.co/facebook/metaclip-b32-400m) | **no** |

The MobileCLIP entry settles a point left open in the hair notes: the licence text was opened and it is non-commercial.

**Attribute data and ready classifiers**

| Item | Content | Licence |
|---|---|---|
| Google Cartoon Set | 10k/100k **cartoon** faces by one artist; 111 hairstyles, 15 facial-hair types, 14 brow shapes, 12 glasses, 7 face shapes, plus colours and proportions | Data **CC BY 4.0** — [download page](https://google.github.io/cartoonset/download.html) |
| FairFace | Real faces labelled with age, gender, race only | CC BY 4.0 in the README — [repo](https://github.com/joojs/fairface) |
| Microsoft Face Synthetics | 100k synthetic faces with labels | non-commercial research — [repo](https://github.com/microsoft/FaceSynthetics) |
| CelebA / CelebA-Dialog | beard, glasses, hair attributes | non-commercial — [CelebA-Dialog](https://mmlab.ie.cuhk.edu.hk/projects/CelebA/CelebA_Dialog.html) [S] |
| FFHQ features | beard, glasses fields | CC BY-NC-SA 4.0 — [repo](https://github.com/DCGM/ffhq-features-dataset) [S] |
| glasses-detector | glasses / sunglasses yes-no, detection, segmentation | code MIT, but trained on a mix of Kaggle and Roboflow sets whose terms vary — [repo](https://github.com/mantasu/glasses-detector) |

- Microsoft's Hairmony shows the cleanest training recipe: a frozen DINOv2 plus small heads, trained **only on photorealistic synthetic renders** of a 480-style library, reaches 87.6 % mean attribute accuracy on real photos (ResNet34: 83.0 %). Its released data are research-only; the method is not restricted by that licence. — [arXiv 2410.11528](https://arxiv.org/html/2410.11528v1)
- Colour failures are the commonly reported weakness: both AgileAvatar (shadows) and SwiftAvatar (ambient light) misjudge skin or hair colour. — [AgileAvatar](https://arxiv.org/html/2211.07818), [SwiftAvatar](https://arxiv.org/html/2301.08153)

### Inferences

| Attribute | Suggested method | Needs training? |
|---|---|---|
| Skin, hair, eye, lip colour | Existing measurements, snapped to a designed palette | no |
| Face shape, eye tilt/opening, brow height, lip thickness | Ratios from the 478 landmarks / fitted ICT head | no |
| Brow thickness, darkness, arch | Dark-pixel profile inside the brow polygon, then nearest of ~10 designed brows | no |
| Hair length, volume, parting, fringe | Mask against landmarks (see the Snap patent in Section 1) | no |
| Hairstyle, curl | Frozen DINOv2-small or SigLIP 2 + small head, or nearest library item, re-ranked by the measured length and curl | yes |
| Beard type (~8–12 classes) | Same encoder on a lower-face crop; existing beard yes/no as the gate | yes |
| Glasses yes/no, frame shape | Same encoder on the eye band | yes |

- Cartoon Set is the only openly licensed set with the right *taxonomy*. It helps to design our own part list (which brow, beard, hair categories to draw). It cannot train a photo classifier alone, because its pictures are cartoons, i.e. the same gap as in Section 1.
- Hairmony and the renders-only failure in Section 1 do not conflict: *photorealistic* renders transfer to selfies, *cartoon* renders do not.
- Cleanest training data: our own photo-like renders with known attributes (the project already has realistic heads and will have hair assets) plus a few hundred consented, hand-labelled selfies. How many are enough has to be measured.
- Feasibility: one encoder pass per photo at creation time. At 16-bit, 22 M parameters are about 44 MB and 86 M about 172 MB; 8-bit halves that (arithmetic, not measured). Speed is not critical since it runs once.
- SigLIP 2's text encoder does not have to ship: label texts can be embedded beforehand and stored, so only the 86 M image part is needed.
- Always show the chosen parts and let the user change them. This is what covers the gap between 0.72 (best automatic hair style) and 0.86 (expert).

### Gaps
- No measured accuracy of SigLIP 2 / DINOv2 on beard, brow or glasses *type* was found; no on-phone timing for these exact models was found in this pass.
- Licences of web images behind SigLIP 2 (WebLI), LAION and YFCC are not granted by the weight licences; this residual risk is common to all such encoders and was not researched.
- TinyCLIP and PE-Core were checked by Hugging Face tag only.

---

## 6. Synthesis for this project

### Takeaway
Build the parametric route with own assets; use the literature for method, not for code. Expected quality is set by the sculpted base and the part library.

### Cited Findings
- The four supporting facts, each sourced above: experts with a good part library reach 0.96 matching ([AgileAvatar](https://arxiv.org/html/2211.07818)); a ResNet-18 suffices at inference ([SwiftAvatar](https://arxiv.org/html/2301.08153)); raw delta copying fails on enlarged eyes ([pixiv 2026](https://arxiv.org/html/2610.35076)); familiar viewers do not prefer exaggerated shape ([Hancock & Little](https://www.storre.stir.ac.uk/bitstream/1893/2732/1/Hancock_Adaptation%20Caricature.pdf)).

### Inferences

| Building block | Licence-clean source | Status |
|---|---|---|
| Topology, mean face, identity modes | ICT-FaceKit Light (MIT) | in use |
| Cartoon base head(s) in ICT topology | **must be commissioned or sculpted** | missing; decides the result |
| Expressions for the base | Deformation transfer (MIT code or own) + artist fixes | offline, once per base |
| Personal shape offset | Own code: normalised, per region, clamped | on phone |
| Part library: hair, brows, beards, glasses, eyes | Own assets; HairDeck possibly for drafts | missing |
| Part selection | Landmarks/masks + DINOv2-small or SigLIP 2 head (Apache-2.0) | on phone; needs own training data |
| User correction screen | own | needed |

Suggested order, so that the risky part is tested first:
1. one sculpted base head with eyes, brows, lids and 55 shapes, judged by eye *before* any personalisation;
2. the offset at four strengths on the eight existing people, judged with the pick-one-of-four test;
3. 8–12 hairstyles, 8 brows, 8 beards, 6 glasses, chosen **by hand** for the eight people, to learn the ceiling;
4. only then the automatic selection.

Do not use in the product: LeGO and Deep Deformable 3D Caricatures (AGPL), NFS (GPL), DeformToon3D and OmniFaceRig data (non-commercial), MobileCLIP and MetaCLIP weights, any FLAME-bound or CelebA-trained checkpoint without separate clearance, and repositories without a LICENSE.

### Gaps
- Cost and time for a commissioned base head and part library were not researched here.
- Legal questions left open: the patents listed, GPL-tagged training data behind Apache-2.0 weights (HairDeck), and web-scraped training images of the encoders.
