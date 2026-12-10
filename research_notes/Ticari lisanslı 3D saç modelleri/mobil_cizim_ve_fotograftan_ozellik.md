# Real-time hair rendering on mobile phones, and photo -> hair attributes, with commercial-friendly licences

All licence checks below were made on **2026-12-10** by reading the LICENSE file / README / model card at the linked primary source, unless a line says otherwise. "Commercial use" values: **yes / no / conditional / could not be verified**. Nothing here is legal advice; "yes" means "the stated licence permits it".

Verification method legend: **[L]** = LICENSE file read directly; **[R]** = README / model-card statement read directly; **[HF]** = Hugging Face licence metadata read via API; **[S]** = only seen in a search-result summary, page not opened (weaker).

---

## 1. Does Google Filament (Apache-2.0) have any hair support (hair/cloth model, anisotropy, alpha-to-coverage, OIT, community hair shaders)?

### Takeaway
Filament has **no hair shading model and no order-independent transparency**; what it does have is everything needed for the classic "hair cards" recipe: an anisotropic lit model with a direction map, a cloth/sheen model, `masked` blending that **automatically turns on alpha-to-coverage under MSAA**, two-pass transparency modes, per-renderable back-to-front sorting with priorities, MSAA/TAA/FXAA, and a `customSurfaceShading` hook for writing a Kajiya-Kay style lobe yourself. No community hair shader for Filament was found.

