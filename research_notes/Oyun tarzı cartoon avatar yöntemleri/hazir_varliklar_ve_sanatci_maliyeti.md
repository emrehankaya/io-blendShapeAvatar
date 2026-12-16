# Ready-made stylized 3D characters/heads and artist costs for a library-based cartoon avatar (state as of 15 December 2026)

How to read these notes:
- All prices were seen on 15 December 2026 unless another date is given. USD, taxes excluded. Nothing was bought, downloaded or signed up for.
- **[page]** = the page or file itself was read. **[excerpt]** = only a search-engine excerpt of that page was seen (the site refused automated reading or returned an empty page). Treat [excerpt] as lower confidence and re-open it before buying.
- Use case tested against every licence: assets ship inside an iOS/Android app (Filament, no Unity/Unreal), are recombined per user on the device, and the user exports **videos** (not 3D files).
- Hair-only libraries were already covered in `research_notes/Ticari lisanslı 3D saç modelleri/hazir_sac_kutuphaneleri.md`; only new or stylized-specific points are repeated here.
- Not legal advice. Clauses are quoted so a lawyer or the vendor can be asked precise questions.

## 1. Which free/open assets can be used commercially, and do they have facial blendshapes?

### Takeaway
No free asset found gives the whole package (good stylized look + ARKit-52 + many hairstyles + clean licence). The legally cleanest free *technical* base is MPFB/MakeHuman (CC0, with a CC0 ARKit-style face-unit pack); the best-looking free *art* is Blender Studio's CC-BY characters, but their faces are film rigs that must be converted to 52 shapes. The free cartoon avatar collections (100Avatars, Quaternius, VRM) are either too crude or have no confirmed ARKit set.

### Cited Findings

| Source | Licence | Facial blendshapes | Fit for this app |
|---|---|---|---|
| MPFB / MakeHuman + Faceunits 01 | CC0 (core + Faceunits 01) | 54 ARKit-style face units | Legal: very good. Look: realistic/plain, must be stylized |
| Blender Studio (Snow, Rain, Ellie, Storm) | CC-BY | Film rigs; no ARKit-52 set confirmed | Look: best of the free ones. Needs conversion and credit |
| Microsoft Rocketbox (115 avatars) | MIT | ARKit set + 15 visemes + 48 FACS + 30 Vive | Realistic and dated, not cartoon |
| Quaternius Universal Base Characters | CC0 on pack page; site licence now QAL v1.0 | None stated | 20 hairstyles; low-poly look |
| 100Avatars / Open Source Avatars | CC0 (some collections CC-BY) | Optional in VRM; not stated per avatar | Crude, varied quality |
| VRoid Studio output | pixiv terms, broadly commercial | Not verified | Anime only; app-embedding clause not verified |
| ICT-FaceKit (already in use) | MIT | 53 expression shapes, ARKit names | Already the project's base; realistic identities |
| Google GNM Head | Apache 2.0 | 380+ expression controls (not ARKit names) | Realistic only |
| MB-Lab | AGPL on generated models | n/a | Do not use |
| three.js facecap.glb | No licence file next to it | Face Cap model | Do not ship without written permission |
| Ready Player Me leftovers | Non-commercial CC for users; partner terms tied to a dead service | Yes | Do not use |
| Mixamo characters | Royalty-free if embedded; no raw redistribution | Not addressed in anything read | Bodies/animation only |

