# The generative-AI route to game-quality cartoon 3D characters: 2D stylization, image-to-3D, and turning output into a 52-ARKit-blendshape head (state as of 2026-12-15)

Reading guide for the report writer:
- Two use cases are kept apart throughout. **RUNTIME** = on the user's phone, per user, photo never leaves the device, no commercial avatar SDK/service. **OFFLINE** = the team makes assets on its own machines or with paid tools, from its own art or synthetic images (never users' photos), and ships the finished files.
- "Verified" = read on 2026-12-15 from the repo's LICENSE/README, the Hugging Face card/metadata, or the paper. Items read only through a search summary or an aggregator are marked "(secondary)".
- The licence table for 3D generators was already built on 2026-12-10 in `research_notes/Ticari lisanslı 3D saç modelleri/goruntuden_3d_modeller.md`; it is not repeated here. This file adds what is new, corrects two points in it, and covers stylization, rigging, wrapping and law.
- Nothing here is legal advice. No model was run for these notes; every quality statement is somebody else's.

**Overall answer (inference from everything below).**
1. RUNTIME generation of the *character* (mesh, hair, rig) per user: no. No mesh generator of usable quality fits a phone, and the one modern on-device editor with public weights (DreamLite) is licensed CC BY-NC.
2. RUNTIME 2D stylization: technically possible on an iPhone 13, but it yields a picture, not a head, and would pass input noise on to the character, which is the failure already seen in the team's first attempt.
3. OFFLINE: yes, as a concept-art and sculpt-blockout tool for a fixed library (heads, hair, textures). A human artist must still finish each asset, for quality and for copyright ownership.
4. Rig: do not generate it. Wrap the ICT-FaceKit topology (MIT, separate eyes/teeth/tongue, ARKit-named shapes) onto each finished cartoon head offline, transfer the shapes, and hand-correct eyelids and lips. The phone then only *selects and blends* library assets from measured features.

## 1. Open-weight portrait stylization/editing models: licence, quality, hardware, and can any run on an iPhone 13 or Galaxy A56?

### Takeaway
For OFFLINE work there are strong, freely usable editors (FLUX.2 [klein] 4B, Qwen-Image-Edit-2511, both Apache-2.0). For RUNTIME, the field's best on-device editor, DreamLite, has Apache-2.0 code but **CC BY-NC 4.0 weights**, and almost every classic face toonifier is non-commercial. The only ready-made permissible-looking phone path is MediaPipe Face Stylizer (real-time, 256 px, 2023 quality) or a small model the team trains itself.

### Cited Findings

**Server/desktop-class editors (OFFLINE candidates)**

| Model | Weights licence (verified on HF metadata) | Note |
|---|---|---|
| FLUX.2 [klein] 4B | Apache-2.0 | ~13 GB VRAM, distilled, generation + editing |
| FLUX.2 [klein] 9B, FLUX.2 [dev], FLUX.1 Kontext [dev] | FLUX non-commercial licence (gated) | but see the output clause below |
| Qwen-Image-Edit-2511 / 2509, Qwen-Image-Layered | Apache-2.0 | repo is 57.7 GB |
| Z-Image, Z-Image-Turbo | Apache-2.0 | text-to-image; no public Z-Image-Edit weights found |
| LongCat-Image-Edit, Step1X-Edit v1p2 | Apache-2.0 | not evaluated here |
| SDXL base 1.0 | CreativeML OpenRAIL++ | base for InstantID / IP-Adapter |
| DreamO, UNO (ByteDance) | Apache-2.0 | subject/identity customization; underlying FLUX base has its own licence |

