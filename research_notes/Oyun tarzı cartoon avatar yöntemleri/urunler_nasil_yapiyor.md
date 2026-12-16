# How shipped products and games turn a person into a stylized 3D avatar (checked 15 December 2026)

Evidence labels: **[P]** = primary source (paper, patent, vendor documentation or blog) whose page was opened. **[S]** = credible secondary source whose page was opened. **[R]** = seen only as a search-result summary; the page was not opened or could not be, so treat it as a lead and re-check before quoting. Patents show what a company described, not what it ships. All pages were read through an automated page reader, so re-check a number against the page before printing it in a final document.

## 1. Is the avatar assembled from parts, a morphed artist base, deformed from a photo/scan, or AI-generated?

### Takeaway
In every system here whose construction could be documented, the mainstream stylized avatar is **an artist-made stylized character: a library of parts plus sliders**. The photo, where used at all, only picks parts and sets sliders. The exceptions (Samsung AR Emoji 2018, Roblox Photo-to-Avatar alpha 2025, Snap's Snapmoji research) either drew poor reactions or had not been shown to ship widely. No shipped, well-received cartoon avatar was found that is made by warping the person's realistic head and repainting the photo.

### Cited Findings

**Summary table** (a = parts + sliders; b = artist base with morphs; c = deformed from photo/scan; d = AI-generated)

| System | Type | Selfie step? | Confidence |
|---|---|---|---|
| Apple Memoji | a + b | None found in shipped product; patent only | Medium |
| Bitmoji (2D and 3D) | a | Yes, per-trait classifiers (patent) | High |
| Snapmoji (Snap research, 2025-26) | d | Yes, image to Gaussian avatar | High (paper, not a confirmed product) |
| TikTok Avatars | a | Not in 2022 launch coverage; research exists on its engine | Medium-high |
| Meta Avatars | a + b | Yes (method unpublished) | Medium |
| Ready Player Me | a (+ photo) | Yes | Medium; service closed |
| Nintendo Mii | a | Yes (3DS / Wii U) | High |
| Microsoft Teams avatars | a | Yes, landmarks matched to builder options | Medium-high |
| Google Allo / Gboard "Mini" (2D) | a | Yes, classifiers to artist drawings | High |
| NetEase Justice etc. | b + a | Yes, regress engine parameters | High |
| VRoid Studio | a + b, user-drawn hair | No evidence of one | Medium |
| ZEPETO | a + b | Yes (method unpublished) | Low-medium |
| Genies | a + AI-generated items | Not confirmed | Low |
| Roblox classic / Marketplace | a, community-made | No | High |
| Roblox auto-setup | rigs a mesh that already exists | n/a | High |
| Roblox Photo-to-Avatar (alpha) | d | Yes | High |
| Samsung AR Emoji (2018) | c | Yes | Medium-high |
| MetaHuman, stylized | b, fully artist-sculpted | No | High |

**Apple**
- US10452896B1 (filed 2017, granted 22 Oct 2019): landmarks and facial attributes are measured, the closest stored **template mesh** is chosen and deformed, then colour, hair template, glasses and beard are added. For the cartoon case the patent uses a **second, separate set of caricature meshes** driven by points from the matched realistic mesh; features can be split between subject and character (e.g. skin/eye colour from the person, ears/brows from the character). Cartoon meshes are about 750 nodes versus 3,000+ for photorealistic ones. [P] — [Google Patents US10452896B1](https://patents.google.com/patent/US10452896B1/en)
- iOS 16 Memoji grew by adding library items: 17 new and updated hairstyles and six new sticker poses. [S] — [9to5Mac, June 2022](https://9to5mac.com/2022/06/08/memoji-ios-16-everything-new/)
- Apple's avatar-editor patents describe a Mii-like editor (pick eyes, hair, brows, beard, glasses, hats). [R] — [MacTech, Oct 2022](https://www.mactech.com/2022/10/29/apple-granted-patent-for-an-avatar-editing-environment-for-memoji-in-games)

**Snap / Bitmoji**
- Snap's patent describes choosing a value for each of "over 20 traits" (hair style, hair tone, nose, jaw, eye, skin, pupil...), with several art styles each having its own trait set (Bitstrips, Bitmoji Classic, Bitmoji Deluxe). [P] — [US11973732B2](https://patents.google.com/patent/US11973732B2/en)
- Snap's own researchers describe such platforms as restricted by predefined traits, needing new 3D assets for each new style. Snapmoji instead generates 3D Gaussian avatars. [P] — [Snapmoji, arXiv 2503.11978](https://arxiv.org/html/2503.11978v1); accepted at [WACV 2026](https://wacv.thecvf.com/virtual/2026/poster/647)

**TikTok / ByteDance**
- Launch coverage (June 2022): users pick a template or build from skin tones, hair, face shapes, brows, eyes. [R] — [TikTok newsroom](https://newsroom.tiktok.com/en-us/express-yourself-through-tiktok-avatars)
- SwiftAvatar (AAAI 2023) used the TikTok engine, described as an "avatar vector" of discrete parts + continuous values. [P] — [SwiftAvatar](https://ar5iv.labs.arxiv.org/html/2301.08153)

**Meta Avatars**
- SDK v24 (19 Dec 2023) brought a new rig behind an abstraction layer, so visuals can improve without breaking apps, a new editable shader, normal maps for hair and clothing, and eye glints. [P] — [Meta developer blog](https://developers.meta.com/horizon/blog/v24-of-the-meta-avatars-sdk-is-now-publicly-available/)
- 2024 generation: **16 premade face shapes**, then parametric controls for width, cheek fullness, jaw/chin, depth, maturity; AI is used for **outfit** suggestions, not the face. Avatar from selfie exists. [R] — [Meta blog](https://www.meta.com/blog/avatars-new-body-types-poses-emotes-stickers-ai-styling/), [UploadVR](https://uploadvr.com/meta-avatars-deeper-body-face-customization-and-ai-outfit-assist)
- **Status 2026:** the Meta Avatars SDK is at End-of-Feature; 40.0.1 is the final release, existing integrations and backend keep working (page updated 8 April 2026). [P] — [Meta overview](https://developers.meta.com/horizon/documentation/unity/meta-avatars-overview/)

**Ready Player Me**
- Netflix announced the acquisition on 19 Dec 2025; about 20 people join; only one of four founders (CTO Rainer Selvet) moves; services wind down 31 Jan 2026; $72M had been raised. [S] — [TechCrunch](https://techcrunch.com/2025/12/19/netflix-acquires-gaming-avatar-maker-ready-player-me/)
- That the public platform did go offline is stated by [a competitor's blog](https://viggle.ai/blog/ready-player-me-vs-custom-characters) [R]. Consistent with this, [docs.readyplayer.me](https://docs.readyplayer.me/ready-player-me/faq) did not resolve in DNS when tried for these notes on 15 Dec 2026.

**Nintendo Mii**
- A simple doll form was deliberate. Developers said super-deformed models suit personal characters because small changes to eyes and eyebrows are enough to resemble someone; no one had asked for realistic looks; the mind fills in the rest. The part-based face came from DS caricature software. [P] — [Iwata Asks: Wii Sports](https://www.nintendo.com/en-gb/Iwata-Asks/Iwata-Asks-Wii/Iwata-Asks-Wii-Sports/2-A-Question-of-Realism/2-A-Question-of-Realism-217824.html)

**Microsoft**
- Xbox: the "next generation" Avatar Editor closed on 9 Jan 2025 for "low engagement"; the Original editor remained. [R] — [Engadget](https://www.engadget.com/gaming/xbox/microsoft-is-taking-away-the-xbox-avatar-editor-233712034.html), [VGC](https://videogameschronicle.com/news/the-xbox-avatar-editor-app-is-closing-due-to-low-engagement)
- Teams: "Create from photo" (2024) finds points on the face and matches them to options in the avatar builder; the user then keeps editing. [R] — [Microsoft Support](https://support.microsoft.com/en-us/teams/meetings/customize-your-avatar-in-microsoft-teams), [MC789315](https://mc.merill.net/message/MC789315)

**Google**
- Allo selfie stickers (2017; the approach later came to Gboard Mini, 2018): neural networks recognise traits, **artists drew every hairstyle and feature**. A deliberately simpler, emoji-like look was chosen to avoid the uncanny valley. 2D, not 3D. [P] — [Google Research blog](https://research.google/blog/neural-network-generated-illustrations-in-allo/)
- Android XR "Likeness" (beta from Dec 2025) is **photorealistic**, not cartoon. [R] — [Road to VR](https://roadtovr.com/google-android-xr-likeness-avatars-photorealistic/)

**Roblox**
- Auto-setup takes an existing mesh (.fbx/.obj/.gltf) and adds an R15 rig, skinning, cages, FACS poses, facial rig, 15-part split and attachments in "several minutes". It does not create a character from a photo. [P] — [Roblox docs](https://create.roblox.com/docs/avatar-setup)
- Photo-to-Avatar APIs (alpha, 12 Sept 2025): selfie → **2D preview** with optional text prompt → user approval → 3D, rigged, FACS-enabled head (optional hair) + body. Only a "more realistic aesthetic"; no clothing; the result may not resemble the person. 13+, live selfies only. [P] — [Roblox DevForum](https://devforum.roblox.com/t/early-preview-alpha-release-of-photo-to-avatar-apis/3931624). Docs still call it alpha. [R] — [Roblox docs](https://create.roblox.com/docs/en-us/avatar/avatar-generation)

**Epic / MetaHuman**
- Epic's stylized workflow starts with an **artist-sculpted stylized character**, imported via From Custom Mesh; the MetaHuman rig is fitted; then the face rig, neutral mesh and expression shapes, body rig, textures and materials are all edited by hand in Maya. Five steps, UE 5.8+. Stylisation is not a slider. [P] — [Epic docs](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-tutorial)
- Since June 2025 MetaHumans may be used in other engines. [R] — [CG Channel](https://www.cgchannel.com/2025/06/you-can-now-sell-metahumans-or-use-them-in-unity-or-godot/). Listed only as context; the licence text was not read.

**Samsung AR Emoji**
- Built on Loom.ai: one photo → personalised 3D face (shape, texture, movement) + facial rig, computed on the phone. Founders came from DreamWorks and ILM. [S] — [fxguide, March 2018](https://www.fxguide.com/quicktakes/samsung-galaxy-embrace-loom-ai-virtual-humans/)
- Rebranded Galaxy Avatar with One UI 7 (2025). [R] — [Wikipedia](https://en.wikipedia.org/wiki/Galaxy_Avatar)

**VRoid, ZEPETO, Genies**
- VRoid: preset items + parameter sliders; hair is drawn as bundles with a pen tool and given bones. [R] — [Steam page](https://store.steampowered.com/app/1486350/VRoid_Studio/)
- ZEPETO: avatar from selfie/photo, then editing of eyes, mouth, chin, face shape etc. [R] — [Vidabytes](https://vidabytes.com/en/zepeto-how-to-create-an-avatar/)
- Genies: Unity Avatar SDK with customisable avatars plus AI-assisted item creation. [R] — [GamesBeat](https://gamesbeat.com/genies-brings-ai-avatar-tech-to-unity-with-new-developer-sdk/)

### Inferences
- The realistic ICT head should not become the cartoon by deformation. The common pattern is a **separate stylized head designed by an artist**, with the person's measurements moving it only within a range the artist has checked.
- Apple's patent is the closest blueprint to "isteyen gerçekçi, isteyen cartoon": one measurement step, two separate mesh sets.
- Designed limits protect quality: if the output can only be a combination of checked parts, bad lighting or missing hair can pick a wrong part but cannot make an ugly one. That directly addresses the first attempt's main fault (input noise passing into the character).

### Gaps
- No Apple talk or interview on how Memoji assets were made, and no shipped Apple selfie-to-Memoji feature was confirmed.
- Meta, ZEPETO, Genies and Ready Player Me: no published description of the selfie step was found.
- Fortnite itself (as opposed to MetaHuman) yielded no evidence of any person-to-avatar feature.

## 2. How does selfie → avatar work, and how large are the part libraries?

### Takeaway
Two families are documented: **per-trait classifiers** (Snap, Google, Apple patent, Teams-style matching) and **regressing the engine's whole parameter vector** (ByteDance, NetEase). Libraries used in published systems are modest: roughly **20-45 hairstyles, 5-36 brow types, 4-7 beards, plus 12-200+ continuous face controls**. Hair style is the hardest attribute to get right automatically, and users are always left to edit.

### Cited Findings

**Methods**
- **Snap (classifiers):** one MobileNet-based network with shared lower layers and a separate classifier per trait, small enough for a phone. Trained on real users' selfies paired with **the avatars those users had built themselves** ("hundreds to tens of millions"). Rare values are filtered and class imbalance weighted. For a new art style only the top layers are mostly retrained. [P] — [US11973732B2](https://patents.google.com/patent/US11973732B2/en)
- **Google (classifiers on pretrained features):** pixel measurement of colour/shape was judged unreliable because of lighting and pose; existing networks' features + a small human-labelled set were used. Raters chose the closest hairstyle, and gaps they found led artists to draw more. [P] — [Google Research](https://research.google/blog/neural-network-generated-illustrations-in-allo/)
- **Apple patent (retrieval for hair):** hair is segmented, the mask is scored against each stored hair template (per-pixel XOR or probabilistic), templates are ranked, optionally filtered by straight/curly/frizzy. Glasses and beard are yes/no detectors with thresholds. [P] — [US10452896B1](https://patents.google.com/patent/US10452896B1/en)
- **AgileAvatar (ByteDance, SIGGRAPH Asia 2022):** selfie → stylise the **image** to look like an avatar render → predict parameters using a differentiable imitator of the engine → search to turn soft values into real part choices. 100,000 synthetic renders, 21,522 real faces. [P] — [AgileAvatar](https://ar5iv.labs.arxiv.org/html/2211.07818)
- **SwiftAvatar (ByteDance, AAAI 2023):** generates paired realistic-face/avatar data, then trains a light estimator to predict the vector in one pass. 50,000 pairs for TikTok, 10,000 for Alter. Preferred by 59% of 50 volunteers vs 31% for F2P. [P] — [SwiftAvatar](https://ar5iv.labs.arxiv.org/html/2301.08153)
- **NetEase F2P (ICCV 2019):** optimises bone-driven face parameters through an imitator network; ~16 s on a desktop GPU; live since Oct 2018, used over 1 million times; sensitive to head pose. [P] — [F2P](https://ar5iv.labs.arxiv.org/html/1909.01064)
- **EasyCraft (NetEase, CVPR 2025):** one transformer encoder + per-engine translator for Justice Mobile and Naraka Mobile; 0.026 s on an RTX 4090; trained on 200,000 parameter-screenshot pairs per engine. [P] — [EasyCraft](https://arxiv.org/html/2503.01158)
- **Nintendo 3DS:** the photo gives **several candidate Miis** to choose from and fine-tune; an outside company's portrait system was adapted; about 20-30 s in tests; the goal was enough caricature, not exactness. [R, the page failed to open] — [Iwata Asks](https://iwataasks.nintendo.com/interviews/3ds/how-nintendo-3ds-made/4/1). On 3DS the user **picks hairstyle and hair colour by hand** after the photo. [R] — [Nintendo Support](https://en-americas-support.nintendo.com/app/answers/detail/a_id/1719/~/how-to-create-a-mii-from-a-photo)

**Library sizes**

| System | Hair | Brows | Beard | Other |
|---|---|---|---|---|
| TikTok engine (2023 paper) [P] | 36 types, 9 colours | 8 | 4 | 6 heads, 39 skin tones, 1 glasses, ~12 continuous |
| Alter engine (same paper) [P] | 22, 7 colours | 5 | not listed | 6 heads, 8 skin tones, 1 glasses, no continuous |
| AgileAvatar's engine [P] | 45 | not given | not given | assets "usually in the hundreds" in total |
| NetEase Justice (2019) [P] | 23 male / 22 female | 26 / 36 | 7 | 208 continuous |
| Justice Mobile / Naraka Mobile (2025) [P] | not given | - | - | ~400 face-structure + 200+ makeup-texture parameters |
| Tomodachi Life: Living the Dream (2026) [S, fan count of **new** parts only] | 115 | 19 | 30 | 15 eyes, 13 noses, 16 mouths, 38 glasses, 4 face shapes |
| Google Allo [P] | not given | - | - | 563 quadrillion combinations claimed |
| Snap [P] | not given | - | - | 20+ traits |
| Meta (2024) [R] | not given | - | - | 16 face presets |

Sources: [SwiftAvatar](https://ar5iv.labs.arxiv.org/html/2301.08153); [AgileAvatar](https://ar5iv.labs.arxiv.org/html/2211.07818); [F2P](https://ar5iv.labs.arxiv.org/html/1909.01064); [EasyCraft](https://arxiv.org/html/2503.01158); [SimsCommunity, May 2026](https://simscommunity.info/2026/05/27/tomodachi-mii-maker-improvements/); [Google Research](https://research.google/blog/neural-network-generated-illustrations-in-allo/); [US11973732B2](https://patents.google.com/patent/US11973732B2/en); [Meta blog](https://www.meta.com/blog/avatars-new-body-types-poses-emotes-stickers-ai-styling/).

- Memoji noses: summaries of iOS 16 coverage say the choice went from 3 to 12. [R] — [Tom's Guide](https://www.tomsguide.com/news/ios-16-memojis-heres-all-the-new-options-in-apples-software-update)

**Accuracy by attribute** (AgileAvatar, judged by people; automatic vs made by hand) [P] — [AgileAvatar](https://ar5iv.labs.arxiv.org/html/2211.07818)

| Attribute | Automatic | By hand |
|---|---|---|
| Face shape | 0.94 | 0.97 |
| Brow type | 0.88 | 0.85 |
| Hair colour | 0.82 | 0.90 |
| Skin tone | 0.82 | 0.94 |
| Beard type | 0.82 | 0.94 |
| **Hair style** | **0.72** | **0.86** |
| Matching the right person | 0.92 | 0.96 |

- Both ByteDance papers report wrong colours caused by lighting. [P] — [AgileAvatar](https://ar5iv.labs.arxiv.org/html/2211.07818), [SwiftAvatar](https://ar5iv.labs.arxiv.org/html/2301.08153)

### Inferences
- The team already has what a rule-based first version needs: 478 landmarks, skin/hair/eye colour, beard yes/no, hair segmentation. That maps to: ratios → sliders; hair mask → ranked hair templates (the Apple patent method); colours → snapped to a fixed palette; beard/glasses → yes/no + nearest type. No training is needed to start, and it fits on-device.
- Snap the measured colour to a designed palette rather than using it raw; this limits the lighting error every paper reports.
- Offer 3-4 candidates and an edit screen, as Nintendo does. With hair style at 0.72 even in a trained system, silent automatic choice is not enough.
- A first library of about 20-40 hairstyles, 8+ brows, 4-7 beards and 6 head shapes would match published systems. Fewer is possible but will look repetitive; that is judgement, not sourced.
- Reported speeds are for desktop GPUs, except Snap's patent, which targets phones.

### Gaps
- Current Bitmoji, Memoji, Meta and ZEPETO part counts: no reliable source found.
- SwiftAvatar's text (8 discrete, 13 continuous) and table do not match exactly; the table is used above.
- Which product AgileAvatar's 45-hair engine belongs to is not stated in the paper.

## 3. How do they carry facial animation?

### Takeaway
Expression sets range from **16 to about 71 shapes, nearly all FACS-style**. Both blendshapes and bones ship. An ARKit-named set of 52 on a new cartoon head is normal practice, so the team's speech and live-face drive can stay as it is, provided the shapes are re-sculpted for the new head.

### Cited Findings
- **Apple Animoji:** the TrueDepth camera tracks 50+ facial muscle movements. [R] — [MacRumors, Sept 2017](https://www.macrumors.com/2017/09/12/animoji-iphone-x-exclusive-feature/)
- **Apple "optimized avatar zones" patent** covers blend shapes for parts such as hair following head movement; assignee not confirmed. [R] — [US10719969](https://uspto.report/patent/grant/10719969)
- **Roblox:** 50 base FACS poses; **17 are required** to publish: both eyes closed, eyes look down, jaw drop, pucker, lip corner pullers, chin raiser, chin raiser upper lip, cheek raisers, inner brow raisers, lip corners down, lower lip depressors. [P] — [FACS reference](https://create.roblox.com/docs/art/characters/facial-animation/facs-poses-reference)
- Roblox uses **joints, not blendshapes**: fewer than 50 face joints advised, 30+ in the sample head, one pose per timeline frame, with combination poses as correctives. [P] — [Creating basic heads](https://create.roblox.com/docs/art/characters/facial-animation/creating-basic-heads)
- Roblox's camera tracking regresses FACS values per frame on the device, trained on artist/synthetic animation + real images. [R] — [Roblox, 2022](https://about.roblox.com/newsroom/2022/03/real-time-facial-animation-avatars)
- **Ready Player Me:** ARKit-compatible blendshapes + Oculus visemes. [R] — [RPM docs, now offline](https://docs.readyplayer.me/ready-player-me/api-reference/avatars/morph-targets/apple-arkit)
- **Meta:** Face Tracking API offers 70 FACS-based expressions or visemes; a separate model turns microphone audio into expressions. [R] — [Meta docs](https://developers.meta.com/horizon/documentation/unity/move-face-tracking/). This is the headset's signal; the avatar's own shape count was not found.
- **ZEPETO:** 71 facial expressions, not counting in-betweens, in its item-creation guide. [R, page returned 404 when opened] — [ZEPETO Studio guide](https://naverz-group.readme.io/studio-item/docs/blend_shape)
- **Snapmoji:** 16 FACS-based shapes, with MediaPipe weights on mobile; 30-40 fps on an iPhone 13 Pro, ~3 MB per avatar. [P] — [Snapmoji](https://arxiv.org/html/2503.11978v1)
- **VRoid:** a small default set (A/I/U/E/O + emotions); ARKit's 52 are added with extra tools ("Perfect Sync"). [R] — [community FAQ](https://www.patreon.com/posts/faq-addendum-116134962)
- **NetEase Justice:** face shape is bone-driven. [P] — [F2P](https://ar5iv.labs.arxiv.org/html/1909.01064)
- **MetaHuman stylized:** joints + skinning + blendshapes + correctives; expression shapes are re-edited by hand for the stylized face. [P] — [Epic docs](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-tutorial)

### Inferences
- Roblox's 17 poses are a useful **priority order** for the artist: sculpt these first, then the rest of the 52.
- Automatic transfer of ICT shapes to a cartoon head is a starting draft only. Epic's own workflow still has an artist correct expressions, and big eyes, lids and mouths are where transfer breaks.
- Hair, beard, glasses and brows must follow the face. With one shared head topology per style, each part is fitted once and works for all faces.

### Gaps
- Number of shapes in Memoji's internal rig, Bitmoji 3D's rig and Meta's avatar rig: not found.

## 4. Team size, cost and time

### Takeaway
Hard numbers are scarce. What exists says a polished stylized person takes **weeks of artist time**, while the libraries come from teams of tens of people. No vendor has published the cost of a part library.

### Cited Findings
- One high-quality hand-made stylized Zuckerberg: a little under **4 weeks, ~40 iterations**, built from scratch by a Meta character artist; it was concept art, not a system output. [S] — [UploadVR, Aug 2022](https://uploadvr.com/zuckerbergs-meta-avatars-graphics-tease-was-concept-tech-art/)
- Bitstrips (Bitmoji's maker) had **23 employees** at its Series B, when Bitmoji launched as an app. [R] — [TechCrunch](https://techcrunch.com/?p=1076337)
- A new Bitmoji design typically takes three to four weeks to reach the app. This is about stickers/scenes, not avatar parts. [R] — [Fast Company, 2017](https://www.fastcompany.com/40437794/meet-snaps-secret-weapon-digital-avatar-maker-bitmoji)
- Ready Player Me: $72M raised; ~20 staff at sale. [S] — [TechCrunch](https://techcrunch.com/2025/12/19/netflix-acquires-gaming-avatar-maker-ready-player-me/)
- Freelance market, as rough signals only: 52 ARKit shapes added to an existing head listed at up to about $50 and 2 days (quality unverified). [R] — [Fiverr listing](https://fiverr.com/usmare/do-realistic-3d-character-modeling-and-printing-for-vtuber-52-arkit-blendshape). A ready-made stylized character with 54 blendshapes is listed at $149. [R] — [CGTrader](https://www.cgtrader.com/3d-models/character/child/cute-stylized-cartoon-boy-3d-character-rigged-54-blendshapes)
- EasyCraft's encoder took about two weeks on 8 A100 GPUs. [P] — [EasyCraft](https://arxiv.org/html/2503.01158)

### Inferences
- For a small team the affordable version is **one excellent stylized base head** (plus perhaps a second), made or commissioned once, with a growing part library. Art quality of the base matters more than the selfie model.
- The 4-week figure is for one polished bust in one look. It suggests counting in artist-weeks for the base and then days per good hairstyle; the latter is an estimate, not sourced.

### Gaps
- No studio quote or developer talk giving hours per hairstyle or per head was found.

## 5. What was abandoned or badly received, and why

### Takeaway
The failures cluster in three places: **half-realistic faces made from the photo**, **forced changes of a style people already liked**, and **low use or weak business**. The last two say little about which method to use; the first matches this project's first attempt.

### Cited Findings
- **Samsung AR Emoji (2018, photo-deformed):** press called it "terrible". Loom.ai's co-founder pointed to Samsung's 2D face tracker. [R] — [9to5Google](https://9to5google.com/2018/04/16/samsung-ar-emoji-loom-ai-interview/). The fuller Loom.ai process took about seven minutes per avatar, too slow for the phone. [R] — [SamMobile](https://www.sammobile.com/news/ar-emojis-actual-creators-explain-why-it-doesnt-work-that-great/)
- **Roblox Photo-to-Avatar alpha (2025, AI-generated):** forum replies were mostly negative: uncanny realistic style that does not fit Roblox, selfie privacy, other priorities. [P] — [DevForum](https://devforum.roblox.com/t/early-preview-alpha-release-of-photo-to-avatar-apis/3931624)
- **Roblox classic faces → dynamic heads (2026):** classic faces left sale on 23 March 2026; players said the 3D version lost the crisp 2D look; Roblox partly backed down, including a setting to turn face animation off. [R] — [PC Gamer](https://www.pcgamer.com/games/roblox-walks-back-some-of-its-dramatic-changes-to-avatar-faces-but-not-enough-to-make-everyone-happy), [Distractify](https://www.distractify.com/p/why-did-roblox-remove-classic-faces)
- **Bitmoji 2D → 3D (2023):** petitioners complained of limbs that "dont add up", square torsos and ugly faces; Snap brought back a 2D "Comic" look for paying subscribers in Nov 2025, drawn as a filter over the same 3D avatar. [S] — [9to5Mac](https://9to5mac.com/2025/11/11/snapchat-reintroduces-2d-avatars-after-users-rejected-3d-ones/). Nearly 100,000 signatures. [R] — [Gadget Hacks](https://smartphones.gadgethacks.com/news/snapchat-brings-back-2d-bitmoji-after-100k-user-petition)
- **Meta (Aug 2022):** Zuckerberg's Horizon selfie was mocked as basic and dead-eyed. [S/R] — [UploadVR](https://uploadvr.com/zuckerbergs-meta-avatars-graphics-tease-was-concept-tech-art/), [Business Insider via AOL](https://www.aol.com/news/mark-zuckerberg-unveils-boyish-metaverse-112145498.html)
- **Closed or frozen:** Ready Player Me (Jan 2026), Xbox's newer Avatar Editor (Jan 2025, low engagement), Meta Avatars SDK (End-of-Feature, 2026). Sources in section 1.
- **Research on why hybrids look wrong** (Zell et al., SIGGRAPH Asia 2015): shape drives perceived realism and expression strength; **material drives appeal**; realism alone predicts appeal poorly; strong **mismatch** between shape and material stylisation lowers appeal. [R; the paper was too large to open] — [project page](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.page/), [authors' slides](https://cg.cs.tu-dortmund.de/downloads/publications/2015/sigasia2015-slides.pdf)
- **Platform limits named by Snap researchers:** fixed traits, tedious menus, low texture and polygon detail. [P] — [Snapmoji](https://arxiv.org/html/2503.11978v1)

### Inferences
- The first attempt sits in the mismatch zone: cartoon proportions and lighting on human lids, nose, ears, lips and photo-derived masks. More tuning of the warp would not remove that.
- AI generation is best used where it can be checked: drafting hairstyles or clothes that an artist cleans up before shipping (the role Meta and Genies give it), not producing each user's face unchecked.

**Suggested choice, ranked (judgement from all the evidence above)**
1. **Copy the Bitmoji/Mii/Memoji pattern:** a purpose-built stylized head with fixed topology and the same 52 shape names, 10-20 sliders with limits, a part library, a fixed palette. The photo picks parts; the user edits. Best supported, runs on the phone, keeps the current animation drive.
2. **Add a trained selector later** (Snap/SwiftAvatar style), once users' own edits or rendered pairs give training data. Training off-device does not break the "photo stays on the phone" rule if it uses synthetic or licensed data.
3. **Watch, do not build:** per-user AI-generated avatars (Snapmoji, Roblox). Strong speed claims, but thin evidence of quality or acceptance; Snapmoji is Gaussian-based and would need a different renderer from the current mesh pipeline.
4. **Drop:** warping the realistic head and repainting the photo.

### Gaps
- No controlled comparison of "library avatar" vs "photo-warped cartoon" was found; the case against warping rests on press reaction, the Zell study, the absence of successful examples, and this project's own result.
- No source gives Ready Player Me's own reasons for closing. Blaming its avatar method would be speculation.
- The open-source Alter engine used in SwiftAvatar is archived and its licence is marked "other" [R] — [alter-core](https://github.com/facemoji/alter-core). Check the licence before reusing anything.