### Cited Findings
- Filament is Apache-2.0 [L]. — [google/filament LICENSE](https://github.com/google/filament/blob/main/LICENSE)
- Backends: "OpenGL ES 3.0+ for Android and iOS", "Metal for macOS and iOS", "Vulkan 1.0 for Android, Linux, macOS, and Windows", WebGPU. Feature list includes "Anisotropic lighting", "Approximated translucent (subsurface) materials", "Cloth/fabric/sheen shading", "Transparent shadows", "TAA, FXAA, MSAA"; glTF `KHR_materials_anisotropy` and `KHR_materials_sheen` are supported [R]. — [Filament README](https://github.com/google/filament/blob/main/README.md)
- The materials guide lists the material models as Lit (standard), Subsurface, Cloth, Unlit, Specular-glossiness (legacy). There is no hair model. A text search of the whole materials guide source (151 KB, fetched 2026-12-10) finds **no occurrence** of "Kajiya", "fur", "OIT", "order-independent" or lowercase "hair"; the only "Hair" hit is a row in the reflectance/IOR table (Hair: 4.6 % reflectance, IOR 1.55). — [Filament Materials guide](https://google.github.io/filament/Materials.md.html)
- Anisotropy: `anisotropy` in [-1..1] ("positive values define anisotropy in the tangent direction and negative values in the bitangent direction") plus `anisotropyDirection`, a 3-vector "that usually come[s] from a texture, encoding the directions local to the surface in tangent space". Cost note, verbatim: "The anisotropic material model is slightly more expensive than the standard material model. Do not assign a value (even 0.0) to the `anisotropy` property if you don't need anisotropy." — [Filament Materials guide, Anisotropy](https://google.github.io/filament/Materials.md.html)
- Alpha-to-coverage, verbatim: `alphaToCoverage` is boolean, "Defaults to `false`"; "When alpha to coverage is enabled, the coverage of fragment is derived from its alpha. This property is only meaningful when MSAA is enabled. Note: setting `blending` to `masked` automatically enables alpha to coverage. If this is not desired, you can override this behavior by setting alpha to coverage to false". — [Filament Materials guide, Rasterization: alphaToCoverage](https://google.github.io/filament/Materials.md.html)
- `maskThreshold`: 0..1, "Defaults to `0.4`"; "Sets the minimum alpha value a fragment must have to not be discarded when the `blending` mode is set to `masked`. If the fragment is not discarded, its source alpha is set to 1." — [Filament Materials guide, maskThreshold](https://google.github.io/filament/Materials.md.html)
- Transparency modes (only valid when blending is not `opaque`): `default`; `twoPassesOneSide` ("first rendered in the depth buffer, then again in the color buffer ... effectively renders only half of the transparent object"); `twoPassesTwoSides` ("rendered twice in the color buffer: first with its back faces, then with its front faces ... reducing or eliminating sorting issues"; "can be combined with `doubleSided`"). Caveat verbatim: "None of these methods can accurately render concave geometry, but in practice they are often good enough." — [Filament Materials guide, transparency](https://google.github.io/filament/Materials.md.html)
- `customSurfaceShading` (bool, default false): "When surface shading is enabled, the fragment shader must provide an extra function that will be invoked for every light in the scene that may influence the current fragment." — [Filament Materials guide, customSurfaceShading](https://google.github.io/filament/Materials.md.html)
- Sorting of translucent objects (maintainer answer, 16 Dec 2020): "Filament will sort renderables back to front"; give "the proper bounding boxes"; "overlapping transparent objects won't necessarily render in the order you expect"; suggested remedies are priorities or `twoPassesTwoSides`. Nothing in the thread says triangles inside one renderable are sorted. — [google/filament discussion #3369](https://github.com/google/filament/discussions/3369)
- Release notes: grep for hair / OIT / order-independent returns nothing; the only related entries are "materials: new alphaToCoverage property can be used to control alpha to coverage behavior" and "Metal: fix, respect alpha to coverage rasterization". — [Filament RELEASE_NOTES.md](https://github.com/google/filament/blob/main/RELEASE_NOTES.md)
- Anecdotal third-party report (DAZ Studio's Filament draw mode, old): "Filament can't handle multiple layers of transparency" [S]. — [DAZ forum](https://www.daz3d.com/forums/discussion/comment/8927336)

### Inferences
- In Filament the cheapest robust hair-card path is: `blending: masked` + MSAA (alpha-to-coverage then comes on by itself, on GL ES, Vulkan and Metal), so cards write depth, need no sorting, and edges get up to N+1 coverage levels with N-sample MSAA. Blended cards (`transparent`/`fade`) need manual ordering: split hair into a few renderables (inner -> outer layers) and order them with renderable priority, because sorting is per renderable, not per triangle.
- A two-material split mirrors the classic ATI scheme (see Q3): an opaque/masked core that writes depth, plus an optional blended soft-edge pass drawn after it (`twoPassesOneSide`/`twoPassesTwoSides` or two renderables).
- Hair-like highlights can be had two ways: (a) built-in `anisotropy` + `anisotropyDirection` from a flow/tangent texture (GGX anisotropic lobe, "slightly more expensive"); (b) `customSurfaceShading` with a hand-written two-lobe Kajiya-Kay. The cloth model (sheen + subsurface colour) is a plausible cheap stand-in for very short/fuzzy hair but is not a hair model.
- No OIT means per-pixel-linked-list / weighted-blended OIT would have to be written against Filament's internals; not a sensible path for a phone app.

### Gaps
- The exact rules of `customSurfaceShading` (which shading model it requires, function signature, whether IBL is still applied) were **not** re-read in this session; check the "Custom surface shading" section before relying on it.
- The Filament issue tracker could not be searched (GitHub API rate limit); "no community hair shader exists" is based on web search only, so it is "none found", not "none exists".
- Whether Filament's TAA is stable enough to resolve dithered/hashed alpha on phones was not tested or found documented.
- No published frame-time numbers for MSAA 4x + alpha-to-coverage in Filament on phones were found.

---

## 2. Open-source real-time hair renderers and their licences; which are usable on mobile GPUs?

### Takeaway
The permissively licensed strand renderers (TressFX, O3DE's TressFX gem) are desktop DX12/Vulkan compute-shader systems, not phone-ready; HairWorks and Unity's hair packages are not usable outside their ecosystems; Unreal states outright that strands do not run on mobile. For a Filament phone app the usable open material is **techniques plus small MIT/Apache snippets** (alpha-hash, anisotropy, shell texturing), not a drop-in hair renderer.

### Cited Findings

| Project | What it is | Code licence | Mobile? | Commercial use outside its engine | Source |
|---|---|---|---|---|---|
| AMD TressFX 4.1 | Strand hair/fur simulation + rendering; compute-shader simulation; Cauldron sample on DirectX 12 and Vulkan; UE 4.22 patch | MIT [L] ("Copyright (c) 2020 Advanced Micro Devices") | Not stated; README only names DX12/Vulkan desktop sample. gpuopen page lists Radeon GCN-class GPU / Windows 10 [S] | yes | [license.txt](https://github.com/GPUOpen-Effects/TressFX/blob/master/license.txt), [README](https://github.com/GPUOpen-Effects/TressFX), [gpuopen.com/tressfx](https://gpuopen.com/tressfx/) |
| O3DE "Atom TressFX" gem | "hair and fur simulation and rendering in Atom enhancing the AMD TressFX 4.1" | "Apache-2.0 Or MIT" [R, gem.json] | not stated | yes | [gem.json](https://github.com/o3de/o3de/blob/development/Gems/AtomTressFX/gem.json), [O3DE LICENSE.txt](https://github.com/o3de/o3de/blob/main/LICENSE.txt) |
| VHair (sasa42) | Hair renderer repo surfaced next to TressFX | MIT [L] (2018) | not verified | yes | [LICENSE](https://github.com/sasa42/VHair/blob/master/LICENSE) |
| vkhr (CaffeineViking) | "Real-Time Hybrid Hair Rendering using Vulkan" | **could not be verified** (no LICENSE file at common paths) | desktop Vulkan | could not be verified | [repo](https://github.com/CaffeineViking/vkhr) |
| NVIDIA HairWorks | Strand hair (GameWorks) | NVIDIA GameWorks EULA, access-gated; the source EULA says "no license is granted under this Agreement to integrate, embed or distribute the Source Code ... with Games, Expansion Packs, Demos and other applications" [S] | no (desktop DirectX) | **no** as open source; proprietary | [GameWorks source EULA](https://developer.nvidia.com/gameworks-source-sdk-eula), [access page](https://developer.nvidia.com/gameworks-source-github) |
| Unity `com.unity.demoteam.hair` | Strand hair authoring/sim/render | Unity Companion License "for Unity-dependent projects" [L] | Unity only | **no** outside Unity | [LICENSE.md](https://github.com/Unity-Technologies/com.unity.demoteam.hair/blob/master/LICENSE.md) |
| Unity `com.unity.demoteam.digital-human` | Digital Human tech package | Unity Companion License [L] | Unity only | **no** outside Unity | [LICENSE.md](https://github.com/Unity-Technologies/com.unity.demoteam.digital-human/blob/master/LICENSE.md) |
| Unity SRP "Graphics" repo (HDRP hair shader: Kajiya-Kay "approximate" + Marschner) | Shader source | Unity Companion License [L] | Unity only | **no** outside Unity | [LICENSE.md](https://github.com/Unity-Technologies/Graphics/blob/master/LICENSE.md), [HDRP hair shader doc](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@12.1/manual/hair-shader.html) |
| IllusionRP (community URP hair shading) | Unity URP shaders | Unity Companion License [L] | Unity only | **no** outside Unity | [LICENSE](https://github.com/AkiKurisu/IllusionRP/blob/master/LICENSE) |
| Unreal Groom | Strands / cards / meshes | Epic EULA (source-available, not open) | Cards + meshes on all platforms; strands not on mobile | no (engine-bound) | [Groom platform support](https://dev.epicgames.com/documentation/en-us/unreal-engine/groom-platform-support-in-unreal-engine) |
| three.js | WebGL/WebGPU engine; examples `webgl_materials_alphahash`, `webgl_loader_gltf_anisotropy`, `webgl_loader_gltf_sheen` (and WebGPU twins). No example with "hair" or "fur" in its name in `examples/files.json` | MIT [L] | runs in mobile browsers | yes | [LICENSE](https://github.com/mrdoob/three.js/blob/master/LICENSE), [examples/files.json](https://github.com/mrdoob/three.js/blob/master/examples/files.json) |
| Godot Engine | Engine; alpha-to-coverage + alpha-to-one added by PR #40364 | MIT [L] | yes (mobile renderer) | yes | [LICENSE.txt](https://github.com/godotengine/godot/blob/master/LICENSE.txt), [PR #40364](https://github.com/godotengine/godot/pull/40364) |
| Wicked Engine | Engine with hair-particle system | MIT [L] | not verified | yes | [LICENSE.txt](https://github.com/turanszkij/WickedEngine/blob/master/LICENSE.txt) |
| PlayCanvas engine | Web engine | MIT [L] | mobile browsers | yes | [LICENSE](https://github.com/playcanvas/engine/blob/main/LICENSE) |
| Shell-Texturing (Acerola / GarrettGunnell) | "fully annotated beginner graphics programming project for Unity (built-in rendering pipeline)" for shell fur | MIT [L] (2023) | technique is portable | yes | [LICENSE](https://github.com/GarrettGunnell/Shell-Texturing/blob/main/LICENSE), [README](https://github.com/GarrettGunnell/Shell-Texturing) |
| Inria `gaussian-splatting` | Reference 3DGS | Custom: research only; "THE USER CANNOT USE, EXPLOIT OR DISTRIBUTE THE SOFTWARE FOR COMMERCIAL PURPOSES" [L] | n/a | **no** | [LICENSE.md](https://github.com/graphdeco-inria/gaussian-splatting/blob/main/LICENSE.md) |
| `gsplat` (nerfstudio) | Gaussian splatting library | Apache-2.0 [L] | training/desktop | yes | [LICENSE](https://github.com/nerfstudio-project/gsplat/blob/main/LICENSE) |
| GaussianHaircut (eth-ait) | Strand reconstruction with Gaussians | CC BY-NC-SA 4.0 [L] | n/a | **no** | [LICENSE.md](https://github.com/eth-ait/GaussianHaircut/blob/main/LICENSE.md) |
| NeuralHaircut | Strand reconstruction from video | CC BY-NC 4.0 [L] | n/a | **no** | [LICENSE.txt](https://github.com/Vanessik/NeuralHaircut/blob/main/LICENSE.txt) |

- Unreal: "Groom Cards and Groom Meshes geometry are supported on all platforms. However, Groom Strands rendering can only run on certain platforms due to its demanding rendering cost." [S] An Epic staff forum answer (UE 5.4 era) said there was "no planned work on supporting strands geometry on mobile device at the moment" [S]. — [Groom platform support](https://dev.epicgames.com/documentation/en-us/unreal-engine/groom-platform-support-in-unreal-engine), [forum: Groom on mobile?](https://forums.unrealengine.com/t/groom-on-mobile/529059)
- Unity Companion License grants rights only for work used with a valid Unity engine licence [S]. — [Unity Companion License](https://unity.com/de/legal/licenses/unity-companion-license)
- Strand rendering research is all desktop-class: Hair Meshes (SIGGRAPH 2024) reports real-time for hundreds of strand models, benchmarked on an RTX 4090-class GPU [S]; the LoD strand paper reports "up to a 13x speedup" by replacing strand clusters with thick hairs [S]; a July 2026 software-rasterisation strand renderer reports far-view frame time dropping "from 4.5 ms to 0.4 ms" (hardware not seen) [S]. — [Hair Meshes](https://www.cemyuksel.com/research/hairmesh_rendering/Real-Time_Hair_Rendering_with_Hair_Meshes-SIGGRAPH24.pdf), [arXiv 2405.10565](https://arxiv.org/pdf/2405.10565), [arXiv 2607.04230](https://arxiv.org/pdf/2607.04230)
- A Dec 2025 paper remarks that real-time hair in Unreal/Unity "compromise[s] on quality while still requiring a desktop GPU" [S]. — [arXiv 2512.17094](https://arxiv.org/pdf/2512.17094.pdf)
- 3D Gaussian hair: GaussianHair (2024) models hair as chains of cylindrical Gaussians; CGHair (Apr 2026) compresses Gaussian hair by hair-card clustering with "over 200x lower memory footprint"; FHAvatar (Mar 2026) builds face+hair-composable avatars from a few phone images and claims real-time rendering — none of the summaries seen reports phone frame rates [S]. — [GaussianHair](https://arxiv.org/pdf/2402.10483), [CGHair arXiv 2604.03716](https://arxiv.org/html/2604.03716v1), [FHAvatar](https://www.alphaxiv.org/abs/2603.23345.md)

### Inferences
- TressFX is the only permissively licensed full strand system, but it assumes compute shaders, per-pixel linked lists / "ShortCut" OIT and tens of thousands of line segments; it is not a realistic 60 fps path on a mid-range phone and does not plug into Filament's material system. Its MIT shader source is still a legitimate reference for the Marschner-style strand lighting and for the Kajiya-Kay code paths.
- Unity/HDRP/URP hair shader source may be *read* for ideas but must not be copied into a Filament app: the Unity Companion License ties the code to Unity.
- Gaussian hair is blocked twice for this use: the reference rasteriser and the hair-specific research code are non-commercial, and it does not fit Filament's mesh/material pipeline (it would need its own sorted splat pass). `gsplat` (Apache-2.0) only removes the first obstacle, on the training side.

### Gaps
- Godot community hair shaders (e.g. on godotshaders.com) and their per-shader licences were not checked.
- Bevy's licence/OIT implementation was not verified in this session (API rate limit).
- HairWorks' current repository state could not be inspected (EULA-gated); statements come from NVIDIA's EULA pages via search summary.
- No evidence was found of any strand-based or Gaussian hair renderer measured at 60 fps on a phone GPU. Absence of evidence, not proof.

---

## 3. How do mobile games and avatar apps render hair today, with numbers (cards, layers, overdraw, shells)?

### Takeaway
Published guidance converges on **hair cards or a sculpted textured "shell/helmet" mesh**, with strands excluded on mobile; the only hard public budget found is Epic's MetaHuman spec (**iOS/Android: cards only, best LOD 3, about 3,000 hair-card vertices, 2048 textures, no hair physics**). Hardware vendors' advice is uniformly "minimise layered transparency"; no GDC/SIGGRAPH talk with phone frame-time numbers for hair was found.

### Cited Findings
- MetaHuman platform table: iOS/Android = hair type "Cards", best LOD **3**, max texture size **2048**, no ray tracing; Mac = cards, LOD 0, 8192. — [Platform support and LOD specifications for MetaHumans](https://dev.epicgames.com/documentation/metahuman/platform-support-and-lod-specifications-for-metahumans)
- MetaHuman LOD table (guide values): hairstyle strands 50,000 (LOD0) / 25,000 (LOD1); hairstyle **card vertices 30,000 / 15,000 / 10,000 / 3,000 / 1,500** for LOD0-4; hairstyle **mesh vertices 500 / 250 / 100** for LOD5-7; facial-hair card vertices 15,000 / 7,000 / 3,000 / 1,000 / 500 for LOD0-4; hair physics on for LOD0-2 only. Head vertices for comparison: 24,000 / 12,000 / 6,000 / 2,500 (LOD0-3). — [same page](https://dev.epicgames.com/documentation/metahuman/platform-support-and-lod-specifications-for-metahumans)
- "Strand-based grooms (provided with MetaHumans LOD 0 and 1) use a lot of memory, and are not suitable for platforms like mobile" [S]. — [Controlling MetaHuman LODs](https://dev.epicgames.com/documentation/metahuman/controlling-metahuman-levels-of-detail-lods-in-unreal-engine)
- Card-count reference from research: the lowest MetaHuman LoD used as a baseline has **351 cards with 20 textures**; the paper's own experiments use 20-800 cards, 31 quads per card (15 for crossed cards, 48 for Afro), and a 2048x2048 atlas holding 32 strand textures of 512x256. It also states that "mobile games and other low-performance platforms still rely heavily on card-based representations" and that there is "a strict budget on both the number of hair cards and on the size of texture". — [Auto Hair Card Extraction for Smooth Hair with Differentiable Rendering, TOG 2025](https://arxiv.org/html/2505.18805v2)
- Meta (Quest, mobile-class GPU) art direction: realistic hair needs custom shaders or "layers of alpha cards", which "can be prohibitively expensive on all-in-one VR hardware"; a slightly stylised approach with sculpted, textured hair shells performs better; occasional targeted alpha cards are acceptable but costs add up. No numeric budgets on the page. — [Meta: Art direction for all-in-one VR performance](https://developers.meta.com/horizon/documentation/native/android/po-art-direction/)
- Meta Avatars SDK v24 added "more detailed hair and clothing enabled by implementation of normal texture mapping" (i.e. mesh hair with normal maps, not cards) [S]. — [Meta blog: v24 of the Meta Avatars SDK](https://developers.meta.com/horizon/blog/v24-of-the-meta-avatars-sdk-is-now-publicly-available/)
- Android/Arm guidance: "Rendering an object with transparency is always more expensive than an equivalent opaque object. The design of mobile graphics hardware makes transparency comparatively more expensive"; "Multiple layers of transparency overdraw should be avoided"; alpha testing avoids ordering artefacts "at the cost of increased aliasing and sharp edges"; "Alpha blending and alpha testing may take a different amount of time ... you should benchmark"; Unreal "recommends a maximum of five material textures" on mobile; transcendentals (sin, cos, pow, log) are the expensive shader ops. — [Android Developers: Materials and shaders](https://developer.android.com/games/optimize/materials)
- Classic card recipe (ATI, 2004): polygonal hair model shaded with Kajiya-Kay plus an approximation of Marschner's two highlights; draw order = opaque texels first with alpha test and depth write, then the transparent parts back-faces before front-faces; "Early Z culling saves considerable fill overhead" [S, from the slide deck]. — [Scheuermann, Practical Real-Time Hair Rendering and Shading, SIGGRAPH 2004](https://history.siggraph.org/wp-content/uploads/2022/12/2004-Talks-Scheuermann_Practical-Real-Time-Hair-Rendering-and-Shading.pdf), [slides copy](https://web.engr.oregonstate.edu/~mjb/cs557/Projects/Papers/HairRendering.pdf)
- Marschner approximation for real time: Karis factors hair reflection into R / TT / TRT lobes with separate longitudinal and azimuthal terms, and calls parts of it "a giant artistic hack" [S]. Frostbite's 2019 talk says the Marschner model was "approximated for real time use by Karis" [S]. — [Karis, Physically Based Hair Shading in Unreal, SIGGRAPH 2016](https://blog.selfshadow.com/publications/s2016-shading-course/karis/s2016_pbs_epic_hair.pdf), [Frostbite strand hair, SIGGRAPH 2019](https://advances.realtimerendering.com/s2019/hair_presentation_final.pdf)
- Unity HDRP's cheap hair mode is the Kajiya-Kay-based "approximate" type [S]. — [Unity HDRP hair shader](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@12.1/manual/hair-shader.html)
- Alpha-to-coverage for hair: Godot's implementation note says alpha-to-coverage plus alpha-to-one "together are very helpful for creating nice looking Hair and Foliage", and that A2C alone can leave halo artefacts [S]. — [Godot PR #40364](https://github.com/godotengine/godot/pull/40364)
- Hashed (stochastic) alpha testing is the standard alternative when blending/sorting is unaffordable; three.js ships it as `alphaHash`, and a forum thread reports alpha hash as "a better solution to hair card models" than alpha test (anecdotal) [S]. — [Wyman & McGuire, Hashed Alpha Testing, 2017](https://research.nvidia.com/sites/default/files/pubs/2017-02_Hashed-Alpha-Testing/Wyman2017Hashed.pdf), [three.js forum](https://discourse.threejs.org/t/alpha-test-vs-alpha-hash/44493)
- Dither + TAA caveat: an Unreal forum thread reports masked + dither-TAA hair "looks poor without TAA" and points to MSAA alpha-to-coverage for VR/forward rendering (anecdotal) [S]. — [Unreal forum](https://forums.unrealengine.com/t/how-do-you-make-a-good-hair-shader-for-vr-with-msaa/138400)
- Shell texturing: Lengyel et al. render fur as "a series of concentric shells of semi-transparent medium" with "fins" normal to the surface for silhouettes [S]; NVIDIA's whitepaper order is base mesh with depth write, then fins, then shells blended on top [S]; one published example uses **32 shells** for ~55,000 hairs [S]; shells fail at grazing angles where gaps between shells show [S]. — [Lengyel et al. 2001](https://hhoppe.com/proj/fur/), [NVIDIA Fur: shells and fins](https://developer.download.nvidia.com/SDK/10.5/direct3d/Source/Fur/doc/FurShellsAndFins.pdf), [Kloetzli & Olano](https://userpages.cs.umbc.edu/jk3/papers/fur_SH.pdf), [Berger, CESCG 2010](https://old.cescg.org/CESCG-2010/papers/BergerMartin_final.pdf)
- Rule-of-thumb from an art-outsourcing blog (weak source): mobile hair at "no more than 1-2 draw calls per character, minimal alpha layers, and baked specular highlights instead of dynamic shading" [S]. — [yelzkizi.org](https://yelzkizi.org/hair-for-games/)
- Polycount wiki: alpha blending "is usually required to get soft feathery edges, but can cause sorting problems" [S]. — [Polycount HairTechnique](http://wiki.polycount.com/wiki/HairTechnique)

### Inferences
Technique comparison for a mid-range phone at 60 fps (my synthesis; cost statements are qualitative because no phone measurements were found):

| Technique | Visual quality | Cost driver | Verdict for mid-range phone + Filament |
|---|---|---|---|
| Opaque sculpted "helmet"/shell mesh + normal map + anisotropic spec | Stylised; reads as solid hair, hard silhouette | ~1 draw, no overdraw | Always affordable; the baseline Meta recommends on mobile-class GPUs |
| Hair cards, alpha-tested (`masked`), MSAA + alpha-to-coverage | Good; soft-ish edges, no sorting, depth-correct | Overdraw under cards (discard defeats hidden-surface removal), MSAA resolve | Best quality/cost trade; native in Filament (A2C auto-on for `masked`) |
| Hair cards, alpha-blended, 2-4 sorted layers | Softest edges; sorting artefacts when layers interpenetrate | Blended overdraw x layers; manual ordering | Use only for a thin outer fringe layer over an opaque/masked core |
| Dithered / hashed alpha + TAA | Soft, order-independent; noisy/ghosting without good TAA | TAA pass, noise | Risky on phones; keep as fallback if MSAA is unavailable |
| Shell texturing (8-32 shells) | Good for buzz cuts, stubble, short afro, fur; bad at silhouettes and for long hair | N full-coverage layers = N x overdraw over the scalp | Only for short hair and with few shells; cost scales linearly with shell count |
| Strand rendering (TressFX-style) | Best | Tens of thousands of segments, OIT, deep shadows | Not viable at 60 fps on mid-range phones (Epic excludes it on mobile) |
| 3D Gaussian hair | Photoreal for a captured person | Sorted splats, memory; licences | Not viable/licence-safe today |
| OIT (per-pixel lists, weighted-blended) | Fixes sorting | Extra render targets/memory; not in Filament | Not available |

- A defensible starting budget, taken from Epic's mobile tier: about **3,000 card vertices** (LOD3) for the hairstyle, rising to ~10,000 (LOD2) for a hero close-up avatar on a 2025 mid-range phone or iPhone 13, one 2048 (or 1024) atlas, 1-2 draw calls. A few hundred cards (cf. 351 cards in the MetaHuman lowest card LoD) is the right order of magnitude.
- A full-screen head close-up is the worst case for cards: cost is dominated by fragment overdraw, not vertex count, so limiting stacked layers (2-4) matters more than triangle count.
- For shading, a two-lobe Kajiya-Kay (primary shifted highlight + coloured secondary) costs a couple of `pow`/`sqrt` per light and is the long-established cheap choice; Karis-style Marschner lobes are more expensive and were designed for strands.

### Gaps
- No GDC / SIGGRAPH / Arm / Qualcomm talk with measured phone numbers (ms per layer, fill-rate cost of cards on Mali/Adreno/Apple GPUs) was found despite several searches. The Arm artist guides and Meta's "Meta Avatars optimizing" page were not opened.
- No published shell-count vs frame-time data for mobile was found.
- How shipping avatar apps (e.g. Ready Player Me, Zepeto, Genies, Snapchat Bitmoji) build hair was not found in primary sources; common knowledge says opaque/masked meshes and cards, but that is unsourced here.
- Per-lobe shader cost numbers for Karis's model were not found.

---

## 4. Tools that convert strand grooms into hair cards automatically, with permissive licences

### Takeaway
No permissively licensed, maintained **strands -> cards** converter was found: the strongest method (LightSpeed's differentiable card extraction, TOG 2025) has no released code, Unreal's generator is engine-bound, and Blender add-ons are commercial/GPL. The one new permissive item is **HairDeck (Apache-2.0, Oct 2026)**, which generates *stylised* hair cards with UVs and spring bones directly from a single image — but it leans on gated third-party models and GPL-tagged training data.

### Cited Findings
- "Auto Hair Card Extraction for Smooth Hair with Differentiable Rendering" (a.k.a. DiffHairCard; Zheng et al., LightSpeed Studios + Univ. of Utah, ACM TOG 2025, DOI 10.1145/3763295). Pipeline: k-means strand clustering -> card geometry from mean strands (Bishop frames, 20 candidate root normals) -> strands projected to UV as 2D curves -> textures clustered with LPIPS so cards share textures -> joint optimisation with tangent, depth and silhouette losses -> bake tangent, depth, alpha, AO maps; extras: crossed cards and a scalp "hair cap". Input ~40K strands x 32 samples. Limitation: "hair type with highly curved geometry, such as coily hair, remains a challenge". Built on PyTorch + nvdiffrast. **No code URL or licence in the paper.** — [arXiv 2505.18805v2](https://arxiv.org/html/2505.18805v2)
- Unreal's Hair Card Generator plugin "procedurally generate[s] hair cards from hair strands", with a clumping step grouping similar strands and an option to reduce tri-count per card between LODs [S]; it ships inside the engine under Epic's licence. — [Hair Card Generator for Grooms](https://dev.epicgames.com/documentation/unreal-engine/hair-card-generator-for-grooms-in-unreal-engine), [Creating hair cards and LODs](https://dev.epicgames.com/documentation/unreal-engine/creating-hair-cards-and-lods-using-hair-card-generator)
- Blender add-ons found are paid marketplace products: Cardify (particle hair / Hair Curves -> UV-mapped cards, $24.99) [S]; Tuftwork (beta; GPL-3.0-or-later; free via a Discord; draws strips on the head, not a converter) [S]; Simple Hair Cards (GPL, $14.99) [S]. — [Cardify](https://superhivemarket.com/products/cardify), [Tuftwork](https://superhivemarket.com/products/tuftwork), [Simple Hair Cards](https://superhivemarket.com/products/simple-hair-cards)
- Houdini has a documented "Generating hair cards for games" workflow (commercial software) [S]. — [SideFX docs](https://www.sidefx.com/docs/houdini/fur/haircards.html)
- **HairDeck** ("Animation-Ready Stylized Hair Cards from a Single Image", Tsinghua / CMU / CUHK; arXiv 2610.40599; released 2026-10-30): "generates stylized hair cards and the spring-bone chains that animate them from a single image"; each card is one token of a set-diffusion transformer; output "preserves individual hair cards and provides per-card UV coordinates"; a colour model predicts colours along every card (added 2026-11-05); exports GLB or VRM. Runs on NVIDIA CUDA (Linux/Windows) or Apple-silicon MPS — an offline/server generator, not a phone runtime. — [HairDeck README](https://github.com/hyz317/HairDeck)
- HairDeck licence: "HairDeck code and checkpoints are licensed under Apache-2.0. Third-party models, code and datasets retain their respective licences." [L][R][HF: apache-2.0]. Dependencies it names: CHARM dataset, Dora-VAE, DINOv3, SAM 3, BiRefNet-matting, VRM Add-on for Blender; "SAM 3 and DINOv3 are gated: first accept their licences". — [LICENSE](https://github.com/hyz317/HairDeck/blob/main/LICENSE), [HF model](https://huggingface.co/hyz317/HairDeck)
- HairDeck's training dataset CHARM is tagged **gpl-3.0** on Hugging Face [HF]; the repo ships "the provided VRoid Studio template avatar". — [hyz317/CHARM](https://huggingface.co/datasets/hyz317/CHARM), [HF model card](https://huggingface.co/hyz317/HairDeck)
- SAM 3 is under the custom "SAM License" (last updated 19 Nov 2025): royalty-free licence "to use, reproduce, distribute, copy, create derivative works of, and make modifications", with trade-control / military-use restrictions [L]. DINOv3 is under the custom "DINOv3 License" with the same grant wording and restrictions; HF access is manually gated [L][HF]. — [SAM 3 LICENSE](https://github.com/facebookresearch/sam3/blob/main/LICENSE), [DINOv3 LICENSE](https://github.com/facebookresearch/dinov3/blob/main/LICENSE.md)
- Perm (parametric strand hair model, ICLR 2025): code MIT [L]; fitted parameters for the 343 USC-HairSalon hairstyles and a 21,054-style "Hair20k" set are downloadable; "To obtain models trained on Adobe's internal data and our single-view reconstruction pipeline, please reach out ... for an individual release license". — [c-he/perm](https://github.com/c-he/perm)

### Inferences
- HairDeck commercial use = **conditional**: its own code/weights are Apache-2.0, but (a) it targets stylised (VRoid/anime-like) hair, not realistic hair; (b) inference requires accepting Meta's SAM and DINOv3 licences; (c) the weights were trained on a GPL-3.0-tagged dataset of VRM characters, which is a provenance question a lawyer should look at. It is still the closest thing to an open "photo -> ready-to-draw hair cards" generator and worth a test for an offline asset pipeline.
- The DiffHairCard pipeline is described precisely enough to re-implement on top of nvdiffrast, but nvdiffrast's own licence was not checked here (it is an NVIDIA source-code licence and needs checking before commercial use).
- A simple in-house strands -> cards converter is feasible without any of these: cluster strands (k-means on resampled polylines), sweep a ribbon along each cluster's mean strand, and bake a small set of shared strand textures offline in Blender (GPL tools used offline do not license their output).

### Gaps
- Whether DiffHairCard code was released after publication could not be confirmed (paper has no link; GitHub search unavailable).
- nvdiffrast licence not verified.
- USC-HairSalon and Hair20k dataset licences not verified, so strand libraries derived from them are "could not be verified" for commercial use.
- HairDeck output quality, card counts and triangle counts were not read (paper not opened).

---

## 5. Photo -> hair attributes with commercial-friendly licences (segmentation/matting, classification, colour, orientation, retrieval)

### Takeaway
A fully licence-clean chain exists: **MediaPipe hair segmenter or selfie-multiclass (Apache-2.0) -> optional matting refinement with MODNet (Apache-2.0) or BiRefNet (MIT) -> colour statistics and Gabor orientation with OpenCV (Apache-2.0) -> style retrieval with SigLIP/SigLIP 2 (Apache-2.0), OpenCLIP-LAION (MIT) or DINOv2 (Apache-2.0)**. The traps are the face-parsing models trained on CelebAMask-HQ, every public hairstyle-label dataset (CelebA, Hairmony, K-Hairstyle, Hairstyle30k: non-commercial or unverifiable), OpenAI's own CLIP model card, and Apple's MobileCLIP weights.

### Cited Findings

**Segmentation / matting**

| Item | Code licence | Weights licence | Training-data note | Commercial | Source |
|---|---|---|---|---|---|
| MediaPipe **Hair Segmenter** (`hair_segmenter.tflite`, 782 KB, FP32, input 512x512x4, output 2 classes background/hair) | Apache-2.0 [L] | Apache-2.0 [HF][R]; Google model card PDF: "Licensed under Apache License, Version 2.0" [S] | Google internal | **yes** | [HF model card](https://huggingface.co/litert-community/MediaPipe-ImageSegmenter-Hair), [MediaPipe LICENSE](https://github.com/google-ai-edge/mediapipe/blob/master/LICENSE), [Image Segmenter guide](https://developers.google.com/edge/mediapipe/solutions/vision/image_segmenter) |
| MediaPipe **Selfie Multiclass** 256x256 (0 background, 1 hair, 2 body-skin, 3 face-skin, 4 clothes, 5 others/accessories) | Apache-2.0 [L] | Apache-2.0 [HF] | Google internal | **yes** | [HF model card](https://huggingface.co/litert-community/MediaPipe-ImageSegmenter-Selfie-Multiclass), [guide](https://developers.google.com/edge/mediapipe/solutions/vision/image_segmenter) |
| MODNet (trimap-free portrait matting) | Apache-2.0 [L] | Apache-2.0: "The code, models, and demos in this repository ... are released under the Apache License 2.0" [R] | authors' data | **yes** | [ZHKKKe/MODNet](https://github.com/ZHKKKe/MODNet) |
| BiRefNet / BiRefNet-portrait / BiRefNet-matting / BiRefNet_lite | MIT [L] | MIT [HF] | portrait: P3M-10k + TR-humans; general matting adds AM-2k, AIM-500, Human-2k, Distinctions-646, HIM2K, PPM-100 [R] | **yes** for portrait (stated licences); **conditional** for general matting (extra datasets' terms not verified) | [ZhengPeng7/BiRefNet](https://github.com/ZhengPeng7/BiRefNet), [HF BiRefNet-portrait](https://huggingface.co/ZhengPeng7/BiRefNet-portrait) |
| P3M-10k dataset (10,421 face-blurred portraits + alpha mattes) | MIT [L] | n/a | release agreement labelled "Agreement (MIT License)" [R]; PDF not opened | yes (as labelled) | [JizhiziLi/P3M](https://github.com/JizhiziLi/P3M) |
| TR-humans dataset (`schirrmacher/humans`) | n/a | n/a | apache-2.0 [HF] | yes | [HF dataset](https://huggingface.co/datasets/schirrmacher/humans) |
| BEN2 (base) | MIT [HF] | MIT [HF] | "trained on the DIS5k and our 22K proprietary segmentation dataset"; claims strong hair matting; a separate commercial "full" model is sold [R] | **conditional** (DIS5K terms not verified) | [PramaLLC/BEN2](https://huggingface.co/PramaLLC/BEN2) |
| BRIA RMBG-2.0 / 1.4 | custom "bria-rmbg" licence [HF]; BiRefNet README: "their weights are for only non-commercial use" [R] | same | private | **no** without a paid licence | [briaai/RMBG-2.0](https://huggingface.co/briaai/RMBG-2.0), [BiRefNet README](https://github.com/ZhengPeng7/BiRefNet) |
| Robust Video Matting | **GPL-3.0** [L] | — | — | **no** for a closed app (copyleft) | [LICENSE](https://github.com/PeterL1n/RobustVideoMatting/blob/master/LICENSE) |
| U-2-Net | Apache-2.0 [L] | not separately verified | — | conditional | [LICENSE](https://github.com/xuebinqin/U-2-Net/blob/master/LICENSE) |
| ViTMatte | MIT [L]; HF weights apache-2.0 [HF] | trained on Composition-1k (Adobe matting data; terms not verified) | needs a trimap | **conditional** | [hustvl/ViTMatte](https://github.com/hustvl/ViTMatte), [HF](https://huggingface.co/hustvl/vitmatte-small-composition-1k) |
| SAM 2 / Segment Anything | Apache-2.0 [L] | (weights ship under repo licence; not separately verified) | SA-1B | yes (code) | [sam2 LICENSE](https://github.com/facebookresearch/sam2/blob/main/LICENSE), [segment-anything LICENSE](https://github.com/facebookresearch/segment-anything/blob/main/LICENSE) |
| PaddleSeg (PP-Matting, PP-HumanSeg) | Apache-2.0 [L] | not verified per model | — | conditional | [LICENSE](https://github.com/PaddlePaddle/PaddleSeg/blob/master/LICENSE) |
| face-parsing.PyTorch (BiSeNet, has hair class) | MIT [L] | trained on CelebAMask-HQ [R] | CelebAMask-HQ = non-commercial | **no** (weights tainted by data terms) | [repo](https://github.com/zllrunning/face-parsing.PyTorch) |
| `jonathandinu/face-parsing` (SegFormer) | — | "RESTRICTED to non-commercial research and educational purposes" [R] | CelebAMask-HQ + NVIDIA SegFormer | **no** | [HF card](https://huggingface.co/jonathandinu/face-parsing) |
| `mattmdjaga/segformer_b2_clothes` (class 2 = Hair, IoU 0.82) | licence "other", points to NVlabs SegFormer licence [R] | same | ATR dataset | **could not be verified** (treat as no) | [HF card](https://huggingface.co/mattmdjaga/segformer_b2_clothes) |
| pytorch-hair-segmentation (YBIGTA) | MIT [L] | trained on Figaro-1k [R] | Figaro-1k licence not verified | **could not be verified** | [repo](https://github.com/YBIGTA/pytorch-hair-segmentation) |
| Apple `AVSemanticSegmentationMatte` (hair, skin, teeth, glasses mattes) | platform API (iOS 13+) | n/a | n/a | yes under Apple's developer terms; iOS only | [Apple docs](https://developer.apple.com/documentation/avfoundation/avsemanticsegmentationmatte.md), [WWDC19 session 260](https://developer.apple.com/videos/play/wwdc2019/260/) |

- MediaPipe latency on Pixel 6 for the whole task pipeline: HairSegmenter **57.90 ms CPU / 52.14 ms GPU**; SelfieMulticlass 256 **217.76 ms CPU / 71.24 ms GPU**. — [Image Segmenter guide](https://developers.google.com/edge/mediapipe/solutions/vision/image_segmenter)
- The hair segmenter takes a 4-channel input "RGB plus temporal/prior channel, populated automatically by MediaPipe ImageSegmenter". — [HF model card](https://huggingface.co/litert-community/MediaPipe-ImageSegmenter-Hair)
- Caveat: a Nov 2026 Google AI forum post asks a maintainer to clarify whether Apache-2.0 covers the entire Face Landmarker `.task` bundle; no maintainer answer was seen. It concerns the face landmarker, not the hair segmenter [S]. — [Google AI forum](https://discuss.ai.google.dev/t/mediapipe-face-landmarker-license-coverage-and-third-party-hosting-clarification/197824)
- Apple's WWDC 2019 session introduced hair, skin and teeth mattes with iOS 13; a forum thread reports the hair matte option returning nil on an iPhone X [S]. — [WWDC19 260](https://developer.apple.com/videos/play/wwdc2019/260/), [Apple forum](https://developer.apple.com/forums/thread/120264)

**Datasets (they decide whether a model you train, or a third-party checkpoint, is clean)**

| Dataset | Content | Licence | Commercial | Source |
|---|---|---|---|---|
| CelebA (40 attributes incl. hair colour, bangs, bald, straight/wavy) | 200K celebrity faces | "available for non-commercial research purposes only"; no exploitation "for any commercial purposes, any portion of the images and any portion of derived data" | **no** | [CelebA page](https://mmlab.ie.cuhk.edu.hk/projects/CelebA.html) |
| CelebAMask-HQ (hair mask class) | 30K face-parsing masks | "non-commercial research purposes only"; same derived-data clause | **no** | [repo README](https://github.com/switchablenorms/CelebAMask-HQ) |
| LaPa (hair class) | 22K face-parsing images | README: "for non-commercial purposes such as academic research, teaching, scientific publications, or personal experimentation" — **conflicts** with the repo's LICENSE file, which is Apache-2.0 [L] | **no / conflicting — treat as non-commercial** | [README](https://github.com/JDAI-CV/lapa-dataset), [LICENSE](https://github.com/JDAI-CV/lapa-dataset/blob/master/LICENSE) |
| Hairmony (Microsoft, SIGGRAPH Asia 2024): taxonomy of 18 attributes (10 global + 8 local over 8 scalp regions, 74 labels per style), 100,000 synthetic 512x512 training images over 480 library hairstyles, 1,805 annotated FairFace images for evaluation | synthetic | "Research Use of Data Agreement v1.0": "use the Data solely for Computational Use for non-commercial research" [L] | **no** | [microsoft/hairmony LICENSE](https://github.com/microsoft/hairmony/blob/main/LICENSE), [paper](https://arxiv.org/html/2410.11528v1), [project page](https://microsoft.github.io/hairmony/) |
| Figaro-1k | 1,050 images, 7 hairstyle classes x 150, with hair masks [S] | **could not be verified** (project page did not load) | could not be verified | [K-Hairstyle paper describing it](https://arxiv.org/pdf/2102.06288), [dataset page](http://projects.i-ctm.eu/it/progetto/figaro-1k) |
| K-Hairstyle | Korean hairstyle images, blurred faces | **could not be verified**; a mirror lists "Other" [S]; the baseline repo's CC BY-NC 4.0 note refers to StarGAN v2 code, not the data [R] | could not be verified | [project page](https://psh01087.github.io/K-Hairstyle), [KbeautyBaseline](https://github.com/KbeautyHair/KbeautyBaseline) |
| Hairstyle30k | ~30K web images, hairstyle classes, no masks [S] | **could not be verified** (a derivative paper's page shows CC BY-NC-SA 4.0 [S], not the original host) | could not be verified | [paper](https://yanweifu.github.io/papers/hairstyle_v_14_weidong.pdf) |
| DigiFace-1M (Microsoft synthetic faces) | synthetic | Research Use of Data Agreement [L] | **no** | [LICENSE](https://github.com/microsoft/DigiFace1M/blob/main/LICENSE) |

**Classification / retrieval backbones**

| Model | Code | Weights | Commercial | Source |
|---|---|---|---|---|
| SigLIP (`google/siglip-base-patch16-224`), SigLIP 2 (`google/siglip2-*`, `timm/ViT-B-16-SigLIP2`) | Apache-2.0 [L] (big_vision) | apache-2.0 [HF] | **yes** | [big_vision LICENSE](https://github.com/google-research/big_vision/blob/main/LICENSE), [HF siglip2](https://huggingface.co/google/siglip2-base-patch16-224) |
| OpenCLIP + LAION-trained weights (`laion/CLIP-ViT-B-32-laion2B-s34B-b79K`) | MIT-style [L] | mit [HF] | **yes** | [open_clip LICENSE](https://github.com/mlfoundations/open_clip/blob/main/LICENSE), [HF](https://huggingface.co/laion/CLIP-ViT-B-32-laion2B-s34B-b79K) |
| OpenAI CLIP | MIT [L] | HF card carries no licence tag [HF]; model card: "**Any** deployed use case of the model - whether commercial or not - is currently out of scope" [R] | **conditional** (MIT text permits; the authors' model card discourages deployment) | [LICENSE](https://github.com/openai/CLIP/blob/main/LICENSE), [model-card.md](https://github.com/openai/CLIP/blob/main/model-card.md) |
| DINOv2 | Apache-2.0 [L] | apache-2.0 [HF] | **yes** | [LICENSE](https://github.com/facebookresearch/dinov2/blob/main/LICENSE), [HF](https://huggingface.co/facebook/dinov2-base) |
| DINOv3 | custom "DINOv3 License" [L] | gated (manual) [HF] | **conditional** | [LICENSE](https://github.com/facebookresearch/dinov3/blob/main/LICENSE.md) |
| Apple MobileCLIP / MobileCLIP2 | MIT [L] | tagged `apple-amlr` (Apple model research licence) [HF]; terms not opened | **could not be verified — assume no** | [ml-mobileclip LICENSE](https://github.com/apple/ml-mobileclip/blob/main/LICENSE), [HF MobileCLIP2-S2](https://huggingface.co/apple/MobileCLIP2-S2) |

- Hairmony's method (ideas are not restricted by the data licence): frozen DINOv2 backbone + fully connected layers trained **only on synthetic renders of the hairstyle library**, with auxiliary attribute heads; reports 87.6 % mean attribute accuracy and 92.5 % mean fairness on real images (ResNet34 baseline 83.0 %); the classifier outputs one of the 480 library hairstyles, which is then placed on a reconstructed face mesh. — [Hairmony paper](https://arxiv.org/html/2410.11528v1)

**Orientation / colour**

- OpenCV is Apache-2.0 [L] (Gabor kernels, filtering, colour-space conversion, k-means all live in it). — [opencv LICENSE](https://github.com/opencv/opencv/blob/master/LICENSE)
- Learned strand-map estimator HairStep: no LICENSE file found at common paths and no licence statement matched in its README — **could not be verified**. — [GAPLab-CUHK-SZ/HairStep](https://github.com/GAPLab-CUHK-SZ/HairStep)
- DiffLocks (image -> strands): "DiffLocks License (Non-Commercial Scientific Research Use Only)" [L] — **no**. CT2Hair: CC BY-NC 4.0 [L] — **no**. — [difflocks LICENSE](https://github.com/Meshcapade/difflocks/blob/main/LICENSE), [CT2Hair LICENSE](https://github.com/facebookresearch/CT2Hair/blob/main/LICENSE)

### Inferences
- Recommended licence-safe attribute extractor:
  1. **Mask**: MediaPipe Hair Segmenter (782 KB, ~50-60 ms on a Pixel 6; a one-off photo analysis, so speed is irrelevant) or Selfie Multiclass when face-skin/clothes classes are also wanted. On iOS, `AVSemanticSegmentationMatte` hair is an optional higher-quality source, but it is tied to the photo-capture pipeline and device support, so it cannot be the only path.
  2. **Soft matte** (only if wispy edges matter, e.g. to measure frizz/volume or build a silhouette target): MODNet (Apache-2.0, code+weights) or BiRefNet-portrait (MIT). Otherwise a guided filter on the MediaPipe probability map is enough.
  3. **Colour**: robust statistics (median / 2-3 k-means clusters in Lab) over the eroded mask, excluding specular highlights; gives base colour, highlight colour and root/tip gradient. Pure in-house maths; no licence exposure.
  4. **Orientation / curliness**: Gabor filter bank (e.g. 32 orientations) inside the mask -> dominant direction + confidence per pixel; the spatial variance of orientation and the response frequency give a straight / wavy / curly / coily cue. Classical method, no trained weights, no licence issue.
  5. **Length / volume / parting / fringe**: geometry of the mask relative to face landmarks (already available from the face tracker): mask extent below chin/shoulders, width beyond the head ellipse, coverage of forehead, left/right asymmetry.
  6. **Style retrieval**: render every library hairstyle on a neutral head from the capture viewpoints, embed renders and the user's masked hair crop with SigLIP 2 or OpenCLIP-LAION (or DINOv2), and take nearest neighbours, re-ranked by the measured attributes from steps 3-5. Alternatively train a small head on frozen DINOv2 using only synthetic renders of your own library (the Hairmony recipe), which avoids every non-commercial real-image dataset.
- Avoid: any checkpoint whose README says CelebAMask-HQ / CelebA / LaPa; NVIDIA SegFormer-derived checkpoints; RVM (GPL); BRIA RMBG; MobileCLIP weights; Hairmony's released images/labels (the taxonomy's *structure* can inspire an in-house schema, but the released files are research-only).
- OpenAI CLIP is legally MIT but its model card explicitly puts deployed use out of scope; SigLIP 2 and LAION weights give the same capability without that note, so prefer them.

### Gaps
- Figaro-1k, K-Hairstyle, Hairstyle30k, USC-HairSalon licences: could not be verified from primary sources.
- The P3M-10k release-agreement PDF and the DIS5K / Composition-1k / AM-2k terms were not opened; rows depending on them are marked conditional.
- Apple's `apple-amlr` licence text and NVIDIA's SegFormer licence text were not opened; classified by tag/pointer only.
- No commercially licensed, ready-made **hairstyle classifier weights** were found at all; the classification step has to be zero-shot/retrieval or self-trained.
- No licence-clean pretrained **hair orientation / strand-map network** was found; only classical Gabor filtering is clean.
- Accuracy of CLIP/SigLIP zero-shot hairstyle retrieval was not found measured in any source; it needs an in-house test.
- Whether the MediaPipe hair segmenter performs equally across hair types/skin tones was not checked (its model card PDF was not opened).

---

## 6. Any permissively licensed open-source project that fits a library hairstyle to a head mesh automatically?

### Takeaway
None found. The only direct product match is a paid, GPL Blender add-on; research code is either non-commercial or solves a different problem. Fitting has to be written in-house, which is tractable because the app already has the head mesh and landmarks.

### Cited Findings
- HairFit (Blender add-on, sold on Superhive): fits hair onto a different head, keeps "every hair vertex at least 1 mm from the head", hair bones follow; listed licence GPL [S]. — [HairFit](https://superhivemarket.com/products/hairfit)
- MPFB2 (MakeHuman for Blender): source code GPLv3; assets (base mesh, proxies, "Clothes (any MHCLO-based asset)", etc.) are licensed separately from the code; the LICENSE has a section "Concerning the output from MPFB" [L, headings and code section read; asset-licence text not read]. — [mpfb2 LICENSE.md](https://github.com/makehumancommunity/mpfb2/blob/master/LICENSE.md)
- Perm (MIT code) generates/fits parametric strand hair relative to a supplied head mesh (`--head_mesh data/head.obj`), i.e. hair is defined in a canonical head frame. — [c-he/perm](https://github.com/c-he/perm)
- HairDeck (Apache-2.0) stores "canonical head-frame data" and a head-frame fit for its template avatar, and attaches generated cards to an avatar for VRM export. — [HF model card](https://huggingface.co/hyz317/HairDeck)
- Hairmony places the predicted library hairstyle on a reconstructed face mesh but does not describe the fitting step in detail. — [Hairmony paper](https://arxiv.org/html/2410.11528v1)
- three-vrm and UniVRM (VRM avatar runtimes with spring-bone hair) are MIT [L]. — [three-vrm LICENSE](https://github.com/pixiv/three-vrm/blob/master/LICENSE), [UniVRM LICENSE](https://github.com/vrm-c/UniVRM/blob/master/LICENSE.txt)

### Inferences
- Practical in-house fit (no third-party code needed): author every library hairstyle on one template head; at runtime compute a similarity transform from template-head landmarks to the user's head (scalp/forehead/ear/temple points), then a smooth non-rigid warp (RBF or cage/lattice driven by corresponding scalp vertices) so roots stay on the scalp, followed by a push-out along the head normal for any card vertex that ends up inside the head (the "1 mm clearance" idea). If the user's head mesh shares topology with the template (blendshape/3DMM head), root correspondence is exact and the warp reduces to transferring per-vertex scalp offsets.
- GPL tools (MPFB2, HairFit) can be used offline to prepare assets, but their code cannot ship inside a closed app; the VRM spring-bone runtimes (MIT) are a clean reference for cheap secondary motion on cards.

### Gaps
- MPFB2/MakeHuman asset licence (commonly described as CC0) was not confirmed from the licence text in this session.
- No search of GitHub code was possible (rate limit); "none found" rests on web search only.
- No published evaluation of landmark/RBF hair fitting quality across head shapes was found.

---

## Cross-cutting recipe (synthesis of the sections above; inference, not a cited finding)

1. **Assets**: a library of card-based hairstyles authored on a template head; per style: an opaque/masked inner "cap" mesh + 2-4 card layers, about 3k (default) to 10k (close-up) card vertices, one atlas up to 2048 with alpha, a flow/tangent map, root-to-tip gradient and AO; hair colour applied as a tint so one asset serves all colours. Short styles: cap mesh only, optionally a few shells.
2. **Drawing in Filament**: cards as `blending: masked` with MSAA on (alpha-to-coverage comes on automatically; verify on Metal, GL ES and Vulkan), `doubleSided`, anisotropic highlight via `anisotropy` + `anisotropyDirection` or a custom two-lobe Kajiya-Kay; optional single blended fringe renderable ordered after the core via priority. Keep stacked layers low; overdraw is the budget, not triangles.
3. **Photo analysis**: MediaPipe hair mask -> colour stats, Gabor orientation/curl cue, mask-geometry length/volume/fringe -> SigLIP 2 / OpenCLIP / DINOv2 retrieval against renders of the library -> pick nearest style, tint to measured colour, fit to the user's head with landmark similarity + RBF warp.
4. **Do not ship**: Unity Companion-licensed shader code, HairWorks, GPL code (RVM, MPFB2, Blender add-ons) in the app binary, CelebA/CelebAMask-HQ/LaPa-trained checkpoints, Hairmony data, Inria 3DGS or any CC BY-NC hair-reconstruction code/weights.