- Table sources: [klein 4B](https://huggingface.co/black-forest-labs/FLUX.2-klein-4B), [klein 9B](https://huggingface.co/black-forest-labs/FLUX.2-klein-9B), [FLUX.2 dev](https://huggingface.co/black-forest-labs/FLUX.2-dev), [Kontext dev](https://huggingface.co/black-forest-labs/FLUX.1-Kontext-dev), [Qwen-Image-Edit-2511](https://huggingface.co/Qwen/Qwen-Image-Edit-2511), [Qwen-Image-Layered](https://huggingface.co/Qwen/Qwen-Image-Layered), [Z-Image](https://huggingface.co/Tongyi-MAI/Z-Image), [LongCat-Image-Edit](https://huggingface.co/meituan-longcat/LongCat-Image-Edit), [Step1X-Edit](https://huggingface.co/stepfun-ai/Step1X-Edit-v1p2), [SDXL](https://huggingface.co/stabilityai/stable-diffusion-xl-base-1.0), [DreamO](https://huggingface.co/ByteDance/DreamO), [UNO](https://huggingface.co/bytedance-research/UNO)
- klein 4B "fits in ~13GB VRAM"; weights "available for commercial use under the Apache 2.0 license" — [FLUX.2 klein 4B card](https://huggingface.co/black-forest-labs/FLUX.2-klein-4B)
- The FLUX non-commercial licence restricts the *model*, but says of outputs: "You may use Output for any purpose (including for commercial purposes), except as expressly prohibited herein", and bars training a competing model on outputs. It also requires content filtering or review, and AI disclosure where law requires — [FLUX.2 non-commercial licence text](https://github.com/black-forest-labs/flux2/tree/main/model_licenses)
- Independent comparison (arXiv, Dec 2026, CelebA-style edits, not stylization): FLUX.2 [dev] shifts face alignment, [klein] preserves it better but over-smooths faces, Qwen-Image-Edit-2511 scores best on similarity; klein is much smaller and faster (secondary, read via search summary) — [arXiv 2612.08545](https://arxiv.org/pdf/2612.08545)
- Qwen's own page claims reduced image drift and better character consistency in 2511 (vendor claim) — [Qwen-Image-Edit-2511](https://huggingface.co/Qwen/Qwen-Image-Edit-2511)

**Identity adapters: the licence trap is the face encoder**
- InstantID: code Apache-2.0, but the README says the InsightFace models it needs "are for non-commercial research purposes only" and "Our released checkpoints are also for research purposes only" — although the HF metadata says apache-2.0 — [InstantID README](https://github.com/instantX-research/InstantID/blob/main/README.md), [HF card](https://huggingface.co/InstantX/InstantID)
- InsightFace: code MIT, models "available for non-commercial research purposes only"; commercial licence by contacting them — [InsightFace README](https://github.com/deepinsight/insightface/blob/master/README.md)
- PuLID and IP-Adapter: repos Apache-2.0 — [PuLID](https://github.com/ToTheBeginning/PuLID), [IP-Adapter](https://github.com/tencent-ailab/IP-Adapter). Their face variants' dependence on InsightFace was not re-verified (see Gaps).

**GAN toonifiers: mostly non-commercial**

| Tool | Licence (verified) |
|---|---|
| VToonify, DualStyleGAN | S-Lab License 1.0, non-commercial — [VToonify](https://github.com/williamyang1991/VToonify/blob/main/LICENSE.md), [DualStyleGAN](https://github.com/williamyang1991/DualStyleGAN/blob/main/LICENSE.md) |
| AnimeGANv2, AnimeGANv3 | "non-commercial purposes"; commercial authorization by email — [v2](https://github.com/TachibanaYoshino/AnimeGANv2), [v3](https://github.com/TachibanaYoshino/AnimeGANv3) |
| DCT-Net | Apache-2.0 repo — [DCT-Net](https://github.com/menyifang/DCT-Net) |
| JoJoGAN, animegan2-pytorch | MIT repos — [JoJoGAN](https://github.com/mchong6/JoJoGAN), [animegan2-pytorch](https://github.com/bryandlee/animegan2-pytorch) |

- Underlying issue: the FFHQ dataset is CC BY-NC-SA 4.0 — [ffhq-dataset](https://github.com/NVlabs/ffhq-dataset) — and NVIDIA describes its pretrained StyleGAN2 models as for non-commercial use (secondary) — [NGC StyleGAN2](https://catalog.ngc.nvidia.com/orgs/nvidia/teams/research/models/stylegan2)

**On-device evidence**
- **iPhone 13, measured by Apple/Hugging Face:** Stable Diffusion 2.1-base, 512x512, 20 steps, 6-bit: **10.8 s** end to end (with memory-saving mode on), 2.53 it/s. iPhone 14: 8.6 s; iPhone 12 mini: 18.5 s. Tests from Aug 2023 — [ml-stable-diffusion README](https://github.com/apple/ml-stable-diffusion/blob/main/README.md)
- SDXL on phones in the same README: 86 s on iPhone 13 Pro Max, 31 s on iPhone 15 Pro Max — [same](https://github.com/apple/ml-stable-diffusion/blob/main/README.md)
- The README warns that generation can exceed 2 GB peak memory and may still be killed on some iPhones; it recommends compressing below 6 bits — [same](https://github.com/apple/ml-stable-diffusion/blob/main/README.md)
- **DreamLite** (ByteDance, 0.39B): generates or edits 1024x1024 in 4 steps, ~3 s on iPhone 17 Pro — [DreamLite README](https://github.com/ByteVisionLab/DreamLite). On Xiaomi 14 the U-Net takes 415 ms for 4 steps, but that figure **excludes the 2B text encoder**, replaced by precomputed embeddings — [paper](https://arxiv.org/html/2603.28713)
- DreamLite quality: ImgEdit style score 4.42 vs 4.43 for FLUX Kontext dev (28-step base model); the 4-step phone model drops overall from 4.11 to 3.8. The paper lists portrait identity preservation as a weak spot — [paper](https://arxiv.org/html/2603.28713)
- DreamLite licence: "Code: Apache-2.0. Model weights: ... CC BY-NC 4.0"; the README adds that commercial use is "strictly prohibited" — [README](https://github.com/ByteVisionLab/DreamLite), [mobile weights card](https://huggingface.co/carlofkl/DreamLite-mobile)
- DreamLite2 (Dec 2026): 0.39B, 4-step 1024 px editing in under 3 s on iPhone 17 Pro; abstract states no code or weights release — [arXiv 2612.12225](https://arxiv.org/abs/2612.12225)
- BlazeEdit (Google, 2026): 195M parameters, no text encoder, 290 ms per pass on a Pixel 10 Edge TPU; tasks include sticker-style subject stylization; no weights release mentioned — [arXiv 2605.28067](https://arxiv.org/html/2605.28067)
- EdgeFusion (Samsung, 2024): 512x512 in under 1 s on a Samsung Exynos NPU (secondary; flagship-class research model) — [arXiv 2404.11925](https://arxiv.org/html/2404.11925v1)
- Snapdragon 8 Gen 3: 5-10 s at 512 px, 20 steps; mid-range phones falling back to CPU: 30-60 s. Both are one app developer's estimates (secondary) — [dev.to guide](https://dev.to/alichherawalla/how-to-run-stable-diffusion-on-your-android-phone-on-device-ai-image-generation-2gbe)
- **MediaPipe Face Stylizer**: 256 px generator + encoder = 12.6 ms on iPhone 13 Pro, ~23.6 ms on iPhone 11, ~29.7 ms on Galaxy S10; tunable from one or a few style images via Model Maker; Android, iOS and web APIs — [Google Research](https://research.google/blog/mediapipe-facestylizer-on-device-real-time-few-shot-face-stylization/). The ready-made model file is still downloadable (29.8 MB, dated Sept 2023) — [model file](https://storage.googleapis.com/mediapipe-models/face_stylizer/blaze_face_stylizer/float32/latest/face_stylizer_color_sketch.task)
- A 2022 GAN method reports 30 fps portrait stylization at 512x512 on mobile from few style examples — [arXiv 2211.15549](https://arxiv.org/html/2211.15549v2)

### Inferences
- An iPhone 13 could run a distilled 4-step SD-class image-to-image model in roughly 2-5 s (20 steps take ~8 s at 2.53 it/s, so 4 steps take ~1.6 s plus encoder, decoder and load). This is arithmetic, not a measurement.
- For the Galaxy A56, plan on "unknown, probably tens of seconds for diffusion on GPU/CPU". No evidence was found for it. Small GAN/U-Net stylizers should run there; large diffusion should not be assumed.
- The clean RUNTIME recipe, if 2D stylization is wanted at all: use Apache-2.0 klein 4B or Qwen-Image-Edit OFFLINE to turn licensed or synthetic faces into paired data in the house style, then train a small (2-10M parameter) image-to-image network. Do not use FLUX [dev]/9B outputs if the student could count as a competing model.
- The bigger point: a stylized portrait gives no mesh, hair, or blendshapes. Its realistic runtime uses are narrow: a 2D profile picture, or a hint for choosing library parts. The team already measures skin, hair and eye colour and 478 landmarks, which serve that purpose with less noise.

### Gaps
- No benchmark of any image generator on Exynos 1580 / Galaxy A56 was found.
- No head-to-head test of portrait-to-cartoon identity retention across klein, Qwen-Image-Edit and Kontext was found.
- Licence and training data of the bundled MediaPipe stylizer *weights* were not found (the MediaPipe code repo licence does not settle this). Check the model card before shipping.
- SnapFusion and MobileDiffusion were not investigated beyond noting them; no public weights were verified.
- Training-data provenance of the DCT-Net and JoJoGAN weights (likely FFHQ/StyleGAN2) was not verified, so "MIT/Apache" on those repos should not be relied on.

## 2. Image-to-3D: what can be used, quality for stylized heads and hair, topology, price, output ownership

### Takeaway
OFFLINE, two routes are workable: open TRELLIS.2 / Pixal3D (MIT, 24 GB-class GPU), or paid Tripo/Meshy/Rodin, which give native quads and paid-plan rights for roughly US $20-120 a month. Avoid Hunyuan3D open weights for a global app: Turkey is inside the licensed territory, but outputs may not be displayed in the EU, UK or South Korea. Faces and hair remain the weakest area for every tool, so treat output as blockout, not finished heads.

### Cited Findings

**Licences: confirmations and corrections to the 10 December notes**
- Hunyuan3D 2.1: territory is worldwide "excluding the territory of the European Union, United Kingdom and South Korea". Turkey is not named and so falls inside. But section 5(c) bars using, distributing or *displaying* "Output or results" outside the territory, and above 1M monthly users a separate licence is needed. "Tencent claims no rights in Outputs" — [Hunyuan3D-2.1 LICENSE](https://github.com/Tencent-Hunyuan/Hunyuan3D-2.1/blob/main/LICENSE)
- Hosted Hunyuan is separate: Tencent closed older HunyuanTo3D 2.5 endpoints on 2026-10-20 and directs users to HY-3D-3.1 on its cloud (secondary) — [Cinevva timeline](https://app.cinevva.com/guides/ai-3d-model-generation-timeline-2026)
- **Correction 1, Pixal3D:** the licence text is plain MIT with no territory clause, but the HF card metadata carries `extra_gated_eu_disallowed: true` (the repo is currently not gated) — [Pixal3D card](https://huggingface.co/TencentARC/Pixal3D), [LICENSE](https://huggingface.co/TencentARC/Pixal3D/blob/main/LICENSE)
- **Correction 2, Pixal3D:** the current `main` inference script uses **DINOv3** and the **RMBG-2.0** background remover, not DINOv2 only as noted earlier — [inference.py](https://github.com/TencentARC/Pixal3D/blob/main/inference.py). RMBG-2.0 is CC BY-NC — [RMBG-2.0](https://huggingface.co/briaai/RMBG-2.0). Several Pixal3D renderer files also reference nvdiffrast — [repo](https://github.com/TencentARC/Pixal3D/tree/main/pixal3d/renderers)
- Pixal3D gained multi-view weights and an `inference_mv.py` script — [repo](https://github.com/TencentARC/Pixal3D), [weights](https://huggingface.co/TencentARC/Pixal3D/tree/main)
- TRELLIS.2 (MIT, >=24 GB VRAM), TripoSG (MIT), Step1X-3D (Apache-2.0), SF3D/SPAR3D (free below US $1M revenue), SAM 3D Objects (SAM License, >=32 GB): sources and caveats in the 10 December file; repo licences re-checked today for [TRELLIS.2](https://github.com/microsoft/TRELLIS.2), [Step1X-3D](https://github.com/stepfun-ai/Step1X-3D), [SAM 3D Objects](https://github.com/facebookresearch/sam-3d-objects)

**New in 2026** (dates secondary, from [Cinevva timeline](https://app.cinevva.com/guides/ai-3d-model-generation-timeline-2026))
- Meshy 6 (Jan), Tripo P1.0/H3.1 (Mar), Rodin Gen-2.5 (May), Pixal3D (May), Meshy 7 (Aug), Tripo P2.0 (21 Sep), Hi3D v1.0 open weights (23 Oct; geometry refinement only, own licence).
- No evidence of TRELLIS.3 or open Hunyuan3D 3.x weights was found.

**Hosted tools: price and rights (OFFLINE only)**

| Tool | Price found | Rights |
|---|---|---|
| Meshy | Free: 10 downloads/mo; paid tiers up from Starter; Pro ~US $20/mo, 1,000 credits (secondary) | Free output CC BY 4.0; paid "Private & Customer owned"; "you own all assets you create" on paid plans — [pricing](https://www.meshy.ai/pricing), [docs](https://docs.meshy.ai/en/webapp/pricing) |
| Tripo | Pro $20, Max $90, Team $110/seat per month; plans renamed Nov 2026 (secondary) — [Toolradar](https://toolradar.com/tools/tripo-ai/pricing) | Free: Tripo keeps all rights to inputs and outputs; paid: user holds rights, commercial use allowed (secondary, via search) — [Tripo help](https://www.tripo3d.ai/help/privacy-policy/can-i-use-models-commercially) |
| Rodin (Hyper3D) | $30-120/mo (secondary) — [Costbench](https://costbench.com/compare/rodin-hyper3d-vs-tripo-ai/) | "private or commercial use depending on your subscription plan" — [terms](https://hyper3d.ai/legal/terms?lang=en) |

- Tripo's pages contradict each other on free-tier use: one says CC BY 4.0, the help page says Tripo retains rights — [blog](https://www.tripo3d.ai/blog/commercial-use-ai-3d-models) vs [help](https://www.tripo3d.ai/help/privacy-policy/can-i-use-models-commercially)
- API price per model on fal.ai: about US $0.16-0.48 (10 December file, section 4)

**Quality on people, faces and hair**
- Design4real (updated Sept 2026) calls faces and organic beings the most demanding case: asymmetry, "a bit eerie", blurry eyes and teeth in textures, hair often "a rough mass". It finds face tools good enough for background characters, not main animated ones — [Design4real](https://design4real.de/en/3d-models-with-ki/)
- The same article says Tripo P2.0 natively outputs up to 25,000 quads, near hand-modelled quality; Hi3D reaches ~2M polygons and needs retopology — [Design4real](https://design4real.de/en/3d-models-with-ki/)
- Counter-measurement: three identical prompts across public "arena" downloads came back at 11,028 to 2,762,652 triangles, with up to 2,952 non-manifold edges in one model's files — [OpenQuads](https://github.com/wangsheng1991/openquads)
- TRELLIS hair complaints: an open hair issue and user reports of poor faces (10 December file, section 3) — [TRELLIS.2 issue #56](https://github.com/microsoft/TRELLIS.2/issues/56), [TRELLIS issue #129](https://github.com/microsoft/TRELLIS/issues/129)

**Hair specifically: HairDeck is the notable exception**
- HairDeck (Oct 2026, code and checkpoints Apache-2.0) turns one character image into stylized **hair cards** with UVs, per-card colours and spring-bone chains, exported as GLB/VRM — [card](https://huggingface.co/hyz317/HairDeck), [repo](https://github.com/hyz317/HairDeck)
- ~69 cards per style, 1.33 s per image on an RTX A6000; trained on 36,440 VRoid hairstyles; failure rate 3.5% on test characters, 10% on in-the-wild images; very short hair and alpha-textured realistic hair are outside its training range — [paper](https://arxiv.org/html/2610.40599)

### Inferences
- The 10 December notes scored HairDeck low because its anime training was a drawback for *realistic* hair. For a *cartoon* library that becomes an advantage. It directly targets the "clay/brain-fold hair" complaint, since it outputs designed strand cards rather than one fused shell. It is the single most promising generative component found here, OFFLINE.
- Stylized input helps image-to-3D: smooth, simple forms suit these models better than photos. This is plausible but unproven (one user called Hunyuan3D 2.1 "great for low detail chibi stuff", 10 December file).
- Hunyuan is ruled out for anything shipped worldwide, even OFFLINE, because the clause follows the *outputs*.
- For a small team, one month of a paid plan is cheaper than setting up a 24 GB GPU. Open models win when volume, repeatability or keeping art private matters.

### Gaps
- No controlled test on stylized *heads* (eyes, lids, lips) across these tools was found; nearly all "best of 2026" pages are written by or for vendors.
- Hyper3D's ownership clause and Tripo's full terms could not be opened (timeout / 403). Read both before buying, and save a dated copy.
- VRoid-derived training data behind HairDeck (CHARM dataset) has no licence stated in the paper. Likewise no vendor indemnity was verified.
- CSM pricing and terms were not checked.

## 3. Parts, retopology, auto-rigging, and automatic facial blendshapes for a stylized head

### Takeaway
Part separation and quad remeshing are usable offline. Body auto-rigging is solved but irrelevant, because UniRig-style tools predict skeletons, not facial shapes. Automatic facial rigs for stylized heads now exist in research (OmniFaceRig, RigAnyFace) with impressive numbers, but neither has released code, and OmniFaceRig's dataset is non-commercial. The practical option today is the semi-automatic Blender add-on Faceit (52 ARKit shapes, US $78).

### Cited Findings

**Part-separated characters**
- StdGEN (CVPR 2025, Apache-2.0): splits one image into body, clothes and **hair** in up to 3 minutes; trained on 10,811 VRoid anime models; eyes and teeth are **not** separated; stylistic bias toward slim anime faces — [paper](https://arxiv.org/html/2411.05738), [repo](https://github.com/hyz317/StdGEN)
- CharacterGen (Apache-2.0): per the StdGEN authors, hair and clothing "stick together and are attached to the base human model" — [repo](https://github.com/zjp-shadow/CharacterGen), [StdGEN paper](https://arxiv.org/html/2411.05738)
- PartCrafter, HoloPart, FlexPart: MIT — [PartCrafter](https://github.com/wgsxm/PartCrafter), [HoloPart](https://github.com/VAST-AI-Research/HoloPart), [FlexPart](https://github.com/Gucci233/FlexPart). Hunyuan3D-Part: Tencent licence with the same EU/UK/Korea exclusion (10 December file)

**Retopology**

| Tool | Licence | Note |
|---|---|---|
| Instant Meshes, QuadriFlow | BSD-style, commercial use OK — [IM](https://github.com/wjakob/instant-meshes/blob/master/LICENSE.txt), [QF](https://github.com/hjwdzh/QuadriFlow/blob/master/LICENSE.txt) | field-aligned quads, no facial edge loops |
| AutoRemesher | MIT, active Dec 2026 — [repo](https://github.com/huxingyi/autoremesher) | |
| QuadWild | GPL-3.0 — [repo](https://github.com/nicopietroni/quadwild) | fine as an offline tool |
| MeshAnything V1/V2 | S-Lab, **non-commercial** — [V2](https://github.com/buaacyw/MeshAnythingV2/blob/main/LICENSE.txt) | max 1,600 faces — [README](https://github.com/buaacyw/MeshAnythingV2) |
| LATO.2 | MIT — [card](https://huggingface.co/0x4c48/LATO.2) | 2026 topology-aware generator |
| Hunyuan3D-PolyGen 1.5 | hosted only as far as found; native quads (secondary) — [Scenario](https://www.scenario.com/models/hunyuan-polygen-15) | |

**Auto-rigging**
- UniRig (MIT): predicts skeleton and skinning; README lists no facial shapes — [UniRig](https://github.com/VAST-AI-Research/UniRig). SkinTokens, its sibling, is MIT — [repo](https://github.com/VAST-AI-Research/SkinTokens)
- RigAnything: Adobe Research License, non-commercial only — [LICENSE](https://github.com/Isabella98Liu/RigAnything/blob/main/LICENSE.md). Anymate: no licence file — [repo](https://github.com/yfde/Anymate)

**Facial blendshapes for arbitrary stylized heads**
- **OmniFaceRig** (Meta, SIGGRAPH Asia 2026): input is a static surface mesh with no mouth interior. It detects the face, fits a template (human, long-muzzle, short-muzzle), then builds teeth, gums and tongue and up to 155 FACS shapes by deformation transfer, in 20-30 s on an A100 — [paper](https://arxiv.org/html/2606.08043v1)
- Its benchmark on 300 human/humanoid assets: mean error 0.92 vs 3.12 for plain deformation transfer; success 99.0% vs 82.4% — [paper, table 9](https://arxiv.org/html/2606.08043v1)
- The GitHub repo holds the dataset (1,345 rigged stylized characters), under the **FAIR Noncommercial Research** licence; no pipeline code release was found — [repo](https://github.com/facebookresearch/omnifacerig)
- **RigAnyFace** (Penn State/Roblox, Nov 2025): predicts 48 FACS poses + 48 correctives on any triangulation, including separate eyeballs and teeth; 3.1 s on a T4; no code release mentioned — [paper](https://arxiv.org/html/2511.18601v1). OmniFaceRig's authors confirm its code is not public — [paper](https://arxiv.org/html/2606.08043v1)
- RegHead (2026): blendshapes for *non-humanoid* heads in ~5 s; no release stated — [summary](https://www.alphaxiv.org/abs/2607.12206.md)
- TOPOS (2026): single image to a head in fixed MetaHuman topology (24,049 vertices) in ~1 s; trained on realistic heads; "will release" code, none found; hair not generated — [paper](https://arxiv.org/html/2605.14594)
- **Faceit** (Blender add-on): semi-automatic 52 ARKit shape keys; works on "realistic, cartoon or even anthropomorphic models"; needs one connected face surface, neutral pose, eyes open, mouth shut, clean edge flow — [geometry docs](https://faceit-doc.readthedocs.io/en/latest/geometry/). US $78 (ARKit edition), GPL, 10,300+ sales — [Superhive](https://superhivemarket.com/products/faceit)
- Faceit's own FAQ lists the recurring faults: eyelids clipping through eyeballs after baking (shape keys move in straight lines, lids move in arcs), odd `mouthClose`, and non-spherical anime eyes needing manual pivots — [FAQ](https://faceit-doc.readthedocs.io/en/latest/FAQ/)

### Inferences
- Remeshers make tidy quads but not the concentric loops around eyes and mouth that blinking and speech need. That makes wrapping a known template (section 4) better than remeshing for the *face*. Remeshing still suits hair, hats and bodies.
- OmniFaceRig is valuable as a *published recipe*: template fit + deformation transfer + collision handling for lips against teeth. The team already owns the equivalent ingredients in ICT-FaceKit.
- Because all generated heads lack a usable mouth interior and separated eyes, those should come from the ICT template, never from the generator.

### Gaps
- No commercially licensed, downloadable model that outputs ARKit shapes for an arbitrary stylized head was found.
- Face-quality of PartCrafter/HoloPart/FlexPart on heads (does it yield clean eyeballs?) is undocumented.

## 4. Wrapping a cartoon head onto ICT-FaceKit and transferring the 52 blendshapes

### Takeaway
This is the most dependable bridge between generated/sculpted art and the existing app: because every head keeps ICT's topology and shape names, the current driving code works unchanged. Tools are cheap (Faceform Wrap US $570-1,070 perpetual). The known weak points are eyelids, lips and teeth collisions, and they need hand-made corrections for big-eyed designs.

### Cited Findings
- ICT-FaceKit Light is MIT. The template has separate face, mouth socket, eye sockets, gums/tongue, teeth, eyeballs and lash meshes; 53 expression shapes follow Apple ARKit naming, with some split into left/right — [ICT-FaceKit README](https://github.com/USC-ICT/ICT-FaceKit)
- Faceform Wrap: Indie perpetual node-locked $570 (revenue under $100,000/yr), Professional $1,070 node-locked, $1,470 floating (Dec 2025 prices) — [CG Channel](https://www.cgchannel.com/2025/12/faceform-releases-wrap-2025-11-and-wrap4d-2025-11/)
- EULA: the $100,000 revenue test uses the prior fiscal year, and any contractor working for the company needs a Professional licence regardless of own revenue — [Wrap EULA](https://docs.faceform.com/Wrap/LicenseAgreements/Wrap/WrapEULA.html). ZWrap for ZBrush starts at $99/yr (secondary) — [ZWrap](https://faceform.com/zwrap/)
- Wrap workflow: inner throat, nostrils, **eyelids** and lower neck are masked out before projection, i.e. they are not taken from the scan — [80.lv](https://80.lv/articles/creating-facial-expressions-in-wrap-3-3)
- Cheaper Blender options: Wrap for Blender ($49, GPL label; landmark pairs were still listed as planned) — [Superhive](https://superhivemarket.com/products/wrap4blender); BWrap (free tier: one template, one target, up to 50 point pairs) — [BWrap](https://superhivemarket.com/products/bwrap) (both secondary)
- Open-source NICP: a small Python implementation exists but marks its non-rigid step as to-do — [rafcy/nonrigid_icp](https://github.com/rafcy/nonrigid_icp) (secondary)

**Evidence on deformation transfer pitfalls**
- Plain deformation transfer succeeded on 82.4% of 300 stylized human/humanoid assets and averaged ~3.4 times the error of the collision-aware pipeline — [OmniFaceRig, table 9](https://arxiv.org/html/2606.08043v1)
- The same paper reports the outer face passing through teeth and gums in strong lip shapes; its fix is a collision constraint built from the teeth's convex hull (secondary) — [OmniFaceRig](https://arxiv.org/pdf/2606.08043)
- Standard deformation transfer is not contact-aware: lids may interpenetrate or fail to close (secondary, patent text) — [US 9,202,300](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/9202300)
- Adding virtual triangles between upper and lower lids/lips reduces such artifacts but handles individual expressions poorly (secondary) — [Kato](https://dspace5.zcu.cz/bitstream/11025/11920/1/Kato.pdf)
- Epic's guide for a stylized MetaHuman: mouth-corner and jawOpen combinations are the hard part; the automatic ML solver works on humans only, and the fallback takes about an hour per solve — [Epic docs](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-facial-rig-editing)

### Inferences
- Suggested OFFLINE pipeline per head:
  1. Concept images (klein 4B / Qwen-Image-Edit), several views, from prompts and the team's own sketches.
  2. Blockout with TRELLIS.2 or a paid tool, then artist sculpt and cleanup.
  3. Wrap the ICT *face* surface onto it with 40-80 landmarks. Keep lids, mouth socket, teeth and eyeballs from ICT, rescaled by hand.
  4. Deformation transfer of the 53 shapes, with lid-to-lid and lip-to-lip contact constraints.
  5. Artist corrects about 8-12 shapes: eyeBlink, eyeSquint, jawOpen, mouthClose, mouthPucker, mouthFunnel, smiles.
- Large eyes make lid travel longer, so a linear blink cuts through a bigger eyeball. The project's existing full-closure handling for enlarged eyes is directly reusable; adding one in-between blink shape is the standard alternative.
- Since every library head shares topology, heads can be *blended* on the phone, and the 478 landmarks can drive the weights. This gives per-person likeness with every result staying inside artist-approved shapes, which answers the "depends on input noise" complaint.
- A basic landmark-guided NICP can be written in-house from the published method; Wrap mainly saves artist time.

### Gaps
- No published case of wrapping ICT-FaceKit itself onto large-eyed cartoon heads was found; the first head should be a time-boxed trial.
- Hours per head are not documented anywhere reliable.
- Polywink and similar rigging services: current price and terms not found.

## 5. User reaction, consistency, and legal points

### Takeaway
AI-made assets are legally usable with paid-plan or permissive-model rights, but raw AI output is probably not copyrightable in the US, so human reworking is what makes the library ownable. Offline use faces light disclosure duties; runtime generation triggers more. Player dislike is strongest for visible AI art.

### Cited Findings

**User reaction**
- Quantic Foundry (late 2025): 85% of surveyed gamers negative about generative AI in games, 62% "very negative"; art is among the most disliked uses — [Quantic Foundry](https://quanticfoundry.com/2025/12/18/gen-ai/) (read via summary)
- Conflicting: a July 2026 survey found 31% of Steam users have a problem with AI in games, 43% are fine with it — [GamesRadar](https://www.gamesradar.com/games/survey-finds-only-31-percent-of-steam-users-have-a-problem-with-ai-in-games-with-43-percent-totally-fine-with-it/) (headline)

**Copyright and ownership**
- US Copyright Office, Part 2 (29 Jan 2025): protection needs human authorship; "the mere provision of prompts" is not enough; human modification or arrangement can be protected — [copyright.gov](https://www.copyright.gov/newsnet/2025/1060.html)
- The US Supreme Court declined *Thaler v. Perlmutter* on 2 March 2026, leaving the human-authorship rule in place; how much human input suffices is pending in *Allen v. Perlmutter* — [Holland & Knight](https://www.hklaw.com/en/insights/publications/2026/03/the-final-word-supreme-court-refuses-to-hear-case-on-ai-authorship), [Mayer Brown](https://www.mayerbrown.com/en/insights/publications/2026/03/supreme%20court%20denies%20review%20in%20ai%20authorship%20case) (secondary)
- *Disney/Universal v. Midjourney* (C.D. Cal. 2:25-cv-05275): no merits ruling found; 2026 filings are about discovery and motions — [MLex](https://www.mlex.com/mlex/artificial-intelligence/articles/2504374/midjourney-moves-for-judgment-against-disney-warner-s-us-copyright-claims), [The Art Newspaper](https://www.theartnewspaper.com/2026/07/09/midjourney-demands-hollywood-AI-secrets)

**Store policies**
- Apple 5.1.2(i): apps must disclose where personal data is shared with third parties, "including with third-party AI", and obtain explicit permission first — [App Review Guidelines](https://developer.apple.com/app-store/review/guidelines/)
- Steam (Jan 2026): disclosure covers AI content that players consume, not behind-the-scenes efficiency tools — [PC Gamer](https://www.pcgamer.com/software/ai/steam-updates-ai-disclosure-form-to-specify-that-its-focused-on-ai-generated-content-that-is-consumed-by-players-not-efficiency-tools-used-behind-the-scenes/)

**EU AI Act, Article 50**
- In force since 2 August 2026; systems already on the market had until 2 December 2026 for machine-readable marking; fines up to EUR 15M or 3% of turnover — [Goodwin](https://www.goodwinlaw.com/en/insights/publications/2026/08/alerts-technology-dpc-eu-ai-act-transparency-obligations-now-in-force)
- 50(2): *providers* of systems generating synthetic images/video must mark output, except for assistive standard editing. 50(4): deployers must disclose deepfakes, with a lighter duty for evidently artistic or fictional works — [Article 50](https://ai-act-service-desk.ec.europa.eu/en/ai-act/article-50)

### Inferences
- OFFLINE: shipping a finished, human-edited 3D library probably does not make the app a generative "AI system" under 50(2), and a cartoon is unlikely to be a "deepfake". Steam-type rules would still require disclosure, since players see the assets.
- RUNTIME: generating a new image per user on the phone probably makes the team a provider with a marking duty. Choosing and blending library assets probably does not. Both points need a lawyer.
- On-device processing avoids Apple's third-party-AI consent duty, because no data is shared.
- Style in itself is generally understood not to be protected, but names and characters are. Practical rule: never write "Pixar style" or "Disney style" in the product, store listing or marketing; keep studio, film and character names out of prompts and reference images; write an own style guide.
- Keep a provenance log per asset: tool, version, plan, date, saved terms, prompt, human edits. It supports copyright claims and protects against changing terms.
- Consistency is the main production risk: heads generated one by one drift in proportions and finish. A single style guide, one shared template topology, shared materials and one artist's final pass are the remedies.

### Gaps
- No authoritative source on "Pixar style" as a trademark risk was found; the statement above is general understanding, not sourced.
- Google Play's AI-content policy and Turkish law on AI authorship were not researched.

## 6. Decision summary: RUNTIME versus OFFLINE

### Takeaway
Use generative models OFFLINE only; keep the phone's job to measuring, selecting and blending. Start with a small trial before committing to a library.

### Cited Findings

| Step | RUNTIME on phone | OFFLINE by team |
|---|---|---|
| 2D stylization | Possible but weak value: [DreamLite weights are NC](https://huggingface.co/carlofkl/DreamLite-mobile); [MediaPipe stylizer](https://research.google/blog/mediapipe-facestylizer-on-device-real-time-few-shot-face-stylization/) is fast but 256 px | Yes: [klein 4B](https://huggingface.co/black-forest-labs/FLUX.2-klein-4B), [Qwen-Image-Edit-2511](https://huggingface.co/Qwen/Qwen-Image-Edit-2511) |
| Head mesh | No: [TRELLIS.2 needs 24 GB](https://github.com/microsoft/TRELLIS.2) | Blockout only, then artist |
| Hair | No | [HairDeck](https://github.com/hyz317/HairDeck) as first trial, then artist |
| Topology + 52 shapes | No | [Wrap](https://www.cgchannel.com/2025/12/faceform-releases-wrap-2025-11-and-wrap4d-2025-11/) or NICP to [ICT-FaceKit](https://github.com/USC-ICT/ICT-FaceKit); [Faceit](https://superhivemarket.com/products/faceit) as fallback |
| Rejected | any hosted service (photo leaves phone) | [Hunyuan3D weights](https://github.com/Tencent-Hunyuan/Hunyuan3D-2.1/blob/main/LICENSE), [MeshAnything](https://github.com/buaacyw/MeshAnythingV2/blob/main/LICENSE.txt), [RigAnything](https://github.com/Isabella98Liu/RigAnything/blob/main/LICENSE.md), [InstantID checkpoints](https://github.com/instantX-research/InstantID/blob/main/README.md), free tiers of hosted tools |

### Inferences
- Suggested trial, smallest test that settles the question: one head and three hairstyles.
  - Make the head twice: once from a generated blockout, once sculpted from scratch. Compare hours and looks.
  - Wrap both to ICT, transfer shapes, and run the existing speech and live-face clips.
  - Pass test: blink closes fully, lips seal on M/B/P, no teeth poke through, hair reads as a designed haircut from front, side and back.
- If the generated blockout does not clearly save artist hours, buy or commission heads instead, and keep generative tools for concept art, textures and hair.
- "Best quality" depends on the artist's final pass, not on the choice of generator. If no 3D character artist is available, that is the first gap to close.

### Gaps
- Cost and hours per finished asset are unknown until the trial.
- No evidence was found of a shipped product with AI-generated, ARKit-driven cartoon heads that documents its process.
