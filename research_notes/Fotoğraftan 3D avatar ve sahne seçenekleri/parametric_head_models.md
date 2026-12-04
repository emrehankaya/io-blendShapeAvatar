# Parametric / template-based 3D head models and fitting methods (state as of 2 December 2026)

Reading notes for the report writer:
- "gh API" means the value was read directly from the GitHub REST API on 2026-12-02 (licence SPDX id, last push date, licence file text). The link given is the repository.
- "(via search summary)" means the fact came from a search-engine summary of the linked page, and the page itself was not opened. Treat those as weaker.
- Licence names are quoted as they appear in the source. Nothing here is legal advice; three items (FLAME 2023 Open, MetaHuman, LAM weights) need a human to read the full licence text before shipping.

## 1. Which statistical head models exist, and which are licensed for commercial products?

### Takeaway
Three head models are usable in a commercial product today without a negotiated licence: ICT-FaceKit "Light" (MIT, 2020, already ARKit-named, has eyes/teeth/tongue/mouth socket), FLAME 2023 Open (CC-BY-4.0, released November 2025, skin + eyeballs only) and Google GNM Head (Apache 2.0, code and weights, 2026, has eyes/teeth/tongue but PCA expressions). Everything else in the list (older FLAME versions, BFM 2017/2019, FaceScape, LYHM/UHM, Microsoft's synthetic face model and data) is non-commercial or unreleased; MetaHuman became usable outside Unreal in June 2025 but under the Unreal Engine EULA, not an open licence.

### Cited Findings

**FLAME (MPI-IS)**
- FLAME 2023 Open was released in 11/2025 under "Open Source License (CC-BY-4.0)"; the same news item released "conversion code for expression parameters from flame2023.pkl to flame2023_Open.pkl". No FLAME release newer than this is listed on the project page (no 2026 version). — [FLAME project page](https://flame.is.tue.mpg.de/)
- The open licence "applies ONLY to the FLAME 2023 Open model"; it grants sharing and adapting "for any purpose, including commercial use", requires users to "give appropriate credit, provide a link to the license, and indicate if changes were made", and the page additionally lists use restrictions (no pornographic use; no fake, libellous, misleading or defamatory content) and a request to cite the FLAME paper. — [FLAME model licence](https://flame.is.tue.mpg.de/modellicense.html)
- The non-commercial licence covers "FLAME 2017, FLAME 2019, FLAME 2020, FLAME 2023, FLAME Blender Add-on (FLAME 2020)" and prohibits any commercial use. — [FLAME model licence](https://flame.is.tue.mpg.de/modellicense.html)
- The FLAME texture space is licensed separately under CC BY-NC-SA 4.0 (non-commercial), and the data licence is non-commercial research only (via search summary). — [FLAME texture licence](https://flame.is.tue.mpg.de/texturelicense.html); [FLAME data licence](https://flame.is.tue.mpg.de/datalicense.html)
- Model facts: 300 shape components, 100 expression components (PCA, not semantic), articulated jaw, neck and eyeballs, pose-dependent corrective blendshapes; identity space from 3,800 head scans, over 33,000 scans in total. — [FLAME project page](https://flame.is.tue.mpg.de/)
- FLAME has 5,023 vertices (LAM's ARKit basis on FLAME is reported as a 52 x 5023 x 3 array). — [argus-mask issue #126, via search summary](https://github.com/smk762/argus-mask/issues/126)
- FLAME has no mouth interior, teeth or tongue: papers add them by hand. GaussianAvatars adds 120 vertices / 168 faces for upper and lower teeth; TexAvatars adds a 318-vertex / 632-face tongue; AGORA adds a mouth cavity and frontal teeth with skinning weights averaged from the lips (via search summary). — [TexAvatars, arXiv 2512.21099](https://arxiv.org/pdf/2512.21099); [AGORA, arXiv 2512.06438](https://arxiv.org/pdf/2512.06438)
- A converter from the Basel Face Model to FLAME exists (no licence file in the repository; last push 2023-02-05, gh API). — [BFM_to_FLAME](https://github.com/TimoBolkart/BFM_to_FLAME)

**ICT-FaceKit (USC ICT Vision & Graphics Lab)**
- "ICT-FaceKit is released under the MIT license"; the LICENSE file is the MIT text, "Copyright (c) 2020 USC Institute for Creative Technologies". The fuller model is to be released under "a different USC specific license". — [ICT-FaceKit repository](https://github.com/USC-ICT/ICT-FaceKit)
- Topology: 26,719 vertices and 26,384 faces in total. Parts (vertex counts): face 9,409 (narrow face subset 6,706); head and neck 1,839; mouth socket 2,046; eye sockets 384 each; gums and tongue 2,977; teeth 4,412; eyeballs 1,570 each (sclera + iris); lacrimal fluid 204 each; eye blend 24 each; eye occlusion 152 each; eyelashes 684 each. — [ICT-FaceKit repository](https://github.com/USC-ICT/ICT-FaceKit)
- Identity: 100 PCA modes in the released "Light" model (the full model has 200+). Expressions: 53 blendshapes following Apple ARKit naming with `_L`/`_R` suffixes; `browInnerUp` and `cheekPuff` are split into left and right. — [ICT-FaceKit repository](https://github.com/USC-ICT/ICT-FaceKit)
- Maintenance: last push 2020-12-01, 783 stars, not archived (gh API). — [ICT-FaceKit repository](https://github.com/USC-ICT/ICT-FaceKit)
- The USC VGL page describes the model as covering "face, head, eyes, teeth and additional geometries standardized for use in real time game- and rendering engines", and says a higher-resolution model for commercial use is sold separately (via search summary). — [USC VGL ICT Face Model page](https://vgl.ict.usc.edu/Data/ICTFaceModel)
- NVIDIA's Maxine AR SDK states that its default face model is a modification of the ICT Face Model from the ICT-FaceKit repository, with extra linear blendshapes for eye gaze (via search summary). This is evidence of the MIT model being used in a shipping commercial SDK. — [NVIDIA Maxine AR SDK, Appendix C](https://docs.nvidia.com/maxine/ar/Appendix/C3DMMVersions.html)

**Google GNM Head (new in 2026)**
- "Released under the Apache 2.0 permissive license suitable for both non-commercial and commercial applications"; repository created 2026-03-23, last push 2026-12-02, 1,661 stars (gh API). The technical report was announced 2026-07-28. — [google/GNM](https://github.com/google/GNM)
- The Hugging Face model card states Apache 2.0 for the project and the model weights, "suitable for both academic research and commercial applications". — [google/gnm-v3 model card](https://huggingface.co/google/gnm-v3)
- Topology and parameters: 17,821 vertices in total including skin, teeth, tongue and eyeballs; 4 joints (right eye, left eye, neck, head). Identity 253 (head 170, teeth 80, and an eye component the paper's table gives as 33); expression 382 (left eye 100, right eye 100, lower face 150, tongue 31, pupil 1). — [GNM Head technical report, arXiv 2607.23687 v3](https://arxiv.org/html/2607.23687v3)
- Press coverage gives slightly different counts (383 expression parameters, tongue 32, eyeballs 3 identity parameters); the paper's own table is the primary source and the numbers conflict. — [CG Channel, 15 July 2026 (via search summary)](https://www.cgchannel.com/2026/07/google-open-sources-gnm-head-its-parametric-human-head-model/); contradicted by [arXiv 2607.23687 v3](https://arxiv.org/html/2607.23687v3)
- Expression basis is regional PCA (left periocular, right periocular, lower face, with soft vertex masks), not semantic blendshapes; the paper does not mention ARKit, FACS or MetaHuman, and describes no retargeting to them. — [arXiv 2607.23687 v3](https://arxiv.org/html/2607.23687v3)
- Training data: about 5,000 individuals and about 150,000 static expression samples from a 22-camera rig; teeth and tongue bases come from artist rigs. — [arXiv 2607.23687 v3](https://arxiv.org/html/2607.23687v3)
- Scan-fitting accuracy on 15,000 held-out scans (scan-to-mesh, mm): FLAME mean 0.971 / median 0.780; GNM mean 0.748 / median 0.623. On 2,000 synthetic single-view images: FLAME 2.172 mm mean, GNM 1.683 mm mean. These are the authors' own numbers on their own data. — [arXiv 2607.23687 v3](https://arxiv.org/html/2607.23687v3)
- The repository contains `landmarks/` (sparse landmark definitions), `fitting_utils/` (optimisation helpers) and NumPy, JAX, PyTorch and TensorFlow backends. — [GNM shape package README](https://github.com/google/GNM/tree/main/gnm/shape)
- A code search of the repository for "arkit" returns 0 hits (gh API, 2026-12-02). — [google/GNM](https://github.com/google/GNM)

**Basel Face Model 2017 / 2019**
- BFM 2019 licence: internal, non-commercial research, evaluation or testing only; making or selling products is prohibited; no redistribution. Commercial licensing goes through Unitectra (Basel). — [BFM 2019 download page](https://faces.dmi.unibas.ch/bfm/bfm2019.html)
- BFM 2017 carries the same "internal, non-commercial research, evaluation or testing purposes only" wording (via search summary). — [BFM 2017 page](https://faces.dmi.unibas.ch/bfm/bfm2017.html)
- BFM 2019 is built from 200 neutral heads and 160 expression deformations (via search summary). — [BFM 2019 download page](https://faces.dmi.unibas.ch/bfm/bfm2019.html)
- The BFM topology used by Deep3DFaceRecon and 3DDFA-V3 has 35,709 vertices. — [3DDFA-V3 README](https://github.com/wang-zidu/3DDFA-V3)

**FaceScape**
- "The datasets are only released for non-commercial research use"; the licence allows "internal, non-commercial research, evaluation or testing purposes only" (via search summary). Repository has no licence file; last push 2026-01-27 (gh API). — [FaceScape repository](https://github.com/zhuhao-nju/facescape); [FaceScape project page](https://nju-3dv.github.io/projects/FaceScape)

**LYHM / Headspace (Liverpool-York Head Model)**
- The user agreement must be completed by a university employee engaged in non-commercial research; use is limited to "non-commercial research and education purposes only" and commercial exploitation is prohibited (via search summary). — [LYHM agreement](https://www-users.york.ac.uk/~np7/research/LYHM/LYHMagreement08.pdf)

**Microsoft synthetic face model**
- The Face Synthetics dataset is under Microsoft's "Research Use of Data Agreement v1.0": "you may not use the Data or any Results in any commercial offering, including as part of a product or service". — [microsoft/FaceSynthetics LICENSE](https://github.com/microsoft/FaceSynthetics)
- The face model used in "3D Face Reconstruction with Dense Landmarks" has 7,667 vertices and 4 joints (head, neck, two eyes) with separate eyeball and teeth parts; the paper does not state that the model or code is released. — [Wood et al., ECCV 2022 (ar5iv)](https://ar5iv.labs.arxiv.org/html/2204.02776)

**MetaHuman (Epic Games)**
- Epic's EULA page: MetaHuman used with Unreal Engine 5.6 and beyond falls under the Unreal Engine EULA; the older MetaHuman Creator EULA applies to the cloud version on UE 5.5 and earlier (via search summary; the page returned HTTP 403 to direct fetch). — [Epic MetaHuman EULA page](https://www.unrealengine.com/eula/mhc)
- June 2025 change as reported by trade press: finished characters are "non-engine products" and can ship in Unity or Godot builds without the 5% royalty; studios under 1 million USD revenue pay nothing; larger studios need a seat licence ("$1,850 per-seat annual licence"); characters can be sold on Fab; and "feeding MetaHumans back into training data is off-limits". — [Digital Production, 5 June 2025](https://digitalproduction.com/2025/06/05/metahumans-graduate-ready-for-unity-godot-and-the-fab-cash-register/); [CG Channel, 4 June 2025 (via search summary)](https://www.cgchannel.com/2025/06/you-can-now-sell-metahumans-or-use-them-in-unity-or-godot/)
- Recently changed: on 29 October 2026 Epic updated the Unreal Engine EULA so developers "can choose to train AI models on their Unreal Engine and MetaHuman projects" (via search summary). This appears to relax the June 2025 AI-training prohibition; the exact scope was not read. — [Epic announcement](https://unrealengine.com/ue-devs-can-now-choose-to-train-ai-models-on-their-projects)

**Google MediaPipe canonical face mesh / Face Landmarker**
- MediaPipe is Apache-2.0 (gh API; last push 2026-12-02). — [google-ai-edge/mediapipe](https://github.com/google-ai-edge/mediapipe)
- Face Landmarker outputs 478 3D landmarks (z "scaled like x"), 52 blendshape coefficients (0 to 1) and an optional 4x4 transform from the canonical face to the detected pose. Bundle: BlazeFace short-range detector (128 x 128), FaceLandmarker-V2 (256 x 256), blendshape model (input 1 x 146 x 2). Runs on Web, Android, iOS, Python and Flutter. — [MediaPipe Face Landmarker guide](https://developers.google.com/edge/mediapipe/solutions/vision/face_landmarker)
- The canonical face model is "a static 3D model of a human face" following the landmark topology; its default metric unit is a centimetre (via search summary). It has no identity or expression basis. — [MediaPipe 3D Face Transform blog](https://developers.googleblog.com/en/mediapipe-3d-face-transform/)

**Apple ARKit face geometry**
- `ARFaceGeometry` has 1,220 vertices (third-party tutorial); Apple states the mesh topology is constant across instances, and the SceneKit wrapper can optionally "fill in gaps in the mesh for the eyes and mouth" (via search summary). — [Apple ARFaceGeometry documentation](https://developer.apple.com/documentation/arkit/arfacegeometry)
- Face tracking requires a TrueDepth camera on iOS 13 and earlier, and "supports devices with Apple Neural Engine in iOS 14" and later; one developer reports `isSupported == false` on an iPhone 8 on iOS 14.4.2 (via search summary). — [Apple ARFaceTrackingConfiguration documentation](https://developer.apple.com/documentation/arkit/arfacetrackingconfiguration); [Apple developer forum thread](https://developer.apple.com/forums/thread/703607)

**FaceVerse (Tsinghua)**
- Code is BSD-2-Clause; last push 2024-12-19 (gh API). Built from "60K fused RGB-D images and 2K high-fidelity 3D head scan models" of East Asian faces. Version 2 has 28,632 vertices (simplified option 6,335) and its expression components are fitted "to the 52 blendshapes defined by Apple". A full-head v3 exists with Jittor-based tracking. — [FaceVerse repository](https://github.com/LizhenWangT/FaceVerse)

**HIFI3D++ (REALY benchmark model)**
- 20,481 vertices, 40,832 faces, 526 principal components, built from 1,957 meshes (200 HIFI3D, 846 FaceScape, 1,235 LYHM). — [REALY paper (ar5iv)](https://ar5iv.labs.arxiv.org/html/2203.09729)

### Inferences
- Against the hard requirement (fixed topology + 52 ARKit blendshapes + eyes, teeth, tongue, mouth interior + commercial licence), ICT-FaceKit Light is the only model that satisfies all of it out of the box. Its counts suggest the 53 shapes are ARKit's 52 minus `tongueOut`, with `browInnerUp` and `cheekPuff` each split in two (52 - 1 - 2 + 4 = 53); the missing `tongueOut` was not confirmed in the source and would have to be authored on the tongue mesh.
- FLAME 2023 Open is commercially usable but incomplete for this product: PCA expressions (needs an ARKit mapping, see question 2) and no teeth, tongue or mouth interior (must be added by hand, as research projects do).
- GNM Head is the most complete permissive model geometrically (17,821 vertices with teeth, tongue, eyes and an inner mouth), and beats FLAME on the authors' scan-fitting test, but its 382 PCA expression coefficients would need a new ARKit-52 mapping that nobody appears to have published yet.
- The existence of a separate expression-parameter converter between flame2023.pkl and flame2023_Open.pkl implies the open model's expression basis is not identical to FLAME 2023's, so estimator weights trained against FLAME 2020/2023 cannot be assumed to drive FLAME 2023 Open without conversion.
- The FLAME open-licence page lists use restrictions (pornography, misleading content) that plain CC-BY-4.0 does not contain. Whether these are binding additions or guidance needs a legal read.
- MetaHuman fails the "no dependence on a commercial avatar platform" constraint in spirit even though it is free below 1 million USD: the licence is Epic's EULA, and creation tooling is tied to Unreal Engine.
- MediaPipe's canonical mesh and Apple's ARFaceGeometry are tracking meshes, not statistical head models: neither has an identity basis that can be fitted offline to photos, and ARKit's is iOS-only.
- ICT-FaceKit has not been updated since December 2020. That is a maintenance risk only in the sense that no fixes will come; the asset is a static set of OBJ files under MIT.

### Gaps
- FLAME face count (commonly quoted as 9,976 triangles) was not confirmed from a primary source in this pass.
- FaceWarehouse licence terms: no licence text was found; an aggregator lists the licence only as "Other" ([hyper.ai listing](https://hyper.ai/en/datasets/17695)). Treat as academic-only until checked on kunzhou.net.
- UHM (Universal Head Model, Ploumpis et al.): no licence page was found in this pass.
- BFM 2017/2019 vertex counts for the full-head and face-only variants were not on the pages read.
- MetaHuman: the full current Unreal Engine EULA text was not read (403 on Epic's pages; metahuman.com/license redirects to a login). Open questions: whether MetaHuman-derived meshes may be generated or modified by a third-party on-device pipeline, and what exactly the 29 October 2026 AI-training change permits. MetaHuman mesh vertex counts and its ARKit mapping were not sourced.
- Apple's licence terms for redistributing ARFaceGeometry-derived meshes were not researched.
- Whether Microsoft has released its parametric face model itself (as opposed to synthetic datasets) by December 2026 was not confirmed; nothing found indicates it has.
- GNM: exact triangle count, per-part vertex counts and whether the dense (~600) landmark detector used in the paper is released were not confirmed.
- Any other 2025-2026 commercially licensed head model beyond GNM Head and FLAME 2023 Open: none surfaced in searches, which is not proof that none exists.

## 2. Which models ship ARKit-52 expression blendshapes, and how good are the published conversions (for example FLAME expression PCA to ARKit)?

### Takeaway
Only ICT-FaceKit (53 ARKit-named shapes), FaceVerse v2 (expression components fitted to Apple's 52) and MediaPipe's blendshape output (52 coefficients, no geometry basis) are ARKit-aligned natively; FLAME, GNM, BFM and FaceScape need a conversion. Published FLAME-to-ARKit conversions are all informal: a 103 x 51 linear matrix shared in a GitHub issue, a learned MLP in a paper, hand-customised ARKit shapes on FLAME topology in LAM, and a very new converter that itself claims to reproduce only "about three quarters" of the motion. None has a published accuracy benchmark.

### Cited Findings
- ICT-FaceKit: 53 expression blendshapes following ARKit naming, with `_L`/`_R` suffixes and `browInnerUp` / `cheekPuff` split left and right. — [ICT-FaceKit repository](https://github.com/USC-ICT/ICT-FaceKit)
- FaceVerse v2: "Fit the expression components to the 52 blendshapes defined by Apple. Please check 'exp_name_list' in faceverse_simple_v2.npy for the mapping relation." — [FaceVerse repository](https://github.com/LizhenWangT/FaceVerse)
- MediaPipe Face Landmarker: 52 blendshape coefficients predicted by a small model from 146 landmarks; these are weights only, the canonical mesh carries no blendshape geometry. — [MediaPipe Face Landmarker guide](https://developers.google.com/edge/mediapipe/solutions/vision/face_landmarker)
- FLAME: 100 global expression components plus jaw pose; these are PCA components. — [FLAME project page](https://flame.is.tue.mpg.de/)
- GNM Head: regional PCA expression basis; no ARKit, FACS or MetaHuman mapping described. — [arXiv 2607.23687 v3](https://arxiv.org/html/2607.23687v3)
- EMAGE / PantoMatrix (BEAT2): the author shared an ARKit-to-FLAME "transformation matrix" as a Google Drive file on 2024-04-24; it is 103 x 51 ("the additional 3 dims are axis angles of jaw open in FLAME"). No licence is attached to the matrix, and the repository currently reports no licence (gh API). — [PantoMatrix issue #130](https://github.com/PantoMatrix/PantoMatrix/issues/130)
- The reverse direction (FLAME to ARKit) was asked for in a follow-up issue and not answered with a released matrix. — [PantoMatrix issue #170](https://github.com/PantoMatrix/PantoMatrix/issues/170)
- B2F (November 2025) trains a mixture-of-experts MLP that maps 103-dimensional FLAME parameters to 51 ARKit weights, using BEAT data converted with the ARKit-to-FLAME matrix above (via search summary). Release of code or weights was not confirmed. — [B2F, arXiv 2511.13988](https://arxiv.org/pdf/2511.13988)
- LAM / LAM-Audio2Expression (Alibaba, Apache-2.0 code): the authors adapted ARKit blendshapes "to align with FLAME's facial topology through manual customization" (via search summary), shipped as `flame_arkit_bs.npy` (52 x 5023 x 3 vertex offsets). A third-party issue reports that least-squares fitting of these shapes against FLAME 2023's expression basis leaves a high residual, i.e. they are not in the span of FLAME's expression PCA (via search summary). — [LAM_Audio2Expression README](https://raw.githubusercontent.com/aigc3d/LAM_Audio2Expression/main/README.md); [argus-mask issue #126](https://github.com/smk762/argus-mask/issues/126)
- LAM weight licence is unresolved: a Hugging Face discussion opened on "Jun 8" notes "The model card here doesn't state a licence for the weights" and asks which FLAME version is embedded; no maintainer reply is visible. A third-party issue dated 2026-11-16 states "LAM's weights are CC BY-NC 4.0, the FLAME model under them is non-commercial". — [LAM-20K discussion #2](https://huggingface.co/3DAIGC/LAM-20K/discussions/2); [argus-mask issue #126](https://github.com/smk762/argus-mask/issues/126)
- callable-lipsync (Apache-2.0; repository created 2026-11-28, 1 star, gh API) ships a FLAME 2023 Open to 51-ARKit-weight converter: "The 51 ARKit shapes are displacements of the FLAME head's vertices"; `jawOpen` comes from jaw rotation, the eight `eyeLook*` weights from eye rotation, and the rest are solved (ridge-regularised) from vertex displacement. The README calls it "an approximation" in which ARKit's 51 shapes "reproduce about three quarters" of the model's face motion; about 0.2 ms per frame. — [callable-lipsync repository](https://github.com/callabledev/callable-lipsync)
- NVIDIA Audio2Face was open-sourced: SDK source under MIT (repository last push 2025-08-28, gh API), model weights under the "NVIDIA Open Model License", Audio2Emotion under a separate gated licence. It outputs facial blendshapes; ARKit specifics were not confirmed in the sources read. — [NVIDIA Audio2Face-3D-SDK](https://github.com/NVIDIA/Audio2Face-3D-SDK); [NVIDIA ACE page (via search summary)](https://developer.nvidia.com/ace-for-games)
- FLAME_TO_HACK: scripts for mesh-to-mesh registration converting FLAME to the HACK model, which has "the same facial topology as ICT-FaceKit" (via search summary). — [FLAME_TO_HACK](https://github.com/aoru45/FLAME_TO_HACK)
- EMOTE lives in the INFERNO library, which is under MPI's non-commercial licence (gh API licence file; last push 2026-10-30). — [radekd91/inferno](https://github.com/radekd91/inferno)
- Generic route: deformation transfer can generate "all the ARkit facial blend shapes for any 3D face" (MIT). — [deformation_transfer_ARkit_blendshapes](https://github.com/vasiliskatr/deformation_transfer_ARkit_blendshapes)

### Inferences
- There is no widely adopted, licensed, benchmarked FLAME-to-ARKit table. The available artefacts are a Drive link in an issue thread (unlicensed), a paper's learned converter (release unconfirmed), LAM's hand-made shapes (weights' licence disputed) and a days-old 1-star repository. For a commercial product none of these can be relied on as-is.
- The "about three quarters" self-assessment and the high least-squares residual reported for LAM's shapes both point the same way: FLAME's PCA expression space and the ARKit semantic basis do not map linearly onto each other without loss. A linear 51-to-103 matrix is adequate for driving FLAME from ARKit weights, but the inverse is lossy.
- For this product the direction that matters is not parameter conversion but geometry: the output mesh must carry 52 ARKit shapes. If the fitted model is FLAME or GNM, the practical route is to build ARKit shapes on that topology once (deformation transfer from ICT-FaceKit, then manual clean-up), not to convert expression coefficients at run time. Starting from ICT-FaceKit avoids the step entirely.
- MediaPipe's 52 coefficients can drive an ICT-FaceKit rig by name mapping, with the two split shapes (`browInnerUp`, `cheekPuff`) duplicated to left and right.

### Gaps
- No quantitative evaluation (vertex error or perceptual study) of any FLAME-to-ARKit mapping was found.
- Whether NVIDIA Audio2Face's blendshape solve targets ARKit-52 names by default, and whether the NVIDIA Open Model License allows on-device redistribution in a paid app, were not verified.
- A "LiveLink community" FLAME mapping was searched for and not found.
- FaceVerse: the licence of the released PCA model file and checkpoints (as distinct from the BSD-2 code) was not confirmed; the training data is the authors' own scan set.
- Whether ICT-FaceKit lacks `tongueOut` was inferred from counts, not read from the blendshape list.

## 3. Which open-source fitting and tracking tools exist, under which licence, and which can run on a phone?

### Takeaway
Almost every accurate FLAME estimator (DECA, EMOCA, MICA, metrical-tracker, TEMPEH, VHAP, Pixel3DMM, SHeaP) is non-commercial; the MIT-licensed regressors (3DDFA_V2, 3DDFA-V3, Deep3DFaceRecon) are tied to the non-commercial Basel model, and SMIRK's MIT code was trained with MICA supervision on FLAME. The only fully permissive chain found is classical optimisation code (eos under Apache-2.0, photometric_optimization and flame-head-tracker's own code under MIT, GNM's fitting utilities under Apache 2.0) combined with a permissive model and MediaPipe landmarks.

### Cited Findings

Licence and maintenance (all from the GitHub API on 2026-12-02 unless another source is given):

| Tool | Model it outputs | Code / weights licence (as stated) | Last push | Source |
|---|---|---|---|---|
| DECA | FLAME | MPI "Software Copyright License for non-commercial scientific research purposes" covering "model, data and software"; commercial use prohibited | 2023-07-23 | [DECA](https://github.com/yfeng95/DECA) |
| EMOCA v2 | FLAME | Same MPI non-commercial licence | 2024-12-06 | [EMOCA](https://github.com/radekd91/emoca) |
| MICA | FLAME (neutral, metric) | Same MPI non-commercial licence | 2025-03-17 | [MICA](https://github.com/Zielon/MICA) |
| metrical-tracker | FLAME | Same MPI non-commercial licence | 2023-07-23 | [metrical-tracker](https://github.com/Zielon/metrical-tracker) |
| TEMPEH | FLAME-topology heads from calibrated multi-view | Non-commercial; "any use for commercial ... purposes is prohibited" | 2023-06-13 | [TEMPEH licence](https://tempeh.is.tue.mpg.de/license.html) |
| VHAP | FLAME (single- and multi-view video tracker) | CC BY-NC-SA 4.0 | 2026-08-24 | [VHAP](https://github.com/ShenhanQian/VHAP) |
| Pixel3DMM | FLAME | CC BY-NC 4.0 | 2026-01-12 | [Pixel3DMM](https://github.com/SimonGiebenhain/pixel3dmm) |
| SHeaP | FLAME | CC BY-NC 4.0 | 2026-05-04 | [SHeaP](https://github.com/nlml/SHeaP) |
| SMIRK | FLAME | MIT (code) | 2024-05-31 | [SMIRK](https://github.com/georgeretsi/smirk) |
| 3DDFA_V2 | BFM | MIT (code) | 2024-02-02 | [3DDFA_V2](https://github.com/cleardusk/3DDFA_V2) |
| 3DDFA-V3 | BFM (35,709 vertices) | MIT (code) | 2024-11-10 | [3DDFA-V3](https://github.com/wang-zidu/3DDFA-V3) |
| Deep3DFaceRecon_pytorch | BFM09 + `Exp_Pca.bin` | MIT (code) | 2024-11-26 | [Deep3DFaceRecon_pytorch](https://github.com/sicxu/Deep3DFaceRecon_pytorch) |
| FaceVerse | FaceVerse | BSD-2-Clause (code) | 2024-12-19 | [FaceVerse](https://github.com/LizhenWangT/FaceVerse) |
| flame-head-tracker | FLAME | MIT for the author's code, "but it contains dependencies (such as FLAME, DECA, MICA, etc.) that are subject to their own license terms" | 2026-06-28 | [flame-head-tracker](https://github.com/PeizhiYan/flame-head-tracker) |
| photometric_optimization | FLAME | MIT (code) | 2022-03-31 | [photometric_optimization](https://github.com/HavenFeng/photometric_optimization) |
| flame-fitting | FLAME (scan and landmark fitting) | No licence file | 2023-02-16 | [flame-fitting](https://github.com/Rubikplayer/flame-fitting) |
| FlowFace | FLAME | No licence file | 2024-12-16 | [flowface](https://github.com/felixtaubner/flowface) |
| eos | Surrey / 4DFM / BFM 2009, 2017 / LYHM | Apache-2.0 (code) | 2025-05-01 | [eos](https://github.com/patrikhuber/eos) |
| GNM fitting utilities | GNM Head | Apache-2.0 | 2026-12-02 | [google/GNM](https://github.com/google/GNM) |
| LAM | FLAME-rigged Gaussian head | Apache-2.0 (code); weights' licence disputed | 2026-06-10 | [LAM](https://github.com/aigc3d/LAM) |

Size, dependencies and compute:
- SMIRK's encoders are `tf_mobilenetv3_small_minimal_100` and `tf_mobilenetv3_large_minimal_100` (timm). — [SMIRK source](https://github.com/georgeretsi/smirk/blob/main/src/smirk_encoder.py)
- SMIRK pretraining: "we train all 3 encoders (pose, shape, and expression) using only the extracted landmarks and the output of MICA", and installation downloads FLAME (registration required). — [SMIRK README](https://github.com/georgeretsi/smirk)
- 3DDFA_V2: MobileNet-V1 at 120 x 120 with 3.27M parameters and 183.5M MACs (a x0.5 variant has 0.85M parameters); ONNX Runtime CPU inference 1.35 to 4.4 ms on a 2018 MacBook Pro i5 depending on thread count. — [3DDFA_V2 README](https://github.com/cleardusk/3DDFA_V2)
- 3DDFA-V3: ResNet-50 by default; a MobileNet-V3 "fast version" was added on 2024-06-14 "which achieves similar results to the ResNet-50 version at a higher speed". — [3DDFA-V3 README](https://github.com/wang-zidu/3DDFA-V3)
- Deep3DFaceRecon_pytorch: ResNet-50 backbone; requires BFM09 (access via the Basel site) and uses ArcFace features for its training loss. — [Deep3DFaceRecon_pytorch README](https://github.com/sicxu/Deep3DFaceRecon_pytorch)
- Pixel3DMM: DINOv2 ViT-Base backbone predicting per-pixel normals and UV coordinates, followed by 500 Adam steps of FLAME optimisation, "about 30 seconds" in the authors' unoptimised implementation; trained on 2 x 48 GB GPUs for about 3 days. — [Pixel3DMM paper, arXiv 2505.00615](https://arxiv.org/html/2505.00615v1)
- flame-head-tracker: uses MediaPipe Face Landmarker (and saves its 52 blendshape scores); offers landmark-based fitting and photometric fitting, the latter at "~1.9s/frame ... (on Nvidia 4090)". — [flame-head-tracker README](https://github.com/PeizhiYan/flame-head-tracker)
- eos: header-only C++11/14; linear shape-to-landmark fitting (Aldrian and Smith 2013), expression blendshape fitting, contour and edge fitting, and experimental non-linear cost functions with Ceres; ships the low-resolution Surrey shape model `sfm_shape_3448.bin`. — [eos README](https://github.com/patrikhuber/eos)
- Wood et al. (Microsoft): dense landmarks plus model fitting run "at over 150FPS on a single CPU thread" (4.1 ms landmark network with MobileNet V2 and 320 landmarks, 2.3 ms Levenberg-Marquardt fit on an i5-11600K). The offline variant uses ResNet-101 and 703 landmarks. Release of code or model is not stated. — [Wood et al., ECCV 2022 (ar5iv)](https://ar5iv.labs.arxiv.org/html/2204.02776)
- MediaPipe's face mesh network ran in 2.5 ms on an iPhone XS and 7.4 ms on a Pixel 3 (2019 paper, via search summary). — [Kartynnik et al., arXiv 1907.06724](https://arxiv.org/pdf/1907.06724)
- 2026 additions seen but not verified in detail: Skullptor (CVPR 2026), a feed-forward multi-view normal predictor for head reconstruction "in seconds", whose arXiv version says code and model are released (repository not confirmed); KaoLRM (January 2026), which repurposes a large reconstruction model for FLAME regression; RealDenseFace (August 2026), a real-time monocular method using dense UV-space priors; Apple's HeadsUp (ECCV 2026), Gaussian heads from studio multi-view capture with no official code (all via search summary). — [Skullptor, arXiv 2602.21100](https://arxiv.org/html/2602.21100); [KaoLRM, arXiv 2601.12736](https://arxiv.org/pdf/2601.12736); [RealDenseFace, arXiv 2608.09238](https://arxiv.org/pdf/2608.09238); [HeadsUp project page](https://apple.github.io/ml-headsup/)

### Inferences
- Three licence layers have to be cleared separately for every estimator: (a) the code, (b) the pretrained weights and what supervised them, (c) the head model the weights output into. The MIT-labelled tools fail on (b) or (c): 3DDFA_V2, 3DDFA-V3 and Deep3DFaceRecon emit Basel-model coefficients (non-commercial model); SMIRK's weights were pretrained against MICA outputs and FLAME 2020 (both non-commercial), and its repository's MIT file does not address that.
- No pretrained identity-shape regressor with clearly commercial weights was found. A commercially clean pipeline therefore has to be optimisation-based (model fitting to landmarks and, optionally, image terms), or the team must train its own regressor on data it is allowed to use (for example synthetic renders of a permissive model).
- On-device feasibility, judged from sizes and timings above:
  - Realistic on a phone: MediaPipe landmarks (Apache-2.0, milliseconds); landmark-only linear or Gauss-Newton/LM fitting of a linear model (2.3 ms per fit on one desktop CPU thread in Wood et al.; eos is plain C++); MobileNet-class regressors (3DDFA_V2 at 3.27M parameters; SMIRK's MobileNetV3 encoders; 3DDFA-V3 MobileNet-V3) are small enough for Core ML / TFLite conversion in principle, licences aside.
  - Mac or desktop GPU only, as published: Pixel3DMM (ViT-B plus 30 s of Adam with a differentiable renderer), photometric fitting in flame-head-tracker (1.9 s per frame on an RTX 4090), VHAP, metrical-tracker, TEMPEH (calibrated multi-camera), MICA (ArcFace-based; backbone size not confirmed here), DECA / EMOCA (ResNet-50 class).
- flame-head-tracker is the closest open example of the user's intended pipeline (MediaPipe landmarks to FLAME, optional photometric refinement), and its own code is MIT; swapping its FLAME 2020 dependency for FLAME 2023 Open and dropping the DECA / MICA initialisers would be needed for a commercial path.

### Gaps
- TokenFace (ICCV 2023) and HiFace (ICCV 2023): no public code or weights were found; one search returned nothing. Unverified either way.
- Whether any party has retrained DECA / SMIRK-style regressors against FLAME 2023 Open with commercially usable data was not found.
- The licence of the Surrey low-resolution model file shipped inside eos (as distinct from the Apache-2.0 code) was not checked and must be before use.
- Actual Core ML / TFLite conversions and phone timings for SMIRK, 3DDFA-V3 or MICA were not found; the feasibility statements above are inferences from model size.
- Skullptor, KaoLRM and RealDenseFace licences and repositories were not confirmed (the RealDenseFace PDF exceeded the fetch size limit).
- MICA backbone parameter count was not sourced.

## 4. How accurate are these methods on standard benchmarks (NoW, REALY, Stirling/ESRC)?

### Takeaway
On NoW (neutral-face scan-to-mesh distance after rigid alignment) the best single-image methods reach 0.76 to 0.90 mm median, while the unfitted FLAME mean template already scores 1.21 mm; so the entire gap between "no personalisation" and the state of the art is roughly 0.3 to 0.45 mm of median error. Multi-view input helps measurably (Microsoft's dense-landmark fit: 1.02 mm single-view to 0.81 mm multi-view), and the number of landmarks matters (68 landmarks: 1.38 mm mean; 703 landmarks: 1.17 mm mean on NoW validation).

### Cited Findings

NoW, non-metrical leaderboard (official page, last updated 27.10.2025; median / mean / std in mm). — [NoW non-metrical leaderboard](https://now.is.tue.mpg.de/nonmetricalevaluation.html)

| Method | Median | Mean | Std |
|---|---|---|---|
| TokenFace (ICCV 2023) | 0.76 | 0.95 | 0.82 |
| FlowFace (CVPR 2024) | 0.87 | 1.07 | 0.88 |
| LookMa, Hewitt et al. (SIGGRAPH Asia 2024) | 0.89 | 1.11 | 0.93 |
| MICA (ECCV 2022) | 0.90 | 1.11 | 0.92 |
| SHeaP (ICCV 2025) | 0.95 | 1.18 | 0.99 |
| AlbedoGAN (2023) | 0.98 | 1.21 | 0.99 |
| Wood et al., dense landmarks (ECCV 2022) | 1.02 | 1.28 | 1.08 |
| DECA (SIGGRAPH 2021) | 1.09 | 1.38 | 1.18 |
| Deep3DFaceRecon PyTorch | 1.11 | 1.41 | 1.21 |
| RingNet (CVPR 2019) | 1.21 | 1.53 | 1.31 |
| FLAME 2020 template (no fitting) | 1.21 | 1.53 | 1.31 |
| 3DDFA-V2 (failed on a few images) | 1.23 | 1.57 | 1.39 |
| PRNet (ECCV 2018) | 1.50 | 1.98 | 1.88 |

- Pixel3DMM reports 0.87 / 1.07 / 0.89 on NoW in its own paper; it is not on the official leaderboard page read. The authors say they match FlowFace on NoW but do worse than TokenFace. — [Pixel3DMM, arXiv 2505.00615](https://arxiv.org/html/2505.00615v1)

NoW, metrical leaderboard (no scale in the alignment; page last updated 26.08.2022). — [NoW metrical leaderboard](https://now.is.tue.mpg.de/metricalevaluation.html)

| Method | Median | Mean | Std |
|---|---|---|---|
| TokenFace | 0.97 | 1.24 | 1.07 |
| MICA | 1.08 | 1.37 | 1.17 |
| DECA | 1.35 | 1.80 | 1.64 |
| Wood et al. | 1.36 | 1.73 | 1.47 |
| FLAME 2020 template | 1.49 | 1.92 | 1.68 |
| 3DDFA-V2 | 1.53 | 2.06 | 1.95 |
| Deep3DFaceRecon PyTorch | 1.62 | 2.21 | 2.08 |

Single-view versus multi-view, same method (Wood et al., dense landmarks). — [Wood et al., ECCV 2022 (ar5iv)](https://ar5iv.labs.arxiv.org/html/2204.02776)
- NoW single-view: 1.02 / 1.28 / 1.08. NoW multi-view: 0.81 / 1.01 / 0.84 (previous multi-view method, Bai et al.: 1.08 / 1.35 / 1.15).
- MICC Florence mean error (cooperative / indoor / outdoor): single-view 1.64 / 1.62 / 1.61 mm; multi-view 1.43 / 1.42 / 1.42 mm. Multi-view baselines: Piotraschke and Blanz 1.68 / 1.67 / 1.72; Deng et al. 1.60 / 1.61 / 1.63.
- Landmark-count ablation on the NoW validation set (mean error): 68 landmarks 1.38 mm; 320 landmarks 1.24 mm; 703 landmarks 1.17 mm; 703 landmarks without predicted per-landmark uncertainty 1.26 mm.

REALY (100 LYHM subjects, region-wise error in mm after region-aware bICP alignment; original paper's Table 4). — [REALY paper (ar5iv)](https://ar5iv.labs.arxiv.org/html/2203.09729)

| Method | Nose | Mouth | Forehead | Cheek | All |
|---|---|---|---|---|---|
| Deep3D | 1.719 | 1.368 | 2.015 | 1.528 | 1.657 |
| MGCNet | 1.771 | 1.417 | 2.268 | 1.639 | 1.774 |
| GANFit | 1.928 | 1.812 | 2.402 | 1.329 | 1.868 |
| 3DDFA-v2 | 1.903 | 1.597 | 2.477 | 1.757 | 1.926 |
| DECA (coarse) | 1.697 | 2.516 | 2.349 | 1.479 | 2.010 |
| PRNet | 1.923 | 1.838 | 2.429 | 1.863 | 2.013 |
| RingNet | 1.934 | 2.074 | 2.995 | 2.028 | 2.258 |

- Later REALY numbers reported by other papers (frontal view, all-region): HRN about 1.54, Deep3D about 1.66, DECA about 2.01, MICA about 2.13 (MICA: nose 1.585, mouth 3.478, forehead 2.374, cheek 1.099) (via search summary). — [Chai et al., arXiv 2304.12483](https://arxiv.org/pdf/2304.12483)
- An aggregator lists 3DDFA-V3 at about 1.44 overall on REALY side view (HRN 1.468) and MICA at 2.145, which disagrees slightly with the 2.125 quoted in the paper above (via search summary). — [hyper.ai REALY side-view leaderboard](https://hyper.ai/de/sota/tasks/3d-face-reconstruction/benchmark/3d-face-reconstruction-on-realy-side-view); contradicted by [arXiv 2304.12483](https://arxiv.org/pdf/2304.12483)

Pixel3DMM's own NeRSemble-based benchmark (L2 Chamfer distance in mm; neutral / posed). — [Pixel3DMM, arXiv 2505.00615](https://arxiv.org/html/2505.00615v1)
- Neutral: Pixel3DMM 1.12, MICA 1.14, FlowFace 1.31, DECA 1.40, EMOCAv2 1.49.
- Posed (expressive): Pixel3DMM 1.11, FlowFace 1.33, metrical-tracker 1.37, DECA 1.61, TokenFace 1.78, EMOCAv2 1.78.
- FaceScape benchmark (Chamfer distance): Pixel3DMM 1.76, FlowFace 2.21, TokenFace 3.70, DECA 4.69.

Model capacity ceiling (scan fitting, not image fitting). — [GNM Head, arXiv 2607.23687 v3](https://arxiv.org/html/2607.23687v3)
- Fitting directly to 15,000 3D scans: FLAME 0.780 mm median (0.971 mean), GNM 0.623 mm median (0.748 mean).

### Inferences
- Putting the user's own measurement in context: on NoW the unfitted mean face scores 1.21 mm median (non-metrical). Relative to that, MICA removes about 26% of the median error, TokenFace about 37%, Microsoft's multi-view dense-landmark fit about 33%, and DECA about 10%. These percentages are not the same quantity as "fraction of identity shape difference recovered" (NoW error includes scan noise, alignment slack and a floor that no model reaches), but they show that recovering only about a third of what separates a person from the mean face is normal for published methods, not a sign of a broken pipeline.
- The landmark-count ablation is the most directly relevant published evidence for a landmark-only fit: a 68-landmark fit scored 1.38 mm mean on NoW validation, which is in the same range as the mean template's 1.53 mm mean on the test set (different splits, so only indicative). Sparse landmarks carry little identity information; dense landmarks with predicted uncertainty carry substantially more.
- Multi-view input gives a consistent gain of roughly 0.2 mm (about 12 to 20%) for the same landmark-based method, on both NoW and MICC Florence.
- TokenFace's lead on NoW does not transfer to expressive or out-of-distribution data (it is the worst listed method on Pixel3DMM's posed benchmark and on FaceScape), so NoW ranking alone is a poor selector.
- A FLAME-class linear model fitted to a perfect 3D scan still leaves about 0.78 mm median residual on Google's data; image-based errors of 0.8 to 0.9 mm on NoW are therefore close to what the model class allows.
- REALY numbers are larger than NoW numbers for the same methods because the protocols differ (region-wise alignment, different scans); the two benchmarks cannot be compared by value.

### Gaps
- Stirling / ESRC benchmark numbers were not retrieved in this pass.
- No benchmark entry exists for a MediaPipe-landmark-only fit on NoW, REALY or Stirling; nothing found reports one.
- NoW numbers for SMIRK and EMOCA on the official test leaderboard were not found (SMIRK targets expression, not neutral identity shape).
- The official NoW page has no separate multi-view table; the multi-view figures above come from the Wood et al. paper.
- REALY results for Pixel3DMM, SHeaP and other 2025-2026 methods were not found.

## 5. What is the classical multi-view optimisation recipe for fitting a linear head model from 3-5 photos, how accurate is it, and is there permissive code?

### Takeaway
The recipe is a joint non-linear least-squares problem with one shared identity vector and per-photo camera, pose and expression, driven by a landmark reprojection term (ideally dense and uncertainty-weighted), an identity prior, an expression prior, and optionally photometric and silhouette terms through a differentiable renderer. The best-documented result for the landmark-only form is 0.81 mm median on NoW multi-view and about 1.42 mm mean on MICC Florence; permissive code exists in pieces (eos, photometric_optimization, flame-head-tracker, GNM fitting utilities) but not as one ready-made multi-photo fitter for a permissive model.

### Cited Findings
- Energy used by Wood et al.: E = E_landmarks + E_identity + E_expression + E_joints + E_temporal + E_intersect. The landmark term divides squared reprojection error by 2 sigma squared using the network's predicted per-landmark uncertainty; the identity term is the negative log-likelihood under a Gaussian mixture fitted to head scans; expression and joint terms are squared norms; the intersection term penalises skin entering the eyeballs or teeth. Solvers: Levenberg-Marquardt for real time, L-BFGS for offline multi-view. — [Wood et al., ECCV 2022 (ar5iv)](https://ar5iv.labs.arxiv.org/html/2204.02776)
- Accuracy of that landmark-only recipe: NoW multi-view 0.81 / 1.01 / 0.84 mm (median / mean / std) versus 1.02 / 1.28 / 1.08 single-view; MICC Florence multi-view about 1.42 mm mean versus about 1.62 single-view. — [Wood et al., ECCV 2022 (ar5iv)](https://ar5iv.labs.arxiv.org/html/2204.02776)
- Effect of the uncertainty weighting: with 703 landmarks, removing predicted sigma worsens NoW validation mean error from 1.17 to 1.26 mm. — [Wood et al., ECCV 2022 (ar5iv)](https://ar5iv.labs.arxiv.org/html/2204.02776)
- GNM's paper uses the same pattern: single-view and multi-view fitting "with shared identity across frames and per-frame expression" from about 600 dense landmarks, plus an optional temporal smoothness term; multi-view and in-the-wild results are qualitative only. — [GNM Head, arXiv 2607.23687 v3](https://arxiv.org/html/2607.23687v3)
- Pixel3DMM replaces sparse landmarks and photometric terms with predicted per-pixel normals and UV coordinates as the fitting targets (500 Adam steps, about 30 s), arguing that sparse landmarks and photometric terms struggle with extreme viewpoints and expressions. — [Pixel3DMM, arXiv 2505.00615](https://arxiv.org/html/2505.00615v1)
- ASM (2023) argues that reconstruction from uncalibrated multi-view images needs more capacity than a standard 3DMM and reports state-of-the-art multi-view results on Florence MICC Coop. — [ASM, arXiv 2304.09423](https://arxiv.org/abs/2304.09423)
- A smartphone-video method (SLAM plus keypoints, not constrained to a model subspace) claims to beat single- and multi-view baselines; a search summary of the paper quotes a median accuracy of around 0.95 mm against structured-light scans. — [High Accuracy Face Geometry Capture using a Smartphone Video, arXiv 2003.08583](https://arxiv.org/abs/2003.08583)
- Permissive code for the pieces:
  - eos (Apache-2.0): linear shape-to-landmark fitting, expression blendshape fitting, contour and edge fitting, experimental Ceres non-linear fitting; multi-image support was not confirmed in the lines read. — [eos](https://github.com/patrikhuber/eos)
  - photometric_optimization (MIT): PyTorch photometric FLAME fitting with a differentiable renderer. — [photometric_optimization](https://github.com/HavenFeng/photometric_optimization)
  - flame-head-tracker (MIT for own code): MediaPipe-landmark fitting and photometric fitting of FLAME. — [flame-head-tracker](https://github.com/PeizhiYan/flame-head-tracker)
  - GNM `fitting_utils` and landmark definitions (Apache-2.0). — [google/GNM](https://github.com/google/GNM)
- Non-commercial reference implementations of the full recipe: VHAP (CC BY-NC-SA 4.0; single- and multi-view) and metrical-tracker (MPI non-commercial). — [VHAP](https://github.com/ShenhanQian/VHAP); [metrical-tracker](https://github.com/Zielon/metrical-tracker)
- Differentiable-rendering dependencies: PyTorch3D and nvdiffrast both report non-SPDX licences through the GitHub API (NOASSERTION). — [pytorch3d](https://github.com/facebookresearch/pytorch3d); [nvdiffrast](https://github.com/NVlabs/nvdiffrast)

### Inferences
- The user's measurement (30% of identity recovered with MediaPipe landmarks, 87% with perfect 2D landmarks, depth recovered far worse than the image-plane directions) matches the published picture: the optimisation itself is not the bottleneck, the landmarks are. Wood et al. get from 1.38 to 1.17 mm purely by going from 68 to 703 landmarks and a further gain from weighting by uncertainty.
- Depth is weakly constrained in any landmark-only fit from near-frontal photos; it becomes observable only through parallax between views (wide yaw baseline) or through shading/normal cues. Adding profile or three-quarter views and a silhouette/contour term (jaw line, nose profile) addresses exactly the axis where the user measured 15% recovery.
- For a commercial on-device pipeline, the missing ingredient is a permissively licensed dense-landmark or normal/UV predictor. Microsoft's is unreleased and its training data is research-only; Pixel3DMM's is CC BY-NC. Training one on synthetic renders of a permissive model (ICT-FaceKit, FLAME 2023 Open or GNM) is the route the published work implies.
- A landmark-only fit is cheap enough for a phone (2.3 ms per LM solve on a desktop CPU thread). Photometric and silhouette terms need a differentiable rasteriser; on-device that means a custom Metal / GPU implementation or restricting to analytic contour terms, so they are better treated as a Mac-prototype refinement first.
- Since PyTorch3D and nvdiffrast are prototype-only dependencies (and their licences need reading), nothing from them needs to ship in the phone build.

### Gaps
- No published accuracy figure was found for the full classical combination (landmarks + photometric + silhouette) on exactly 3 to 5 uncalibrated phone photos; the numbers above are for landmark-only multi-view fitting and for single-image methods.
- The 0.95 mm figure for the smartphone-video method comes from a search summary; the abstract page read did not contain it.
- No single permissive repository was found that performs shared-identity multi-photo fitting of ICT-FaceKit, FLAME 2023 Open or GNM end to end; `gh search` for "FLAME multi-view fitting" returned nothing.
- ASM's per-model RMSE table (BFM versus FLAME versus ASM for N views) was not retrieved.
- Exact licence terms of PyTorch3D (BSD-style) and nvdiffrast (NVIDIA source code licence) were not read here.

## 6. How is blendshape / rig transfer done for a fixed-topology template versus an arbitrary-topology scan, and which open implementations exist?

### Takeaway
With a fixed-topology linear model the rig comes for free: the personalised neutral is mean + identity basis x coefficients, and the generic expression deltas are added on top; optional "example-based facial rigging" personalises those deltas from a few captured expressions. With an arbitrary-topology scan one first registers the template to the scan (non-rigid ICP) and then either keeps the template topology or pushes the shapes across with deformation transfer; MIT-licensed implementations exist for all three steps.

### Cited Findings
- Linear-model case: FLAME "combines a linear identity shape space ... with an articulated neck, jaw, and eyeballs, pose-dependent corrective blendshapes, and additional global expression blendshapes"; ICT-FaceKit provides 100 identity modes and 53 expression blendshapes on one topology. — [FLAME-Universe README](https://github.com/TimoBolkart/FLAME-Universe); [ICT-FaceKit repository](https://github.com/USC-ICT/ICT-FaceKit)
- Example-based facial rigging (Li et al., SIGGRAPH 2010), open implementation (MIT, last push 2022-01-16): "Provided a set of generic blend shapes and a new face with a small number of scanned training poses ... the algorithm can progressively deform the generic blend shapes so that they can reproduce the training poses optimally". All inputs must share one topology; its demo data uses the ICT-FaceKit face mesh and ARKit blendshapes. — [example_based_facial_rigging_ARkit_blendshapes](https://github.com/vasiliskatr/example_based_facial_rigging_ARkit_blendshapes)
- Deformation transfer (Sumner and Popovic 2004) for ARKit shapes (MIT, last push 2022-01-14): "Implementation of the deformation transfer paper and its application in generating all the ARkit facial blend shapes for any 3D face"; the rigging repository points to it for the case where "a target face ... is in a different topology than the generic blend shapes". — [deformation_transfer_ARkit_blendshapes](https://github.com/vasiliskatr/deformation_transfer_ARkit_blendshapes)
- Other deformation-transfer implementations found (gh API): mickare/Deformation-Transfer-for-Triangle-Meshes (MIT, 2021), chand81/Deformation-Transfer (MIT, 2014), Golevka/deformation-transfer (no licence, 2012). — [mickare](https://github.com/mickare/Deformation-Transfer-for-Triangle-Meshes); [chand81](https://github.com/chand81/Deformation-Transfer); [Golevka](https://github.com/Golevka/deformation-transfer)
- Non-rigid ICP implementations (gh API): wuhaozhe/pytorch-nicp (MIT, last push 2021-11-09), charlienash/nricp (MIT, MATLAB, 2018), MeshMonk (Apache-2.0, last push 2026-11-29). — [pytorch-nicp](https://github.com/wuhaozhe/pytorch-nicp); [nricp](https://github.com/charlienash/nricp); [MeshMonk](https://github.com/TheWebMonks/meshmonk)
- Model-to-model registration examples: BFM_to_FLAME (no licence file) and FLAME_TO_HACK (FLAME to an ICT-FaceKit-topology model, via search summary). — [BFM_to_FLAME](https://github.com/TimoBolkart/BFM_to_FLAME); [FLAME_TO_HACK](https://github.com/aoru45/FLAME_TO_HACK)
- A 2026 open-source editor issue describes the standard pipeline as: fit an ICT template to the target topology with non-rigid ICP, then apply ARKit blendshape deformation transfer (via search summary). — [QtMeshEditor issue #889](https://github.com/fernandotonon/QtMeshEditor/issues/889)
- OmniFaceRig (June 2026) proposes "fully automatic inner-mouth-aware face rigging across diverse 3D character topologies" (title only; via search summary). — [OmniFaceRig, arXiv 2606.08043](https://arxiv.org/pdf/2606.08043)
- Rigid sub-parts in practice: research pipelines attach teeth to the neck and jaw joints (upper teeth follow the head, lower teeth follow the jaw) (via search summary). — [HRAvatar, arXiv 2503.08224](https://arxiv.org/pdf/2503.08224)

### Inferences
- For this product the fixed-topology route is the right one: if identity is solved as coefficients of ICT-FaceKit's 100 identity modes, the 53 ARKit-named deltas, eyes, teeth, gums, tongue and mouth socket are already attached and nothing needs transferring. The only per-user computation is the identity solve, plus placing rigid parts (eyeballs, teeth) from the fitted geometry.
- Generic expression deltas applied to a new identity are an approximation (a wide jaw and a narrow jaw do not smile with the same displacement field). Example-based facial rigging is the documented fix, and it needs a few expression photos per user; it is a later-stage refinement, not a prerequisite.
- Non-rigid ICP plus deformation transfer becomes necessary only if the identity geometry comes from somewhere other than the template model (a photogrammetry or generative mesh, or a FLAME / GNM fit that must be moved onto an ARKit-rigged topology). In that case NRICP of the ICT template to the source surface, done once per user, keeps the output on fixed topology.
- All three algorithms reduce to sparse linear least-squares solves on meshes of 10k to 27k vertices, which is feasible on a phone CPU; the listed implementations are Python / MATLAB references and would need porting.
- Most of these reference repositories are unmaintained (2012 to 2022). They are small enough to be reimplemented; treat them as algorithm references more than as dependencies.

### Gaps
- No licence-cleared, maintained library was found that does example-based facial rigging or ARKit deformation transfer in C++ / Swift / Kotlin for mobile.
- OmniFaceRig's code availability and licence were not checked.
- No source was found that quantifies the error of using generic ARKit deltas on a personalised identity versus personalised deltas.
- Commercial tools that practitioners commonly use for this step (for example wrapping software) were out of scope and not surveyed.

## 7. What do practitioners report about MediaPipe Face Landmarker's 478 landmarks as a geometry source?

### Takeaway
Google's own documentation and paper say the z coordinate is relative, weak-perspective-scaled and supervised only by synthetic renders of a morphable model, and that accuracy was evaluated in 2D only; no source was found that measures MediaPipe's 3D output against ground-truth scans in millimetres. The user's own measurement (about 30% identity recovery, 15% in depth) is therefore more specific than anything published.

### Cited Findings
- MediaPipe's documentation: the Face Landmark model works in screen space and "the Z coordinate is relative and is scaled as the X coordinate under the weak perspective projection" (via search summary). — [MediaPipe face mesh documentation](https://github.com/google-ai-edge/mediapipe/blob/master/docs/solutions/face_mesh.md)
- Google's forum answer: z-coordinates are relative to the face's centre of mass and scaled proportionally to face width; ML Kit describes z as depth scaled to image size with the origin at the average depth of the 468 points (via search summary). — [MediaPipe Google Group thread](https://groups.google.com/g/mediapipe/c/T5qDG5a_KBY); [ML Kit face mesh concepts](https://developers.google.com/ml-kit/vision/face-mesh-detection/concepts)
- The original paper: "As the z-coordinates are obtained exclusively from the synthetic supervision, we report the 2D-only errors". Reported accuracy is a mean absolute distance normalised by interocular distance: 3.96% for the full 256 x 256 model, 5.15% and 5.29% for lighter models, against a human-annotator ambiguity of 2.56%, on 1.7K images (via search summary). — [Kartynnik et al., arXiv 1907.06724](https://arxiv.org/pdf/1907.06724)
- A 2026 clinical-phenotyping paper states that MediaPipe's depth is reported by its authors as not metrically accurate, that x and y were refined against human annotation while z was supervised only by synthetic renders of a morphable face model, and chose to replace per-image depth with a mean canonical depth table (and tested z = 0) (via search summary). — [FaceKit, arXiv 2610.09288](https://arxiv.org/pdf/2610.09288)
- The canonical face model is a single static mesh; head pose is estimated by rigidly fitting it to the runtime landmarks (via search summary). — [MediaPipe 3D Face Transform blog](https://developers.googleblog.com/en/mediapipe-3d-face-transform/)
- Practitioners recover metric scale with outside assumptions, for example a constant iris diameter (via search summary). — [WebEyeTrack, arXiv 2508.19544](https://arxiv.org/pdf/2508.19544)
- Landmark-correspondence error is a separate problem from depth: a 2026 issue on a MediaPipe-to-68-landmark mapping measures face-contour correspondences against a reference head model at 9.90 mm mean (up to 18.9 mm) before correction and 8.75 mm after, and notes that about 7 mm of that is the two models having different face shapes (the last figure via search summary). — [Mediapipe_2_Dlib_Landmarks issue #4](https://github.com/PeizhiYan/Mediapipe_2_Dlib_Landmarks/issues/4)
- For comparison, a landmark predictor built for geometry: 703 dense landmarks with per-landmark uncertainty, trained on synthetic data with exact vertex correspondence, give 1.17 mm mean on NoW validation versus 1.38 mm for 68 landmarks. — [Wood et al., ECCV 2022 (ar5iv)](https://ar5iv.labs.arxiv.org/html/2204.02776)
- The blendshape model inside Face Landmarker uses only 146 of the 478 landmarks as input. — [MediaPipe Face Landmarker guide](https://developers.google.com/edge/mediapipe/solutions/vision/face_landmarker)

### Inferences
- MediaPipe's 3D output should be treated as 2D landmarks plus a prior-shaped depth guess: z never saw real depth during training, so it mostly reflects the synthetic morphable model's average depth for that 2D configuration. This is the mechanism behind "regularised towards a canonical face" and is consistent with the user's finding that depth variation is recovered far worse (15%) than image-plane variation (about half).
- Because x and y were trained against human annotation of semantically defined points, they also slide along contours (jaw line, face oval) as the head turns; contour landmarks in particular are not fixed surface points. The contour-mapping issue above shows centimetre-scale correspondence errors on the jaw line, so jaw-line landmarks should be down-weighted or replaced by a silhouette term when fitting.
- The user's 87% recovery with perfect 2D landmarks shows that the fitting formulation is sound; the 30% with MediaPipe quantifies the landmark error itself. No published source contradicts or refines that number.
- Practical consequences: use only MediaPipe's x and y, never z; rely on multi-view parallax for depth; weight landmarks by reliability (inner face over contour); and expect the largest gain from replacing or supplementing MediaPipe with a predictor trained for vertex-accurate correspondence on the chosen template.

### Gaps
- No paper, benchmark entry or blog post was found that reports MediaPipe face mesh error in millimetres against 3D scans, or that quantifies how strongly its 3D output is pulled towards the canonical face. A search of the MediaPipe issue tracker for z-accuracy issues returned nothing through the API query used.
- The MediaPipe model card for FaceLandmarker-V2 (which may state depth limitations and licence explicitly) was not retrieved.
- No source was found that evaluates MediaPipe's 2D landmark accuracy at large yaw (profile views), which matters for a 3-photo capture.
- "3D Face Reconstruction Error Decomposed" (arXiv 2505.18025) surfaced as a possibly relevant benchmark toolkit but was not read and did not appear to include MediaPipe.