Details and sources:
- MPFB: "Faceunits 01" is an "ARKit style faceunits" pack by Mika Suominen, 0.2 MB, usable "standalone as common targets" [page] — [Faceunits 01](https://static.makehumancommunity.org/assets/assetpacks/faceunits01.html). It contains 54 ARKit face-unit shape keys [excerpt] — [MPFB 2.0.15 release notes](https://static.makehumancommunity.org/mpfb/releases/release_2015.html). The index lists functional packs (Faceunits 01, Visemes 01/02, Hair editor) as CC0 [excerpt], and shows a 2026-10-24 Hair editor update preparing an "upcoming hair card bake feature" [page] — [asset pack index](https://static.makehumancommunity.org/assets/assetpacks/index.html)
- MPFB precedent: the open-source TalkingHead project ships an ARKit/viseme-driven "mpfb.glb" it states is CC0 [page] — [TalkingHead README](https://github.com/met4citizen/TalkingHead)
- Blender Studio Snow v3: CC-BY, ~106 MB, Blender 3.6, released 2 January 2024; credit to Blender Foundation and studio.blender.org required [excerpt] — [Snow v3](https://studio.blender.org/characters/snow/v3/). Rain v2: CC-BY, ~190 MB, Blender 3.0 [excerpt] — [Rain v2](https://studio.blender.org/characters/rain/v2/). Ellie (Sprite Fright): CC-BY, ~20.8 MB, published 2 November 2021 [excerpt] — [Ellie](https://studio.blender.org/characters/ellie/)
- Storm (Blender Studio, November 2025, Blender 5.0): CC-BY, commercial use with credit; the face combines shape keys, ribbon guides and lattice deformers with sculpted corrective shapes [page] — [Digital Production, 2025-11-25](https://digitalproduction.com/2025/11/25/blender-studio-drops-storm-rig-for-blender-5-0/)
- Rocketbox: MIT since 2020; update log lists ARKit-compatible blendshapes (June 2022) and 15 visemes, 48 FACS, 30 Vive shapes (February 2022); four mesh detail levels (hipoly/midpoly/lowpoly/ultralowpoly) [page] — [Microsoft Rocketbox README](https://github.com/microsoft/Microsoft-Rocketbox)
- Quaternius pack page: 6 characters, 20 mix-and-match hairstyles, FBX/OBJ/Blend/glTF, "License CC0"; no facial blendshapes mentioned [page] — [Universal Base Characters](https://quaternius.com/packs/universalbasecharacters.html). The site-wide Quaternius Asset License v1.0 (28 August 2026) lets you put assets in an "application", "sell, sublicense" the product, no credit; it forbids redistributing assets as standalone assets or templates, and says changes are not retroactive [page] — [QAL v1.0](https://quaternius.com/license.html)
- Open Source Avatars registry: 100Avatars R1, R2, R3 by Polygonal Mind (300 avatars) are marked CC0; VIPE Heroes is CC-BY; several others CC0 [page] — [projects.json](https://github.com/ToxSam/open-source-avatars/blob/main/data/projects.json). Its format guide recommends 20,000 polygons or fewer and lists "facial expressions" among VRM features [page] — [avatar-format.md](https://github.com/ToxSam/open-source-avatars/blob/main/docs/avatar-format.md)
- VRoid: guidelines say any individual or corporation may sell or commercially use any mesh, texture or preset item provided by VRoid Studio unless a special clause is indicated; exported data may be edited in other software; sample models follow their own conditions; prohibited conduct is in Article 5 of the Terms [excerpt] — [VRoid Studio guidelines](https://vroid.com/en/studio/guidelines). Of VRoid's sample models, some are CC0, while AvatarSample_A/B/C have their own conditions and copyright is not waived [page, secondary] — [vrm-samples README](https://github.com/madjin/vrm-samples). VRoid hair presets sold by third parties on BOOTH have separate, often no-redistribution terms [excerpt] — [example listing](https://booth.pm/en/items/2470239)
- GNM Head (Google, July 2026): Apache 2.0, commercial use allowed, 250+ identity and 380+ expression controls, built from ~5,000 real people [excerpt] — [GitHub](https://github.com/google/GNM), [CG Channel, 2026-07-15](https://www.cgchannel.com/2026/07/google-open-sources-gnm-head-its-parametric-human-head-model/)
- MB-Lab: repository archived [page] — [GitHub](https://github.com/animate1978/MB-Lab). Its licence file: "The default license for models generated by the software is AGPL 3", and it names closed-source games as a problem case [page] — [license.txt](https://github.com/animate1978/MB-Lab/blob/master/license.txt)
- three.js facecap head: the example page says only "model by Face Cap" with a link; no licence or readme file for it was found in the models/gltf folder listing [page] — [example source](https://github.com/mrdoob/three.js/blob/dev/examples/webgl_morphtargets_face.html)
- Ready Player Me: documentation described avatars as Creative Commons non-commercial for users, commercial for registered partners [excerpt] — [RPM licensing page](https://docs.readyplayer.me/ready-player-me/support/terms-of-use); an RPM sample avatar is labelled CC BY-NC 4.0 by a third-party project [page] — [TalkingHead README](https://github.com/met4citizen/TalkingHead). The service closed on 31 January 2026 — [TechCrunch, 2025-12-19](https://techcrunch.com/2025/12/19/netflix-acquires-gaming-avatar-maker-ready-player-me/)
- Mixamo: usable royalty-free in commercial games when embedded; selling or redistributing raw character/animation files is not allowed [excerpt of forum copy of the FAQ, not the official page] — [Adobe community FAQ thread](https://community.adobe.com/t5/mixamo-discussions/mixamo-faq-licensing-royalties-ownership-eula-and-tos/td-p/13234775)

### Inferences
- Cheapest legal route to a stylized base: start from the CC0 MPFB head (or the MIT ICT-FaceKit head), have an artist sculpt a cartoon head on it, and transfer the ARKit shapes. Licence risk is close to zero and the result is exclusively owned.
- Blender Studio characters are best used as quality references or as one or two bonus CC-BY characters. They are individual film characters, not a modular system, and subdivision/film rigs need retopology or baking for a phone.
- VRoid should not be relied on until Article 5 of the Terms is read, because an app that recombines VRoid hair is itself a character creator. It is also the wrong style (anime).

### Gaps
- Blender Studio, pixiv/VRoid help and Epic store pages refused automated reading; shape-key counts for Snow/Rain/Ellie/Storm are unknown.
- Whether an app may embed and recombine VRoid presets: no primary text found either way.
- Facial blendshape presence per avatar in 100Avatars: not checked.
- Kenney, and Meta/Google sample avatars: not checked in this pass. Meta Avatars SDK is reported to be at end-of-feature status, v40.0.1 being the final release [excerpt] — [Meta docs](https://developers.meta.com/horizon/documentation/unity/meta-avatars-optimizing/)

## 2. Paid assets: what exists and what does it cost?

### Takeaway
Cheap material exists ($15–$303), but no listing was found that combines an attractive stylized head, all 52 ARKit shapes, many matching hairstyles and an off-the-shelf licence for a customizable app. The nearest modular systems are BoZo ($40), ThreeDee/Samuel Briskar Adultz (~$79) and Synty Sidekick (free starter; ~$140–200 per pack). All three have licence questions to settle in writing first.

### Cited Findings

**Modular cartoon systems**

| Product | Price | Blendshapes | Parts / hair | Licence issue |
|---|---|---|---|---|
| BoZo Stylized Modular Characters – Base Pack (v2.7.3, 14 Dec 2026) | $40 | "Facial blendshapes", ARKit-52 not confirmed | 100 outfit pieces; 10 front × 15 back hair pieces | Unity EULA: UGC and "substantial portion" clauses |
| Adultz (ThreeDee / Samuel Briskar) | $79 (Gumroad), $80.19 (Superhive) | 8 predefined expressions + lip-sync; bundle page mentions ARKit shapes, no count | 24 male + 12 female hairstyles, 2 beards | Custom agreement needed for user customization |
| Massive 3D Character Generator (same author, full bundle) | $303.49 | as above | several packs | same |
| Humanz (same author) | $69 | Body and face rigs | modular hair | same |
| Synty Sidekick | Free starter; packs $199.99 (one at $139.99) | Facial shapes "works with ARKit", count not given | head, hair, facial hair, brows, ears, nose, teeth | Licence covers "videogame"; other products need written agreement |

- BoZo: $40, version 2.7.3 of 14 December 2026 [page] — [Unity Asset Store](https://marketplace.unity.com/packages/3d/characters/humanoids/humans/bozo-stylized-modular-characters-base-pack-281577). Described as a "character creation system to allow you or your players to quickly create unique characters", 100 outfit pieces, 10 front and 15 back hair styles, male/female blend [excerpt] — [Asset Store listing](https://assetstore.unity.com/packages/3d/characters/humanoids/humans/bozo-stylized-modular-characters-base-pack-281577)
- Adultz: $79; 24 male hairstyles + 2 beards, 12 female hairstyles, 18 shirts, 39 outfits, 13 eye types, 67 poses, but only "8 Predefined Facial Expressions" plus lip-sync, so ARKit-52 coverage is doubtful [page] — [ThreeDee Gumroad](https://threedeeshop.gumroad.com/l/characterz3). Full package on Gumroad $299 [page] — [Characterz 5](https://threedeeshop.gumroad.com/l/characterz5). Superhive bundle $303.49 (list $433.55), single packs $29.44–$80.19, mentions ARKit blendshapes and visemes, polygon count not given; the page's structured data shows a different price ($209.30) [page] — [Superhive](https://superhivemarket.com/products/masive-3d-character-generator). Humanz $69 [excerpt] — [Superhive](https://superhivemarket.com/products/humanz-modular-low-poly-human-characters)
- Synty Sidekick prices; most packs showed "Sold out" on the Synty page when read [page] — [Synty store](https://syntystore.com/products/sidekick-character-creator). Free starter pack: 90+ base-species parts, 50+ outfit parts, ARKit-compatible facial shapes, body shapes, v1.0.4 of 29 January 2026 [excerpt] — [Unity Asset Store](https://assetstore.unity.com/packages/3d/characters/free-starter-pack-sidekick-modular-characters-by-synty-336970). Packs list 5 seats; one pack page advertises a runtime API for "a full in-game character creator" [excerpt] — [Elven Warriors](https://syntystore.com/products/elven-warriors-sidekick-modular-characters)

**Single characters with ARKit shapes**
- Modular Cartoon Girl (Kilutica3D): $49.99; 52 ARKit shape keys on the head; ~73,800 triangles in total (40,800 body and clothes, 33,000 hair cards); one ponytail; .blend + FBX + UE5; 4K textures; "Royalty Free" [page] — [Superhive](https://superhivemarket.com/products/modular-cartoon-girl-character?search_id=50356279)
- Cute Stylized Cartoon Boy: $149; 54 ARKit shapes; royalty-free, no AI use; triangle count not stated [excerpt] — [CGTrader](https://www.cgtrader.com/3d-models/character/child/cute-stylized-cartoon-boy-3d-character-rigged-54-blendshapes)
- Stylized Character Maxim: $49.99; 52 Apple blendshapes [excerpt] — [CGTrader](https://www.cgtrader.com/3d-models/character/woman/game-ready-stylized-character-maxim)

**Hair packs (stylized)**
- 10 Stylized Low-Poly Male Hairstyles: $8.99; mostly 4,000–5,000 triangles each, all under 10,000; FBX [excerpt] — [CGTrader](https://www.cgtrader.com/3d-models/character/man/10-stylized-low-poly-male-hairstyles)
- Low Poly Hair Pack: 12 models, $14.99 [excerpt] — [CGTrader](https://www.cgtrader.com/3d-models/various/various-models/low-poly-hair-pack)
- Stylized Hair Pack 02: 12 models, ~6,000–27,500 triangles [excerpt, no price] — [CGTrader](https://www.cgtrader.com/3d-models/character/woman/stylized-hair-pack-02)
- Stylized Hairstyle Pack, 10 pieces, $99 [excerpt] — [ArtStation](https://www.artstation.com/a/15833028); Vol 1, 5 pieces, $110 commercial licence [excerpt] — [ArtStation](https://www.artstation.com/a/14371217)

**Reallusion Character Creator**
- CC5 costs $299; Deluxe bundle $499 [excerpt] — [CG Channel, August 2025](https://www.cgchannel.com/2025/08/reallusion-releases-character-creator-5/). It includes male and female stylized designs with toon-style eyes and teeth [excerpt] — [Reallusion content page](https://www.reallusion.com/character-creator/3d-content.html)

### Inferences
- The $8.99–$110 hair packs can make a good-looking prototype quickly, but each comes from a different artist. Mixed styles on one head is exactly what makes an avatar look un-designed, so they are placeholders or starting meshes, not the final library.
- The low prices make a "buy three, look, throw away two" test sensible: e.g. Modular Cartoon Girl ($49.99) + Cartoon Boy ($149) + male hair pack ($8.99) ≈ $208 would prove the 52-shape path in Filament with artist-made heads before any commission.
- Unity/Unreal-only tools (BoZo editor, Sidekick tool) do not run in Filament; only the meshes, textures and shapes carry over, via FBX → glTF.

### Gaps
- Visual quality was not judged: these are text readings. Someone must look at the store pictures and videos.
- ARKit-52 coverage for BoZo, Adultz and Sidekick is not confirmed (counts not published).
- Fab prices and KitBash were not checked; Fab pages could not be read. No stand-alone price found for Reallusion toon packs.

## 3. Which licences allow an avatar-creator app where users assemble characters and export videos?

### Takeaway
This is the decisive filter. CGTrader's standard royalty-free licence is the only marketplace text read that explicitly allows giving a library to platform users to make embedded content. Reallusion, ThreeDee and Synty need a negotiated or written agreement; Unity and TurboSquid contain clauses that can catch this app. Own commissioned work avoids the issue entirely.

### Cited Findings

| Licence | Verdict for this app | Key text |
|---|---|---|
| CGTrader Royalty Free | Allowed, with protection duty | "provided to users of such … applications or platforms to create embedded content"; also "part of a creative tool's bundled end-user asset library" |
| Superhive Royalty Free | Commercial use yes; apps not addressed | no "resell, redistribute, or repackage" |
| Unity Asset Store | Risky without the publisher's written OK | see clause (c) and "substantial portion" |
| TurboSquid | Games/apps yes; open creation tools no | see clause 7(c) |
| Reallusion Standard | No (asset library in a tool, or morphing at runtime) | Enterprise licence |
| ThreeDee | No on Standard | "Extended Commercial" by agreement |
| Synty | Only if it counts as a videogame, else written agreement | definition of "Product" |
| Daz | Interactive licence per product, if offered | — |
| Fab Standard | Any engine allowed; creator-app wording not verified | see earlier hair note |

- CGTrader, section 21A.2 [page]: permitted use includes products bought "by creators of virtual worlds, metaverses, applications or platforms … if Product is provided to users … to create embedded content and distribute, modify, publicly perform, or display such embedded content", provided it is not downloadable in its original form and not re-packaged as goods sold inside the platform; and "as part of a creative tool's bundled end-user asset library". 21A.3 requires "all commercially reasonable measures to prevent the end user from gaining access to the Product". Sellers may attach a Custom or No-AI licence, so check each listing — [CGTrader terms](https://www.cgtrader.com/pages/terms-and-conditions)
- Unity Asset Store EULA [page]: the asset must be embedded with "substantial, original content" so that it "does not comprise a substantial portion of the Licensed Product"; and the buyer may not, "without express authorization, monetize an Asset in a Licensed Product where the Licensed Product's primary purpose is to create user-generated content"; AI training/input use is banned. In-app purchases are otherwise allowed — [Unity Asset Store terms](https://unity.com/legal/as-terms)
- Reallusion Content EULA, updated 1 November 2026 [page]: a "Character Generation System" is any feature letting end-users at runtime "generate, morph, or customize characters"; a system that only lets users equip predefined clothing, hair or accessories without altering the mesh is **not** one. But the Standard licence separately excludes use "as an integrated asset library, template gallery, or reusable digital asset resource within any third-party software, platform, creation tool", and section 2.2 requires an Enterprise licence for an "avatar catalog, or modular component within third-party creation tools, platforms, or general-purpose applications". Price is negotiated (sales@reallusion.com) — [Reallusion Content EULA](https://www.reallusion.com/Content/EULA/EULA.htm)
- ThreeDee [page]: "Asset customization, user-generated exports and public browser delivery of GLB … require a separate written agreement"; rendered images and video fit the Standard licence; builders or tools providing reusable assets need an agreement — [ThreeDee licence](https://threedee.design/license)
- Synty EULA [page]: "Product means any videogame (which will always be covered by your licence), or any other product or production that we agree with you in writing"; not limited by engine or platform; bans use in generative-AI programs — [Synty EULA](https://syntystore.com/pages/end-user-licence-agreement)
- TurboSquid [page]: apps are allowed if files are in proprietary formats; "You typically may NOT include 3D Models in Creations that have the general functionality for importing and/or exporting 3D Models", including as a starter library; virtual-good sales restricted unless you own the platform — [TurboSquid licence](https://blog.turbosquid.com/turbosquid-3d-model-license/)
- Superhive [page]: commercial use allowed; "You may not resell, redistribute, or repackage the purchased product without explicit permission"; embedding in apps is not addressed — [Superhive Royalty Free](https://superhivemarket.com/page/royalty-free-license)
- Daz [page]: an Interactive License is required for 3D content in apps and games; "If no Interactive License options are offered for a product, it is not an option" — [Daz](https://www.daz3d.com/interactive-license-info)

### Inferences
- Exporting only rendered video (never GLB/USD of the character) helps under every licence read. Keep 3D export out of the cartoon mode unless the art is owned.
- A videos-from-avatars app could reasonably be argued to have "user-generated content" as its primary purpose, so the Unity clause should be treated as applying until a publisher confirms otherwise in writing.
- If the photo drives face-shape morphs on the cartoon head at runtime, that matches Reallusion's "Character Generation System" definition directly.
- A one-paragraph e-mail to each vendor ("iOS/Android app, parts recombined on device, users export video only, files encrypted") is the cheapest next step. ThreeDee openly offers such a licence.

### Gaps
- No public price for Reallusion Enterprise or ThreeDee Extended Commercial.
- ArtStation Marketplace and Gumroad licence texts were not read (Gumroad sellers write their own).
- No developer reports of what vendors actually charged were found.

## 4. Can stylized heads be had in ICT-FaceKit, FLAME or MetaHuman topology? MetaHuman outside Unreal?

### Takeaway
No ready stylized identity in ICT-FaceKit topology was found. It is achievable by wrapping a sculpted or purchased stylized head onto the ICT mesh (Wrap, $570 indie) and then correcting the shapes. MetaHuman has an official stylized workflow and permits other engines, but on phones its own specification relies on joints rather than blendshapes, so it does not drop into a 52-blendshape Filament pipeline.

### Cited Findings
- ICT-FaceKit: the public Light model is MIT (the Full model is to be released under a different USC licence); 53 expression shapes; ARKit naming with "_L/_R" and split browInnerUp and cheekPuff [page] — [ICT-FaceKit README](https://github.com/ICT-VGL/ICT-FaceKit)
- FLAME: versions 2017/2019/2020/2023 are for non-commercial research only; commercial use prohibited [page] — [FLAME model licence](https://flame.is.tue.mpg.de/modellicense.html). **FLAME 2023 Open** is CC-BY-4.0 [page] — [FLAME site](https://flame.is.tue.mpg.de/)
- Research on stylized FLAME-topology heads exists: StyleMM makes a stylized morphable model from text [excerpt] — [arXiv 2508.11203](https://www.arxiv.org/pdf/2508.11203); another paper deforms FLAME to a target style and keeps 3DMM blendshapes, published under CC BY-NC-ND [excerpt] — [arXiv 2403.15227](https://arxiv.org/html/2403.15227v1); SOAP deforms FLAME from stylized portraits [excerpt] — [arXiv 2505.05022](https://arxiv.org/html/2505.05022v2)
- MetaHuman licence: usable in any engine or creative software since 5.6 (June 2025), free under $1 million annual revenue, no 5% royalty in other engines [excerpt] — [metahuman.com/license](https://www.metahuman.com/license), [CG Channel, 2025-06-04](https://www.cgchannel.com/2025/06/you-can-now-sell-metahumans-or-use-them-in-unity-or-godot/)
- Stylized MetaHumans: Epic documents importing a stylized custom mesh, refining it in Maya with the MetaHuman plugin, generating the rig, and exporting a DCC package (DNA, textures, FBX). It warns Auto Solve loses detail around eyes, ears, lips and mouth [page] — [Epic stylized character guide](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-character-geometry-and-rig-creation). Another page warns that extreme proportions may give unsatisfactory results [excerpt] — [From Template Mesh](https://dev.epicgames.com/documentation/metahuman/from-template-mesh)
- MetaHuman on iOS/Android: best LOD is 3, hair cards only, max texture 2048. Head LOD0 has 24,000 vertices, 669 blendshapes, 713 joints; LOD3 has 2,500 vertices, 283 joints and no blendshapes listed [page] — [Epic LOD specification](https://dev.epicgames.com/documentation/metahuman/platform-support-and-lod-specifications-for-metahumans)
- Faceform Wrap: perpetual Indie licence $570 for revenue under $100,000/year; Windows and Linux [excerpt] — [CG Channel, 2025-12-26](https://www.cgchannel.com/?p=172821)

### Inferences
- Keeping ICT topology is attractive because the app's existing shapes, landmarks and masks keep working. It is not required: the runtime needs only 52 correctly named morph targets, so a separate cartoon head with its own topology also works.
- ICT's mesh layout was built for realistic faces; very large eyes and a tiny nose will stretch it. Deltas copied from the realistic head will also look wrong on a cartoon face and need an artist's pass. This is the same failure the project saw in its first attempt (a warped realistic head).
- MetaHuman would require RigLogic-style joint evaluation, or baking 52 poses to morph targets offline. Since the stylized sculpt must be made anyway, MetaHuman adds work and no art here.

### Gaps
- Epic's EULA text itself was not readable; whether an app may act as an avatar creator with MetaHumans was not found.
- Licences of the StyleMM and SOAP code/weights were not checked.

## 5. What does commissioning cost and how long does it take?

### Takeaway
Published prices span a huge range. A complete stylized, rigged character with 52 ARKit shapes is offered at about $750–$1,250 by low-cost freelancers, $4,500–$6,500 in a more realistic single proposal, and studio lists imply roughly $1,500–$6,000+ for model plus rig. Plan 6–12 weeks for professional quality. No published price for a "set of 10–30 hairstyles" or for a style guide was found.

### Cited Findings

**Whole character with face rig**
- A near-identical brief (Pixar-style 3D character, full rig, 52 ARKit blendshapes, VRM export; budget $750–1,500) drew 79 bids averaging $886. Bids shown run $750–$1,250, 1–14 days, mainly India and Pakistan, plus Serbia at $950. One bidder's written proposal actually quotes $4,500–6,500 and 6–9 weeks [page, posted about November 2026] — [Freelancer.com](https://www.freelancer.com/projects/digital-art/copyrightable-image-modification)
- 3D VTuber models (2026): Basic $300–800, Mid $800–2,500, Pro $3,000–10,000+; 4–8 weeks for advanced 3D, 8–12 weeks for pro rigs; commercial rights often +20–30%; alternate outfits $50–500 [page, 28 May 2026] — [VIVERSE](https://news.viverse.com/post/vtuber-model-pricing-2026)
- One individual artist: from $700 including ARKit blendshapes; alternative hair or outfit $200–800; full-purpose rights +50%; 3 to 6 months delivery; currently closed [page] — [meetme3d](https://meetme3d.carrd.co/)

**Studios**
- RocketBrush (May 2025): 3D character $1,000–2,500 low-poly, $2,500–4,000 mid-poly, $5,000+ high-poly; character rigs $500–2,000, complex $3,000+; props $100–800 low-poly, $800–1,500 mid-poly; Eastern Europe $25–35/h, Southeast Asia $15–35/h, US $40–60/h [page] — [RocketBrush](https://rocketbrush.com/blog/game-art-outsourcing-prices-complete-pricing-breakdown)
- Pixune (6 September 2026): 3D character $1,000–10,000 including concept, model, textures and basic rig; rig $500–2,500; Eastern Europe $30–80/h, Latin America $30–90/h, Southeast Asia $20–60/h, North America/Western Europe $60–150+/h; realistic costs more than stylized [page] — [Pixune](https://pixune.com/blog/game-art-outsourcing-price/)

**Turkey**
- Upwork's Turkey pages: Blender freelancers typically $25–44/h; character designers $20–34/h; examples include a stylized-character artist at $25/h, another at $40/h and a mesh/topology specialist at $100/h [excerpt] — [Blender, Turkey](https://www.upwork.com/hire/blender-freelancers/tr/), [character designers, Turkey](https://www.upwork.com/hire/character-designers/tr/), [cartoon characters, Turkey](https://www.upwork.com/hire/cartoon-character-freelancers/tr/)

**Blendshape services and tools**
- Polywink: €499 for 157 FACS blendshapes on demand; €299 for "Motion Capture Avatar from iPhone"; says it handles "cartoon monsters" to realistic, under 24 hours. **But a banner says the site is under maintenance, contact@eisko.com** [page] — [Polywink](https://polywink.com/). In 2018 the 52-shape service was $299 per model for commercial use [excerpt] — [CG Channel](https://www.cgchannel.com/2018/07/polywink-creates-blendshapes-and-rigs-for-any-head-model/)
- Faceit (Blender add-on): $78 for v1.8 (ARKit expressions), $99 for v2.3, $289 studio (2–9 seats); GPL; Blender 3.0–5.3; 10,300+ sales [page] — [Superhive](https://superhivemarket.com/products/faceit). It semi-automatically creates the 52 ARKit shapes for arbitrary characters [page] — [Faceit docs](https://faceit-doc.readthedocs.io/en/latest/)
- FaceKeys: $15 Lite (anime/VRoid/toon heads), $25 Full (adds realistic); GPL; Blender 4.2–5.3; needs separate eyelids and an opening mouth [page] — [Superhive](https://superhivemarket.com/products/facekeys)
- Freelance price for adding the 52 ARKit shapes to a model, on top of the model itself [page, all individual artists]: $120 — [MK Atelier](https://mkatelier.carrd.co/); $150 — [Yosua Thamrin](https://yosua.carrd.co); $250 (extra outfit from $500) — [Ke Mao](https://ke-mao3d.carrd.co/); $300 (extra outfits $600–800) — [herostrain](https://herostrain.carrd.co/)

**Concept art**
- Whimsy Games: 2D stylized character concept $600–800; the same page quotes "3D cartoon" at $4,000–5,000 [page, 2023 article with later edits] — [Whimsy Games](https://whimsygames.co/blog/how-much-does-concept-art-cost)

### Inferences (budget estimate, mine, not a quote)

| Item | Low-cost freelancer | Solid freelancer / Eastern European studio | Basis |
|---|---|---|---|
| (3) Concept + style guide (4–6 sheets: face, hair, beard, clothes) | $600–1,500 | $2,400–4,800 | $600–800 per stylized concept |
| (1) Base head/bust + 52 shapes, one topology for male and female | $750–1,250 | $3,000–6,500 | bids; mid-poly character + rig prices |
| (2a) 10 hairstyles | $1,000–2,000 | $2,000–8,000 | $100–800 per low-poly prop; $200–800 per hair/outfit add-on |
| (2b) 30 hairstyles | $3,000–6,000 | $6,000–24,000 | same; volume discount not assumed |
| (2c) ~25 small parts (beards, brows, glasses, tops) | $1,000–2,500 | $2,500–10,000 | $100–400 each |
| **First usable set (1 + 2a + 2c + 3)** | **≈ $3,400–7,300** | **≈ $9,900–29,300** | sum |

- GPL on Faceit/FaceKeys covers the add-on code, not ordinarily the shapes produced with it; using them as production tools should not affect the app's licence. Confirm with the author if in doubt.
- The 1–7 day, $750 bids are auction placeholders. They do not indicate what "game-quality" costs.
- Contract must say: full copyright assignment or an unlimited licence including in-app recombination and user export; source .blend/ZBrush files; no AI-generated or purchased base meshes without disclosure; exact ARKit names; a rights surcharge (20–50% seen above) settled up front.
- Suggested order to limit risk: style guide and one head with 3 hairstyles as a paid test from 2–3 artists, judge inside Filament on the phone, then order the rest from the winner.

### Gaps
- No Turkish studio price list found; only Upwork hourly figures.
- No source for South Asian studio rates specific to 3D characters; only bids.
- No published per-hairstyle rate; the hairstyle rows are derived from prop and add-on prices.

## 6. What polygon and texture budgets do mobile stylized avatars use?

### Takeaway
Full-body avatar platforms work with roughly 7,500–20,000 triangles for everything. A single talking bust on screen can afford several times that. This project already draws a 24,947-vertex head on its target phones, so geometry is not the limit; artistic quality is.

### Cited Findings
- Roblox: head max 4,000 triangles; whole avatar body 10,742; 17 facial poses required for marketplace heads, 50 base poses supported [page] — [character specs](https://create.roblox.com/docs/art/characters/specifications), [FACS poses](https://create.roblox.com/docs/art/characters/facial-animation/facs-poses-reference). Rigid accessories (including hair) max 4,000 triangles [page] — [accessory specs](https://create.roblox.com/docs/art/accessories/specifications)
- VRChat mobile (Android, iOS, Quest): Excellent 7,500 triangles / 10 MB textures / 1 material; Good 10,000 / 18 MB / 1; Medium 15,000 / 25 MB / 2; Poor limit 20,000 / 40 MB / 4 materials [page] — [VRChat performance ranks](https://creators.vrchat.com/avatars/avatar-performance-ranking-system/)
- MetaHuman mobile LOD3: head 2,500 vertices, hair cards 3,000 vertices, facial hair cards 1,000 vertices, textures up to 2048 [page] — [Epic](https://dev.epicgames.com/documentation/metahuman/platform-support-and-lod-specifications-for-metahumans)
- Open Source Avatars recommends 20,000 polygons or fewer [page] — [format guide](https://github.com/ToxSam/open-source-avatars/blob/main/docs/avatar-format.md)
- Sold stylized assets: hairstyles 4,000–5,000 triangles — [CGTrader](https://www.cgtrader.com/3d-models/character/man/10-stylized-low-poly-male-hairstyles); a fuller cartoon girl ~73,800 triangles with 33,000 in the hair — [Superhive](https://superhivemarket.com/products/modular-cartoon-girl-character?search_id=50356279)

### Inferences
- Suggested brief for the artist (one bust on screen): head 8,000–15,000 triangles with dense loops around eyes and mouth; eyes, teeth and tongue 3,000–5,000; each hairstyle 5,000–15,000 as solid sculpted clumps, not alpha cards; clothes/bust 3,000–8,000. Total about 20,000–45,000 triangles.
- Textures: one 2048 head set, 1024 per hairstyle, colour kept as a tint parameter (grey-scale base + mask) so hair, skin and eye colours come from the photo without new textures.
- Solid-mesh hair avoids transparency sorting and is the usual stylized look; it also suits the existing toon material.
- Memory driver is head vertices × 52 shapes, so use one shared head mesh with sparse shapes and keep hair free of facial shapes.

### Gaps
- No public triangle budgets found for Memoji, Genies, Bitmoji, Zepeto or Meta Avatars.

## 7. Short list: what to do, in order

### Takeaway
Commission one original stylized head family and a matching part library; use cheap purchases only to prove the pipeline and as style references.

### Cited Findings
- Evidence for each step is in sections 1–6; no new facts here.

### Inferences
1. **Prove the pipeline (~$60–210):** Modular Cartoon Girl ($49.99, 52 shapes), optionally Cartoon Boy ($149) and the $8.99 male hair pack. Check listing licences first; treat as prototype only.
2. **Ask three vendors in writing:** ThreeDee (Extended Commercial; 36 hairstyles already exist), Synty (whether an avatar-video app is a covered Product), BoZo (authorization under Unity clause 2.2.1.1(c)).
3. **Commission:** style guide → one head with 52 shapes → 3 test hairstyles → full set. Give artists the CC0/MIT base so no third-party rights enter.
4. **Tools for shape making:** Faceit 1.8 ($78) or FaceKeys ($15–25), then manual clean-up by the artist.
5. **Avoid:** MB-Lab, Ready Player Me files, three.js facecap, older FLAME, Daz, Reallusion Standard.

### Gaps
- The choice between buying and commissioning depends on a visual judgement of store images that this text-only research could not make.
