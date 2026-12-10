# Image-based 3D hair strand reconstruction / generation models and their commercial usability (state on 2026-12-10)

All licence statements below were read on 2026-12-10 from the primary source named in the link (the LICENSE file or README of the repository, the dataset's own terms page, or the arXiv / project page). "Could not be verified" means no primary source was found or opened. GitHub's API reports most of these licences as "NOASSERTION / Other"; that only means GitHub could not auto-classify the file, so the LICENSE text itself was opened in each case.

## 1. Release status and licences of each model (primary sources)

### Takeaway
Of roughly thirty models checked, only eleven have any public code, and every one that turns a photo or video into strands (HairStep, Neural Haircut, Gaussian Haircut, MonoHair, DiffLocks, Im2Haircut) is licensed non-commercial (CC BY-NC, CC BY-NC-SA, or a Meshcapade/MPI research licence). The only permissive (MIT) repositories are Perm and StrandHead, and neither is an image-to-strands model in its public form; the 2026 models (HairLRM, HairOrbit, HairGPT, HairFlow, Hao et al.) have no released code.

### Summary table

| Model (venue) | Produces | Input | Code | Weights | Code licence | Weights licence | Commercial use |
|---|---|---|---|---|---|---|---|
| HairStep (CVPR 2023) | strands | 1 photo | yes | yes | CC BY-NC 4.0 | "non-commercial research purposes only" | no |
| NeuralHDHair (CVPR 2022) | strands | 1 photo | partial (network training code) | none found | no LICENSE file | none | no (no permission granted) |
| Neural Haircut (ICCV 2023) | strands | multi-view images or monocular video | yes (original SamsungLabs repo now 404; author copies remain) | yes | CC BY-NC 4.0 | same ("code and model ... scientific research purposes") | no |
| Gaussian Haircut = "Human Hair Reconstruction with Strand-Aligned 3D Gaussians" (ECCV 2024) | strands + Gaussians | monocular video | yes | priors reused from Neural Haircut | CC BY-NC-SA 4.0 + Inria 3DGS licence | inherited, non-commercial | no |
| GaussianHair (ShanghaiTech, 2024) | hair Gaussians / strands | images (multi-view) | no (placeholder repo, "Comming soon") | no | no LICENSE file | — | no |
| MonoHair (CVPR 2024) | strands | monocular video | yes | yes (example data + third-party nets) | CC BY-NC 4.0 | not separately stated | no |
| DiffLocks (CVPR 2025) | ~100K strands | 1 photo | yes | yes (behind MPI registration) | Meshcapade/MPI non-commercial research licence | same licence ("Model & Software") | conditional (paid licence from Meshcapade) |
| Im2Haircut (ICCV 2025) | strands (10K–30K) | 1 photo or several | yes | yes (Google Drive) | README: Inria 3DGS terms + CC BY-NC-SA 4.0; no LICENSE file in repo | not stated | no |
| HAAR (CVPR 2024) | strands | text | yes | yes | CC BY-NC 4.0 | same ("code and model") | no |
| Perm (ICLR 2025, Adobe/Yale) | strands from a parametric latent | latent parameters (public); single photo (not public) | yes | yes (OneDrive) | MIT | not separately stated; trained on non-commercial Hair20k | conditional / unclear (see below) |
| StrandHead (ICCV 2025) | strand hair + head avatar | text | yes | no own weights (per-sample optimisation) | MIT | n/a; needs FLAME, Neural Haircut prior | conditional / in practice no |
| CT2Hair (SIGGRAPH 2023, Meta) | strands | CT scan of a wig | yes (archived) | n/a | CC BY-NC 4.0 | — | no |
| CHARM (SIGGRAPH Asia 2025) | anime hairstyle (control-point representation) | point cloud | yes | yes (Hugging Face) | GPL-3.0 | could not be verified | could not be verified (weights); code is copyleft |
| TANGLED (2025) | strands | 1..n images, linearts | no ("Upcoming") | no | — | — | no |
| GroomGen (SIGGRAPH Asia 2023) | strands (generative) | latent | no | no | — | — | no |
| GroomCap (2024) | strands | multi-view studio | no | no | — | — | no |
| Dr.Hair (CVPR 2024) | strands | multi-view | none found | none found | — | — | no |
| HairCUP (ICCV 2025) | Gaussian avatar with separable hair (not strands) | studio data; few-shot monocular | none found | none found | — | — | no |
| HairFormer (2025) | hair simulation, not reconstruction | hair latent + body pose | none found | none found | — | — | out of scope |
| Hairmony (SIGGRAPH Asia 2024, Microsoft) | hairstyle classification only | 1 photo | no | no | dataset only: R-UDA (non-commercial) | — | no; out of scope |
| StrandDesigner (2025) | strands | sketch | no ("will be released soon") | no | — | — | no |
| HairLRM (SIGGRAPH 2026) | strands | 1 image | none found | none found | — | — | no |
| HairOrbit (arXiv Apr 2026) | strands | 1 portrait | none found | none found | — | — | no |
| HairGPT (SIGGRAPH 2026) | strands | text or image | none (link is a placeholder) | none | — | — | no |
| Hao et al., "Strand-based Hairstyle Generation via Large Reconstruction and Multimodal Models" (arXiv Aug 2026) | strands | 1 image | none found | none found | — | — | no |
| HairFlow (arXiv Oct 2026) | strands | coarse mesh + multi-view sketches | none found | none found | — | — | no |

### Cited Findings

**HairStep**
- The LICENSE file is "Attribution-NonCommercial 4.0 International" (CC BY-NC 4.0). — [HairStep LICENSE](https://github.com/GAP-LAB-CUHK-SZ/HairStep/blob/main/LICENSE)
- README: "The HiSa & HiDa dataset and pre-trained checkpoints based on it are available for non-commercial research purposes only. All real images are collected from the Internet." — [HairStep README](https://github.com/GAP-LAB-CUHK-SZ/HairStep)
- Pretrained 3D networks are on Google Drive; the pipeline also needs the SAM checkpoint and 3DDFA_V2. The original hair matting came from Kuaishou Technology and "cannot be released"; the SAM substitute "fails sometimes". Code tested on torch 1.9.0, CUDA 11.1, Ubuntu 20.04. Repo last pushed 2026-03-30. — [HairStep README](https://github.com/GAP-LAB-CUHK-SZ/HairStep)
- Runtime 3–5 minutes on an RTX 3090, as reported by the Im2Haircut paper. — [Im2Haircut paper](https://arxiv.org/html/2509.01469v1)

**NeuralHDHair**
- The repository has no LICENSE file (GitHub API reports licence: none); the README offers only training commands for the three networks and says "Data, some data processing and rendering code do not have permissions and cannot open source temporarily." No pretrained weights are linked. Needs an NVIDIA GPU + CUDA 11.1. Last pushed 2023-12-06. — [NeuralHDHair README](https://github.com/KeyuWu-CS/NeuralHDHair)

**Neural Haircut (Samsung)**
- The original repository URL returned HTTP 404 on 2026-12-10, and so did the project page samsunglabs.github.io/NeuralHaircut. — [SamsungLabs/NeuralHaircut](https://github.com/SamsungLabs/NeuralHaircut)
- Copies of the official code remain under author-named accounts. The LICENSE.txt there is "Attribution-NonCommercial 4.0 International" and the README says "This code and model are available for scientific research purposes as defined in the LICENSE.txt file." — [egorzakharov/NeuralHaircut LICENSE.txt](https://github.com/egorzakharov/NeuralHaircut/blob/main/LICENSE.txt); [Vanessik/NeuralHaircut](https://github.com/Vanessik/NeuralHaircut)
- Input is "multi-view images or monocular video"; pretrained models are on Google Drive; it depends on NeuS, k-diffusion, MODNet, CDGNet, npbgpp, FLAME fitting and PIXIE. — [Vanessik/NeuralHaircut](https://github.com/Vanessik/NeuralHaircut)

**Gaussian Haircut (same paper as "Human Hair Reconstruction with Strand-Aligned 3D Gaussians")**
- The repository description and citation show the two names are one work: "Gaussian Haircut: Human Hair Reconstruction with Strand-Aligned 3D Gaussians". — [eth-ait/GaussianHaircut](https://github.com/eth-ait/GaussianHaircut)
- LICENSE.md is "Attribution-NonCommercial-ShareAlike 4.0 International"; README: "This code is based on the 3D Gaussian Splatting project. For terms and conditions, please refer to LICENSE_3DGS. The rest of the code is distributed under CC BY-NC-SA 4.0." — [GaussianHaircut LICENSE.md](https://github.com/eth-ait/GaussianHaircut/blob/main/LICENSE.md); [GaussianHaircut README](https://github.com/eth-ait/GaussianHaircut)
- It reuses from Neural Haircut the "FLAME fitting pipeline, strand prior and hairstyle diffusion prior", plus PIXIE, Face-Alignment and OpenPose. Last pushed 2025-01-16. — [GaussianHaircut README](https://github.com/eth-ait/GaussianHaircut)
- Runtime roughly 10 hours per subject, as reported by the Im2Haircut paper. — [Im2Haircut paper](https://arxiv.org/html/2509.01469v1)

**GaussianHair (ShanghaiTech)**
- The repo holds only a README, a requirements file and media; the README says "Comming soon...". No LICENSE file. Last pushed 2024-02-29. — [HaiminLuo/GaussianHair](https://github.com/HaiminLuo/GaussianHair)

**MonoHair**
- LICENSE.txt is "Attribution-NonCommercial 4.0 International". — [MonoHair LICENSE.txt](https://github.com/KeyuWu-CS/MonoHair/blob/master/LICENSE.txt)
- "Give a monocular video, MonoHair reconstruct a high-fidelity 3D strand model." Tested on Ubuntu 22.04, PyTorch 1.11, CUDA 11.3, RTX 3090Ti. Own videos need COLMAP and Instant-NGP training first. Uses MODNet, CDGNet, face-parsing, DELTA, DeepMVSHair, and FLAME for the avatar template. Last pushed 2024-08-14. — [MonoHair repository](https://github.com/KeyuWu-CS/MonoHair)

**DiffLocks (Meshcapade / MPI)**
- LICENSE title: "DiffLocks License (Non-Commercial Scientific Research Use Only)". Copyright owners: "Meshcapade GmbH and Max Planck Institute for Intelligent Systems". Use is allowed "for the sole purpose of performing non-commercial scientific research, non-commercial education, or non-commercial artistic projects". — [DiffLocks LICENSE](https://github.com/Meshcapade/difflocks/blob/main/LICENSE)
- The same licence prohibits "incorporation in a commercial product, use in a commercial service, or production of other artifacts for commercial purposes", and prohibits using the software "to train methods/algorithms/neural networks/etc. for commercial ... use". Derivative works, "retrained models, fine-tuned models" included, stay non-commercial. — [DiffLocks LICENSE](https://github.com/Meshcapade/difflocks/blob/main/LICENSE)
- "Commercial licensing opportunities: For commercial uses of the Software, please send email to sales@meshcapade.com". — [DiffLocks LICENSE](https://github.com/Meshcapade/difflocks/blob/main/LICENSE)
- The licence covers "the DiffLocks model, data and software"; the dataset licence page carries the same terms and the same sales contact. — [DiffLocks dataset licence](https://difflocks.is.tue.mpg.de/license.html)
- Checkpoints are downloaded with a script that requires a registered account at difflocks.is.tue.mpg.de. Inference and training code are both in the repo. Last pushed 2025-10-31. — [DiffLocks repository](https://github.com/Meshcapade/difflocks)
- Input is a single RGB image; output about 100K strands of 256 points each; inference 2.33 s on an NVIDIA H100 (0.10 s features, 1.83 s hair model, 0.40 s strand creation). Uses DINOv2-large features. Trained on a 40K-hairstyle synthetic Blender dataset; SMPL-X supplies the scalp mesh in data creation. The synthetic data lacks braids, accessories, ponytails and buns. — [DiffLocks paper](https://arxiv.org/html/2505.06166v1)

**Im2Haircut**
- README: "This code is based on the 3D Gaussian Splatting project. For terms and conditions, please refer to LICENSE_3DGS. The rest of the code is distributed under CC BY-NC-SA 4.0." No LICENSE file exists at the repo root (LICENSE, LICENSE.md, LICENSE.txt, LICENSE_3DGS all 404 on 2026-12-10); GitHub reports licence: none. Checkpoints are fetched from Google Drive by install.sh. "Code was tested on NVIDIA A100 GPU." Last pushed 2026-02-02. — [Im2Haircut repository](https://github.com/Vanessik/Im2Haircut)
- Single-view reconstruction takes about 10 minutes on one A100 (400 optimisation steps); multi-view about 45 minutes. Output about 10,000 strands, up to 30,000 for visualisation. The hair map lives in the UV space of the FLAME head model. Trained on the Perm dataset (21,054 hairstyles) and the HairStep dataset (1,250 photos). Inference uses Segment-Anything, HairStep direction maps and Deep3DFaceRecon. The same paper gives Perm's single-view fitting as about 4 hours. — [Im2Haircut paper](https://arxiv.org/html/2509.01469v1)

**HAAR**
- LICENSE.txt is "Attribution-NonCommercial 4.0 International"; README: "This code and model are available for scientific research purposes as defined in the LICENSE.txt file." Text-conditioned; needs the Neural Haircut strand prior; tested on an NVIDIA A100 40GB. Last pushed 2024-10-09. — [HAAR LICENSE.txt](https://github.com/Vanessik/HAAR/blob/master/LICENSE.txt); [HAAR README](https://github.com/Vanessik/HAAR)

**Perm (Adobe / Yale)**
- LICENSE is the MIT License, "Copyright (c) 2024 Chengan He". Last pushed 2026-07-11. — [Perm LICENSE](https://github.com/c-he/perm/blob/main/LICENSE)
- Pre-trained networks are released on OneDrive as EG3D-format `.pkl` files; the README names no separate licence for them. — [Perm README](https://github.com/c-he/perm)
- The single-view reconstruction pipeline is not released: the TODO list still has "Release a reimplementation of our single-view reconstruction pipeline with a public license" unchecked, and only 78 pre-computed results are published. — [Perm README](https://github.com/c-he/perm)
- "To obtain models trained on Adobe's internal data and our single-view reconstruction pipeline, please reach out to yizho@adobe.com for an individual release license." — [Perm README](https://github.com/c-he/perm)
- The public training set is Hair20k, "an augmented version of USC-HairSalon"; the README notes "curly/kinky hairstyles are currently not well reconstructed". — [Perm README](https://github.com/c-he/perm)

**StrandHead**
- LICENSE is the MIT License, "Copyright (c) 2024 Xiaokun Sun". Text-to-avatar by per-sample optimisation (scripts `generate_bald_head.py`, `generate_strand.py`). It requires FLAME model files, HumanNorm pretrained models, a "USC_head.obj", and hairstyle initialisation from USC-HairSalon or HAAR via a Neural Haircut prior (`init_NHC_USC.py`, `init_NHC_HAAR.py`). Last pushed 2026-02-26. — [StrandHead LICENSE](https://github.com/XiaokunSun/StrandHead/blob/main/LICENSE); [StrandHead README](https://github.com/XiaokunSun/StrandHead)

**CT2Hair (Meta)**
- LICENSE is "Attribution-NonCommercial 4.0 International"; the repo is archived (last push 2023-08-01). Input is CT scans of real wigs (10 samples released); needs an NVIDIA GPU with 24 GB or more and 64 GB RAM. — [CT2Hair LICENSE](https://github.com/facebookresearch/CT2Hair/blob/main/LICENSE); [CT2Hair README](https://github.com/facebookresearch/CT2Hair)

**CHARM (anime hair)**
- LICENSE is GNU GPL version 3. README: "[2025/09/25] Code, dataset, pretrained checkpoints are released!"; the checkpoint `charm.safetensors` is on Hugging Face and it also needs Michelangelo's ShapeVAE checkpoint; test inputs are point clouds. Training models come from the VRoid dataset, whose raw 3D models the authors "are unable to redistribute" "due to policy restrictions". — [CHARM LICENSE](https://github.com/hyz317/CHARM/blob/main/LICENSE); [CHARM README](https://github.com/hyz317/CHARM)

**No code released (project page or paper only)**
- TANGLED (ShanghaiTech / Deemos, arXiv Feb 2025): project page lists "Code(Upcoming)" and "Dataset(Upcoming)"; no licence. Takes one or several images in arbitrary styles and linearts, outputs strands. — [TANGLED project page](https://sites.google.com/view/tangled1)
- GroomGen is from ETH Zurich and Google (not Meta); its project page links no code. — [GroomGen project page](https://syntec-research.github.io/GroomGen); [GroomGen paper](https://ar5iv.labs.arxiv.org/html/2311.02062)
- GroomCap is a "multi-view hair capture method" from the same group; its project page links no code. — [GroomCap paper](https://arxiv.org/html/2409.00831v4); [GroomCap project page](https://syntec-research.github.io/GroomCap/)
- Dr.Hair (CVPR 2024, Takimoto et al.) is optimisation-based with a differentiable line-segment renderer; no official repository was found. — [Dr.Hair paper](https://arxiv.org/abs/2403.17496)
- HairCUP (ICCV 2025 oral, Seoul National University + Meta Codec Avatars Lab) is a universal prior for 3D Gaussian head avatars with separable hair, trained on studio captures; no code link found. — [HairCUP project page](https://bjkim95.github.io/haircup); [HairCUP arXiv](https://arxiv.org/abs/2507.19481)
- HairFormer (Cornell, July 2025) is "Transformer-Based Dynamic Neural Hair Simulation": it predicts draped and moving hair from a hair latent and body pose. It is not a reconstruction model. — [HairFormer arXiv](https://arxiv.org/abs/2507.12600)
- Hairmony is from Microsoft (not Meshcapade) and "does not enable direct strand-wise representation"; it classifies hairstyle attributes. Its dataset licence is the "Research Use of Data Agreement v1.0", limited to non-commercial use. — [Hairmony project page](https://microsoft.github.io/hairmony); [Hairmony LICENSE](https://github.com/microsoft/hairmony/blob/main/LICENSE)
- StrandDesigner (sketch to strands, 2025): "Code and pretrained models are currently under review and will be released soon." No licence. — [StrandDesigner repository](https://github.com/fighting-Zhang/StrandDesigner)

**Published in 2026 (none with released code)**
- HairLRM (SIGGRAPH 2026 conference paper, submitted 13 June 2026): strands from an image through a Large Reconstruction Model mesh and a "Dual Orientation AutoEncoder"; no code or weights mentioned. — [HairLRM arXiv](https://arxiv.org/abs/2606.15238)
- HairOrbit (arXiv, 3 April 2026): single portrait to strands using a video generation model to synthesise calibrated extra views; no code mentioned. — [HairOrbit arXiv](https://arxiv.org/abs/2604.02867)
- HairGPT (SIGGRAPH 2026 journal track, ShanghaiTech / Deemos, submitted 9 May 2026): autoregressive strand tokens conditioned on text or image; the project page's "Code" and "Data" links point back to the page itself. — [HairGPT arXiv](https://arxiv.org/abs/2605.08824); [HairGPT project page](https://haiminluo.github.io/hairgpt)
- "Strand-based Hairstyle Generation via Large Reconstruction and Multimodal Models" (Hao et al., arXiv 13 August 2026): single-view images to strands "without task-specific training"; no code mentioned. — [arXiv 2608.13679](https://arxiv.org/abs/2608.13679)
- HairFlow (arXiv, 12 October 2026): diffusion conditioned on a coarse mesh and multi-view sketches; no code mentioned. — [HairFlow arXiv](https://arxiv.org/abs/2610.17348)
- "Detangled" (arXiv, 10 July 2026) is a groom editing / strand-texture framework and "Wispy to Voluminous" (arXiv, 6 June 2026) is multi-view facial-hair capture; neither mentions code. — [arXiv 2607.09811](https://arxiv.org/abs/2607.09811); [arXiv 2606.08041](https://arxiv.org/abs/2606.08041)

### Inferences
- A repository with no LICENSE file (NeuralHDHair, GaussianHair placeholder, StrandDesigner) grants no reuse rights at all, so it is at least as closed as a non-commercial one.
- The task brief's attributions need two corrections for the report: GroomGen/GroomCap are Google/ETH work, not Meta; Hairmony is Microsoft work and is a classifier, not a 3D hair generator. HairFormer and HairCUP are also not strand reconstruction models.
- Because Neural Haircut's original Samsung repository has vanished, anything built on it (Gaussian Haircut, HAAR, StrandHead's hair initialisation) now depends on author mirrors whose licence text is CC BY-NC 4.0.

### Gaps
- The Hugging Face model-card licence of the CHARM checkpoint was not opened; whether its weights follow GPL-3.0 or another licence is unverified.
- Affiliations for Dr.Hair, HairLRM, HairOrbit, HairFlow and Hao et al. were not stated on the pages opened.
- MonoHair's own runtime was not found in a primary source.
- GitHub searches for repositories of TANGLED, HairCUP, HairFormer, Dr.Hair, HairLRM, HairOrbit were cut short by the unauthenticated API rate limit; "no code found" for those rests on project pages, arXiv pages and web search, not on an exhaustive GitHub search.
- Why SamsungLabs/NeuralHaircut is gone (deleted, made private, renamed) could not be determined.

## 2. Which have a permissive licence on BOTH code and weights, and which are research-only?

### Takeaway
None of the image-to-strands models has a permissive licence on both code and weights. Perm and StrandHead have MIT code, but Perm's public weights are trained on non-commercial data and exclude the single-photo pipeline, and StrandHead is text-driven and needs non-commercial components.

### Cited Findings
- MIT code: Perm and StrandHead. — [Perm LICENSE](https://github.com/c-he/perm/blob/main/LICENSE); [StrandHead LICENSE](https://github.com/XiaokunSun/StrandHead/blob/main/LICENSE)
- GPL-3.0 code: CHARM (anime hairstyles from point clouds). — [CHARM LICENSE](https://github.com/hyz317/CHARM/blob/main/LICENSE)
- CC BY-NC 4.0: HairStep, MonoHair, HAAR, CT2Hair, Neural Haircut (author mirror). — [HairStep](https://github.com/GAP-LAB-CUHK-SZ/HairStep/blob/main/LICENSE); [MonoHair](https://github.com/KeyuWu-CS/MonoHair/blob/master/LICENSE.txt); [HAAR](https://github.com/Vanessik/HAAR/blob/master/LICENSE.txt); [CT2Hair](https://github.com/facebookresearch/CT2Hair/blob/main/LICENSE); [Neural Haircut](https://github.com/egorzakharov/NeuralHaircut/blob/main/LICENSE.txt)
- CC BY-NC-SA 4.0 plus the Inria 3DGS licence: Gaussian Haircut and Im2Haircut. — [GaussianHaircut README](https://github.com/eth-ait/GaussianHaircut); [Im2Haircut README](https://github.com/Vanessik/Im2Haircut)
- Meshcapade / Max Planck non-commercial research licence: DiffLocks (code, model and dataset). — [DiffLocks LICENSE](https://github.com/Meshcapade/difflocks/blob/main/LICENSE)
- Adobe: the models trained on Adobe's internal data and the single-view pipeline of Perm are available only under "an individual release license". — [Perm README](https://github.com/c-he/perm)
- Microsoft R-UDA (non-commercial): the Hairmony dataset. — [Hairmony LICENSE](https://github.com/microsoft/hairmony/blob/main/LICENSE)
- No licence file at all: NeuralHDHair, GaussianHair, StrandDesigner. — [NeuralHDHair](https://github.com/KeyuWu-CS/NeuralHDHair); [GaussianHair](https://github.com/HaiminLuo/GaussianHair); [StrandDesigner](https://github.com/fighting-Zhang/StrandDesigner)

### Inferences
- Perm's public checkpoints sit in an MIT repository with no separate weights licence, so on paper they follow MIT; but they were trained on Hair20k, whose terms forbid for-profit use, so shipping them commercially is a legal grey zone, not a clean yes. The README's own wording ("reimplementation ... with a public license", "individual release license") shows the authors treat the image pipeline as not freely licensed.
- GPL-3.0 (CHARM) does allow commercial use, and running it only on a server does not trigger source distribution; it is still unsuitable for linking into a closed-source phone app, and it targets anime hairstyles, not photographed real hair.

### Gaps
- No primary source states under which licence Perm's OneDrive checkpoints are offered.
- Whether weights trained on non-commercial data are themselves bound by the data's terms is a legal question no source here settles.

## 3. Inherited restrictions from components (3DGS, FLAME / SMPL-X, USC-HairSalon and derivatives)

### Takeaway
Even where a repository's own licence looks open, its building blocks are mostly non-commercial: Inria's 3D Gaussian Splatting, the usual FLAME releases, USC-HairSalon and its derivative Hair20k all forbid commercial use without a separate agreement. The one exception found is the "FLAME 2023 Open" model, which is CC BY 4.0 and allows commercial use.

### Cited Findings
- Inria 3DGS licence: "The Software may be used 'non-commercially', i.e., for research and/or evaluation purposes only" and "THE USER CANNOT USE, EXPLOIT OR DISTRIBUTE THE SOFTWARE FOR COMMERCIAL PURPOSES WITHOUT PRIOR AND EXPLICIT CONSENT OF LICENSORS. YOU MUST CONTACT INRIA ... stip-sophia.transfert@inria.fr". Licensors are Inria and MPII. — [3DGS LICENSE.md](https://github.com/graphdeco-inria/gaussian-splatting/blob/main/LICENSE.md)
- Gaussian Haircut and Im2Haircut both state their code is based on the 3D Gaussian Splatting project and subject to its terms. — [GaussianHaircut README](https://github.com/eth-ait/GaussianHaircut); [Im2Haircut README](https://github.com/Vanessik/Im2Haircut)
- FLAME 2017, 2019, 2020 and 2023 are under a non-commercial academic licence ("any use for commercial, pornographic, military, or surveillance, purposes is prohibited"); only the "FLAME 2023 Open" model is under a CC BY 4.0-based licence allowing sharing and adapting "for any purpose, including commercial use". Commercial licences for the others: ps-license@tue.mpg.de. — [FLAME model licence](https://flame.is.tue.mpg.de/modellicense.html)
- FLAME is used by Neural Haircut and Gaussian Haircut (FLAME fitting), Im2Haircut (hair map in FLAME UV space), MonoHair (avatar template) and StrandHead (FLAME model files). — [GaussianHaircut README](https://github.com/eth-ait/GaussianHaircut); [Im2Haircut paper](https://arxiv.org/html/2509.01469v1); [MonoHair repository](https://github.com/KeyuWu-CS/MonoHair); [StrandHead README](https://github.com/XiaokunSun/StrandHead)
- USC-HairSalon (343 hair models): "The license granted is for internal, non-commercial research, evaluation or testing purposes only"; no sublicensing or redistribution; commercial licensing requires contacting Hao Li. — [USC-HairSalon page](https://huliwenkidkid.github.io/liwenhu.github.io/)
- Hair20k (Perm's training set, augmented from USC-HairSalon's 343 models): "The license granted is for internal, non-commercial research, evaluation or testing purposes only", and the data may not be used to make or sell products for profit. — [Hair20k dataset page](https://zhouyisjtu.github.io/project_hair/hair20k.html)
- Im2Haircut is trained on the Perm dataset (21,054 hairstyles) and the HairStep dataset; HairStep's dataset and checkpoints are "for non-commercial research purposes only". — [Im2Haircut paper](https://arxiv.org/html/2509.01469v1); [HairStep README](https://github.com/GAP-LAB-CUHK-SZ/HairStep)
- DiffLocks' dataset uses SMPL-X for the scalp mesh and is itself under the Meshcapade/MPI non-commercial licence. — [DiffLocks paper](https://arxiv.org/html/2505.06166v1); [DiffLocks dataset licence](https://difflocks.is.tue.mpg.de/license.html)
- StrandHead's hairstyle initialisation draws on USC-HairSalon or HAAR output through a Neural Haircut prior. — [StrandHead README](https://github.com/XiaokunSun/StrandHead)

### Inferences
- StrandHead's MIT licence covers only its own source files; a working run needs FLAME files, a Neural Haircut strand prior (CC BY-NC 4.0) and USC-HairSalon-derived initialisations, so the pipeline as shipped is not commercially clean.
- Nearly every learned strand prior in this field traces back to USC-HairSalon (343 models, research-only) or to synthetic sets built by non-commercial licensors (DiffLocks), which explains why no commercially licensed weights exist.
- Swapping in FLAME 2023 Open would remove the head-model restriction for a self-built pipeline, but not the 3DGS or hair-data restrictions.

### Gaps
- The SMPL-X licence text itself was not opened in this research.
- Which FLAME version each repository actually ships or expects was not checked file by file.
- The licences of auxiliary networks (MODNet, CDGNet, DeepMVSHair, HumanNorm, 3DDFA_V2, Deep3DFaceRecon, Michelangelo) were not verified.

## 4. Is a paid commercial licence offered for any of them?

### Takeaway
Three licensors name a commercial route in writing: Meshcapade for DiffLocks, Adobe for Perm's image pipeline and internally trained models, and Inria for 3D Gaussian Splatting; USC-HairSalon and FLAME also name a contact. No prices or standard terms are published for any of them.

### Cited Findings
- DiffLocks: "For commercial uses of the Software, please send email to sales@meshcapade.com". — [DiffLocks LICENSE](https://github.com/Meshcapade/difflocks/blob/main/LICENSE); [DiffLocks dataset licence](https://difflocks.is.tue.mpg.de/license.html)
- Perm: models trained on Adobe's internal data and the single-view reconstruction pipeline are obtainable through "an individual release license" from yizho@adobe.com. — [Perm README](https://github.com/c-he/perm)
- 3D Gaussian Splatting: commercial use needs "prior and explicit consent" of Inria via stip-sophia.transfert@inria.fr. — [3DGS LICENSE.md](https://github.com/graphdeco-inria/gaussian-splatting/blob/main/LICENSE.md)
- USC-HairSalon: commercial licensing by contacting Hao Li. — [USC-HairSalon page](https://huliwenkidkid.github.io/liwenhu.github.io/)
- FLAME (non-open versions): ps-license@tue.mpg.de. — [FLAME model licence](https://flame.is.tue.mpg.de/modellicense.html)

### Inferences
- DiffLocks is the only released single-photo strand model with both working weights and a named commercial sales contact, so it is the realistic "conditional (paid licence)" candidate.
- Adobe's wording ("individual release license") does not say that licence permits commercial use; it may be a research-only release.

### Gaps
- No public price, term sheet or confirmation that Meshcapade actually grants DiffLocks commercial licences was found; only the contact line in the licence.
- Whether Samsung offers any commercial licence for Neural Haircut is unknown; the official repository is gone.

## 5. For commercially usable models: input, quality, runtime, and is a phone realistic?

### Takeaway
There is no model a company could ship today without licence trouble: nothing in this field has commercially usable code and weights for photo-to-strands. The nearest options are DiffLocks under a negotiated Meshcapade licence, run on a server GPU, or training one's own model on one's own data; none of the published systems targets a phone.

### Cited Findings
- DiffLocks (paid licence needed): one RGB image in, about 100K strands out, 2.33 s on an NVIDIA H100; needs custom CUDA kernels (NATTEN, FlashAttention-2) and DINOv2-large; its training data has no braids, ponytails, buns or accessories. — [DiffLocks paper](https://arxiv.org/html/2505.06166v1); [DiffLocks repository](https://github.com/Meshcapade/difflocks)
- Im2Haircut (non-commercial): one photo, about 10 minutes of optimisation on an A100. — [Im2Haircut paper](https://arxiv.org/html/2509.01469v1)
- HairStep (non-commercial): one photo, 3–5 minutes on an RTX 3090. — [Im2Haircut paper](https://arxiv.org/html/2509.01469v1)
- Perm single-view fitting (not released): about 4 hours; the released results include "partial failures" and depth errors from other angles, and curly hair is "not well reconstructed". — [Im2Haircut paper](https://arxiv.org/html/2509.01469v1); [Perm README](https://github.com/c-he/perm)
- Video-based methods are far slower: Gaussian Haircut about 10 hours; MonoHair and Neural Haircut need COLMAP-style multi-view preprocessing and desktop GPUs. — [Im2Haircut paper](https://arxiv.org/html/2509.01469v1); [MonoHair repository](https://github.com/KeyuWu-CS/MonoHair)
- Hardware named by the authors is always a desktop or server GPU: H100 (DiffLocks), A100 (Im2Haircut, HAAR), RTX 3090Ti (MonoHair), 24 GB GPU + 64 GB RAM (CT2Hair). — [DiffLocks paper](https://arxiv.org/html/2505.06166v1); [Im2Haircut repository](https://github.com/Vanessik/Im2Haircut); [HAAR README](https://github.com/Vanessik/HAAR); [MonoHair repository](https://github.com/KeyuWu-CS/MonoHair); [CT2Hair README](https://github.com/facebookresearch/CT2Hair)
- DiffLocks reports its output hair rendering in Unreal Engine at about 60 FPS, which concerns display on a desktop, not reconstruction on a phone. — [DiffLocks paper](https://arxiv.org/html/2505.06166v1)

### Inferences
- On-phone reconstruction is not realistic with any of these: the fastest one needs a datacentre GPU and CUDA-only kernels, and 100K strands of 256 points is itself a heavy asset for a mobile renderer. A server behind the app is the only plausible deployment.
- A server deployment does not relax the licences: DiffLocks explicitly bans "use in a commercial service", and CC BY-NC and the Inria licence bar commercial use regardless of where the code runs.
- The clean routes are therefore (a) a negotiated licence with Meshcapade for DiffLocks, (b) an agreement with Adobe for Perm's image pipeline, or (c) an in-house model trained on self-owned or commercially licensed hair grooms, reusing only MIT-licensed code such as Perm's network code and avoiding Inria 3DGS, non-open FLAME and USC-HairSalon-derived data.
- The 2026 papers (HairLRM, HairOrbit, HairGPT, Hao et al., HairFlow) show the research moving to feed-forward and LRM-based strand generation, but with no code released they change nothing for a product today.

### Gaps
- No independent quality benchmark across these models was gathered; quality remarks come from the authors' own papers and READMEs.
- Memory (VRAM) needed for DiffLocks inference was not found in a primary source.
- Commercial hair-generation services or SDKs (as opposed to research models) were outside this scope and were not surveyed.
