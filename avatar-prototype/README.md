# Fotoğraftan avatar: Mac prototipi

Birkaç fotoğraftan, şablonun 52 blendshape'ini taşıyan dokulu bir avatar üretir.
Amaç, telefona taşımadan önce yöntemin (şablon oturtma) ne kadar benzerlik
verdiğini ölçmek. Sunucu ya da ticari SDK kullanmaz; MediaPipe dışında her şey
küçük doğrusal cebir ve birkaç çizim geçişidir.

## Kurulum

```bash
uv venv --python 3.12 .venv
uv pip install --python .venv/bin/python -r requirements.txt
```

`assets/` klasörü depoya girmez; şunlar gerekir (`male_base` kullanılmayacaksa ilki atlanabilir):

- `assets/template/`: şablon avatarın açılmış hali (`Male_Base.usdz` içeriği:
  `Male_Base.usdc` + `textures/`).
- `assets/template_ict/`: ICT şablonu (aşağıda "Şablonlar" bölümündeki iki komutla üretilir).
- `assets/models/`: MediaPipe'ın `face_landmarker.task` ve
  `selfie_multiclass_256x256.tflite` (burada `selfie_multiclass.tflite` adıyla) modelleri.

## Şablonlar

Avatar, hazır bir şablon kafanın kişiye uydurulmuş halidir. İki şablon var; `run.py --template` ile seçilir.

| | `ict` (varsayılan) | `male_base` |
|---|---|---|
| Kaynak | ICT-FaceKit Light, MIT lisanslı | Elle hazırlanmış ilk şablon |
| Köşe noktası | 26.719 | 31.992 |
| Blendshape | 51 ARKit şekli (`tongueOut` yok) | 52 ARKit şekli |
| Parçalar | Yüz, baş-boyun, ağız içi, diş eti-dil, dişler, göz küreleri | Yüz, dişler, göz küreleri, saç ve kaş kartları |
| Kimlik | 100 istatistiksel kimlik modu; tek katsayı vektörü çözülür | Yok; serbest uzay esnetmesi (RBF) |
| Blendshape aktarımı | Gerekmez (şekiller kimlikten bağımsız) | Her şekil esnetmeden geçirilir |
| Doku | Yok; yüz fotoğraftan, gerisi kişinin ten rengi | Şablon dokusu kişinin tonuna boyanır |
| SceneKit çıktısı | Dizilerden kurulur (`avatar_data/` → `avatar.scn`), ~18 MB | USD → `.scn`, ~108 MB |

ICT şablonu bir kez hazırlanır:

```bash
git clone --depth 1 https://github.com/USC-ICT/ICT-FaceKit.git assets/ICT-FaceKit
.venv/bin/python tools/build_ict_template.py      # assets/template_ict/template.npz yazar
```

`ict` çıktısındaki `avatar_data/` klasörü, telefonun ihtiyaç duyacağı biçimdir: konumlar,
normaller, doku koordinatları, malzeme başına üçgenler, blendshape farkları ve dokular düz
diziler halinde durur; `tools/build_scn.swift` bunlardan SceneKit sahnesini kurar.

## Çalıştırma

```bash
.venv/bin/python run.py on.jpg sol.jpg sag.jpg --out out/kisi
```

Bir önden, en az bir de 25–45° yana dönük fotoğraf gerekir; nötr ifade ve düz
ışık en iyi sonucu verir. Görüş açısı EXIF'ten okunur; yoksa `--focal35` ya da
`--fov` ile verilir (verilmezse 26 mm varsayılır).

Çıktılar (`out/kisi/`):

| Dosya | İçerik |
|---|---|
| `avatar.scn` | Uygulamanın yüklediği biçim (SceneKit) |
| `avatar.usdz` | Aynı avatar, USD olarak (yalnızca `male_base`) |
| `avatar_data/` | Avatar düz diziler halinde (yalnızca `ict`) |
| `skin_texture.png` | Fotoğraflardan pişirilen cilt dokusu |
| `comparison.png` | Üstte fotoğraflar, altta aynı kameradan avatar |
| `report.json` | Uyarılar, rig denetimi, oturtma hatası, süreler |
| `rig_settings.json` | Bu avatara özgü iki oynatma sayısı: `jawOpen = 1` dudakları kaç mm açıyor, kapama oranı |

Kullanılamayan çekim (yüz yok, hepsi aynı açıdan) avatar üretmeden sebebiyle
reddedilir; `report.json` içinde `"ok": false` ve `reason` yazar.

## Sesle konuşturma

```bash
.venv/bin/python speak.py out/kisi klip.wav [baska.wav ...]
```

WAV dosyasını uygulamanın kendi mel kodu ve Core ML modeliyle blendshape
değerlerine çevirir (`tools/wav2blend`; `MelSpectromConverter.swift` ve
`AudioProcessor.swift` uygulamadaki dosyalara sembolik bağdır, model ve isim
listesi `~/Desktop/BlendShapeAvatarVideo` altından okunur). Sonra avatarı bu
değerlerle oynatıp sesli bir takip videosu yazar: solda şablon (referans rig),
ortada üretilen avatar, sağda o karedeki blendshape değerleri, altta ses dalga
biçimi ve oynatma çizgisi.

| Dosya (`out/kisi/audio/`) | İçerik |
|---|---|
| `<klip>.mp4` | Sesli takip videosu |
| `<klip>.json` | Kare kare değerler: `model_scores` ham, `blendshape_scores` oynatılan (çarpan, sınır, yumuşatma, kapanma uygulanmış) |
| `<klip>.sync.json` | Ses yüksekliği ile jawOpen arasındaki korelasyon ve en iyi kare kayması |

Çene çarpanı avatara göre otomatik hesaplanır: `--jaw-opening-mm` (varsayılan 10),
modelin 0,1'lik `jawOpen` çıktısının dudakları kaç milimetre açacağını söyler; çarpan,
avatar üretilirken ölçülüp `rig_settings.json` içine yazılan değerden bulunur. Böylece
her avatar aynı ses için aynı kadar açılır ve kişi başına elle ayar gerekmez.
`--jaw-gain 10` uygulamadaki sabit çarpanı zorlar. `--clamp` ağırlıkları 0–1'de tutar,
`--smooth-ms` alçak geçiren süzgecin zaman sabitidir; ikisi de uygulamada yoktur.
`--compare-to` sol tarafın ne göstereceğini seçer: `reference` (şablon rig, varsayılan),
`app` (aynı avatar, uygulama ayarıyla) ya da `no-closures` (aynı ayar, M/B/P katmanı olmadan).
`--out-name` çıktıyı başka bir alt klasöre yazar.

```bash
.venv/bin/python speak.py out/kisi klip.wav --clamp --smooth-ms 36 --compare-to app --out-name audio_app_karsilastirma

# Dudak açıklığını mesh üzerinden mm olarak ölçer (çizilen şeyi, yalnızca jawOpen kanalını değil)
.venv/bin/python tools/lip_opening.py out/kisi audio_app_karsilastirma /ses/klasoru
```

Ölçülen (10 klip, konuşma kareleri): uygulamadaki ×10 ile ortalama açıklık 13,2 mm, en
yüksek 73,4 mm, kare geçişlerinin %18'i 8 mm'den büyük sıçrama; otomatik çarpan (bu avatarda
×3,95) + sınır + 36 ms yumuşatma ile 5,3 mm, 23,1 mm ve %0. Yumuşatma hareketi yaklaşık bir
kare geciktirir.

Otomatik çarpanın farklı rig'lerde aynı sonucu verdiği sayısal olarak denendi (açıklığın
%95'lik değeri): sabit ×4 ile şablon 12,8 mm, sentetik avatar 12,7 mm, çene şekli yarıya
indirilmiş rig 7,2 mm, 1,6 katına çıkarılmış rig 20,4 mm; otomatik çarpanla hepsi 13,0 mm.

```bash
# Tüm kliplerin kanal kanal özeti: sessizlikte / konuşmada ortalama, ses ile korelasyon
.venv/bin/python tools/analyze_takes.py out/kisi/audio /ses/klasoru
```

## iPhone ile derinlikli çekim (TrueDepth)

`ios-capture/` küçük bir iPhone uygulamasıdır: ön TrueDepth kamerayla her çekimde fotoğrafı, süzülmemiş
derinlik haritasını ve kamera parametrelerini bir oturum klasörüne kaydeder.

```bash
cd ios-capture && xcodegen generate && open TrueDepthCapture.xcodeproj   # proje dosyası zaten üretilmiş durumda
```

1. Xcode'da kendi iPhone'unuzu seçip çalıştırın (TrueDepth simülatörde yok).
2. "Yeni çekim" ile yönergeyi izleyerek üç çekim yapın: önden, ~35° sola, ~35° sağa
   (ekranlar için aşağıda "iPhone uygulamasının arayüzü").
3. Ana ekrandaki araç simgesi → "Çekim dosyalarını paylaş" ile oturum dosyalarını Mac'e gönderin (AirDrop) ya da
   Dosyalar uygulamasından alın; hepsini tek klasöre koyun.
4. Mac'te: `.venv/bin/python run.py --capture /yol/capture_YYYYMMDD_HHMMSS --out out/kisi`

Her çekim üç dosyadır: `NN_etiket.jpg`, `NN_etiket.depth` (ham Float32, metre, ölçülemeyen yerler NaN) ve
`NN_etiket.json` (boyutlar, odak ve merkez). Fotoğraf ve derinlik sensörün kendi yönünde saklanır;
`avatarproto/capture.py` ikisini aynı çeyrek dönüşlerle dik hale getirir (yüzün dik durduğu yönü deneyerek
bulur) ve kamera parametrelerini birlikte döndürür. Çıktıdaki `capture_check.png`, derinlik haritasını
fotoğrafın üstüne renkli bindirir; ikisinin örtüştüğünü buradan kontrol edin.

Oturtmada derinlik iki işe yarar: yüzün kabartması ölçülen mesafeye uydurulur ve her fotoğrafın kamera
pozu derinliğe göre düzeltilir. Yalnızca kabartma kullanılır; ölçülen ile modellenen mesafe arasındaki
sabit fark (baş büyüklüğü) fotoğraf başına çıkarılır. `--depth-weight 0` derinliği yok sayar.

**Ölçüm** (`tools/eval_depth.py`, ICT, 12 sentetik kişi, derinlik fotoğrafın 1/3 çözünürlüğünde ve 0,7 mm gürültülü):

| Girdi | Kimlik uzayından kişiler: köşe noktası / yüzey | Uzay dışı kişiler: köşe noktası / yüzey |
|---|---|---|
| Yalnızca yüz noktaları | %23 / %17 | %16 / %10 |
| + DAViD normalleri | %35 / %35 | %16 / %14 |
| + normaller + derinlik | %51 / %58 | %29 / %37 |

"Yüzey" sütunu, gerçek yüzün oturtulan yüzeye uzaklığıdır (köşe noktasının yüzey üzerinde nereye düştüğüne
bakmaz); kimlik uzayından kişilerde 1,43 mm'den 0,60 mm'ye iniyor.

- `--depth-refine` ek bir adım çalıştırır: cildi normali boyunca ölçülen derinliğe doğru serbestçe kaydırır.
  Uzay dışı kişilerde yüzey hatasını düşürdü (1,14 → 0,78 mm), ama köşe noktalarını yüzey üzerinde kaydırdığı
  için köşe noktası hatasını artırdı ve özçekim mesafesindeki denemede sonucu kötüleştirdi. Varsayılan olarak kapalı.
- Derinlik ağırlığını artırmak (2'nin üstü) sonucu bozuyor; varsayılan 1.
- Mac tarafı ayrıca uygulamanın dosya biçiminde üretilmiş sentetik bir oturumla
  (`tools/make_synthetic_capture.py`) uçtan uca sınandı.

**Gerçek çekim (3 Aralık 2026, iPhone 13, tek kişi, üç çekim).** Uygulama cihazda çalıştı: çekim başına
640×480 süzülmemiş, mutlak derinlik haritası; yüz yaklaşık 31 cm uzakta. Derinlik fotoğrafla örtüşüyor
(`capture_check.png`). `tools/eval_capture.py`, her yöntemin yüzeyini çekimlerin derinlik haritasıyla
karşılaştırır (noktadan düzleme uzaklık, mm, katı hizalama sonrası; fotoğraf yöntemleri derinliği hiç görmez):

| Yöntem | Ölçülen yüzeye ortalama uzaklık |
|---|---|
| Ortalama şablon, oturtma yok | 2,21 mm |
| Yalnızca yüz noktaları | 1,95 mm |
| + DAViD normalleri | 1,96 mm |
| + derinlik, ayrı tutulan çekimde ölçüm | 1,62 mm |
| + serbest yüzey düzeltmesi (`--depth-refine`), ayrı tutulan çekimde | 1,45 mm |

(Yalnızca sensörün görebildiği ciltte; ilk ölçümde burun deliği içi gibi gizli cilt de
sayılıyordu ve aynı satırlar 2,62 / 2,36 / 2,36 / 2,06 / 1,75 mm idi.)

- Normaller bu çekimde ölçülebilir bir kazanç vermedi (tek kişi, tek oturum); taramalı
  20 kişilik testte ise belirgin kazandırıyor (aşağıda). Buradaki ölçüm gürültülü derinlik
  haritasına karşı yapıldığı için sensör gürültüsü puanın içinde.
- Serbest yüzey düzeltmesi gerçek yüzde işe yaradı, ama yanak ve çene hattında hafif pütürlü bir yüzey bırakıyor.
- Kalan ~1,5 mm'nin ne kadarının sensör gürültüsü, sakal ya da gerçek şekil hatası olduğu ayrıştırılmadı.
- Gizli cildi derinlik teriminden çıkarmak (aşağıda "Burun sorunu") bu çekimde puanı
  değiştirmedi (1,43 → 1,45 mm), ama burun deliği kenarlarındaki buruşmayı giderdi.
- Okuyucu, çekimi dik hale getirmek için kameranın yön etiketini kullanır; yüz algılayarak yön bulmak
  baş aşağı bir çekimi kabul ettiği için yalnızca etiketsiz dosyalarda yedek olarak kalıyor. Ölçülmeyen
  derinlik pikselleri yaklaşık 10 km'lik bir değerle geliyor ve atılıyor.

### iPhone uygulamasının arayüzü (4 Aralık 2026)

Uygulama artık tek bir sınama ekranı değil, dört ekranlık bir akış (`ios-capture/Sources/UI/`,
kök `ContentView.swift`):

| Ekran | Dosya | Ne gösterir |
|---|---|---|
| Ana ekran | `HomeScreen.swift`, `AvatarLibrary.swift` | Seçili avatar canlı; "Konuştur", "Yeni çekim"; altında **"Avatarlarım"**: bu telefonda oluşturulmuş bütün avatarların küçük resimleri, dokununca o avatar üste gelir (seçim uygulama kapanıp açılınca da kalır); avatarı oluşturulmamış çekimler ayrı listede; hiç çekim yoksa davet ekranı. Silme "…" menüsünde, onay sorulur. Geliştirici araçları (hız testi, dosya paylaşımı) sağ üstteki simgenin arkasında |
| Yönlendirmeli çekim | `CaptureScreen.swift`, `FilmCamera.swift` | **21 Aralık 2026'dan beri video:** "Videoyla çekim" bölümünde. Ondan önce üç fotoğraf çekiliyordu (ön, bir yan, öbür yan); o ekranın kararları aşağıda "Üç görünüme dönüş" ve "Kaç fotoğraf?" bölümlerinde, kodu git geçmişinde (`CameraModel.swift`, `FaceGuide.swift`). O çekimlerden avatar yapmak hâlâ mümkün |
| Oluşturma ilerlemesi | `ProcessingScreen.swift` | Beş adım (fotoğraflar, yüz, yüz şekli, cilt dokusu, avatar), ilerleme çubuğu, geçen ve kalan süre; bitince kendiliğinden avatara geçer; hata olursa ne olduğu, "Yeniden çek" ve "Aynı fotoğraflarla yeniden dene" |
| Konuşan avatar | `SpeakingScreen.swift`, `ExportSheet.swift` | Avatar tam ekran; üstte geri, yeni çekim ve sahne seçimi; altta ses seçimi (paketteki klipler ya da dosyadan), oynat/duraklat, süre ve ilerleme, sağ üstte filtreler ("Yüzün nasıl sürüldüğünü gösteren filtreler"), sesi parça parça verme seçeneği ("Parça parça gelen ses: akış"), **"Video"**: konuşmayı video dosyası yapan sayfa (aşağıda "Telefonda video çıktısı") |

`AvatarPipeline.run` her adımın başında haber verir (`progress`), ilerleme ekranı bunu izler;
kalan süre iPhone 13'teki tipik sürelerden tahmin edilir. Çizim başarısız olursa avatarın
yerinde artık boş alan değil hata metni görünür. Dar ve uzun görünümde (konuşan avatar ekranı)
kamera, kulaklar kesilmesin diye en çok dörtte bir geri çekilir; kare ve 4:5 görünümler ile
Mac karşılaştırma çizimleri değişmedi.

**Aynı fotoğraflarla yeniden oluşturma (8 Aralık 2026).** Her çekimin fotoğrafları telefonda
durduğu için avatarı yeniden çekim yapmadan baştan oluşturulabilir; yöntem değiştiğinde eski
avatarlar böyle yenilenir. Ana ekranda seçili avatarın "…" menüsünde "Aynı fotoğraflarla
yeniden oluştur", "Avatarlarım" sırasında basılı tutunca "Yeniden oluştur"; onay sorulur, sonra
oluşturma ekranı açılır ("Avatarınız yeniden oluşturuluyor") ve yeni avatar eskisinin yerine
yazılır. Avatar dosyaları ancak oturtma ve doku bittikten sonra yazıldığı için bu adımlardaki
bir hata eski avatarı bozmaz. iPhone 13'te kamera açılmadan denendi (`-open remake`: gösterilen
avatarı yeniden oluşturur): üç fotoğraflı bir çekim 5,3 sn, avatar dosyaları ve küçük resim
yenilendi, fotoğraflar yerinde. Android uygulamasına da aynı menü eklendi; Galaxy A56'da
kamera açılmadan denendi (`--es process <çekim>`, menünün açtığı ekranın aynısı): avatarı olan
üç fotoğraflı bir çekim 19,1 sn'de yeniden oluşturuldu, avatar dosyaları ve küçük resim
yenilendi, fotoğraflar yerinde. İki telefonda da menüye elle dokunulmadı; menünün açtığı yol
komut satırından çalıştırıldı.

**Canlı yönlendirme (hedef 2.0).** Çekim sırasında kameranın video kareleri saniyede yaklaşık
sekiz kez iOS'un yüz algılayıcısından (Vision) geçer; yüzün büyüklüğü, konumu ve baş açıları
tek bir öneriye çevrilir ("Biraz yaklaşın", "Telefonu göz hizasına kaldırın", "Biraz daha
çevirin" …).

**Otomatik çekim.** Öneri "uygun" olduğunda ve yüz ardışık ölçümler arasında yerinde
durduğunda (sapma 5°'den, öne eğim 8°'den, yana eğim 12°'den, yüz büyüklüğü ve konum 0,05'ten
az değişiyorsa) bir sayaç başlar ve telefon hafifçe titrer ("böyle durun"); ön çekimde 0,9,
yan çekimlerde 0,7 saniye dolunca fotoğraf çekilir. Sayaç sürerken bütün sınırlar biraz
gevşer ve tek bir aykırı okuma sayacı sıfırlamaz: poz 0,35 saniyeden uzun bozuk kalırsa
sıfırlanır. Her çekimden sonra 1,2 saniye beklenir. Yan adımlarda hangi yana dönüldüğü
denetlenmez: ilk yan çekimde dönülen yön kaydedilir, ikinci yan çekim için öbür yön istenir;
böylece algılayıcının hangi yönü artı saydığına bağlı hiçbir şey kalmadı. Yuvarlak düğme her
an elle çeker; canlı ölçümün olmadığı durumda tek yol odur. Dosya adları eskisi gibi
(`01_on`, `02_sol`, `03_sag`); yan çekimlerin etiketi artık gerçekten dönülen yöne göre verilir.

Halkanın hangi yanının dolacağı şu varsayıma dayanır: ön kamera önizlemesi ayna gibidir, bu
yüzden kişinin soluna dönüşü (kayıtlı fotoğraflarda artı sapma) ekranın sol yanına düşer.
Halkanın altı durumu ayrı çizdirilip bakıldı. Kullanıcı 4 Aralık'ta iPhone 13'te halkalı
çekimi denedi: düzgün çalışıyor ve dolan yan doğru.

- **Eşikler kayıtlı çekim fotoğraflarında seçildi.** Aynı algılayıcı Mac'te iki çekimin sekiz
  fotoğrafına uygulandı. Okuduğu sapma: ön çekimlerde 0,5°–4°, yan çekimlerde 22° / −15°
  (iPhone) ve 14° / −8° (A56); yüz kutusu yüksekliği karenin 0,34'ü (iPhone) ve 0,46'sı (A56).
- **Bu ölçüm bir şeyi ortaya çıkardı:** oturtmanın çözdüğü pozlara göre iki çekimde de yan
  fotoğraflarda baş, istenen ~35° yerine yalnızca **17–20°** çevrilmiş. Yönlendirme yan
  adımlarda algılayıcının okuduğu 22°–45° arasını "uygun" sayar.
- **Algılayıcı kaba:** sapmayı gerçek dönüşten birkaç derece (A56 fotoğraflarında 4–12°) az
  okuyor. Yukarı/aşağı açı (telefonun göz hizasına göre yeri) oturtmanın çözdüğüyle uyumlu.
- **iPhone 13'te canlı:** uygulama kamerayla açıldığında günlükte saniyede bir `GUIDE` satırı
  çıkar. 4 Aralık'ta kameraya bakan bir yüz için `yaw -1 pitch 8 roll 2 height 0.33` okundu;
  bu, aynı kişinin ön fotoğrafındaki değerlerle (0,5°, 10°, 0,34) uyumlu.
- **Baş çevrilirken çekim zorlanıyordu (7 Aralık).** Kullanıcı, insanların özellikle başını
  sağa sola çevirirken fotoğrafı çektirmekte çok zorlandığını bildirdi. Aynı algılayıcı Mac'te
  44 kayıtlı çekim fotoğrafına ve bir canlı kaydın 205 kamera görüntüsüne (ARKit'in baş
  açılarıyla birlikte) uygulandı; dört neden çıktı:
  - *Algılayıcının kendi oynaması eşiklerden büyüktü.* Baş hiç kıpırdamazken (ARKit: sapma
    0,4° içinde sabit) iki okuma arasında yana eğim 7,8°'ye, öne eğim 4,6°'ya, sapma 2,5°'ye,
    yüz büyüklüğü 0,027'ye kadar oynuyor. "Sabit" sayılmak için her açıda 4°'den az oynama
    isteniyordu; sayaç duran bir yüzde de sıfırlanıp duruyordu. Kayıttaki 204 ardışık okuma
    çiftinin 152'si eski kurala, 195'i yenisine göre "sabit".
  - *Algılayıcı bir yanı eksik okuyor.* Okuduğu sapma ≈ 0,73 × gerçek dönüş + 3,3°: düz bakan
    yüzü 1–5° dönük sayıyor, hep aynı yana. Okunan 22° eşiği bir yanda başın 26°, öbür yanda
    35° çevrilmesi demekti. Artık dönüş, ön fotoğraf çekilirken okunan sapmadan sayılıyor
    (en çok ±8°) ve eşik 20 (baş ≈ 27°), sayaç sürerken 16 (≈ 22°).
  - *Baş dönünce yüz kutusu kayıyor, küçülüyor ve eğik okunuyor.* Kayıtlı yan fotoğraflarda
    kutunun ortası karenin 0,32–0,66'sında, yüksekliği 0,27'ye kadar, yana eğim dik duran
    başta −19°'ye kadar. Yan adımlarda sınırlar buna göre: orta 0,22–0,78, yükseklik en az
    0,20, yana eğim 25°. Kayıtlı 30 yan ve ek fotoğrafta "başınızı dik tutun" artık hiç çıkmıyor
    (önce 2).
  - *Sınırda gidip gelen okuma sayacı sıfırlıyordu.* Yukarıdaki gevşeme payı ve 0,35 saniyelik
    hoşgörü bunun için.

  Kişi başı dönükken ekranı iyi göremediği için sayaç başlarken telefon titrer; alttaki yazı
  da bunu söyler. Yeni kurallar önce kayıtlı okumalarla denendi; **kullanıcı 7 Aralık'ta
  iPhone 13'te yeni bir çekimle denedi: "şu anda gayet iyi".** Android'e yalnızca algılayıcıdan bağımsız kısımlar taşındı (hoşgörü,
  gevşeme payı, yan çekimde 0,7 saniye, titreşim); MediaPipe'ın oynaması ölçülmedi, oradaki
  eşikler olduğu gibi duruyor ve hiçbiri telefonda denenmedi.
- **Canlı denenmeyenler:** eşiklerin başka kişilerde, başka ışıkta ne kadar isabetli olduğu.

```bash
# Kamerayla açıp yönlendirme değerlerini izlemek (telefon kilitli olmamalı):
xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -open capture
# Sesi kapalı oynatmak (ekranı Mac'ten denetlerken): -mute
```

**Avatarların saklanması.** Her avatar kendi çekim klasörünün içinde (`capture_…/avatar/`)
durur ve o çekim silinene kadar kalır; yeni bir çekim eskilerini etkilemez. Avatar
oluşturulunca kendi küçük resmi de çizilip yanına yazılır (`avatar/thumb.png`, 480×600);
daha önce oluşturulmuş avatarlar için uygulama ilk açılışta bir kez çizer (iPhone 13'teki
yedi avatar için çizildi). Kamera ekranı artık ilk fotoğraf çekilene kadar klasör
oluşturmuyor; önceki sürümlerin bıraktığı boş çekim klasörleri açılışta silinir.

**Sesler.** Pakette artık on TTS klibinin tamamı var (`~/Downloads/notr_tts_10`; hepsi 16 kHz,
6–8,6 sn), her birinin M/B/P kapanma dosyasıyla (`out/closures/`). Aynı dosyalar Android
uygulamasının `assets/` klasörüne de kopyalandı. On klibin hepsi Mac'te ortak ses kodundan
geçti; iPhone 13'te yeni eklenenlerden biri (`08_Studio-O`) denendi (0,09–0,10 sn).

**Ekranların denetimi.** Ekranlara ayrı bir simülatörde ("Avatar UI", iPhone 17, iOS 27.2)
bakıldı; içine kayıtlı bir çekim ve avatarı kopyalandı. Görülenler: ana ekran (açık ve koyu
tema), konuşan avatar (sessiz oynatma, duraklatma simgesi, süre), oluşturma ilerlemesi
(işlem hattı simülatörde baştan sona çalıştı ve ekran avatara geçti), çekim ekranının "kamera
izni verilmedi" durumu (halkalı yeni düzenle), tarama halkasının altı durumu (örnek değerlerle), geliştirici araçları, avatar sırası (dokununca geçiş, yeniden
açılınca seçimin korunması, silme onayı ve silme) ve on kliplik ses menüsü. iPhone 13'te ise yeni derleme kuruldu ve Mac'ten
denetlendi: kamera + yönlendirme çalışıyor, ses yolu aynı sonucu veriyor, konuşan avatar
15 saniyede ortalama 59 fps.

**Görülmeyenler ve bilinen kusurlar:**

- Telefondaki ekranlara ben bakamıyorum; gerçek kamerayla çekim akışı (halka, öneri satırı,
  üç görünüm, "Avatarı oluştur") yalnızca kullanıcı tarafından görülebilir. Kullanıcı
  4 Aralık'ta otomatik çekimin (halkadan önceki oval düzenle) düzgün çalıştığını söyledi.
- Uygulama çekimin ortasında kapatılırsa (ör. Mac'ten yapılan denetimde) yarım çekim
  klasörü kalır ve "Avatarı oluşturulmamış çekimler" listesinde görünür; oradan silinebilir.
- Hata ekranı ve "hiç çekim yok" ekranı yalnızca yazıldı, çalışırken görülmedi.
- Avatarın çizildiği bir ekrana girerken çizim motoru ana iş parçacığında kuruluyor;
  simülatörde bu birkaç saniye sürdü ve o sırada yapılan dokunuş kayboldu. iPhone 13'te ne
  kadar sürdüğü ölçülmedi.
- Çekimden "Vazgeç" ile çıkılırsa o çekimin fotoğrafları onay sorulduktan sonra silinir.
  Bir avatarı silmek, o çekimin fotoğraflarını da siler ve geri alınamaz.
- Küçük resimlerde uzun basınca açılan menü simülatörde açılmadı (nedeni bilinmiyor);
  silme bu yüzden görünür "…" menülerine de kondu.
- Android uygulaması da aynı akışa geçirildi (aşağıda "Android uygulamasının arayüzü"); orada
  yalnızca emülatörde bakılabildi.

Arayüz değişikliğinden önceki kaynakların bir kopyası `out/backup/ios-Sources-20261204-arayuz-oncesi/`
altında (depo henüz bu klasörü izlemediği için).

## Telefonda çalışan oturtma çekirdeği (`core/`)

`avatarproto/fit.py` içindeki oturtmanın (kimlik tabanı + normal + derinlik + serbest yüzey)
bağımlılıksız C++17 karşılığı. iOS'ta Swift'ten, Android'de JNI üzerinden aynı C arayüzüyle
(`core/include/avatar_core.h`) çağrılır; OpenCV, Eigen ya da başka kütüphane gerektirmez.

```bash
.venv/bin/python tools/export_core.py template                    # assets/core/template_ict.pack (33 MB)
.venv/bin/python tools/export_core.py fixture <çekim> out/core_fixture/ad   # girdi + Python'un sonucu
./core/build.sh                                                   # core/build/fit_cli (Mac)
.venv/bin/python tools/compare_core.py out/core_fixture/ad        # C++ ile Python'u karşılaştırır
```

**Doğrulama (3 Aralık 2026).** Aynı girdide C++ sonucu Python referansından en çok 0,05 mm
ayrılıyor (ortalama 0,005 mm), kamera pozları aynı; gerçek iPhone çekiminde ve bir sentetik
çekimde sınandı. Normal haritası telefondaki gibi yalnızca yüz çevresi için 384 px verildiğinde
(tam boy harita yerine) sonuç ortalama 0,04–0,08 mm değişiyor.

**Süre** (3 çekim, oturtma + serbest yüzey; yüz noktası ve normal modelleri hariç):

| Cihaz | Yalnızca fotoğraf | Derinlikle | Şablonu yükleme |
|---|---|---|---|
| Python (Mac) | ~4 sn | ~5 sn | — |
| C++ (Mac) | ~0,10 sn | ~0,14 sn | 0,02 sn |
| C++ (iPhone 13) | 0,14 sn | 0,21 sn | 0,02–0,05 sn |

iPhone ölçümü çekim uygulamasının içinden alındı ("Hız testi" düğmesi; Mac'ten
`xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -speedtest`).

### Telefonda uçtan uca: çekim → yüz noktaları → normaller → oturtma (3 Aralık 2026)

`ios-capture/` artık çekimden sonra oturtmayı da telefonda yapıyor ("Avatarı oturt" düğmesi,
`Sources/AvatarPipeline.swift`): çekim dosyalarını okur, görüntüyü dik çevirip 1600 px'e
indirir, MediaPipe ile 478 yüz noktasını ve cilt maskesini bulur, DAViD ile yüzey
normallerini tahmin eder ve çekirdeği çağırır. Sonuç çekim klasörüne `device_fit.pack`
olarak yazılır.

```bash
# Bir kez: normal modelini Core ML'e çevir (ayrı ortam: anaconda'nın torch + coremltools'u, onnx 1.16, onnx2torch)
/opt/anaconda3/bin/python -m venv --system-site-packages .venv-convert
.venv-convert/bin/python -m pip install "onnx==1.16.2" "numpy==1.26.4" onnx2torch
.venv-convert/bin/python tools/convert_david_coreml.py        # assets/models/david_normal.mlpackage (226 MB)

cd ios-capture
xcodegen generate && LANG=en_US.UTF-8 pod install     # MediaPipeTasksVision (CocoaPods)
open TrueDepthCapture.xcworkspace                      # .xcodeproj değil
# Mac'ten, telefondaki bir oturumda başsız çalıştırma ve sonucu karşılaştırma:
xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -process capture_YYYYMMDD_HHMMSS [-nodepth]
xcrun devicectl device copy from --device <id> --domain-type appDataContainer --domain-identifier com.emrehan.TrueDepthCapture \
      --source Documents/capture_YYYYMMDD_HHMMSS/device_fit.pack --destination out/device/device_fit.pack
.venv/bin/python tools/compare_device.py <çekimin Mac'teki kopyası> out/device/device_fit.pack
```

`ios-capture/Resources/` depoya girmez; şunlarla doldurulur: `assets/core/template_ict.pack`,
`assets/models/face_landmarker.task`, `assets/models/selfie_multiclass.tflite`,
`assets/models/david_normal.mlpackage` ve
`tools/export_core.py compact <çekim> ios-capture/Resources/bench_fixture.pack`.

**Normal modelinin Core ML çevirisi.** ONNX → PyTorch (onnx2torch) → Core ML (FP16). Mac'te
özgün modelle (ONNX Runtime) karşılaştırma: ortalama 0,04°, %95'i 0,12° içinde. Boyut
428 MB → 226 MB. Süre Mac'te: ONNX Runtime işlemci 337 ms, Core ML işlemci 140 ms, Core ML
grafik işlemci 24 ms. (ONNX Runtime'ın iOS paketi kurulamamıştı: indirme sunucusu
`download.onnxruntime.ai` bu ağdan erişilemezdi; ayrıca onun Core ML hızlandırıcısı bu
modelin planını kuramıyordu.)

**iPhone 13'te süre** (3 çekim, derinlikle, ikinci çalıştırma):

| Adım | Süre |
|---|---|
| Çekimleri okuma ve ölçekleme | 0,35 sn |
| Yüz noktaları | 0,04 sn |
| Cilt maskesi | 0,52 sn |
| Normal modelini yükleme | 0,73 sn |
| Yüzey normalleri | 0,56 sn |
| Oturtma + yüzey düzeltmesi | 0,24 sn |
| Doku pişirme (2048 px) | 2,33 sn |
| Dokuyu PNG olarak kaydetme | 0,20 sn |
| **Toplam** | **4,6–5,0 sn** |

Yalnızca fotoğrafla (derinliksiz) oturtma 0,16 sn sürüyor; diğer adımlar aynı. Uygulama ilk
kez çalıştığında normal modelinin yüklenmesi 7,8 sn sürüyor (cihaz modeli derliyor).
Uygulama paketi 330 MB.

**Doku pişirme** (`core/src/texture.cpp`, `avatarproto/texture.py` karşılığı): UV uzayında
tarama, kamera başına görünürlük (yazılımsal derinlik tamponu), cilt maskesi, ışık çıkarma
(küresel harmonik), pozlama eşleme, harmanlama ve dikiş doldurma. Mac'te aynı girdide
Python sonucuyla piksel düzeyinde aynı (`tools/compare_texture.py`: ortalama fark 0,00,
birkaç texelde en çok 50/255); Mac'te 1,3 sn, iPhone 13'te 2,3 sn. 7 Aralık'ta başın saçı
dokunun dışında tutuldu (bölütleyicinin saç sınıfıyla; doku 2,4–2,5 sn): "Sekiz kişiyle iPhone
çekimleri" bölümündeki "Düzeltme: yalnızca saç".

**Örtülme sınırında doku (4 Aralık).** Bir avatarın göz iç köşelerinde açık renkli ince bir yay ve
altında basamaklı çapraz bir çizgi görüldü. Geometri sağlamdı (fotoğrafsız çizimde iz yok); kusur
dokudaydı. Göz köşesi, yan fotoğrafta burun sırtının arkasında kalır; oturtulan kafa fotoğrafla
pikseli pikseline örtüşmediği için, "görünür" sayılan bölgenin tam sınırındaki dokular rengini öndeki
şeyden (burun sırtının parlak kenarı) alıyordu, ve o fotoğrafın katkısı sınırda birden kesildiği için
iki fotoğrafın ışığı arasında keskin bir çizgi kalıyordu. Düzeltme (`occlusion_falloff`, Python ve
C++): her fotoğrafta, yakınında (yüz yüksekliğinin %1,5'i, yaklaşık 3 mm) en az 8 mm daha öndeki bir
yüzey bulunan pikseller işaretlenir; işaretler aynı yarıçapta ortalanır ve fotoğrafın o dokudaki
ağırlığı sınıra yaklaştıkça yumuşakça sıfıra iner. O bölgeyi başka bir fotoğraf (çoğunlukla öndeki)
doldurur. Aynı çekimde izler kayboldu (`out/eyes/phone_before_after.jpg`); dokunun %2,7'si 10/255'ten
fazla değişti, yüzün geri kalanında bozulma görülmedi. C++ ile Python farkı 0,006/255. iPhone 13'te
doku pişirme 2,0–2,2 sn'den 2,3 sn'ye çıktı. Eski avatarlar yeniden üretilmedikçe eski dokularıyla
kalır. Bu kusuru yakalayacak otomatik bir sınama yok (o çekim depoda değil); C++ ile Python'un aynı
sonucu verdiği sınanıyor. İrisin alt kenarındaki tırtıklı görüntü ayrı bir kusurdur ("Göz bantları
sabit") ve duruyor.

```bash
.venv/bin/python tools/export_core.py texture <çekim> out/core_fixture/ad   # girdi + Python'un dokusu
.venv/bin/python tools/compare_texture.py out/core_fixture/ad
```

Göz açıklıklarını boyama adımı bu taşıma için değiştirildi: OpenCV'nin `inpaint` işlevi
yerine, iki tarafta birebir aynı çalışan basit bir doldurma (`fill_from_surroundings`:
içe doğru halka halka, sonra yumuşatma). Görsel olarak eşdeğer
(`out/fsmview_check/eye_fill.png`); `without_eyeballs(view, "telea")` eskisini verir.

**Telefon ile Mac aynı sonucu veriyor mu** (aynı çekim dosyaları, `tools/compare_device.py`):

- Görüntü boyutu, kamera parametreleri ve derinlik haritası birebir aynı.
- Yüz noktaları ortalama 0,7–0,8 px (en çok 3 px) ayrılıyor; yüz 560 px yüksekliğinde.
- Normaller yüz cildinde ortalama 1,1–1,5° (%95'i 3–4° içinde) ayrılıyor; cilt maskesi iki
  tarafta aynı alanı kaplıyor.
- Aynı C++ çekirdeği Mac'te telefonun girdileriyle: 0,0002 mm'den küçük fark.
- Telefon ile ham dosyalardan çalışan Python referansı: yüzde ortalama 0,10 mm (derinlikle
  en çok 0,28 mm, yalnızca fotoğrafla en çok 0,43 mm).
- Doku (her biri kendi oturtmasından): fotoğraftan gelen bölgede ortalama 2,2/255 fark,
  renk kayması yok; kapsama iki tarafta %36.

**Renk profili.** iPhone fotoğrafları Display P3'tür. Mac hattı piksel değerlerini profili
yok sayarak okur; telefon da karşılaştırılabilir kalsın diye aynı şeyi yapar (görüntüyü
kendi renk uzayında çizer). İlk denemede telefon sRGB'ye çeviriyordu ve doku ortalama
8/255 kaymıştı. Doğrusu iki tarafta da sRGB'ye çevirmektir; yapılmadı.

### Telefonda çizim (Filament, 3 Aralık 2026)

Mac'teki çizici paylaşılan bir sınıfa ayrıldı (`filament_renderer/avatar_renderer.{h,cpp}`;
`main.cpp` artık yalnızca Mac test programı, görüntüleri eskisiyle birebir aynı). iOS
uygulaması aynı sınıfı Filament'in iOS kütüphaneleriyle (v1.81.0, `assets/filament-ios/`)
bağlar; `Sources/FilamentBridge.{h,mm}` Swift'e açar.

```bash
# Bir kez: Filament'in iOS paketi (32 MB) assets/filament-ios/ altına açılır:
#   https://github.com/google/filament/releases/download/v1.81.0/filament-v1.81.0-ios.tgz
.venv/bin/python tools/export_core.py template     # şablon paketi + assets/core/render_ict/ (kişiden bağımsız çizim verisi; kirpikler dahil)
.venv/bin/python tools/export_core.py scenes       # assets/core/scenes/ (üç sahne: ayar metni + ışık + 512 px arka plan)
for m in skin eye mouth lash lidshade tear lidback hair hairscan mesh body ground place placeleaf; do assets/filament/filament/bin/matc -p mobile -a metal -o ios-capture/Resources/$m.filamat filament_renderer/materials/$m.mat; done
cp assets/core/template_ict.pack assets/core/render_ict/* assets/core/scenes/* ios-capture/Resources/

./core/build.sh && ./core/build/avatar_cli assets/core/template_ict.pack out/core_fixture/ad/texture_input.pack "$PWD/assets/core/render_ict" "$PWD/out/core_fixture/ad/avatar"
.venv/bin/python tools/render_device_avatar.py out/core_fixture/ad/avatar --scene ev     # telefonun yazdığı biçimdeki avatarı Mac'te çizer
```

Telefonda akışın sonuna iki adım eklendi: **avatarı yazma** (`core/src/avatar.cpp`:
konumlar, normaller, doku, göz rengi ve avatarın çizim satırları; kişiden bağımsız veriler
uygulama paketinden okunur) ve **çizim**. Uygulamada "Avatarı oturt" ekranından
"Avatarı göster" ile canlı görünüme geçilir (kamera salınır, ağız açılır, göz kırpar;
üç sahne arasında geçiş).

- **Mac ile aynı görüntü.** Telefonun ekran dışı çizdiği üç kare, aynı avatar dosyalarını
  Mac'in çizdiğiyle ortalama 0,57/255 fark veriyor (`out/device/render_phone_vs_mac.jpg`).
- **C++ ile yazılan avatar, Python'un dışa aktardığıyla** aynı sahnede ortalama 1,3/255
  farklı. Farkın kaynakları aşağıdaki üç yaklaşıklık.
- **Hız (iPhone 13, ekran dışı, her kare beklenerek, 300 kare):** 1170×1560'ta 70–76 fps,
  tam ekran 1170×2532'de 58–59 fps. Kareler tek tek beklendiği için gerçek hız en az bu
  kadar. Yalnızca ~5 saniyelik ölçüm; iş planındaki "3 dakika boyunca ≥ 30 fps" ve ısı
  ölçülmedi.
- Avatar dosyalarını yazma 0,01 sn; ilk üç karenin çizimi (yükleme dahil) 0,08 sn.
  Çekimden çizilmiş avatara toplam yaklaşık 4,8 sn. Uygulama paketi 374 MB. (4 Aralık'ta normal
  modeli iPhone uygulamasından çıkarıldı: 4,1 sn ve 196 MB; "Derinlik varken DAViD gerekli mi?".)

Telefondaki avatarın Mac'tekinden bilinen farkları:

- **Ortam kapanması (AO) kişiye özel değil.** Mac her avatar için 128 yönden pişirir;
  telefon ortalama şablonun AO'sunu kullanır.
- **Göz kürelerinin yatay dönmesi kaldırılıyor (4 Aralık).** Şablonda iki gözün ekseni paraleldir.
  iPhone 13 ile çekilmiş 15 çekimin avatarlarında eksenler arasında yatayda ortalama 4,1° (en çok
  6,4°) vardı; 14'ünde gözler içe, birinde dışa dönüktü ve avatar şaşı görünüyordu. Neden: kimlik
  katsayıları yüzle birlikte göz kürelerinin köşelerini de taşıyor ve küreye yaptığı şey tam olarak bir
  dönme (2–8,7°) ile neredeyse eşit oranlı bir ölçek (0,97–1,02); fotoğraflar bu dönmeyi istemiyor,
  oturtma göz kürelerine hiç bakmıyor. Düzeltme (`straighten_eyes`, Python ve C++, kimlik oturtmasının
  sonunda): her kürenin değişimi dönme ve esnemeye ayrılır; yer ve esneme korunur, dönmenin yalnızca
  yukarı-aşağı bölümü bırakılır. 15 çekimde yatay açı 0°'ye indi; göz kapağı noktalarının küre
  yüzeyine uzaklığı ortalama 0,14 mm (en çok 0,5 mm) değişti, boşluk açılmadı. C++ ile Python'un
  göz küreleri 0,006 mm içinde aynı; `tests/run.py` her örnekte kürenin yatay dönmesini 0,05° ile
  sınırlıyor. **Yukarı-aşağı dönme bilerek bırakıldı** (ortalama 5° aşağı): iki gözde aynıdır ve
  oturtulan kapakların açıklığıyla uyumludur; tamamı kaldırılınca iris yukarı kayıp alt kapakla
  arasında boşluk açılıyor (denendi). Göz kürelerinin yeri hâlâ fotoğraftaki iristen ölçülmüyor.
  Eski avatarlar yeniden üretilmedikçe eski gözleriyle kalır.
- **Göz bantları sabit.** Gözbebeği / iris / göz akı üçgenleri şablonda bir kez belirlenir
  (Mac her avatarda açıya göre yeniden ayırıyordu). 5 Aralık'tan beri iris bu üçgenlerle değil,
  aşağıdaki resimle çizilir; bantlar yalnızca eski avatarların iris rengini taşır.
- **Göz, kişinin kendi fotoğrafından (5 Aralık).** Göz küresi yüz dokusunun parçası olamaz: kapaklar
  üzerinden kayar ve bakış döner, bu yüzden ayrı bir nesnedir. Ama eskiden üzerine sabit renkler
  boyanıyordu: göz akı 237/255 (kâğıt beyazı), iris tek renk, hepsi ıslak cam gibi parlak. Yüz ise
  fotoğrafın kendi ışığını taşıyor; göz bu yüzden yüze göre parlıyor, iris de üçgen kenarları
  boyunca tırtıklı görünüyordu. Ölçüm (iPhone 13, 15 çekim): fotoğrafta göz akı, çevresindeki cildin
  0,6–1,8 katı parlaklıkta (çoğunda 1,0–1,45); bizim çizimde yaklaşık 2 katıydı. Şimdi:
  - **Okuma** (`eye_picture`, Python `avatarproto/texture.py` ve C++ `avc_add_eyes`): en önden çekilmiş
    fotoğrafta iki iris, merkezlerinden (MediaPipe iris noktaları) dışarı 26 halka hâlinde okunur.
    Yalnızca gözün ortasından geçen yatay bir şerit kullanılır (iris yarıçapının 0,4'ü; gerisini
    kapaklar örter ve kapak noktaları bunu ayırt edecek kadar sıkı değildir), ekran ve oda yansımaları
    (irisin ortancasının 1,8 katından parlak pikseller) atılır. Her halkanın ortanca rengiyle yuvarlak
    bir resim boyanır (128 px): hafif lifler, her zaman koyu bir gözbebeği, kenarın ötesinde göz akı.
  - **Göz akının rengi:** irisin yanındaki piksellerin parlak yüzde 40'ının en az renkli olanları
    (kirpik ve kapak gölgesi değil, cilt değil). Renginin yarısı alınır (bu boyutta pikseller kapakla
    karışır ve ışığın rengini taşır) ve parlaklığı çevredeki cildin 1,2–1,6 katı arasında tutulur.
  - **İrisin boyu:** fotoğraftaki iris yarıçapının iki iris merkezi arasındaki uzaklığa oranı,
    oturtulan kafadaki göz aralığıyla çarpılır (bu kişide 5,9 mm; eskiden küre üzerinde sabit 27,5°,
    yani 7,1 mm idi).
  - **Çizim** (`eye.mat`, `eyeCoordinates`): çizici her göz küresinin köşelerine, korneanın tepesini
    merkez alan düz bir daire üzerindeki yerini yazar (küre arkadaki köşelerden, kornea tepesi küreden
    en çok taşan köşelerden bulunur); malzeme irisi oradan okur, yani iris hangi üçgenlerin üzerinde
    olursa olsun yuvarlaktır. Parlaklık kornea üzerinde azaltıldı (clear coat 1,0 → 0,75), göz akında
    çok daha az (0,22, pürüzlülük 0,42).
  - Avatar klasörüne `iris.rgba` ile `avatar.job` sonuna `iris iris.rgba 128 <yarıçap, m>` ve
    `sclera r g b` satırları yazılır. Bu satırlar yoksa (eski avatarlar) çizici, iris bandının
    renginden bir iris boyar ve göz akını 0,80 / 0,78 / 0,76 alır.
  - **Sınırı:** telefonun ön kamerası irisin liflerini çözmüyor (iris 12 MP fotoğrafta yaklaşık 140
    piksel, kamera tarafından yumuşatılmış). Fotoğraftan gelen, irisin rengi, koyuluğunun merkezden
    kenara değişimi, boyu ve göz akının o ışıktaki rengidir; lifler boyanır. (Kirpikler ve üst
    kapağın göze düşürdüğü gölge 7 Aralık'ta eklendi; aşağıda "Kirpikler ve kapak gölgesi".)
  - C++ ile Python aynı resmi veriyor (fark 0/255, üç örnekte); telefonda okuma milisaniyeler sürüyor
    (avatar üretimi 4,1–4,2 sn olarak kaldı).
- **Nötr dudak kapatma** telefonda avatar yazılırken yapılmıyor (`close_neutral_lips` yalnızca Mac'te);
  4 Aralık'tan beri çizici aynı düzeltmeyi çizerken uyguluyor (aşağıda "Dinlenirken dudaklar").
- Arka plan 1024 yerine 512 px.

### Kirpikler ve kapak gölgesi (7 Aralık 2026)

> **15 Aralık 2026:** Kirpik kartlarının yerini tek tek teller aldı, göz kapağı artık gözün üstünden kayıyor
> ("Kirpik telleri ve gözün üstünden kayan kapak"). Aşağıda kartlar için yazılanlar eski hali anlatıyor; kapak gölgesi aynı.

Avatarın gözleri çıplaktı: kapak kenarı keskin bir çizgiyle bitiyor, göz akı kapağın altına kadar aynı
parlaklıkta kalıyordu. İkisi de şablonun (ICT-FaceKit, MIT) içinde hazır duruyordu ve o güne dek
gizliydi; yeni bir model, indirme ya da dış hizmet yok.

- **Kirpikler** (`M_EyeLashes`): göz başına altı kart (üst kapak boyunca üç kat, alt kapak boyunca üç
  kat; her biri 19 × 6 nokta, üsttekiler 8–10 mm, alttakiler 5–7 mm). Kartların kök sırası şablonda
  kapak kenarındaki cilt noktalarıyla tam çakışıyor (0,00 mm). Kartlara, kökten uca incelen, hafifçe
  eğilen, bir kısmı uçta birleşen kırkar kıl çizilmiş bir örtü dokusu (1024 × 256, tek kanal) konur;
  göz köşelerine doğru kıllar kısalır, kökte yumuşak koyu bir çizgi kalır. Alt kirpikler %55 güçte.
- **Kapak gölgesi** (`M_EyeOcclusion`): göz açıklığına gerilmiş, göz küresinin hemen önünde duran bir
  kabuk; kenarı iki kapağın kenar noktalarıyla çakışıyor (0,06 mm). Resim taşımaz: her noktasına üst
  ve alt kapak kenarına uzaklığı (şablonda, mm) yazılır, malzeme bundan bir kararma hesaplar. Üst
  kapağın hemen altında %42, 1,5 mm'de bunun üçte biri; alt kapak boyunca %10; göz köşelerine 4 mm
  kala söner (ilk denemede göz pınarında koyu bir leke çıkıyordu).
- **Kişiye nasıl oturuyor.** Avatar dosyaları yalnızca çizilen eski noktaları tutar ve bu değişmedi.
  Yeni her nokta, avatarın zaten sahip olduğu noktalara bağlanır:
  `yer = Σ ağırlık × (avatarın noktası) + ölçek × fark`. Bir kirpik noktası, kökünün durduğu kapak
  noktasına (ağırlık 1) bağlıdır, fark kirpiğin kendisidir ve o gözün genişliğinin şablondakine
  (27,3 mm) oranıyla ölçeklenir. Kabuğun noktaları en yakın dört kapak ve göz küresi noktasına,
  yakın olan daha ağır olacak biçimde bağlıdır. Toplamı çizici avatarı yüklerken yapar
  (`avatar_renderer.cpp`, `Impl::lashes`); **daha önce üretilmiş avatarlar da, yeniden üretilmeden,
  kirpiklerini alır** (telefondaki 17 avatarın küçük resimleri yeniden çizildi).
- **Hareket.** Blendshape farkları şablonun kendisinindir (bir göz kırpma üst kirpikleri 17 mm
  indirir); kökler kapakla aynı farkı taşıdığı için kirpik kapaktan ayrılmaz, gölge de göz
  kapanırken kapağın altında kalır.
- **Çizim.** İkinci bir ağ (1672 nokta, 2672 üçgen, iki malzeme: `lash.mat`, `lidshade.mat`), ikisi
  de saydam ve ışıksız: kirpik her ışıkta neredeyse siyahtır ve bir kartın, kılı doğru aydınlatacak
  bir yüzey yönü yoktur. Kabuk şablonda yer yer göz küresine değiyor (en az 0,0 mm, ortanca 0,7 mm);
  içi, bakış doğrusu boyunca kameraya 1,5 mm yaklaştırılarak çizilir. Bu, noktanın ekranda nerede
  göründüğünü değil yalnızca neyin önünde olduğunu değiştirir.
- **Dosyalar:** `tools/export_lashes.py` → `assets/core/render_ict/lashes.txt` + `lashes.u8`
  (1,5 MB; `export_core.py template` de çağırır). Dosyalar ya da iki malzeme yoksa avatar eskisi gibi
  çizilir; iş dosyasında `lashes 0` satırı da onları kapatır (karşılaştırma için).

**Bakılanlar.** Mac'te beş avatar (iPhone'da, A56'da ve Mac'te üretilmiş olanlar), üç sahne,
altı poz (dinlenme, 25° dönük, yarım ve tam kapalı göz, aşağı bakış,
açık göz): kirpikler her birinde kapak kenarında, kapalı gözde kapakla birlikte iniyor
(`out/lashes/*_eyes.jpg`, `*_face.jpg`). iPhone 13'te kamerasız çizim (`-thumbs <oturum>`,
`tmp/draw_check.png`) Mac'tekiyle aynı görünüyor; çizim hızı `-fps` ile 63–69 kare/sn (önce 63–75).
Sınama (`[files] lashes`): bağlar şablonun kendisine uygulanınca noktalar şablondaki yerlerine
0,0000005 mm içinde düşüyor; bir avatarda kirpikli ve kirpiksiz çizim arasındaki fark resmin
%0,3'ü ve yalnızca göz şeridinde.

**Sınırlar.** Kirpiklerin rengi sabit koyu kahve, boyu ve sıklığı şablonun; kişinin fotoğrafından
okunmuyor. Dar açılmış gözde gölge göz akının büyük bölümünü kaplıyor (ilk ayar %62 idi ve gözü
fazla kararttığı için %42'ye indirildi). Yarı kapalı gözde üst kirpikler göz açıklığının alt
kısmının önüne düşüyor (kartların eğriliği şablonun). **Kullanıcı 7 Aralık'ta iPhone 13'te
baktı: "iyi görünüyor".** Android'de derleniyor, telefonda denenmedi.

### Telefonda sesle sürüş (3 Aralık 2026)

> **4 Aralık 2026:** iPhone uygulaması sesi artık Android ve Mac ile **aynı ortak C++ koduyla**
> işliyor (aşağıda "Blendshape kontrol API'si"). Bu bölümde anlatılan Swift + Core ML yolu
> uygulamada karşılaştırma için duruyor (`-speech <klip> -coreml`); ekranda kullanılmıyor.

Asıl uygulamanın ses kodu ve modeli bu uygulamaya **kopyalandı**; asıl uygulamaya
dokunulmadı (kural: tüm geliştirme burada yapılır).

| Kopyalanan | Yeri | Değişiklik |
|---|---|---|
| `MelSpectromConverter.swift` | `ios-capture/Sources/Audio/` | yok |
| `AudioProcessor.swift` (mel, parçalama, `ModelRunner`) | `ios-capture/Sources/Audio/` | `ModelRunner` modeli adıyla arıyor (bu uygulamada iki Core ML modeli var) |
| `mel2blendshape.mlpackage`, `blendshape_names.json` | `ios-capture/Resources/` | yok |
| `QALogger` | `Sources/Audio/QALogger.swift` | asıl uygulamadakinin yerine sistem günlüğüne yazan küçük bir karşılık |

Mel kodunun kullandığı FFT paketi (PlainPocketFFT 0.0.9, PocketFFT 0.0.1) `project.yml`
içinde Swift paketi olarak tanımlı.

Model çıktısının avatara uygulanması `Sources/SpeechDriver.swift` içinde, Mac'teki
`speak.py` + `avatarproto/lips.py` ile aynı sırada:

1. **Çene kazancı rig'den** (asıl uygulamadaki sabit ×10 yerine): 0,1'lik model çıktısı
   dudakları 10 mm açsın diye ×3,05. Blendshape deltaları şablondan geldiği için rig
   değerleri her avatarda aynı (`rig.txt`: 32,758 mm/birim, kapanma oranı 0,841).
2. Ağırlıklar 0–1'e sınırlanır, 36 ms zaman sabitiyle yumuşatılır.
3. **M/B/P kapanması:** ses dosyasının yanında `<ad>.closures.json` varsa uygulanır
   (önceden üretilmiş TTS ile birlikte gelir; Mac'te `tools/align_bilabials.py` üretir).
4. Ada göre avatarın 55 şekline eşlenir; modelin vermediği dört ayrık şekil
   (`browInnerUpLeft/Right`, `cheekPuffLeft/Right`) sıfır kalır, birleşik hâlleri sürülür.

Çalma sırasında kare, sesin o anki zamanına göre seçilir (`kare = ⌊t · 30⌋`, asıl
uygulamadaki gibi); göz kırpma üstüne eklenir. Uygulamada: "Avatarı oturt" → "Avatarı
göster" ya da ana ekrandaki "Son avatar" → ses seç → "Konuştur" ("Dosyadan…" ile başka
bir WAV; onda M/B/P verisi olmaz). Pakette iki örnek ses var.

```bash
xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -speech 01_Chirp3-HD-Leda
```

- **Telefon ile Mac aynı ağırlıkları üretiyor** (aynı klip, Mac'te `tools/wav2blend`):
  model çıktısında ortalama 0,00006, en çok 0,003 fark; kazanç, sınır, yumuşatma ve M/B/P
  sonrasında ortalama 0,00004, en çok 0,002.
- **Süre (iPhone 13, 8 saniyelik klip, 242 kare):** mel 8 ms, model 337 ms (ilk
  çalıştırmada 37 ms + 527 ms).
- Görüntünün sesle eşzamanlılığı ve dudak kapanmaları telefonda ölçülmedi; iPhone 13'te
  gözle kontrol edildi (düzgün görünüyor).

### Telefonda 3 dakikalık performans (iPhone 13, 3 Aralık 2026)

İş planının eşiği: referans cihazda 3 dakika boyunca ≥ 30 fps. Konuşan avatar ekranda,
tam ekran (1170×2532), "ev" sahnesi, ses döngüde (sessiz); her saniye gerçekten çizilen
kare sayılır (`Sources/PerformanceTest.swift`):

```bash
xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -perf capture_YYYYMMDD_HHMMSS 180
```

| Ölçü | Sonuç |
|---|---|
| Ortalama | 59,6 fps (ekran 60 Hz) |
| En düşük saniye | 52 fps |
| 30 fps'in altındaki saniye | 0 / 180 |
| Dakika dakika ortalama | 59,6 / 59,7 / 59,6 |
| Kare çizilmeyen ekran yenilemesi | 16 / ~10.800 |
| İki kare arasındaki en uzun süre | 117 ms (bir kez) |
| Isı durumu | baştan sona "fair" (değişmedi) |
| Bellek | 268–293 MB |

- 180 saniyenin 155'i tam 60 fps, 17'si 59, 8'i 52–58.
- Telefon ölçüm başlarken zaten "fair" ısı durumundaydı (kabloya bağlı ve önceki
  denemelerden ısınmış); 3 dakikada daha kötüye gitmedi. Soğuk telefonla ya da daha uzun
  süreyle ölçülmedi.
- Tek cihaz. Orta sınıf Android ölçümü yok.

**Telefonda henüz olmayanlar:** video dışa aktarma, nötr dudak kapatma, canlı (akış hâlinde)
ses, etiketsiz (EXIF yönü 1) dosyalarda yön bulma. Canlı görünüm ekranı iPhone 13'te
gözle kontrol edildi (düzgün görünüyor); ölçümle doğrulanan kısım ekran dışı çizim. Tek bir
iPhone 13'te, tek bir çekimde sınandı.

### Filament'e karşı Unity, hedef telefonda (`unity-compare/`, 8 Aralık 2026)

Araştırma raporu, çizim motoru seçilmeden önce Filament ile Unity'nin hedef telefonda yan
yana denenmesini önermişti; o gün yapılmamıştı. Burada yapıldı: aynı avatar (telefonda
üretilmiş, 24.947 köşe, 55 şekil, 2048² doku) iki motorda da aynı sahnede, aynı
hareketle çizildi ve süre ölçüldü.

`unity-compare/` küçük bir Unity 6 (6000.0.66f2, URP 17) projesidir. Avatarı telefonun
yazdığı dosyalardan çalışma anında kurar (`Assets/Scripts/Bench.cs`), sahneyi ve bütün
ayarları koddan üretir (`Assets/Editor/CompareBuild.cs`), editör penceresi açılmadan
derlenir:

```bash
cd unity-compare
sh prepare.sh ../out/unity_compare/avatar 0.0493     # telefondan alınan avatar klasörü, dudak dozu
U=/Applications/Unity/Hub/Editor/6000.0.66f2/Unity.app/Contents/MacOS/Unity
COMPARE_TEAM=<ekip> $U -batchmode -quit -projectPath "$PWD" -executeMethod CompareBuild.IOS      # Builds/ios (Xcode projesi)
$U -batchmode -quit -projectPath "$PWD" -executeMethod CompareBuild.Android                      # Builds/android/UnityCompare.apk
```

Uygulama açılınca üç kareyi çizer (`unity_sheet.png`), ekran dışında üç boyutta 300'er kare
ölçer, sonra 60 saniye ekranda çizer; sonuç `Documents/unity_result.json`. Filament tarafı
aynı gün aynı telefonda `-fps <oturum>` ve `-perf <oturum> 60` ile ölçüldü.

**Eşit tutulanlar:** avatar, kamera (85 mm, aynı uzaklık ve açı), 4x MSAA, HDR + nötr ton
eşleme, gölgeli tek yön ışığı + aynı HDRI'dan ortam ışığı, 300 karelik aynı hareket (çene,
göz kırpma, baş dönüşü), her karenin ekran kartında bitmesinin beklenmesi.

**Eşit olmayanlar:** Unity'de URP'nin hazır "Lit" malzemesi var. Bizim Filament'te
yazdığımız ten, göz, ağız içi malzemeleri, kirpikler, kapak gölgesi, kıvrımlardaki
ortam gölgesi (AO) ve yumuşak (PCSS) gölge Unity tarafında yok; yani Unity piksel başına daha az iş yapıyor.
Şekiller iki motorda da işlemcide toplanıyor (Unity'de bu projenin varsayılanı).

**iPhone 13:**

| Ölçü | Filament | Unity |
|---|---|---|
| Ekran dışı, 1170×1560 | 71 fps (14,1 ms) | 107 fps (9,4 ms) |
| Ekran dışı, 1170×2532 | 64 fps (15,7 ms) | 79 fps (12,7 ms) |
| Ekranda 60 sn, tam ekran, ortalama | 59,5 fps | 59,9 fps |
| Ekranda en düşük saniye | 53 fps | 59 fps |
| Bellek | 252 MB (tepe 277) | 470 MB |
| Isı durumu | baştan sona "nominal" | ölçülmedi |

- İkisi de eşiğin (≥ 30 fps) iki katından hızlı; ekranda ikisi de 60 Hz sınırında.
- Ekran dışında Unity 1,5 kat (3:4) ve 1,2 kat (tam ekran) hızlı. İki boyuttan çıkan
  hesap: Filament'te kare başına sabit iş ~11 ms, piksel başına ~1,5 ms/MP; Unity'de sabit
  iş ~4 ms, piksel başına ~3 ms/MP. Yani fark sabit işten geliyor, piksel başına Filament
  daha ucuz. Filament'teki sabit işin neye gittiği ayrılmadı.
- Unity'nin belleği 1,9 kat. Sınama uygulaması bellek için ayarlanmadı (avatar dosyaları
  bellekte kalıyor); bir kısmı bundan.
- Unity uygulaması 112 MB: 65 MB motor, 47 MB veri (çoğu avatar ve HDRI). Filament'in
  bizim uygulamadaki payı ayrıca ölçülmedi.
- **Görüntü:** Filament'teki çizim belirgin biçimde daha iyi: gözler canlı, kirpik var,
  çene altı gölgesi yumuşak. Unity'de gözler mat, kirpik yok, boyunda sert bir gölge
  çizgisi var. Bu Unity'nin sınırı değil; aynı görüntü için bizim malzemelerin Unity'de
  yeniden yazılması gerekir. Görüntüler kullanıcının yüzü olduğu için depoda değil
  (`out/unity_compare/`).

**Galaxy A56** (ekran 1080×2340, 120 Hz; Unity Vulkan ile çalıştı):

| Ölçü | Filament | Unity |
|---|---|---|
| Ekran dışı, 1080×2340 | 55 fps (18,2 ms) | 42 fps (23,6 ms) |
| Ekranda 60 sn, tam ekran, ortalama | 80,8 fps | 117,4 fps |
| Aynısı, Filament'te düz (PCF) gölgeyle | 104,3 fps | (Unity'nin gölgesi zaten düz) |
| Ekranda en düşük saniye | 45 fps (ilk saniye; sonra ≥ 80) | 113 fps |
| Bellek | 537 MB (tepe 566) | 582 MB |

- Ekranda Unity 1,45 kat hızlı ve 120 Hz sınırına yakın. Farkın çoğu Filament'in yumuşak
  gölgesinden: gölge Unity'deki gibi düz yapılınca (`--es quality 'shadowtype pcf'`) Filament
  104 fps, fark 1,13 kat.
- Ekran dışında sıra tersine dönüyor (Filament 1,3 kat hızlı). Bu telefonda ekran dışı ölçüm
  iki motorda da ekrandakinden yavaş, çünkü her karenin bitmesi bekleniyor; Unity'de süre
  boyuttan neredeyse bağımsız (22–25 ms), yani ölçülen çoğunlukla bekleme. Bu telefon için
  ekrandaki sayı daha anlamlı.
- **Unity'nin kare ayarlayıcısı kapatıldı.** İlk çalıştırmada (Unity'nin varsayılanı,
  "optimized frame pacing") uygulama ekranda tam 30,0 fps'e kilitlendi; kare maliyeti buna
  yol açacak kadar değildi (ekran kartı 11,8 ms). `CompareBuild.Android` bunu kapatıyor;
  tablodaki sayılar kapalıyken.
- Eşit olmayan iki şey daha: Filament'in ekran dışı ölçümü A56'daki sınama avatarıyla
  (aynı ağ, aynı doku boyutu, başka yüz), ekrandaki ölçümü uygulamada seçili avatarla ve
  kayıtlı konuşma hareketiyle yapıldı; Unity ikisinde de iPhone'da üretilen avatarı ve 300
  karelik hareketi çizdi.
- Unity'nin A56'daki görüntüsü iPhone'dakiyle aynı.

**Sonuç:** Karar değişmiyor. Unity hız açısından geride değil; hazır malzemesiyle iPhone'da
ekran dışında, A56'da ekranda önde. Ama iki motor da iki telefonda eşiğin üstünde,
Unity'yi seçmemenin nedenleri hız değildi (yerel uygulamaya gömme, hazır ten/göz malzemesi
olmaması, uygulamanın yeniden yazılması) ve bunlar duruyor. Ölçülmeyen: Unity'de bizim
malzemelerin eşdeğeri yazılsaydı hızın ne olacağı.

### Telefonun kaynak kullanımı: işlemci, bellek, ısı (`tools/phone_trace.py`, 8 Aralık 2026)

Uygulamanın telefona maliyeti uygulamanın dışından, platformun kendi araçlarıyla ölçülür;
bunun için uygulamalara kod eklenmedi. iPhone'da Xcode'un Instruments aracı komut satırından
(`xctrace`) kullanılır: uygulama kendi modlarından biriyle başlatılır, Activity Monitor şablonu
(işlemin işlemci süresi ve belleği, saniyede bir) ve Thermal State aracıyla kaydedilir; pil
sıcaklığı o sırada Mac'ten `idevicediagnostics` ile okunur. Kayıt `out/health/<ad>.trace`
olarak kalır (Instruments'ta açılabilir), özeti `out/health/<ad>.json`. Android'de aynı araç
`adb` ile sistemin kendisine sorar (`/proc`, `dumpsys meminfo`, `dumpsys thermalservice`,
`dumpsys battery`, SurfaceFlinger'ın kare sayacı).

```bash
.venv/bin/python tools/phone_trace.py iphone <UDID> konusma15 --seconds 930 -- -perf capture_YYYYMMDD_HHMMSS 900
.venv/bin/python tools/phone_trace.py iphone <UDID> uretim --seconds 90 -- -process capture_YYYYMMDD_HHMMSS -once
.venv/bin/python tools/phone_trace.py iphone <UDID> video --seconds 90 -- -export latest
.venv/bin/python tools/phone_trace.py iphone <UDID> gpu30 --seconds 45 --gpu -- -perf capture_YYYYMMDD_HHMMSS 30     # ekran kartı
.venv/bin/python tools/phone_trace.py iphone <UDID> sizinti --seconds 100 --template Leaks -- -perf capture_YYYYMMDD_HHMMSS 60
.venv/bin/python tools/phone_trace.py android <seri> konusma15 --until "PERF done" -- --ei perf 900
```

**iPhone 13 (iOS 26.2.1, hata ayıklama derlemesi, kabloya bağlı, beş fotoğraflı oturum):**

| Adım | Süre | İşlemci (bir çekirdeğin %'si; telefonda 6 çekirdek) | Bellek |
|---|---|---|---|
| Ana ekran, boşta (avatar canlı) | 45 sn | ortalama 31 | 204 MB |
| Konuşan avatar, tam ekran | 15 dk | ortalama 41, %95'i 42'nin altında | 252 MB, baştan sona aynı |
| Avatar üretimi (`-process`, beş fotoğraf) | 12 sn | ortalama 168, en çok 425 | **tepe 1.054 MB** |
| Video yazma (`-export`, 8,3 sn'lik klip) | 5 sn | ortalama 39 | 251 MB |

- **15 dakikada bellek büyümüyor.** Dakika dakika 252 MB; ikinci yarıdaki eğim dakikada 0,00 MB.
  İşlemci yükü de dakika dakika %41.
- **Kare hızı 15 dakika boyunca aynı:** ortalama 59,65 kare/sn (uygulamanın kendi sayacı,
  `perf_<oturum>.json`), dakika ortalamaları 59,5–59,7, en düşük saniye 51, 30'un altında saniye
  yok. 900 saniyenin 28'i 55'in altında; her dakikada bir saniye 51–53'e iniyor.
- **Isı:** telefon bu kayda soğuk başlamadı. Önceki kayıtlardan ve o sırada telefonda açık olan
  başka şeylerden ötürü ısı durumu "serious", pil 38,4 °C idi. 15 dakika boyunca konuşan avatar
  çizilirken telefon **soğudu**: pil 36,1 °C'ye indi, ısı durumu 716. saniyede "fair"e döndü.
  Kare hızı "serious" durumda da düşmedi. Yani bu iş telefonu o sıcaklıkta tutacak kadar
  ısıtmıyor; dengenin nerede olduğu (dinlenmiş telefonla 32 °C'den başlayıp nereye çıktığı)
  ölçülmedi. iOS uygulamaya ve Instruments'a derece vermez, yalnızca dört basamaklı ısı durumunu;
  derece olarak okunabilen tek değer pilin sıcaklığıdır.
- **Ekran kartı** (GPU aracı, 30 sn, telefon serinken): zamanın %78'inde meşgul. Ekrana çıkan
  1.699 karenin 7'si iki ekran yenilemesi ya da daha uzun kaldı, biri üç ya da daha uzun (en uzun
  117 ms); Instruments'ın saydığı 59,5 kare/sn, uygulamanın saydığıyla aynı. Yüzde, ekran
  kartının bütün işini sayar (sistemin ekranı birleştirmesi dahil) ve kayıt açıkken ölçüldü.
- **Sızıntı yok** (Leaks şablonu, 60 sn konuşan avatar): Instruments sızan blok bulmadı; sonda
  144 MB tutuluyor. Aynı kayıt 60 saniyede 1.850 MB'ın 1,81 milyon parça hâlinde ayrılıp geri
  verildiğini gösteriyor (kare başına yaklaşık 500 ayırma): sızıntı değil, ama azaltılabilecek
  bir yük.
- **Avatar üretiminin tepe belleği yaklaşık 1 GB** (iki kayıtta da 1.054 MB; saniyede bir
  örnekle, yani gerçek tepe biraz daha yüksek olabilir). Konuşmanın dört katı. iPhone 13'te
  (4 GB) sorun çıkarmadı; daha az bellekli telefonlarda sistemin uygulamayı kapatma sınırına
  yaklaşabilir. Nereden geldiği (beş fotoğrafın açılmış hâlleri, doku pişirmenin ara
  görüntüleri) incelenmedi.
- **Ölçülmeyenler:** canlı ayna (kamerayı açar), akışlı ses, enerji tüketimi (telefon kabloda,
  pil akımı anlamsız), yayın derlemesi, başka bir iPhone.

**Galaxy A56 (Android 16, hata ayıklama derlemesi, kabloya bağlı ve şarj olurken, üç fotoğraflı
oturum; 8 çekirdek, 8 GB):**

| Adım | Süre | İşlemci (bir çekirdeğin %'si) | Bellek (PSS) |
|---|---|---|---|
| Ana ekran, boşta (avatar canlı) | 43 sn | ortalama 75 | 388 MB |
| Konuşan avatar, tam ekran | 15 dk | ortalama 91, dakika dakika 89–92 | 540 MB (grafik 332, yerel 187) |
| Avatar üretimi (`--es process`, normal modeliyle) | 20,6 sn | ortalama 297, en çok 441 | **tepe 1.554 MB** (yerel 1.310) |
| Video yazma (8,4 sn'lik klip) | 16,0 sn | ortalama 96 | 571 MB |

- **Telefon ısınıyor.** Serin başladı (pil 30,2 °C, kasa 34,1 °C, ısı durumu "none"). 15 dakikada:

  | | Başta | 4. dk | 8. dk | 12. dk | Sonda |
  |---|---|---|---|---|---|
  | Kasa (SKIN) | 34,1 °C | 40,5 | 42,9 | 44,5 | 44,7 |
  | İşlemci (AP) | 36,4 °C | 48,9 | 52,1 | 53,5 | 53,9 (en çok) |
  | Pil | 30,2 °C | 32,1 | 34,4 | 36,0 | 36,8 |
  | Isı durumu | none | light (212. sn) | moderate (374. sn) | moderate | moderate |

  Telefonun kendi eşikleri kasa sıcaklığına göre: 40 °C "light", 42 °C "moderate", 45 °C
  "severe". Kayıt 44,7 °C'de bitti ve sıcaklık hâlâ yavaşça yükseliyordu (son 2 dakikada
  0,2 °C); daha uzun bir oturumda "severe"e ulaşıp ulaşmadığı ölçülmedi. Telefon bu sırada şarj
  oluyordu; ısının bir kısmı ondan.
- **Kare hızı ısındıkça biraz düşüyor ama eşiğin çok üstünde.** Ortalama 80,7 kare/sn, 30'un
  altında saniye yok, yüzde 1'lik dilim 78. İlk 11 dakikada 30 saniyelik ortalamalar 81,0–81,3;
  sonra 80,7 → 78,5'e iniyor. SurfaceFlinger aynı sürede ekrana 72.649 kare saydı (saniyede
  80,9), hiçbiri düşürülmedi.
- **Bellek büyümüyor:** 540 MB, ikinci yarıdaki eğim dakikada +0,07 MB.
- **Avatar üretiminin tepe belleği 1,55 GB.** Tepe, yüzey normali modeli çalışırken (yerel
  bellek 1.310 MB; model dosyası 449 MB); model bitince 499 MB'a iniyor, doku pişirmede 877 MB'a
  çıkıyor. 8 GB'lık bu telefonda sorun çıkarmadı; 4 GB'lık bir Android'de risk. Süre bu kayıtta
  20,6 sn (telefon "moderate" ısı durumundaydı; serinken 17,4–18,5 sn ölçülmüştü).
- **Video yazma 16,0 sn** (çizim 10,8 sn, kodlama 5,3 sn); blendshape'ler işlemciye alınmadan
  önce 24,6 sn ölçülmüştü.
- **Boşta ana ekran bile bir çekirdeğin %75'ini kullanıyor** (iPhone'da %31): ana ekrandaki canlı
  avatar tam hızda çiziliyor.
- **60 kare/sn'ye sınırlamak ısınmayı azaltıyor ama gidermiyor** (`--ei perf 900 --ef rate 60`,
  tam görünüm, aynı gün; telefon kasa 34,4 °C'ye soğuduktan sonra, pil 33,2 °C ile ilk ölçümden
  3 °C sıcak başladı):

  | 15 dakikada | Sınırsız (ortalama 80,7 kare/sn) | 60'a sınırlı (ortalama 59,3) |
  |---|---|---|
  | Kasa (SKIN) | 34,1 → 44,7 °C (+10,6) | 34,4 → 42,1 °C (+7,7) |
  | İşlemci (AP), en çok | 53,9 °C | 49,1 °C |
  | Pil | 30,2 → 36,8 °C | 33,2 → 35,1 °C |
  | "light" / "moderate" | 212. sn / 374. sn | 298. sn / 763. sn |
  | İşlemci (bir çekirdeğin %'si) | 91 | 84 |
  | Bellek | 540 MB | 540 MB |

  Kare sayısı dörtte bir azaldı, kasadaki ısınma da yaklaşık dörtte bir azaldı. Telefon yine
  "moderate"e ulaştı, 6,5 dakika geç. Sınırlı ölçümde 30 saniyelik ortalamalar 57,3–60,0, en
  düşük saniye 52, 30'un altında saniye yok. Tablodaki işlemci yüzdesi yanıltıcı: %91'den %84'e
  inmesi yükün kare sayısına bağlı olmadığını göstermiyor. Yük hafifleyince telefon
  çekirdekleri daha düşük hızda çalıştırıyor; aynı yüzde daha az iş demek. Yapılan işi işlemci
  döngüsü sayısı gösteriyor (sonraki madde).
- **İşlemci yükü çizilen kare sayısıyla orantılı** (`simpleperf stat`, 20'şer saniye, tam
  görünüm, telefon serin, ısı durumu "none"):

  | Kare hızı | İşlemci döngüsü (20 sn) | Kare başına | Bir çekirdeğin %'si |
  |---|---|---|---|
  | Sınırsız, 82,1 kare/sn | 15,6 milyar | 9,5 milyon | 88 |
  | 60'a sınırlı (`--ef rate 60`), 59,6 | 9,9 milyar (−%36) | 8,3 milyon | 85 |
  | 30'a sınırlı (`--ef rate 30`), 29,6 | 5,9 milyar (−%62) | 10,0 milyon | 50 |

  Kare başına iş üç hızda da 8–10 milyon döngü; üç noktadan geçen doğruya göre kare sayısından
  bağımsız kalan pay %3 dolayında. Yani A56'daki işlemci yükünün neredeyse tamamı kare çizmekten
  geliyor ve gerekenin (30) üstünde çizilen kareler bu işin yaklaşık %60'ı. Telefon ısınmışken
  ("moderate") yapılan ilk sayım aynı sonucu verdi: 15,7 → 10,1 milyar. 30'a sınırlı hızda
  ısınma ölçülmedi; o hızda en düşük saniye 19 kare (60'ta 48, sınırsızda 49).
- **Yükün dağılımı** (sınırsız hız; `simpleperf record -g`, 10 sn, 9.830 örnek):
  - Filament'in sürücü iş parçacığı (`FEngine::loop`): %57. Kendi içinde çizim çağrıları %30,
    kareyi ekrana verme (`eglSwapBuffers`) %25, çizim geçişini başlatma %8, her karede
    oluşturulan eşzamanlama nesnesi (`eglCreateSyncKHR`) %7,5.
  - Bizim çizim iş parçacığımız (`avatar-render`): %34. Yarıya yakını (tümün %15'i)
    blendshape'leri işlemcide toplayan `Renderer::Impl::move`. %3,4'lük bir `read` payı büyük
    olasılıkla ölçüm modunun saniyede bir yaptığı bellek okuması; normal kullanımda yok.
  - Geri kalan %9: sistemin kare zamanlama ve ileti iş parçacıkları.
  - Kitaplığa göre: %38 libc (çoğu `ioctl` ve `syscall`, yani çekirdeğe ve grafik sürücüsüne
    giden çağrılar), %29 Samsung'un iki grafik kitaplığı (bu telefonda OpenGL ES, Vulkan
    üzerinde çalışıyor), %21 uygulamanın kendi kitaplığı (Filament dahil).
- **Uygulama artık ekrandan 60 kare/sn istiyor** (`AvatarView.DEFAULT_FRAME_RATE`; ana ekran,
  konuşma ekranı, ayna ve ölçüm modu aynı görünümü kullanıyor). Ölçüm modunda `--ef rate 0`
  sınırı kaldırır, `--ef rate 30` 30 ister. Sınırdan sonra ölçülen (telefon serin):

  | Ekran | Kare hızı | İşlemci döngüsü (20 sn) |
  |---|---|---|
  | Tam görünüm (`--ei perf`), yeni varsayılan | 59,5 kare/sn | 9,7 milyar |
  | Aynısı, sınırsız (`--ef rate 0`) | 82,2 | 15,5 milyar |
  | Ana ekran | 60 (ekran 60 Hz kipine geçiyor) | 7,7 milyar |
  | Konuşma ekranı (`--es speech`, sessiz) | 60 (15 sn'de 903 kare, düşen yok) | sayılmadı |

  Uygulama kapanınca ekran 120 Hz'e dönüyor. Yukarıdaki 15 dakikalık ölçümler sınırsız hızla
  yapıldı; yeni varsayılanın karşılığı "60'a sınırlı" sütunu. Sayılmayanlar: ana ekranın
  sınırdan önceki döngü sayısı, ayna modu (kamerayı açar), sesle dudak arasındaki gecikme
  (81 karede 29 ms ölçülmüştü; 60 karede ölçülmedi).
- **Ölçülmeyenler:** ekran kartının meşguliyeti (adb vermiyor), hafif kademedeki (MSAA'sız, düz
  gölge) ısınma, 30 kare/sn'ye sınırlı hızda ısınma, şarjsız ısınma,
  canlı ayna (kamerayı açar), akışlı ses.

**iPhone ile yan yana:** iPhone 13 aynı işi bir çekirdeğin %41'i ve 252 MB ile yapıyor ve
ısınmıyor; A56 %91 ve 540 MB ile yapıyor ve 15 dakikada kasası 10 °C ısınıyor. A56 ekranı
120 Hz olduğu için saniyede 81 kare çiziyor (iPhone 60); gereken 30.
İki yüzde doğrudan karşılaştırılamaz: yüzde, çekirdeğin o andaki hızına göre ölçülüyor.
iPhone'da döngü sayısı ölçülmedi.
Bu ölçümlerden sonra A56 uygulaması 60 kare/sn'ye sınırlandı (yukarıda).

Instruments'ın Display ve GPU araçları kayıt sırasında Mac'in geçici klasörüne çok yazar
(ölçülen: saniyede yaklaşık 12 ve 30 MB). 15 dakikalık ilk denemede Display aracı açıktı,
8,8 GB yazdı ve Mac'in diskini doldurdu; kayıt yarıda kaldı ve telefonu da ısıttı. Araç artık
uzun kayıtlarda bu iki aracı açmıyor, diske sığmayacak kaydı başlatmıyor, disk azalırsa
kaydı durduruyor ve `xctrace`'in geride bıraktığı çalışma dosyasını siliyor.

## Çekimde kalite ölçüsü: her duruşta birkaç fotoğraf, en iyisi kalır (9 Aralık 2026)

Çekim her duruşta tek fotoğraf çekiyordu; o tek kare bulanıksa (el ya da baş oynadıysa, netleme
kaçtıysa) ya da kişi tam o anda göz kırptıysa avatar o kareden yapılıyordu. Artık her duruşta art
arda **üç** fotoğraf çekiliyor, her biri ölçülüyor ve oturuma yalnızca en yüksek puanlısı
yazılıyor. Oturumun biçimi değişmedi (`NN_etiket.jpg/.json/.depth`): boru hattı, Mac araçları ve
eski oturumlar olduğu gibi çalışıyor.

**Ölçü** ortak C++ kodunda (`core/src/quality.cpp`, `core/include/avatar_core_quality.h`), iki
telefonda aynı; fotoğraf, boru hattının çalıştığı hâliyle (dik, uzun kenarı en çok 1600 px) ve
içinde bulunan 478 yüz noktasıyla ölçülür:

| Ölçü | Nasıl | Ne yakalar |
|---|---|---|
| `sharpness` | Yüz noktalarının dış çizgisi içinde, gri görüntünün 4 komşulu Laplace'ının karekök ortalaması, ortalama parlaklığa bölünür (×100). Yüz kutusu en çok 512 hücre genişliğe indirilir, böylece yüzün karedeki boyu sonucu değiştirmez | Netleme kaçması, hareket bulanıklığı |
| `eyes_open` | İki gözde kapak aralığının (noktalar 159–145, 386–374) göz genişliğine oranı, iki gözün ortalaması | Göz kırpma |
| `mouth_open` | Dudak aralığının (13–14) ağız genişliğine oranı | Konuşurken ya da gülerken çekilmiş kare |

Göz ve ağız genişliği fotoğrafta görüldüğü gibi değil, yüzün orta hattının (alın tepesi–çene,
noktalar 10–152) sabit bir payı olarak alınır: göz için 0,162, ağız için 0,294 (25 kayıtlı ön
fotoğrafın ortancaları; 0,155–0,172 ve 0,26–0,36). İlk yazımda genişlikler fotoğraftan ölçülüyordu;
baş döndükçe genişlik kısaldığı için aynı dinlenen yüz uzak yan görünümde göz 0,53, ağız 0,03–0,05
okunuyor, A56'da uzak yan karenin puanı yalnızca bu yüzden %9 düşüyordu. Orta hat ve açıklıklar
dönüşle kısalmaz: beş görünümlü çekimde göz artık 0,28–0,33, ağız 0,002–0,021 (iki telefonda).

Puan: `sharpness × (0,2 + 0,8·G) × (0,5 + 0,5·A)`; G gözler 0,10'da 0, 0,20'de 1; A ağız 0,03'te
1, 0,12'de 0. Yani gözü kapalı bir kare puanının beşte birine, ağzı açık bir kare yarısına iner;
gözler açık ve ağız kapalıyken sıralamayı keskinlik belirler. Eşiklerin dayanağı kayıtlı
çekimlerdir: dinlenen yüzlerde göz oranı 0,20–0,37, ağız oranı en çok 0,03; kayıtlı 648 canlı
görüntüde MediaPipe'ın "iki göz de kapalı" dediği 31 karede göz oranı 0,02–0,13, gözleri açık
365 karede %95'i 0,20'nin üstünde; ağzı açık karelerde ağız oranının ortancası 0,63, kapalı
karelerin %95'inde 0,04'ün altında.

**Ölçü işe yarıyor mu?** `tools/eval_quality.py` gerçek çekimlerin her fotoğrafını bilinen
biçimlerde bozar (bozma, kaydedilmiş fotoğrafın pikselleriyle; sonra ölçüm boyutuna indirilir) ve
keskinliğin ne kadarının kaldığını yazar. Kayıtlı iPhone çekimleri (44 fotoğraf, 14 oturum) ve sekiz
kişinin çekimleri (24 fotoğraf):

| Bozma | Kalan keskinlik, 44 fotoğraf (en az – ortanca – en çok) | 24 fotoğraf | Bozulmamış kare daha yüksek puan alıyor |
|---|---|---|---|
| Netleme kaçmış, 1 px | 0,60 – 0,66 – 0,73 | 0,62 – 0,67 – 0,75 | 44 / 44 ve 24 / 24 |
| Netleme kaçmış, 2 px | 0,29 – 0,34 – 0,46 | 0,30 – 0,36 – 0,47 | hepsi |
| Netleme kaçmış, 4 px | 0,09 – 0,14 – 0,27 | 0,09 – 0,16 – 0,21 | hepsi |
| Yana kaymış, 4 px | 0,71 – 0,75 – 0,80 | 0,72 – 0,77 – 0,82 | hepsi |
| Yana kaymış, 8 px | 0,44 – 0,52 – 0,60 | 0,48 – 0,54 – 0,62 | hepsi |
| Yana kaymış, 16 px | 0,30 – 0,36 – 0,44 | 0,32 – 0,37 – 0,48 | hepsi |
| Aşağı kaymış, 8 px | 0,47 – 0,57 – 0,63 | 0,46 – 0,55 – 0,68 | hepsi |
| Yeniden kaydedilmiş, JPEG 85 | 1,01 – 1,02 – 1,07 | 1,01 – 1,02 – 1,05 | — (bozulma sayılmıyor) |
| Yeniden kaydedilmiş, JPEG 50 | 0,96 – 1,00 – 1,01 | 0,98 – 1,00 – 1,01 | — |

12 megapiksellik fotoğrafta 1 piksellik bir bulanıklık bile keskinliği üçte bir düşürüyor ve 68
fotoğrafın 68'inde bozulmamış kare seçiliyor; JPEG sıkıştırması ölçüyü oynatmıyor (%±7 içinde).
Dinlenen yüzlerde keskinlik 4,1–17,3 (ortanca 9,5; sekiz kişide 6,1–15,6): mutlak değer kişiye,
ışığa ve sakala göre değişir, bu yüzden ölçü bir eşik olarak değil **aynı duruşun kareleri
arasında sıralama** olarak kullanılır.

**Çekimde.** iPhone'da `CameraModel.capture(label:)` üç pozlamayı art arda ister (derinlikleriyle),
kareleri bellekte tutar; `PhotoMeter` (`PhotoQuality.swift`) her birini ölçer, en iyisi oturumun
sıradaki çekimi olarak yazılır. Android'de `FrontCamera.captureBurst` üç kareyi oturumun `adaylar`
klasörüne yazar, `PhotoMeter.kt` ölçer (JNI: `Native.measurePhoto`), en iyisi yerine taşınır,
ötekiler silinir. İkisi de her duruşun bütün adaylarının ölçülerini ve hangisinin kaldığını
oturumun `quality.json` dosyasına yazar (boru hatları bu dosyayı çekim saymaz). Hiçbir karede yüz
bulunamazsa ilk kare kalır. Ekranda çekim sırasında "Kıpırdamayın · 2 / 3", ardından "En iyi kare
seçiliyor" yazar. Seçilmeyen kareler `-keepburst` (iPhone) ya da `--ez keepburst true` (Android)
ile `adaylar` klasöründe bırakılır.

**Telefonda, kamera açılmadan.** `-quality <oturum>` (iPhone) ve `--es photoquality <klasör>`
(Android) kayıtlı fotoğrafları çekimin kullandığı kodla ölçer. Aynı beş fotoğraf (12 megapiksel)
üç yerde:

| | Mac | iPhone 13 | Galaxy A56 |
|---|---|---|---|
| Keskinlik (beş fotoğraf) | 8,5 – 13,6 | 8,6 – 14,1 (Mac'in %1–4 üstü) | 7,7 – 12,4 (Mac'in %7–9 altı) |
| Göz oranı, Mac'ten en çok | — | 0,011 | 0,009 |
| Ağız oranı, Mac'ten en çok | — | 0,003 | 0,005 |
| Fotoğraf başına süre | — | 101–147 ms | 206–256 ms |

Keskinlikteki fark küçültme yönteminden geliyor ve her telefonda bütün karelerde aynı yönde;
sıralama üç yerde de aynı. Üç adayın seçimi iPhone'da yaklaşık 0,35 sn, A56'da 0,7 sn sürer.
Boru hattındaki dik çizim ortak bir işleve alındı; aynı oturumun oturtma sonucu öncekiyle bayt
bayt aynı.

**Denetim.** `tests/run.py` içinde yeni `[repo]` denetimi: C++ ölçüsü NumPy ikiziyle
(`tests/reference.py`, `photo_quality`) uydurma yedi fotoğrafta karşılaştırılır (gri, RGB ve
dört kanallı; fark en çok 5·10⁻⁸), bulanıklığın, kapalı gözün ve açık ağzın puanı düşürdüğü ve
programın seçtiği karenin beklenen kare olduğu denetlenir. `core/build/quality_cli` aynı ölçüyü
Mac'te bir paket dosyasındaki fotoğraflar için yazar.

**Gerçek çekimde (9 Aralık, iki telefonda birer çekim, aynı kişi).** Her duruşun üç adayının
ölçüleri oturumun `quality.json` dosyasından okundu (A56'da yarıda bırakılan bir çekimin ön karesi
dahil 6 duruş, iPhone'da 5):

| | iPhone 13 | Galaxy A56 |
|---|---|---|
| Üç pozlama | 2,28 – 2,44 sn | 1,17 – 1,21 sn |
| En iyinin seçimi | ölçülmedi (kayıtlı fotoğrafla ~0,35 sn) | 0,45 – 0,57 sn |
| Kalan kare (0, 1, 2) | 2, 0, 1, 2, 2 | 0, 0, 1, 1, 0, 1 |
| Aynı duruşta en iyi ile en kötü puan arası | %9 – %22 | %5 – %24, bir duruşta %61 |
| Kalan karenin ilk kareye üstünlüğü | %28, 0, %7, %10, %12 | 0, 0, %3, %31, 0, %6 |

11 duruşun 7'sinde ilk kare (tek çekimde alınacak olan) en iyisi değildi. A56'da bir duruşun
üçüncü karesinde ağız aralanmış (oran 0,13) ve kare puanının yarısını yitirmiş; iki telefonda da
hiçbir karede göz kapalı değil. iPhone'da kalan kare çoğunlukla sonuncusu: poz tutulduktan sonra
baş biraz daha duruluyor olabilir (incelenmedi). %5'in altındaki farkların ölçünün kendi
oynaklığından ayrılıp ayrılmadığı bilinmiyor: aynı sahnenin art arda kareleriyle bir yinelenebilirlik
ölçümü yapılmadı. iPhone'da üç pozlama 2,3 sn sürüyor (kişi her duruşta o kadar daha sabit
kalıyor); A56'da 1,2 sn. Puanda derinlik haritasının doluluğu yok.

## Deneme: ortak kod yerine her platformda ayrı yazım (dal `platform-native`, 8–9 Aralık 2026)

Telefonda çalışan çekirdek (`core/`: oturtma, doku, avatar dosyaları, çekimden avatara, ses,
katmanlı yüz kontrolü) `platform-native` dalında ikinci kez yazıldı: iPhone için Swift
(`ios-capture/NativeCore/`), Android için Kotlin
(`android-app/app/src/main/java/com/emrehan/avatarproto/core/`). Amaç iki yolu ölçerek
karşılaştırmak. Çizim (Filament) iki yazımda da ortak C++; denemenin dışında. **Karar
(9 Aralık 2026): ortak C++ ile devam.** İki yazımın kodu ve aşağıdaki komutlar yalnızca
`platform-native` dalında duruyor; bu dalda sonuçları kayıtlı.

O dalda iki uygulama iki yazımı birlikte taşıyor ve açılışta seçiyor: varsayılan platformun kendi
yazımı, iPhone'da `-shared`, Android'de `--ez shared true` ortak C++. Uygulama hangisini
kullandığını yazıyor (`CORE Swift`, `CORE Kotlin`, `CORE C++`).

```bash
ios-capture/NativeCore/build_tools.sh                         # out/native/swift/*_cli (Mac)
AVC_CLI_DIR=out/native/swift  .venv/bin/python tests/run.py   # denetimler Swift yazımına karşı
AVC_CLI_DIR=out/native/kotlin .venv/bin/python tests/run.py   # denetimler Kotlin yazımına karşı
xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -process <çekim> -once [-shared]
adb shell am start -n com.emrehan.avatarproto/.MainActivity --es process <çekim> [--ez shared true]
```

Kotlin sınama programları Mac'te `android-app/portcli/kotlinc.sh` ve `kotlin.sh` ile derlenip
çalışır (Gradle'ın indirdiği derleyiciyle; ayrıca kurulum gerekmez).

**Kod miktarı** (satır):

| | Ortak C++ | Swift | Kotlin |
|---|---|---|---|
| Çekirdek | 4.142 (bir kez) | 5.209 | 5.552 |
| Mac sınama programları | 644 | 734 | 873 |
| Dile bağlama | 639 (JNI) + C başlıkları 517 | yok | yok |

Ayrı yazımda çekirdek toplam 10.761 satır ve iki dilde; her düzeltme iki yerde yapılır.

**Mac'te doğruluk.** İki yazım da deponun 17 denetiminin 17'sinden geçiyor (18.'si C++'ın
derlenmesi, atlanır). Ortak C++ ile fark yuvarlama düzeyinde:

| | Swift | Kotlin |
|---|---|---|
| Oturtma: köşeler | en çok 0,000015 mm | en çok 0,000015 mm |
| Oturtma: katsayılar | en çok 1,2e-7 | en çok 1,2e-7 |
| Doku (12,6 milyon bayt) | 28–140 bayt 1 farklı | en çok ~140 bayt 1 farklı |
| Avatar dosyaları (doku dışında) | bayt bayt aynı | bayt bayt aynı |
| Ses: yüz ağırlıkları | en çok 2,1e-7 | en çok 1,8e-7 |

Sonuçlar bit bit aynı değil: clang arm64'te çarpma ve toplamayı tek işlemde birleştiriyor,
Swift ve JVM birleştirmiyor.

**Mac'te hız** (Mac ölçüm sırasında başka işlerle yüklüydü; yalnızca fikir verir):

| | Swift / C++ | Kotlin / C++ (ısınmış) | Kotlin / C++ (ilk çalıştırma) |
|---|---|---|---|
| Oturtma | 1,1–1,2 | 1,3–1,5 | ~3 |
| Doku | 0,9–1,0 | 1,1–1,7 | 1,6–2,3 |
| Ses: ağ | 0,8–1,0 | 2,0–2,6 | 3,5–7 |

Kotlin'in geride kaldığı yerlerde neden derleyici: JVM bu döngüleri vektör işlemlerine
çevirmiyor (makine kodundan doğrulandı). Kotlin'de doku pişirme dizileri Java belleğinde
tutuyor: Mac'te 3 çekimde en az 512 MB, 5 çekimde 1 GB Java belleği gerekti. Android bir
uygulamanın Java belleğini sınırlar; ortak C++ bu belleği sınırın dışından alıyor.

**iPhone 13'te ölçüm** (aynı çekim: 5 fotoğraf, derinlikli; kamerasız kipler; Swift çekirdek
`-O`, C++ `-O2`):

| | Swift | Ortak C++ |
|---|---|---|
| Hız testi: oturtma (fotoğraf / derinlikle) | 159 / 206 ms | 153 / 192 ms |
| Avatar üretimi, toplam (3 ve 2 çalıştırma) | 11,9 – 12,3 sn | 12,0 – 12,5 sn |
| – oturtma + yüzey düzeltmesi | 138 – 154 ms | 124 – 129 ms |
| – doku pişirme | 8,5 – 8,9 sn | 8,6 – 9,0 sn |
| Üretimde işlemci (ortalama) / bellek tepesi | %172 / 976 MB | %175 / 1.054 MB |
| Ses, 8,2 sn'lik klip (243 kare) | 98 – 118 ms | 110 – 125 ms |
| Akış: 100 ms'lik parça başına | 2,5 ms | 2,7 ms |
| Konuşan avatar, 60 sn: işlemci / bellek | %39 / 257 MB | %41 / 252 MB |
| Konuşan avatar: kare hızı (60 Hz ekran) | 59,2 fps, en az 47 | 59,2 fps, en az 49 |
| Makine kodu (nesne dosyaları) | 328 KB | 268 KB |

Aynı çekimden iki yazımın telefonda ürettiği avatar: oturtma sonucu bayt bayt aynı, dokuda
12.582.912 bayttan 52'si 1 farklı, öteki dosyalar aynı. iPhone'da iki yazım arasında
ölçülebilir bir fark yok. Bellek saniyede bir okunduğu için tepe değerleri kabadır.

**Galaxy A56'da ölçüm** (9 Aralık 2026; release sürümü, aynı çekim: 3 fotoğraf, derinlik yok,
normaller var; kamerasız kipler). Kotlin iki durumda ölçüldü: kurulduğu gibi (kod çalışırken
derlenir) ve telefonda önceden derlenmiş (`adb shell cmd package compile -m speed -f
com.emrehan.avatarproto`; Kotlin'in en iyi durumu).

| | Kotlin, kurulduğu gibi | Kotlin, önceden derlenmiş | Ortak C++ |
|---|---|---|---|
| Avatar üretimi, Android'in olağan Java belleğiyle (256 MB) | **bellek yetmiyor, üretim duruyor** | aynı | çalışıyor |
| Avatar üretimi, `largeHeap` ile (512 MB): oturtma | 678 – 813 ms | 512 – 641 ms | 220 – 256 ms |
| – doku pişirme | 8,9 – 9,0 sn | 6,1 sn | 4,3 – 4,7 sn |
| – avatar dosyalarını yazma | 104 – 114 ms | 77 – 79 ms | 40 – 47 ms |
| – toplam (modeller dahil) | 22,3 – 22,5 sn | 19,1 – 19,4 sn | 17,3 – 18,4 sn |
| Hız testi, 5 denemenin en iyisi: oturtma (fotoğraf / derinlikle) | 513 / 626 ms | 515 / 622 ms | 224 / 280 ms |
| Ses, 8,2 sn'lik klip (243 kare) | ölçülmedi | 367 – 514 ms | 211 – 226 ms |
| Üretimde Java belleği, en çok (2 sn'de bir okuma) | ölçülmedi | 327 MB | 80 MB |
| Konuşan avatar, 20 sn: işlemci çevrimi | ölçülmedi | 9,51 – 9,53 milyar | 9,58 – 9,64 milyar |
| Konuşan avatar: kare hızı (60 fps'e sınırlı) | ölçülmedi | 60,0 / 59,9 fps | 60,0 / 59,9 fps |

- Kotlin yazımı Android'in bir uygulamaya verdiği olağan Java belleğine sığmıyor
  (`OutOfMemoryError`, sınır 256 MB). O dalda manifeste `android:largeHeap="true"` eklendi;
  bu telefonda sınır 512 MB'a çıkıyor ve üretim tamamlanıyor. Mac'te 5 çekim 1 GB istemişti;
  5 çekimle bu telefonda denenmedi.
- Aynı çekimden iki yazımın telefonda ürettiği avatar: oturtma sonucu bayt bayt aynı, dokuda
  12.582.912 bayttan 31'i 1 farklı; küçük resim (`thumb.png`) 6 bayt farklı boyda, öteki
  dosyalar aynı.
- Konuşan avatarda fark yok: yükün neredeyse tamamı çizimde, o da iki yazımda ortak.
- Üretimde bütün sürecin bellek tepesi iki yazımda aynı (1.509 ve 1.508 MB); tepe çekirdekten
  değil normal modelinden geliyor.
- Release sürümünün dışarıdan ölçülebilmesi için manifeste `<profileable android:shell="true"/>`
  eklendi (`simpleperf` onsuz bağlanamıyor).

**Sonuç.** Ayrı yazım doğruluğu koruyor ama bir kazanç getirmiyor:

- iPhone'da Swift ile ortak C++ arasında ölçülebilir fark yok (süre, bellek, kare hızı, çıktı).
- Android'de Kotlin oturtmada 2–3,7 kat, dokuda 1,3–2,1 kat, seste 1,6–2,4 kat yavaş ve
  olağan Java belleğine sığmıyor.
- Çekirdek 4.142 satır yerine iki dilde 10.761 satır; her düzeltme iki yerde yapılır ve
  iki yazımın aynı kaldığı ayrıca denetlenir.
- Ayrı yazımın getirdiği: dile bağlama katmanı (639 satır JNI ve C başlıkları) gerekmez,
  hata ayıklama platformun kendi dilinde kalır.

Ortak C++ ile (`prototype` dalı) devam ediliyor. Denemeden bu dala iki şey taşındı:
denetimler başka bir yazıma karşı da çalışabiliyor (`AVC_CLI_DIR=<sınama programlarının
klasörü>`; verilmezse `core/build`) ve yazım sırasında `core/tools/speech_cli.cpp`'de bulunan
iki kusur düzeltildi: satır sonu CR LF olan ad dosyasında dizinin dışını okuyordu, paket
yazılamadığında yakalanmayan hatayla çıkıyordu.

## Blendshape kontrol API'si (ortak C++, 4 Aralık 2026)

İş planının 5.0 hedefinin ilk adımı: avatarın yüzünü süren kod iki telefonda ve Mac'te **tek
yerde**. Önceden iPhone'da Swift + Core ML, Android'de C++ çalışıyordu; göz kırpma her
uygulamanın kendi ekran kodundaydı, modelin çıktı adları kodun içinde avatara eşleniyordu.

| Parça | Dosya | Ne yapar |
|---|---|---|
| Ses → ağırlıklar | `core/src/speech.cpp`, `avatar_core_speech.h` | WAV → mel → ses modeli → avatarın şekilleri (aşağıda "Android'de sesle sürüş") |
| Modelin ayar dosyası | `config/speech_model.txt` | Kare hızı, çene açıklığı, sınır, yumuşatma ve **hangi çıktı hangi avatar şeklini sürer** |
| Katmanlı kontrol | `core/src/control.cpp`, `avatar_core_control.h` | Katmanları sırayla harmanlayıp o an için tek bir ağırlık satırı verir |
| iOS köprüsü | `ios-capture/Sources/FaceController.swift`, `SpeechDriver.swift` | Aynı C arayüzünü çağırır |
| Android köprüsü | `native.cpp` (`createFace`, `setFaceSpeech`, `faceWeights`), `AvatarView.kt` | Aynı C arayüzünü çağırır |

**Katmanlar.** Bir kontrolcü, eklenme sırasıyla uygulanan katmanlardan oluşur; her katmanın
bir harmanlama biçimi (yerine geç / topla / büyük olanı al) ve 0–1 arası bir gücü vardır:

- **klip:** zaman içinde ağırlık tablosu (ör. bir konuşma); uygulama her karede "sesin
  neresindeyiz" bilgisini verir, katman o ana ait kareyi seçer (`kare = ⌊t · fps⌋`). Ses
  çalmıyorken katkı vermez.
- **göz kırpma:** kontrolcünün kendi saatine göre belli aralıkla iki gözü kapatıp açar.
- **elle değerler:** uygulamanın adıyla verdiği şekiller (bir ifade, bir sınama pozu).

İki uygulamanın kullandığı yığın tek işlevde tanımlı (`avc_controller_create_face`): konuşma
klibi + üstünde 3,2 saniyede bir 0,16 saniyelik göz kırpma.

**Ayar dosyasıyla eşleme.** Modele özgü olan her şey `speech_model.pack` (ağ ve çıktı adları)
ile `config/speech_model.txt` içinde; kodda yok. Listelenmeyen çıktılar aynı adlı avatar
şeklini sürer; `map <çıktı> <şekil> [kazanç]` satırı bir çıktıyı başka bir şekle (ya da
birkaçına) bağlar, `-` çıktıyı düşürür. Avatarda ya da modelde olmayan bir ad yazılırsa işlem
açık bir hata ile durur. Kazanç, sınır, yumuşatma ve M/B/P kapanması eşlemeden **sonra**,
avatarın şekil adları üzerinde uygulanır; yani başka adlar kullanan bir model için yalnızca
yeni bir paket ve ayar dosyası gerekir.

**Doğrulama:**

| Karşılaştırma | Sonuç |
|---|---|
| Ortak kod, ayar dosyasıyla ↔ ayar dosyası eklenmeden önce (Mac, klip 01) | fark yok (0) |
| iPhone 13'te ortak kod ↔ Mac'te ortak kod (klip 01 ve 05, model çıktısı ve avatar ağırlıkları) | fark yok (0) |
| iPhone 13'te ortak kod ↔ aynı telefonda eski Core ML yolu (klip 01, ilk 234 kare) | model çıktısı ortalama 0,00006, en çok 0,0026; avatar ağırlıkları 0,00004 / 0,0022 |
| Android emülatöründe ortak kod ↔ Mac | en çok 0,0000001 |
| Kontrolcü (klip + göz kırpma, 576 an) ↔ aynı hesabın Python'da yapılmışı (`tools/compare_speech.py`) | en çok 0,000004 |
| Deneme ayar dosyaları: yanlış şekil adı; bir çıktının iki şekle yarımşar bağlanması | hata veriyor; beklenen değerler çıkıyor |

**Süre (iPhone 13, 8,2 sn'lik klip, model yüklemesi dahil):** ortak kod 0,10–0,13 sn; aynı
telefonda aynı gün eski Core ML yolu 0,8–1,0 sn (3 Aralık'ta 0,35 sn ölçülmüştü).

**Ekranda (iPhone 13):** konuşan avatar yeni kontrolcüyle 15–20 saniyelik iki denemede
ortalama 59 fps, 30 fps'in altına düşen saniye yok. Görüntüye kullanıcı henüz bakmadı.

```bash
R=ios-capture/Resources
./core/build/speech_cli assets/core/speech_model.pack $R/01_Chirp3-HD-Leda.wav $R/blendshapes.txt out/speech/01_cpp.pack \
      $R/01_Chirp3-HD-Leda.closures.json $R/rig.txt config/speech_model.txt
.venv/bin/python tools/compare_speech.py out/speech/01_cpp.pack out/device/ortak_ses/speech_01_Chirp3-HD-Leda_coreml.json
# iPhone'da: ortak kod, sonra eski yol; sonuçlar Documents/speech_<klip>.json ve speech_<klip>_coreml.json
xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -speech 01_Chirp3-HD-Leda
xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -speech 01_Chirp3-HD-Leda -coreml
```

Uygulamalara kopyalananlar: `assets/core/speech_model.pack` ve `config/speech_model.txt`
(`ios-capture/Resources/` ve Android `assets/` altına).

### Canlı ayna: avatarı kameradaki yüzle sürmek (4 Aralık 2026)

Avatar ekranında "Ses" ile "Canlı" arasında bir seçim var. "Canlı"da ön kamera kişinin yüzünü
izler ve avatar aynadaki yansıma gibi aynı ifadeyi yapar, başını aynı yana çevirir. İkisi
birlikte çalışmaz: "Canlı"ya geçince ses durur.

| Parça | iPhone | Android |
|---|---|---|
| Yüzü ölçen | ARKit yüz takibi (TrueDepth), 52 değer, saniyede 60 (`LiveFace.swift`) | MediaPipe yüz noktaları + 52 blendshape değeri, kameranın 640×480 ham resimlerinden, saniyede 30 (`LiveFace.kt`; 7 Aralık'a kadar önizlemenin kopyasından, saniyede 12) |
| Baş dönüşü | yüzün baktığı yön ile yüz–telefon doğrultusu arasındaki açı (düşey eksen çevresinde) | göz dış köşelerinin derinlik farkından (çekim yönlendirmesindeki hesap) |
| Küçük kamera görüntüsü | `LivePreview` (geri düğmesinin altında, yüz izlenirken yeşil çerçeve) | aynı yerde, aynı çerçeve |
| Avatara aktarım | `AvatarMetalView.live` → `FaceController.setLive` | `AvatarView.live` → `Native.setFaceLive` |

Ortak kısım `core/src/control.cpp` içinde yeni bir katman türü ("canlı"): izleyicinin verdiği
değerleri adlarıyla alır (`eyeBlinkLeft` ya da ARKit'in yazımıyla `eyeBlink_L`), avatarda
karşılığı olmayanları yok sayar, istenirse sağ–solu değiştirir, değerleri 50 ms'lik bir
gecikmeyle izler (titremesin diye) ve 0,4 sn beslenmezse 0,2 sn içinde devreden çıkar. İki
uygulamanın yüz yığını artık üç katman: konuşma klibi, canlı yüz, zamanlı göz kırpma; canlı
yüz devredeyken zamanlı göz kırpma susar (kişi kırpınca avatar kırpar).

- **Ayna yönü.** iPhone'da ARKit değerleri kişinin kendi sağ–soluna göre adlandırır; avatar
  kişiye baktığı için sağ–sol değiştirilerek aktarılır. Android'de değerler ekranda görünen
  resme göre adlandırılır ve değiştirilmeden aktarılır. İkisinde de amaç aynı: küçük kamera
  görüntüsünün bir yanında olan, avatarın ekrandaki aynı yanında olur.
- **Çizicinin sınırı:** baş yalnızca sağa–sola döner (en çok 40°); öne–arkaya eğilme ve yana
  yatma aktarılmaz. Şablonda dil şekli (`tongueOut`) yok.

**Denetlenenler:**

| Ne | Sonuç |
|---|---|
| Canlı katman, Mac'te yazılmış bir "izleyici" ile (`speech_cli` → `tools/compare_speech.py`) | beslenmeden önce 0, beslenirken 1, sonra 0; çene 0,15 içinde izleniyor; kişinin sol göz kırpması avatarın sağ gözünde; bilinmeyen ad yok sayılıyor |
| iPhone 13, Mac'ten konsol (`-open speak -live`) | yüz yokken `LIVE no face`; yüz varken değerler hareketle değişiyor (ör. çene 0,64, gülümseme 0,75, baş dönüşü 35°) |
| iPhone ekran düzeni (simülatör; yüz izleme desteklenmiyor) | seçim, uyarı satırı ve düğme yerinde |
| Android, kayıtlı A56 fotoğraflarında (`--es livetest`) | fotoğraf başına 52 değer; baş dönüşü 2° / 28° / −25°; çene 0,00 |
| Android ayna kipi, emülatör (`--ei mirror 1`) | seçim, küçük kamera görüntüsü ve durum satırı yerinde; sanal sahnede yüz olmadığı için `LIVE no face` |

```bash
xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -open speak -live
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --ei mirror 1"      # LIVE satırları: adb logcat -s AvatarProto
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --es livetest <fotoğraf klasörü>"
```

**Görülmeyenler:**

- **iPhone'da avatarın kendisi:** değerlerin izleyiciden geldiği konsoldan görüldü; ekrandaki
  avatarı kullanıcı 4 Aralık'ta iPhone 13'te denedi ve düzgün çalıştığını söyledi (hangi
  yanda kırptığı ve hangi yöne döndüğü ayrıca sorulmuştu). Ayrı bir ölçüm yapılmadı.
- **Android'de gerçek yüz:** 7 Aralık'ta Galaxy A56'da denendi ("Android'de kamerayla denemeler"):
  saniyede 30 ölçüm, 38,5 kare/sn çizim, yön doğru; MediaPipe yanak şişirmeyi hiç, dudak büzmeyi
  zayıf veriyor (9 Aralık'ta ayrıntısıyla ölçüldü ve dudak yuvarlama kısmen düzeltildi: "Android
  aynasında dudak yuvarlama").
- İki ölçüm yöntemi aynı değildir: ARKit derinlik sensörünü kullanır, MediaPipe yalnızca
  görüntüyü; aynı ifade için farklı değerler verebilirler. Karşılaştırılmadı.
- Ayna kipinde çizim hızı iPhone'da ölçülmedi (ARKit ile çizim birlikte çalışıyor); A56'da ölçüldü.

**Henüz olmayanlar (5.0'ın kalanı):**

- Mikrofondan canlı ses iki uygulamada da yok. (Android'de akışla ses ve video çıktısı
  7 Aralık'ta eklendi; "Android'i iPhone ile eşitleme" bölümü.)
- **Başka bir mel ön işlemi isteyen model:** mel ayarları (80 bant, 16 karelik pencere) kodda
  sabit; ayar dosyası yalnızca çıktı tarafını kapsıyor.
- "Elle değerler" katmanı ve katman gücü yazıldı ama hiçbir ekran kullanmıyor ve yalnızca
  derlenerek denendi (klip, canlı yüz ve göz kırpma katmanları kullanılıyor).
- Eski Swift + Core ML yolu, mel kodu ve FFT paketleriyle birlikte iPhone uygulamasında
  duruyor (yalnızca karşılaştırma için).

### Yüzün nasıl sürüldüğünü gösteren filtreler (iPhone, 4 Aralık 2026)

Konuşan avatar ekranının sağ üstündeki katman düğmesi üç filtre açar; ses kipinde de canlı
kipte de çalışır (`ios-capture/Sources/UI/FaceOverlay.swift`):

| Filtre | Ne gösterir |
|---|---|
| Blendshape noktaları | Yüzün üstünde her blendshape için bir nokta: o şeklin yüzde en çok oynattığı yer. Dinlenen şekiller küçük ve soluk; çalışanlar yeşil ve değerle büyür. Değeri 0,08'i geçenler (en çok 16) kenarda adı ve 0–1 arası değeriyle yazılır, noktasına bir çizgiyle bağlanır |
| Tüm değerler | 55 şeklin tamamı, iki sütunluk bir tabloda çubuk ve sayı olarak; çalışanlar parlak |
| Yalnız şekil (fotoğrafsız) | Cilt, fotoğraftan pişirilen doku yerine tek renkle çizilir: kişiye oturtulmuş kafanın şekli fotoğraf olmadan görülür |

- Noktanın yeri çizicide bulunur (`avatar::Renderer::anchors`): her şekil için, o şeklin en çok
  oynattığı köşenin en az yarısı kadar oynayan köşelerin ortasına en yakın olan; önce öne bakan
  cilt (çene en çok çenenin altında oynar, nokta orada kalmasın), sonra herhangi bir cilt, sonra
  herhangi bir köşe (yalnızca göz küresini oynatan şekiller). Nokta, yüzün o anki hâliyle
  birlikte hareket eder ve çizimle aynı kameradan geçirilir; kameraya arkası dönük olan çizilmez.
- Gösterilen değerler **avatara uygulanan** ağırlıklardır (kontrol katmanının çıktısı), izleyicinin
  ham ölçümü değil. Canlı kipte avatar ayna gibi sürüldüğü için kişinin sol göz kırpması
  `eyeBlink R` olarak görünür. "L" ve "R" avatarın kendi solu ve sağıdır.
- Başlatırken açmak için: `-filter points`, `-filter values`, `-filter clay` (virgülle birkaçı).

Simülatörde ses kipinde görüldü (noktalar yüzün doğru yerlerinde, konuşurken değerler değişiyor);
canlı kipte iPhone 13'te elle denendi ve düzgün çalıştığı söylendi (4 Aralık). Android'e
7 Aralık'ta eklendi (`FaceOverlayView.kt`; A56'da ses kipinde görüldü).

**Dinlenirken dudaklar.** Telefonda üretilen avatarlarda dudaklar dinlenirken yaklaşık 1 mm aralık
kalıyordu (fotoğraflarda ağız kapalı olduğu hâlde dişler görünüyordu): Mac yolunun avatarı yazarken
yaptığı kapatma telefona taşınmamıştı. Çizici artık avatarı yüklerken iç dudakların orta hattaki
aralığını ölçer ve her poza, aralığı kapatacak kadar `mouthClose` ekler (`avatar::Renderer::lipSeal`).
Avatarın yeniden üretilmesi gerekmez; iki uygulama da aynı çiziciyi kullandığı için ikisinde de geçerlidir.

| Avatar | Dinlenirken aralık | Eklenen `mouthClose` | Python (`avatarproto/lips.py`) ile fark |
|---|---|---|---|
| `out/core_fixture/kisi2` | 1,23 mm | 0,0371 | aralık 0,000001 mm, doz 0,00000001 |
| iPhone 13'teki seçili avatar | 0,97 mm | 0,0303 | (telefonda ölçüldü; Mac'te karşılaştırılmadı) |

**Canlı kipte hareket kaydı.** Filtre menüsündeki "Hareketi kaydet", canlı kipte izleyicinin ölçtüğü
52 değeri, avatara verilen ağırlıkları, saniyede yaklaşık 10 kez izleyicinin yüz ağını, görüntüden
ölçülen kaş yüksekliklerini ve saniyede yaklaşık 5 kez kameranın küçük görüntüsünü (480 piksel,
yüzün gerçekte ne yaptığını görmek için) `Documents/Kayitlar/canli_<tarih>/` altına yazar
(`meta.json` + dört `.f32` dosyası + `pictures/`; en çok bir dakika). Ekran, kayıt sırasında
görüntülerin de kaydedildiğini söyler; kayıt telefondan dışarı kendiliğinden çıkmaz.
Avatarın yüzü neden tam izlemediğini sayılarla incelemek içindir. Başlatırken denemek için
`-open speak -live -liverecord <saniye>`.

**Nötr yüz ölçümü (kalibrasyon).** Bir ekran kaydında, kişi rahat bir yüzle bakarken avatarın
dudaklarının aralık ve kaşlarının çatık durduğu, ağız az açıldığında da avatarın bütün üst dişleri
gösterdiği görüldü. Neden: ARKit dinlenen yüz için sıfır vermiyor (bu kişide önden bakarken
`browDown` 0,15, `jawOpen` 0,02–0,05; yandan bakarken çok daha fazlası) ve bu değerler avatara
olduğu gibi gidiyordu.

- Ortak kontrol katmanı artık dinlenme değerlerini alır (`avc_controller_set_live_rest`); sonraki
  her değer dinlenmeden sayılır: `(değer − dinlenme) / (1 − dinlenme)`, sıfırın altına inmez.
  Dinlenme 0, tam değer yine 1 olur. 0,6'dan büyük dinlenme 0,6 sayılır (ölçüm sırasında yüz
  rahat değilse şeklin bütün aralığı yitmesin).
- iPhone'da canlı kip her açılışta ilk 1,5 saniyeyi dinlenen yüz olarak ölçer (0,6 sn bekler, 0,9
  sn boyunca her şeklin orta değerini alır); panelde "Rahat bir yüzle bakın…" yazar. Paneldeki
  **"Nötrle"** düğmesi ölçümü istenince yineler.
- Ağzın içi (dişler) artık yalnızca çeneye göre değil, o pozda iç dudakların kaç milimetre aralık
  olduğuna göre aydınlanır; gülümsemeyle açılan dişler koyu gri kalmaz.

Sınama: kontrol katmanının dinlenmeden saydığı `speech_cli` içinde denetlenir (dinlenmede 0, yarı
yolda 0,5, tamda 1, ayna tarafı doğru) ve `tests/run.py` bunu sınır 0,0001 ile tutar. Telefonda
ölçümün çalıştığı konsoldan görüldü. **Avatarın artık rahat durup durmadığı ve ağzın az açılınca
ne kadar açıldığı telefonda henüz denenmedi.**

**ARKit'in bir değerle ne kastettiği: kaşlar ve çene (7 Aralık).** Kaşların yalnızca birlikte
kalkıp birlikte indiği ve ağzın fazla açıldığı bildirilmişti. Kamera açmadan ölçüldü: ARKit, verilen
blendshape değerleri için kendi yüz ağını üretebiliyor (`ARFaceGeometry(blendShapes:)`); uygulama
`-arkitshapes` ile dinlenme ağını ve her şeklin tek başına 1 olduğu ağı `Documents/arkit_shapes`'e
yazıyor, `tools/eval_live_shapes.py` bunları avatarın aynı addaki şekilleriyle karşılaştırıyor
(ARKit'in ağı değerlerinde tam doğrusal: 0,5'teki çene 1'dekinin yarısı, fark 0,000 mm).

| | ARKit'in ağı | Avatar | Avatar / ARKit |
|---|---|---|---|
| `browInnerUp`: cildin en çok hareketi | 12,3 mm | 6,3 mm | 0,52 |
| `browOuterUp_L/R` | 12,6 mm | 8,6 mm | 0,68 |
| `browDown_L/R` | 9,5 mm | 6,5 mm | 0,68 |
| `jawOpen`: dudakların orta hatta açılması | 40,4 mm | 32,5 mm | 0,80 |
| `mouthClose`'un `jawOpen`'ı kapatma oranı | 1,01 | 1,20 | |
| `mouthFunnel`: dudak açılması | 9,2 mm | 13,6 mm | 1,48 |

- **Kaşlar, iki neden.** (1) Avatarın kaş şekilleri, ARKit'in aynı değerle kastettiğinin yarısı ile
  üçte ikisi kadar hareket ediyordu. (2) ARKit iç kaşı iki taraf için **tek** değer olarak ölçer
  (`browInnerUp`); tek kaşını kaldıran kişi "iki iç kaş + bir dış kaş" olarak bildirilir ve avatar
  iki kaşını birden kaldırıyordu.
- **Düzeltme, ortak kontrol kodunda** (`core/src/control.cpp`): canlı katmana değer başına kazanç
  (`avc_controller_set_live_gains`; dinlenme değeri çıkarıldıktan sonra çarpılır) ve iç kaşın
  paylaştırılması: izleyici tek `browInnerUp` veriyor, avatarda `browInnerUpLeft/Right` varsa değer,
  dış kaşı daha yukarıda olan tarafa tam, öbür tarafa `(onun dış kaşı + 0,15) / (yüksek olan + 0,15)`
  oranında verilir; dış kaşlar eşitken iki tarafa da tam gider (iki kaşı birden kaldırmak değişmez;
  şablonda birleşik şekil sol + sağın toplamıdır, fark 0,0000005 mm). iPhone'un kazançları ölçümden:
  `browInnerUp` 1,95, `browOuterUp` 1,46, `browDown` 1,46 (`LiveFace.avatarGains`; `tests/run.py`
  bunları ölçümle %3 içinde karşılaştırır). Paylaştırma Android'de de geçerli (MediaPipe de tek değer
  verir); Android'e kazanç verilmedi, çünkü MediaPipe'ın değerleri ölçülmedi.
- **Çene: eşleme abartmıyor.** Aynı `jawOpen` değeri için avatarın dudakları ARKit'in ağındakinin
  0,8'i kadar açılıyor; değiştirilmedi. 4 Aralık'ta düzeltilen iki şey ağzı olduğundan açık
  gösteriyordu: dinlenirken 1,8 mm aralık ve izleyicinin dinlenen yüz için 0 vermemesi. Bu ikisinden
  sonra hâlâ fazla açılıyorsa neden ARKit'in bu kişi için verdiği değerlerdir; bunu görmek için
  "Hareketi kaydet" kaydı gerekir (kayıt ARKit'in değerlerini ve yüz ağını birlikte tutar).
- **Sınırı:** kazançlar ARKit'in *kendi genel yüzündeki* harekete göredir, kişinin yüzündeki gerçek
  harekete göre değil. Tek kaş paylaştırması bir varsayımdı (ARKit dış kaşları ayrı ayrı doğru verir)
  ve **canlı yüzle denenince tutmadı**: avatarın iki kaşı yine birlikte kalktı. Nedeni ve yerine
  geçen çözüm aşağıda.

**Kaşlar görüntüden (7 Aralık, kayıtla ölçüldü).** Kişi tek kaşını kaldırıp indirirken "Hareketi
kaydet" ile 41 saniyelik bir kayıt alındı (kayıt artık saniyede yaklaşık 5 küçük kamera görüntüsü de
tutar, 480 piksel; görüntüler yalnızca telefonda ve bu Mac'in `out/` klasöründe durur). Kayıt üç şey
gösterdi:

| Kayıttaki an | Görüntüde kaşlar (sol, sağ; göz arası uzaklığın kesri) | ARKit `browOuterUp_L`, `_R` |
|---|---|---|
| İki kaş yukarıda | +0,124, +0,132 | 0,89, 0,89 |
| Yalnız sol kaş yukarıda | +0,129, +0,023 | 0,60, 0,59 |
| Yalnız sağ kaş yukarıda | +0,009, +0,092 | 0,34, 0,34 |
| Sağ kaş yukarıda, sol çatık | −0,007, +0,078 | 0,04–0,10 |
| Kaşlar duruyor, baş 18° dönük | −0,044, −0,004 | 0,35–0,45 |

1. **ARKit bu telefonda (iPhone 13) iki dış kaşa hep aynı değeri veriyor**, hangi kaş kalkarsa
   kalksın (`browDown`, `eyeWide`, `eyeSquint` de öyle). Değerler üzerindeki hiçbir hesap iki kaşı
   ayıramaz; bir önceki düzeltme bu yüzden işe yaramadı.
2. Bazı tek kaş kaldırmaları ARKit hiç görmüyor (0,04), baş dönükken de duran kaşlara 0,4 veriyor.
3. Oturumun başında ölçülen **nötr yüz yanlıştı**: kaşların dinlenme değeri 0,40 çıkmış (kişi o an
   kaşlarını kaldırmış ya da başını çevirmiş olmalı) ve oturum boyunca her kaş hareketinin üçte ikisi
   yitmiş.

Çözüm, kamera görüntüsünün kendisi:

- **Ölçüm** (`avc_brow_heights`, ortak çekirdek): MediaPipe'ın 478 yüz noktasından, her kaşın dış ve
  iç yarısının (dörder nokta) kendi gözünün köşe çizgisine olan yüksekliği; yüzün kendi "yukarı" yönünde ve üç boyutta
  (burun altı–göz arası doğrultusu, göz çizgisine dik), göz arası uzaklığa bölünmüş. Üç boyutta
  ölçüldüğü için dönük başta az değişir (iki boyutta ölçülünce 18° dönüşte +0,07 yanlış yükselme
  çıkıyordu). Dinlenirken oynaması ±0,008.
- **Kural** (`avc_controller_set_live_brows`, `core/src/control.cpp`): her tarafın dış ve iç kaşı
  `en büyük(ARKit değeri × o tarafın payı, görüntünün kendi değeri) × kazanç`. 0,015'in altındaki
  yükselme yok sayılır; pay, daha çok kalkan kaş için 1, onun beşte birinden az kalkan için 0'dır
  (ikisi de kalkmamışsa 1); görüntünün kendi değeri yükselme 0,015'ten dış yarıda 0,115'e, iç yarıda
  0,16'ya giderken 0'dan 1'e çıkar (bu kayıtta tam kalkmış kaş: 0,103 ve 0,149, ARKit 0,89 ve 0,94
  derken). Dış kaş şekli dış yarılardan, iç kaş şekli iç yarılardan beslenir. Görüntü bir şey
  demiyorsa (yüz bulunamadı) eski kural geçerlidir.
- **iPhone** (`LiveBrows.swift`): ARKit'in verdiği kamera görüntüsü saniyede 30 kez, ana iş
  parçacığının dışında, dik çevrilip 480 piksele küçültülerek MediaPipe yüz işaretleyicisine
  (uygulamada zaten var) verilir; görüntü başına 9–12 ms (iPhone 13). Dinlenme yüksekliği tek bir
  anda ölçülmez, oturumun kendisinden bulunur (aşağıda, "İkinci kayıt").
- **Nötr ölçümü sağlamlaştı** (`LiveFace.swift`): ölçüm yalnızca yüz telefona dönükken (|dönüş| ≤ 12°)
  örnek toplar; sonrasında yüz bir saniye boyunca kıpırtısız ve telefona dönük durur ve o an,
  ölçülmüş nötrden belirgin biçimde sakinse (bakış ve göz kapağı dışındaki değerlerin toplamı 0,25
  daha az) nötr kendiliğinden o ana çekilir. Kural kayıt üzerinde denendi: kaşın nötr değerini yanlış
  ölçümden (0,40) önce 0,16'ya, sonra 0,06'ya getiriyor (kişi kayıt boyunca yüzünü oynattığı için
  kıpırtısız ilk saniye 32. saniyede geliyor; olağan kullanımda çok daha erken gelir).

Kayıttaki değerlerle kuralın verdiği (kazançtan önce; sol dış, sol iç, sağ dış, sağ iç): iki kaş
0,89 / 0,94 / 0,90 / 0,97; yalnız sol 1,00 / 0,78 / 0,00 / 0,16; yalnız sağ 0,00 / 0,00 / 0,79–0,81 /
0,45–0,54; ARKit'in görmediği sağ kaş 0,00 / 0,00 / 0,73 / 0,30.

Sınama: kural ve yükseklik ölçümü `speech_cli` içinde denetlenir (altı durum; uydurma bir yüz
döndürülüp, eğilip, ölçeklenip ters çevrilince yükseklikler değişmemeli) ve `tests/run.py` ikisini de
0,0001 sınırıyla tutar. Telefonda, kamerayı açmadan, `-browcheck <kayıt | latest>` aynı kodu kayıttaki
görüntüler üzerinde çalıştırır: 205 görüntünün 205'inde yüz bulundu, yükseklikler Mac'te ölçülenle
ortalama 0,0016 (en çok 0,014) farklı. **Canlı yüzle denendi (7 Aralık, iPhone 13): tek kaş
kaldırılınca avatarın yalnızca o kaşı kalkıyor.** Ağız kapalıyken dudakların durumu ve nötrün
kendiliğinden düzelmesi bu denemede ayrıca bildirilmedi.

Sınırları: "tam kalkmış kaş 0,115 / 0,16" tek kişiden ölçüldü; kaşı daha az ya da daha çok oynayan birinde
tek kaş hareketi az ya da çok görünebilir. Baş dönükken ARKit'in duran kaşlara verdiği 0,4
düzeltilmedi (görüntü yalnızca hangi kaşın kalktığını ve ARKit'in kaçırdığı kalkışı söyler; ARKit'in
fazlasını geri almaz). Kaş çatma (`browDown`) hâlâ iki tarafa birlikte gider. Android'de bu ölçüm
bağlanmadı: orada izleyici zaten MediaPipe'tır ve değerleri iki kaşı ayırıyor (aynı kayıtta yalnız
sol kaş: 0,78'e 0,01), ama canlı yüzle hiç denenmedi.

**Çene, aynı kayıtla.** Kişi ağzını yavaşça sonuna kadar açtı. Dudakların orta hatta aralığı
(görüntüde MediaPipe'ın iç dudak noktalarından; ARKit'in kendi ağından; o an çizilen avatardan):

| ARKit `jawOpen` | Görüntü | ARKit'in ağı | Avatar |
|---|---|---|---|
| 0,34 | 17,3 mm | 13,1 mm | 16,7 mm |
| 0,47 | 19,4 mm | 17,3 mm | 19,6 mm |
| 0,60 | 29,9 mm | 24,1 mm | 24,6 mm |
| 0,80 | 36,9 mm | 34,0 mm | 33,5 mm |
| 0,96 | 49,8 mm | 48,3 mm | 44,0 mm |

Avatarın ağzı gerçek ağızdan fazla açılmıyor; orta ve geniş açıklıkta biraz az açılıyor. Ağız
kapalıyken ise avatarın dudakları ölçerde dinlenme hâline göre 1–2,4 mm aralanıyor; `jawOpen` değil
(ağırlığı 0), `mouthFunnel` (0,5–1,4 mm; avatarın şekli ARKit'inkinden 1,5 kat fazla açıyor) ve
`noseSneer` (0,5–1 mm) yüzünden. Düzeltmesi aşağıda ("İkinci kayıt").

**İkinci kayıt (7 Aralık): sağ kaş, kapalı ağız, dişler.** Canlı denemede tek kaş ayrı kalktı ama
sağ kaşın soldan az kalktığı, ağız az açıkken de dişlerin gri göründüğü bildirildi; 21 saniyelik
ikinci bir kayıt alındı.

- **Sağ kaş: dinlenme yüksekliği yanlış ölçülüyordu.** Kişinin kaşlarının dinlenme yüksekliği iki
  kayıtta da aynı çıkıyor (sol 0,306 ve 0,310; sağ 0,287 ve 0,288), ama ikinci oturumda başta bir
  saniyede ölçülen değer 0,329 ve 0,325'ti: sağda 0,038, solda 0,023 fazla. Sağ kaşın kalkışının
  üçte biri böyle yitiyordu. Artık dinlenme yüksekliği oturumun kendisinden bulunur
  (`avc_resting_value`): son 45 saniyede, yüz telefona dönükken ölçülen yüksekliklerin alt beşte
  üçünün en sık toplandığı değer (kaş çoğu zaman dinlenir; kaldırma üstte kalır ve dışarıda bırakılır,
  çatma ve gülme kısa sürer). İki kayıtta doğru değerden en çok 0,021, çoğunlukla 0,01'den az
  sapıyor. "Nötrle" bu geçmişi de sıfırlar.
- **Sağ kaş, ikinci neden: kaş bir bütün olarak ölçülüyordu.** Tek kalkan kaş kavislenir: dış yarısı
  iki kaş birlikte kalktığındaki kadar yükselir (sağda 0,095'e 0,105), iç yarısı yarısı kadar (0,08'e
  0,154). On noktanın ortalaması bunu "yarım kalkmış kaş" diye okuyordu (0,52–0,64); dış ve iç yarı
  ayrı ölçülünce dış kaş 0,79–0,81 alıyor. Sol kaş tek kalktığında dışı 1,00: bu kişinin sağ kaşı
  tek başına gerçekten biraz az kalkıyor, avatar da öyle yapıyor.
- **Kapalı ağızda dudak aralığı** (`avc_controller_set_live_seal`): avatarın bazı şekilleri dudakları,
  aynı değerin ARKit'in kendi ağında araladığından fazla aralıyor (`noseSneer` 3 mm'ye 0;
  `mouthFunnel` 13,6'ya 9,2; `mouthRollUpper` 1,7'ye −4,9; `jawForward` 1,3'e −0,3 mm). Canlı katman bu
  şekillerin o anki değeriyle orantılı `mouthClose` ekler (`LiveFace.avatarLipSeal`:
  `tools/eval_live_shapes.py lip_seal` ölçümünden), en çok 0,04 (yaklaşık 1,5 mm). Sınırın nedeni:
  diş gösterilen pozda aynı şekiller çok yüksektir ve sınırsız pay dudakları 6 mm kapatıyordu. Kapalı
  ağızda aralık 1,1–2,4 mm'den 0,4–1,3 mm'ye iniyor (ARKit'in kendi ağı aynı anlarda 0,1–0,7 mm).
- **Dişler** (`filament_renderer`, üç platformda ortak): çizici ağzın içini tek bir karartma değeriyle
  çarpıyordu ve bu değer dudak aralığıyla artıyordu (0,22'den 0,85'e, 19 mm'de tam); ağız az açıkken
  ön dişler de ağzın dibi kadar karanlıktı, yani gri. Artık ağız içindeki her nokta ne kadar derinde
  olduğunu bilir (en öndeki noktanın 12 mm gerisine kadar "ön", 40 mm'den sonra "dip"; köşe renginin
  yeşil kanalında). Ağzın dibi eskisi gibi kararır; ön dişler dudaklar aralanır aralanmaz aydınlanır
  (4 mm'de tam), diş eti ve dil ucu daha yavaş (12 mm'de tam). Kayıttaki pozlar Mac'te eski ve yeni
  çizimle yan yana çizilip bakıldı; telefonda yeni malzemeyle çizim hızı 63–75 kare/sn.

Sınama: `speech_cli` içinde dört yüksekliğin ölçümü, "kavisli kaş" durumu, dinlenme değerinin
bulunması ve dudak kapatma payı (sınırıyla) denetlenir; `tests/run.py` ayrıca `LiveFace.avatarLipSeal`
tablosunu `out/core_fixture` avatarlarındaki ölçümle %15 içinde karşılaştırır. Telefonda `-browcheck`
dört yüksekliği Mac'tekiyle ortalama 0,0016 farkla veriyor. **Kullanıcı 7 Aralık'ta iPhone 13'te
denedi: "şu anda gayet iyi"** (hangi değişikliğe tek tek bakıldığı sorulmadı).

**Canlı kipte açık kalanlar:**

- Öbür şekillerde de ARKit ile avatar arasında fark var (`mouthPress` 0,39; `mouthLowerDown` 0,60;
  `noseSneer` 1,97; `mouthLeft/Right` 1,45; tablo `tools/eval_live_shapes.py` çıktısında); bunlara
  kazanç verilmedi, çünkü görünür bir şikâyet yok ve en çok hareket eden nokta iki ağda aynı yerde değil.
- Kaş çatmada iki tarafın ayrılması ve baş dönükken ARKit'in duran kaşlara verdiği değer.
- Android'de dinlenme ölçümü ve görüntüden kaş ölçümü yok (MediaPipe ile izleme; kontrol katmanındaki işlevler ortak).

### Parça parça gelen ses: akış (4 Aralık 2026)

Ses, üretilirken ya da ağdan gelirken parça parça verilebilir; avatar klibin tamamını beklemeden
konuşmaya başlar. İş ortak C++ kodunda (`core/src/speech.cpp`, `avc_speech_stream_*`):

```c
avc_speech_stream* s = avc_speech_stream_create(model, sample_rate, names, count, &options, error, sizeof(error));
avc_speech_stream_add_closure(s, t0, t1);          // biliniyorsa, sesten önce: M/B/P zamanları
int made = avc_speech_stream_push(s, samples, n);  // gelen her parça; dönen: o ana dek üretilen kare sayısı
avc_speech_stream_read(s, first, count, frames);   // yeni kareler, avatarın sırasıyla
avc_speech_stream_finish(s, error, sizeof(error)); // ses bitti: son kareler
```

- Toplu işlemedeki adımların aynısı (16 kHz'e çevirme, mel, ağ, eşleme, çene kazancı, sınırlama,
  yumuşatma, M/B/P), her biri gereken ses gelir gelmez yapılır. Bir kare, kendi anından
  **0,225 sn sonrasına kadarki sesi** ister (`avc_speech_stream_lookahead`); yüz, gelen sesi bu
  kadar geriden izler.
- Mel ve eşleme kodu toplu yolla ortaklaştırıldı (`MelMaker`, `routes_of`); toplu yolun sonuçları
  değişmedi (mel, ağ çıktıları ve kareler öncekiyle farksız).
- Kontrol katmanına `avc_controller_append_clip` eklendi: konuşma katmanına kare eklenebilir,
  yüz sesin o anki zamanına göre seçilmeye devam eder.

**iPhone'da çalma** (`ios-capture/Sources/SpeechStream.swift`):

- `SpeechStream`: yukarıdaki API'nin Swift yüzü.
- `StreamPlayback`: gelen parçaları `AVAudioEngine` ile çalar ve o an duyulan saniyeyi verir.
  Çalma, ilk 0,12 saniyenin kareleri hazır olunca başlar. Ses gelmez olursa çalma yüzün önüne
  geçmek yerine olduğu yerde **bekler**, 0,4 saniyelik kare birikince sürer.
- `ClipStreamer`: ağın yerine geçer; paketteki bir klibi 0,1 saniyelik parçalar hâlinde, 0,08
  saniyede bir verir (duyulduğundan biraz hızlı).
- Ekran: "Ses seç" menüsünde **"Parça parça gelsin (akış)"**. Açıkken klip adının yanında "Akış"
  etiketi, çubukta gelen (soluk) ve dinlenen (koyu) bölüm, altında ilk sesin ne kadar sonra
  çıktığı ve kaç kez ses beklendiği görünür; ortadaki düğme oynat/durdur olur (akış duraklatılmaz).

**Ölçülenler:**

| | Sonuç |
|---|---|
| Akış ile toplu işleme, Mac (10 klip; düzensiz parçalar 1–4000 örnek, tek parça, 0,1 sn'lik parçalar) | kareler **birebir aynı** (fark 0) |
| Aynısı, 48 kHz ve 22 kHz stereo dosyayla (yeniden örnekleme yolu) | fark 0 |
| Aynısı iPhone 13'te (2 klip, 0,1 sn'lik parçalar) | fark 0; parça başına ortalama 2,6 ms, en yavaş 3,2 ms |
| iPhone 13'te çalarken: ilk parçadan ilk sese | 0,26 sn |
| iPhone 13'te çalarken: yüzün hazır olduğu an ile duyulan an | yüz hep önde (0,3–1,3 sn), bekleme yok |
| Kesinti benzetimi (3. saniyede 1,5 sn gönderim durur) | 1 bekleme; duyulan 2,74 sn'de durdu, kareler 2,80 sn'ye kadar hazırdı; ses gelince sürdü |

Karşılaştırma Mac'te `core/build/speech_cli` ile (her çalıştırmada yazdırır), telefonda arayüzsüz:

```bash
xcrun devicectl device process launch --console --terminate-existing --device <UDID> \
  com.emrehan.TrueDepthCapture -- -stream 01_Chirp3-HD-Leda
```

Çalma günlüğü için `-open speak -streamrun -mute` (kesinti için `-streamstall` eklenir); uygulama
saniyede bir `STREAM heard … face ready to … arrived …` satırı yazar.

Sınama bir hata da yakaladı: klip tek parçada verilince son karenin baktığı mel kareleri
erken siliniyordu (sonuç her çalıştırmada değişiyordu); düzeltildi.

**Denenmeyenler ve sınırlar:**

- Ölçümler telefonda sessiz çalıştırılarak günlükten alındı. Akış seçeneği ayrıca iPhone 13'te
  sesli olarak elle denendi ve düzgün çalıştığı söylendi (4 Aralık); kesinti durumu elle denenmedi.
- Kaynak gerçek bir ağ değil, parçalara bölünmüş bir klip. Gerçek bir ses servisine bağlanmadı.
- M/B/P zamanları klibin dosyasından, sesten önce verildi. Gerçek akışta bunları sesle birlikte
  (yaklaşık 0,3 sn önceden) gönderen biri olmazsa dudak kapanışı uygulanmaz.
- Yalnızca WAV. Bluetooth kulaklık gibi gecikmeli çıkışlarda uyum denenmedi (çıkış gecikmesi
  hesaba katılıyor).
- Mikrofondan canlı ses yok. Android uygulamasına 7 Aralık'ta bağlandı (`SpeechStream.kt`).

### Telefonda video çıktısı (iPhone, 4 Aralık 2026)

Konuşan avatar, sesiyle birlikte telefonda bir video dosyasına yazılır (`ios-capture/Sources/VideoExport.swift`):

1. Klibin ağırlıkları her zamanki gibi ortak koddan gelir (`SpeechDriver.prepare`).
2. Her kare, ekranı çizen aynı çiziciyle **ekran dışında** çizilir. Yüz, ekrandakiyle aynı
   katmanlı kontrolden gelir (konuşma + göz kırpma); kamera ekrandaki gibi yavaşça salınır.
3. Hiçbir şey saate bağlı değildir: `i` numaralı kare, çizim ne kadar sürerse sürsün sesin
   `i / 30` saniyesi için çizilir ve dosyaya o zaman damgasıyla yazılır. Dudak–ses eşleşmesi
   bu yüzden telefonun hızından bağımsızdır.
4. Kareler H.264, klibin sesi AAC (44,1 kHz) olarak tek bir `.mp4` dosyasına yazılır
   (`AVAssetWriter`). Renk etiketi BT.709.

| Biçim | Boyut | iPhone 13'te 8,3 sn'lik klip | Dosya |
|---|---|---|---|
| Dikey 9:16 | 1080 × 1920 | 5,3–5,6 sn (gerçek zamanın 1,5–1,6 katı hızında) | 5,8 MB |
| Kare 1:1 | 1080 × 1080 | 4,5 sn | 3,5 MB |
| Yatay 16:9 | 1920 × 1080 | 5,0 sn | 5,1 MB |

Sürenin çoğu çizim ve karenin geri okunmasıdır (dikeyde kare başına 18 ms); kodlama 0,5–1,0 sn.
30 kare/sn, yaklaşık 8 Mbit/sn (dikey).

**Ekran.** Konuşan avatar ekranındaki "Video" düğmesi bir sayfa açar: seçili klip ve sahne,
üç biçim kartı, "Videoyu oluştur". Çalışırken yüzdeli halka, kare sayacı, kalan süre ve
"Vazgeç" (yarım dosya silinir). Bitince video sayfada oynar; süre, boyut, dosya büyüklüğü ve
hazırlanma süresi görünür; "Paylaş ya da kaydet" iOS'un paylaşım sayfasını açar. Dosyalar
`Documents/Videolar/` altında durur (Dosyalar uygulamasında görünür); aynı avatar, klip, sahne
ve biçim yeniden yapılırsa eskisinin yerine yazılır. Video çizilirken ekrandaki canlı avatar
yerini durağan resmine bırakır (aynı anda tek çizim motoru).

**Önizlemede ses (8 Aralık 2026).** Kullanıcı, oluşturduğu videoda ses gelmediğini bildirdi.
Dosyada ses vardı (ortalama −24,7 dB); sessiz olan sayfadaki önizlemeydi. Uygulama sesini,
telefonun sessiz anahtarına uymayan türe (`.playback`) ancak konuşma ekranında bir klip
çalınınca geçiriyordu; klip çalmadan (ya da aynadan sonra) video yapılırsa önizleme, telefon
sessizdeyken sessiz çalıyordu. Önizleme artık çalmadan önce sesi kendisi bu türe geçiriyor.
iPhone 13'te, kamera açılmadan (`-open speak -videorun -mute`) görülen: önce
`SoloAmbient`, düzeltmeyle `Playback`. Sesin kendisi kulakla dinlenmedi.

**Arayüzsüz sınama:**

```bash
xcrun devicectl device process launch --console --terminate-existing --device <UDID> \
  com.emrehan.TrueDepthCapture -- -export latest 01_Chirp3-HD-Leda dikey ev
```

`latest` yerine oturum klasörünün adı, `dikey` yerine `kare` / `yatay` yazılabilir. Süreleri
yazdırır; çizilen üç kareyi PNG olarak `tmp/video_check/` altına bırakır.

**Doğrulama (iPhone 13'te üretilen dosya, Mac'te `ffprobe` / `ffmpeg` ile):**

- 248 kare, zaman damgaları baştan sona tam 1/30 sn aralıklı; video 8,27 sn, ses 8,23 sn.
- Dosyadan çıkarılan 0., 121. ve 241. kareler, telefonun o kareler için çizdiği resimle
  ortalama 0,8–1,2/255 farklı (sıkıştırma kaybı; renk kayması yok: işaretli ortalama fark
  +0,2). Aynı kareler başka bir anın çizimiyle karşılaştırılınca fark 12–56/255: dosyadaki
  kare doğru anın karesi.
- Dosyadaki ses özgün kliple örnek kaydırması olmadan örtüşüyor (ilinti 0,9998).

**Denenmeyenler ve sınırlar:**

- "Video" sayfası iPhone 13'te elle denendi ve düzgün çalıştığı söylendi (4 Aralık); videonun
  görüntüsü ve sesle uyumu gözle onaylandı. Paylaşım sayfası ve Fotoğraflar'a kaydetme için
  ayrıca bir onay yok (izin metni eklendi).
- Vazgeçme yalnızca simülatörde denendi.
- Uygulama arka plana alınırsa üretim durdurulur ve nedeni yazılır (arka planda çizim
  yapılamaz); bu yol yazıldı, denenmedi.
- Yalnızca 8 saniyelik kliple ölçüldü; dakikalarca süren kliplerde ısınma ve süre ölçülmedi.
- Klip, ağırlıkların bittiği yerden biraz uzunsa (bu klipte 243'e karşı 248 kare) son
  karelerde yüz dinlenme hâlindedir.
- Canlı ayna kipi videoya yazılmaz; yalnızca ses klipleri.
- Android'de 7 Aralık'ta eklendi (`VideoExport.kt`; "Android'i iPhone ile eşitleme" bölümü).

## Android uygulaması (`android-app/`, 3 Aralık 2026)

iOS ile **aynı C++ kodunu** kullanan Android uygulamasının başlangıcı: oturtma, doku pişirme
ve avatar yazma (`core/`) ile Filament çizicisi (`filament_renderer/avatar_renderer.cpp`,
Android'de OpenGL ES 3) NDK ile derlenir; `app/src/main/cpp/native.cpp` JNI köprüsüdür.

```bash
# Bir kez: Filament'in Android yerel paketi (87 MB) assets/filament-android/ altına açılır:
#   https://github.com/google/filament/releases/download/v1.81.0/filament-v1.81.0-android-native.tgz
A=android-app/app/src/main/assets
for m in skin eye mouth lash lidshade tear lidback hair hairscan mesh body ground place placeleaf; do assets/filament/filament/bin/matc -p mobile -a opengl -a vulkan -o $A/$m.filamat filament_renderer/materials/$m.mat; done
cp assets/core/template_ict.pack assets/core/render_ict/* assets/core/scenes/* ios-capture/Resources/bench_fixture.pack $A/
cp assets/core/speech_model.pack config/speech_model.txt ios-capture/Resources/{03_,10_,11_,supertonic_}*.{wav,closures.json} $A/     # ses modeli, ayar dosyası ve uygulamanın yedi örnek sesi (ötekiler yalnız testler ve video araçları için)

cd android-app
export JAVA_HOME="/Applications/Android Studio.app/Contents/jbr/Contents/Home"
./gradlew :app:assembleDebug            # AGP 9.5.3, Gradle 9.9.3, NDK 29.0.13599879, Kotlin (AGP'nin yerleşik desteği)
adb install -r app/build/outputs/apk/debug/app-debug.apk
# Doku + çizim denemesi için Mac'te üretilen girdiyi uygulamanın klasörüne koy:
adb push ../out/core_fixture/ad/texture_input.pack /sdcard/Android/data/com.emrehan.avatarproto/files/
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --ei selftest 1" && adb logcat -s AvatarProto:I
adb pull /sdcard/Android/data/com.emrehan.avatarproto/files/device_render.png
```

Uygulama bir menüyle açılır (Çekim yap / Son çekimden avatar oluştur / Avatarı göster /
Kendi kendini sına). Kendi kendini sınama (`--ei selftest 1` ya da menüdeki düğme): (1) kayıtlı çekimde oturtma hız testi (iPhone'daki
"Hız testi" ile aynı iş), (2) itilen girdi varsa doku pişirme + avatar dosyaları + ekran
dışı üç karelik çizim. Sonuçlar ekrana, logcat'e ve yukarıdaki klasöre yazılır.

**Gerçek telefonda: Samsung Galaxy A56** (SM-A566B, Exynos 1580, 8 GB, Android 16, 1080×2340,
orta sınıf). Aynı girdi, Mac ile karşılaştırma:

- Oturtma: katsayı büyüklüğü 0,540 (fotoğraf) ve 0,670 (derinlik); iPhone ve Mac ile aynı.
- Doku: Mac'in aynı girdiden ürettiğiyle **bit bit aynı** (kapsama %36); göz ve ten rengi aynı.
- Çizim (OpenGL ES, ANGLE üzerinden Xclipse 540) ile Mac'in (Metal) aynı avatarı çizmesi
  arasında ortalama 0,85/255 fark (`out/android/a56/render_a56_vs_mac.jpg`).

| Adım | Galaxy A56 | iPhone 13 |
|---|---|---|
| Oturtma, yalnızca fotoğraf (3 çekim) | 0,23 sn | 0,14 sn |
| Oturtma, derinlikle + yüzey düzeltmesi | 0,28 + 0,04 sn | 0,18 + 0,03 sn |
| Doku pişirme (2048 px) | 3,7 sn | 2,2–2,3 sn |
| İlk üç karenin çizimi (yükleme dahil) | 0,35–0,59 sn | 0,08 sn |
| Çizim hızı, tam ekran, ekran dışı, 300 kare | 59–60 fps (1080×2340) | 58–59 fps (1170×2532) |

- A56'da piksel sayısı dörtte bire inince hız 86 fps'e çıkıyor; yani tam ekrandaki ~60 fps
  bir tavan değil, grafik işlemcinin o çözünürlükteki hızı.

### Android'de ekranda canlı görünüm ve 3 dakikalık performans (Galaxy A56)

`AvatarView.kt`: Filament, `SurfaceView`'in yüzeyine ayrı bir çizim iş parçacığından çizer;
kareleri `Choreographer` ister. Avatar, iPhone'da üretilmiş gerçek bir konuşma klibinin
blendshape ağırlıklarıyla (`speech_demo.f32`, döngüde) hareket eder ("Avatarı göster" ve
performans ölçümü böyle çalışır; sesle konuşturma için aşağıdaki "Android'de sesle sürüş"e bakın).

```bash
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --ei live 1"          # avatarı göster
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --ei perf 180"        # tam görünüm, 3 dakika ölç
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --ei perf 180 --ef rate 60 --ez force false --es quality 'msaa 1;shadowtype pcf'"   # hafif kademe
adb logcat -s AvatarProto:I | grep PERF
```

| | Tam görünüm (4x MSAA, yumuşak PCSS gölge), 120 Hz | Hafif kademe (MSAA yok, PCF gölge), 60 Hz |
|---|---|---|
| Ortalama | 43,0 fps | 60,0 fps |
| En düşük saniye | 37 fps | 47 fps (ilk saniye; sonra 59–60) |
| 30 fps'in altındaki saniye | 0 / 180 | 0 / 180 |
| Dakika dakika | 43,1 / 42,9 / 42,9 | 59,8 / 60,0 / 60,1 |
| Isı durumu | değişmedi ("none") | değişmedi ("none") |
| Pil sıcaklığı | 30,8 → 30,8 °C | 30,8 → 32,1 °C |
| Bellek (PSS) | 510 MB | 377 MB |

- **İş planının eşiği (3 dakika ≥ 30 fps) orta sınıf Android'de iki ayarla da karşılanıyor.**
- **Karar (3 Aralık 2026): Android'de varsayılan tam görünüm.** Hafif kademe kodda duruyor
  (`quality` satırları) ve gerekirse sonra açılacak.
- İki kademe arasındaki görüntü farkı küçük: Mac'te aynı avatarda ortalama 0,56/255
  (`out/android/a56/quality_zoom.jpg`). Kenar yumuşatma hafif kademede Filament'in FXAA'sından gelir.
- Ekran dışı kare maliyeti (A56, 1080×2340): tam görünüm 17,8 ms; MSAA'sız 14,2; PCF gölgeyle
  13,9; ikisi birlikte 11,3; tam görünüm %75 boyutta 15,9 (çözünürlük az etkiliyor).
  Ekranda her kare bunun ~5 ms üstünde.
- **Zamanlama bulgusu:** Filament'in "GPU geride, kareyi atla" tavsiyesine uyulduğunda 120 Hz
  ekranda hız kalite ayarından bağımsız ~40 fps'te ve dalgalı kalıyordu. Kare her
  yenilemede çizdirilince (`draw(force = true)`, Android'de varsayılan) tam görünüm kararlı
  43 fps veriyor.
- **7 Aralık 2026'da iki şey değişti** ("Android'de kamerayla denemeler"): blendshape'ler işlemcide
  uygulanıyor (tam görünüm 3 dakikada ortalama 43 yerine yaklaşık 80 kare/sn) ve sırada en çok bir
  kare bekliyor (her yenilemede çizim istemek kareleri ekrana 0,65 sn geç çıkarıyordu). Yukarıdaki
  tablo 3 Aralık'ın ölçümüdür.
- Uygulama hata ayıklama (debug) derlemesi; C++ kısmı -O2 ile derleniyor.
- Emülatörde de (Android 16, arm64) aynı doğrulama yapıldı: doku bit bit aynı, çizim 0,92/255.

### Android'de çekimden avatara: fotoğraf → yüz noktaları → oturtma → doku → çizim (Galaxy A56)

`CapturePipeline.kt` bir çekim oturumunu (iPhone çekim uygulamasının yazdığı `NN_ad.jpg` +
`.json` + varsa `.depth` dosyaları) hazırlar: fotoğrafı dik ve en çok 1600 px yapar,
MediaPipe'ın Android sürümüyle (`com.google.mediapipe:tasks-vision` 1.2.3; model dosyaları
Mac ve iPhone'dakilerle aynı) 478 yüz noktasını ve yüz cildi maskesini bulur, hepsini tek
bir pakete yazar. Gerisi ortak C++ kodundadır: yeni `avc_avatar_from_capture`
(`core/include/avatar_core_capture.h`) paketten oturtmayı, dokuyu, göz rengini ve avatar
dosyalarını üretir. Aynı işlev Mac'te `core/build/capture_cli` ile çalışır; telefonun
paketini Mac'e alıp aynı sonucu üretmek tek komuttur.

```bash
APPDIR=/sdcard/Android/data/com.emrehan.avatarproto/files
# Klasörü uygulama açmalı (adb'nin açtığı klasörü uygulama listeleyemez): ilk çalıştırma klasörü açar.
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --es process capture"
adb push ~/Desktop/blendshape/. $APPDIR/capture/
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --es process capture --ez nodepth true"   # yalnızca fotoğraf
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --es process capture"                     # derinlik dosyaları da kullanılır
adb logcat -s AvatarProto:I | grep "PROCESS\|RENDER"
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --ei live 1"                              # üretilen avatarı canlı göster

# Mac'le karşılaştırma (telefondan capture_input.pack, device_fit.pack ve avatar/ → avatar_phone/ alındıktan sonra):
python tools/compare_device.py ~/Desktop/blendshape out/android/capture_foto/device_fit.pack
python tools/compare_capture_pack.py ~/Desktop/blendshape out/android/capture_foto --nodepth
```

Tek kişinin tek çekimiyle (3 fotoğraf, 4032×3024), Galaxy A56'da:

| Adım | Yalnızca fotoğraf | Derinlikle |
|---|---|---|
| MediaPipe modellerini yükleme | 0,27 sn | 0,29 sn |
| Fotoğrafları açma, çevirme, küçültme | 0,47 sn | 0,48 sn |
| Yüz noktaları (3 fotoğraf) | 0,13 sn | 0,15 sn |
| Cilt maskesi (3 fotoğraf) | 0,84 sn | 0,84 sn |
| Derinliği okuma | — | 0,12 sn |
| Oturtma (+ yüzey düzeltmesi) | 0,03 sn | 0,10 + 0,04 sn |
| Doku pişirme (2048 px) | 3,66 sn | 3,70 sn |
| **Toplam (çekim dosyalarından avatar dosyalarına)** | **5,6 sn** | **6,0 sn** |
| İlk üç karenin çizimi | 0,33 sn | 0,32 sn |

Mac ile karşılaştırma:

- **Ortak kod:** telefonun hazırladığı paket Mac'te `capture_cli`'den geçirildiğinde köşe
  konumları, normaller ve doku telefonunkiyle **bit bit aynı**.
- **Telefonun hazırladığı girdi** Mac'inkinden az farklı (JPEG çözücü, küçültme yöntemi ve
  MediaPipe derlemesi farklı): fotoğraf pikselleri ortalama 1,2/255; yüz noktaları ortalama
  0,25–0,71 px (yüz ~560 px), en çok 2,2 px; cilt maskesinde piksellerin %0,01–0,03'ü
  eşiğin öbür yanında; mercek değerleri ve derinlik haritası aynı.
- **Sonuç:** Python başvurusuna göre yüz köşeleri ortalama 0,04 mm (fotoğraf) / 0,06 mm
  (derinlikle) farklı, en çok 0,21 mm. Doku ortalama 1,4/255 (fotoğraf) / 0,8/255 (derinlikle)
  farklı; teksellerin %1,3–1,5'i 8'den fazla ayrışıyor (kenarlar).
- Fotoğraflar iPhone'da çekilmiş bir oturumun dosyaları; Android kamerasıyla çekim henüz yok.

### Android'de normal modeli (ONNX Runtime, Galaxy A56)

`NormalModel.kt` DAViD'i ONNX Runtime'ın Android paketiyle
(`com.microsoft.onnxruntime:onnxruntime-android` 1.32.0) çalıştırır; adımlar Mac
(`avatarproto/normals.py`) ve iPhone (`estimateNormals`) ile aynıdır. Model dosyası
(`david_normal_vitb16_384.onnx`, 449 MB) APK'nın içinde **değil**; uygulama klasörüne
kopyalanır, orada yoksa akış normalsiz çalışır.

```bash
adb push assets/models/david_normal_vitb16_384.onnx /sdcard/Android/data/com.emrehan.avatarproto/files/
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --es process capture --ez nodepth true"
# --ez nonormals true: normalsiz; --ei threads 4, --es provider cpu|xnnpack|nnapi: modelin çalışma biçimi
python tools/compare_device.py ~/Desktop/blendshape out/android/capture_normal/device_fit.pack
```

Aynı çekim, yalnızca fotoğraf + normaller, Galaxy A56:

| Adım | Galaxy A56 | iPhone 13 (Core ML) |
|---|---|---|
| Normal modelini yükleme | 0,8 sn | (uygulama açılışında) |
| Yüzey normalleri (3 fotoğraf) | **8,4 sn** (fotoğraf başına 2,8 sn) | ~1,1 sn |
| Oturtma (normallerle) | 0,23 sn | 0,14 sn |
| Doku pişirme | 3,7 sn | 2,2–2,3 sn |
| **Toplam (çekim dosyalarından avatar dosyalarına)** | **15,2 sn** | ~4,8 sn |

- **Doğruluk Mac ile aynı:** telefonun normalleri Mac'inkilerden yüz cildinde ortalama
  1,0–1,4° farklı (iPhone'da 1,1–1,5° idi); oturan yüzün köşeleri Python başvurusundan
  ortalama 0,06 mm, en çok 0,27 mm farklı. Ortak C++ kodu aynı girdiyle yine bit bit aynı.
  Katsayı büyüklüğü 0,540; iPhone ve Mac'tekiyle aynı.
- **Hız işlemciden geliyor.** Model 4 iş parçacığıyla işlemcide çalışıyor. Denenen öbür
  ayarlar hızlandırmadı: 8 iş parçacığı 8,4 sn, 2 iş parçacığı 15,2 sn, XNNPACK 13,6 sn,
  NNAPI 8,4 sn (işlemcide kalıyor). iPhone'daki hız Core ML'in grafik işlemciyi/sinir
  motorunu kullanmasından geliyor; Android'de karşılığı (TFLite GPU, daha küçük girdi ya da
  küçültülmüş model) denenmedi.
- **Ölçülmeyenler:** model çalışırken bellek kullanımı ve ısınma; 449 MB'lık dosyanın
  uygulamayla nasıl dağıtılacağı (iPhone'da yarı duyarlıklı 226 MB'lık sürüm kullanılıyor).

### Android'de kamerayla çekim (`FrontCamera.kt`, `CaptureScreen.kt`)

**21 Aralık 2026'dan beri fotoğraf değil video çekilir** ("Videoyla çekim"). Bu bölüm fotoğraf çekiminin kaydıdır.

Menüdeki "Çekim yap" ön kamerayı açar (Camera2; yeni bağımlılık yok) ve iPhone
uygulamasıyla aynı üç adımı ister: ön, ~35° sol, ~35° sağ. Her çekim kameranın en büyük 4:3
fotoğrafı olarak, iPhone'unkiyle aynı adlarla ve aynı kayıt dosyasıyla
(`01_on.jpg` + `01_on.json`, derinliksiz) uygulama klasöründeki yeni bir
`capture_<tarih>_<saat>` klasörüne yazılır. "Avatarı oluştur" o klasörü yukarıdaki akıştan
geçirir; "Avatarı göster" sonucu canlı çizer. Klasör Mac'e alınırsa Mac akışı da okur
(`run.py --capture`).

```bash
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --ei capture 1"       # doğrudan çekim ekranı
adb pull /sdcard/Android/data/com.emrehan.avatarproto/files/capture_<tarih>_<saat> out/android/
```

- **Mercek değerleri:** telefon kendi kalibrasyonunu bildiriyorsa
  (`LENS_INTRINSIC_CALIBRATION`, optik merkez sensörün ortasına yakınsa) o kullanılır;
  bildirmiyorsa odak uzaklığı ve sensör boyutundan hesaplanır. Hangisinin kullanıldığı kayıt
  dosyasına yazılır (`intrinsicsSource`). **Galaxy A56 kalibrasyon bildirmiyor**; ön kamerası
  için hesap 3,18 mm odak ve 4,48 mm sensör genişliğinden 4000 pikselde ~2840 px odak
  (yatayda ~70°) veriyor. Bu değerin doğruluğu ölçülmedi.
- **Yön:** fotoğraf sensörün kendi yönünde saklanır, nasıl çevrileceği etiketle yazılır;
  önizleme ayna gibi görünür, kaydedilen fotoğraf aynalanmaz.
- **Sınananlar:** emülatörde (sanal ön kamera) önizleme, üç çekim, kayıt dosyaları, yön
  etiketi ve "Avatarı oluştur"a geçiş çalıştı (sanal sahnede yüz olmadığı için akış beklendiği
  gibi "yüz bulunamadı" dedi). Galaxy A56'da uygulama menüsüyle açılıyor.
- **Canlı yönlendirme yok:** çekim sırasında baş açısı ve yüzün kadrajda olması denetlenmiyor;
  iPhone uygulamasında da yok.

**Galaxy A56'nın kendi kamerasıyla ilk gerçek çekim (1 kişi, 3 Aralık 2026).** Kullanıcı
uygulamada beş fotoğraf çekti (üç adım + iki ek ön çekim, 4000×3000), avatarı telefonda
oluşturdu, canlı görünüme baktı ve "düzgün görünüyor" dedi.

| Adım (5 fotoğraf) | Galaxy A56 |
|---|---|
| Fotoğrafları açma, yüz noktaları, cilt maskesi | 2,0 sn |
| Normal modeli (yükleme + 5 fotoğraf) | 0,7 + 14,1 sn |
| Oturtma (normallerle) | 0,32 sn |
| Doku pişirme | 4,3 sn |
| **Toplam** | **22,1 sn** |

- **Telefon ile Mac aynı fotoğraflardan aynı sonucu üretiyor:** yüz noktaları ortalama
  0,4–0,6 px (yüz 590–765 px), normaller 0,9–1,4°, yüz köşeleri ortalama 0,04 mm (en çok
  0,14 mm), doku ortalama 1,1/255 farklı; ortak C++ kodu aynı girdiyle bit bit aynı.
  Yüzün gerçek şekline göre doğruluk ölçülemiyor (tarama yok).
- **Bulgu ve düzeltme: doku fotoğraflardan daha turuncu çıkıyordu.** Fotoğraflarda cilt
  ortalaması (171, 122, 96) iken dokunun ten rengi (192, 127, 72) idi. Neden doku
  pişirmedeki renk eşitleme adımıydı: bütün fotoğraflar "en çok alanı kaplayan" fotoğrafa
  kanal kanal eşitleniyordu ve bu çekimde o fotoğraf bir yan çekimdi (sağ); yüzün o yanı
  daha sıcak ışık almış, öbür fotoğraflar kırmızıda ×1,09–1,23, mavide ×0,66–0,84 ile ona
  çekiliyordu. Kamera kaynaklı değildi: beş fotoğrafın cilt rengi birbirine çok yakın.
  **Artık başvuru, yüze en dik bakan (ön) fotoğraf** (`core/src/texture.cpp` ve
  `avatarproto/texture.py`, ikisi yine birebir aynı sonucu veriyor). Yeni ten rengi
  (174, 127, 88). Aynı adım iPhone çekiminde dokuyu hafif soğuğa çekiyordu; orada ten rengi
  (182, 142, 110) → (191, 144, 99) oldu (ön fotoğrafta cilt 173, 129, 98).
  Kullanıcı 4 Aralık'ta Galaxy A56'da yeni rengi "düzgün" buldu. Aynı gün düzeltmeli uygulama
  iPhone 13'e kuruldu ve avatar kayıtlı çekimden telefonda yeniden üretildi (5,9 sn; dokunun
  ortalaması 178, 139, 110 → 186, 139, 98; `out/device/renk_duzeltme/`); kullanıcı iPhone'daki
  yeni rengi de "düzgün" buldu.
  Önce/sonra: `out/android/texture_before_after.jpg`. Bu belgede daha önce verilen doku
  karşılaştırma sayıları (telefon–Mac farkları) eski başvuruyla ölçüldü; iki taraf aynı kodu
  kullandığı için farklar değişmez, ama dokuların kendisi artık farklı.
- Çekimde kullanıcı telefona yukarıdan bakıyor (telefon göz hizasının altında, gözler
  aşağıda); uygulama bunu denetlemiyor.
- Bu denemede kendi kendini sınamanın, çekimden üretilen avatarın üstüne yazdığı görüldü;
  sınama artık kendi klasörüne (`avatar_selftest`) yazıyor.

### Android'de sesle sürüş (ortak C++ kodu, 4 Aralık 2026)

Ses → mel → model → blendshape zinciri artık **ortak C++ kodunda** (`core/src/speech.cpp`,
arayüz `core/include/avatar_core_speech.h`); başka kütüphane gerektirmez ve Mac'te de çalışır.
Asıl uygulamaya dokunulmadı.

| Adım | Neyin karşılığı |
|---|---|
| WAV okuma, 16 kHz'e çevirme | iOS'ta sistemin dönüştürücüsü (burada pencereli sinc) |
| Mel spektrogramı (80 bant, 12,5 ms adım) | asıl uygulamanın `MelSpectromConverter.swift` dosyası, adım adım |
| Video karesi başına 16 mel karelik pencere | `AudioProcessor.chunkMelForFPS` |
| Ses modeli | Core ML modelinin adımları (5 evrişim + 3 doğrusal katman), ağırlıklar aynı |
| Avatar şekillerine eşleme, çene kazancı, sınır, yumuşatma, M/B/P | `ios-capture/Sources/SpeechDriver.swift` içindeki eski Swift yolu |

**Model.** Modelin tek biçimi Core ML dosyası (`mel2blendshape.mlpackage`) ve Core ML
Android'de çalışmaz. Ağ küçük ve sade olduğu için başka bir çalıştırıcıya dönüştürmek yerine
ağırlıkları dosyadan çıkarılıyor ve aynı adımları C++ kodu kendisi çalıştırıyor:

```bash
.venv-convert/bin/python tools/export_speech_model.py --check    # ilk ağ (2,0 MB, 23 adım, 499 bin ağırlık); bugünkü ağ: "Yeni konuşma modeli: tcb3"
./core/build.sh                                                  # core/build/speech_cli (Mac)
R=ios-capture/Resources
./core/build/speech_cli assets/core/speech_model.pack $R/01_Chirp3-HD-Leda.wav $R/blendshapes.txt out/speech/01_cpp.pack $R/01_Chirp3-HD-Leda.closures.json $R/rig.txt config/speech_model.txt
.venv/bin/python tools/compare_speech.py out/speech/01_cpp.pack out/device/speech_01.json out/device/speech_01_mac.json
```

**Doğrulama** (klip `01_Chirp3-HD-Leda`, 8,2 sn, 16 kHz):

| Karşılaştırma | Ortalama fark | En büyük fark |
|---|---|---|
| Modelin adımları ↔ Core ML (Mac, işlemci), 20 rastgele girdi | — | 0,0016 |
| C++ (Mac) ↔ iPhone 13, model çıktısı | 0,00006 | 0,0026 |
| C++ (Mac) ↔ iPhone 13, kazanç + sınır + yumuşatma + M/B/P sonrası | 0,00004 | 0,0022 |
| C++ (Mac) ↔ Mac'teki Swift aracı (`tools/wav2blend`), model çıktısı | 0,00005 | 0,0022 |
| C++ (Android emülatörü) ↔ C++ (Mac), avatar ağırlıkları | 0,000000003 | 0,0000001 |

Bu, iPhone ile Mac'teki Swift aracı arasındaki farkla aynı düzeyde (0,00006 / 0,003).
Sayılar klibin ilk 234 karesi için; son kareler ayrı:

- **Klibin sonu farklı, bilerek.** Asıl uygulamanın kodu sesi 16 kHz'e yeniden yazarken son
  tamamlanmamış 4096 örneklik bloğu atıyor (bu klipte 131 755 → 131 072 örnek, yani son
  43 ms). C++ kodu klibin tamamını kullanır: 242 yerine 243 kare üretir ve son 8 karede
  fark en çok 0,013'e çıkar.
- **16 kHz olmayan klipler.** Aynı klibin 48 kHz ve 22,05 kHz (stereo, float) hâlleriyle
  denendi. C++ kodu 16 kHz'e kendi süzgeciyle çevirir, iOS sistemin dönüştürücüsüyle; sonuç
  örnek örnek aynı olmaz: aynı dosyada Swift aracına göre ortalama 0,0006–0,0009, en çok
  0,05–0,07 fark. 16 kHz asıl klibe göre ise C++ ortalama 0,0005 (en çok 0,04), Swift aracı
  ortalama 0,0010–0,0011 (en çok 0,09–0,11) ayrışıyor; yani model yeniden örneklemeye duyarlı
  ve C++ kodu bu konuda daha kötü değil. TTS klipleri 16 kHz üretilirse sorun hiç doğmaz.
- **Süre:** Mac'te mel 8 ms + model 38 ms (243 kare, 4 iş parçacığı); emülatörde 13–39 ms +
  53–192 ms. iPhone 13'te Core ML ile aynı klip 8 ms + 337 ms sürüyordu. **Gerçek Android
  telefonda ölçülmedi.**

**Uygulamada.** Menüde "Avatarı konuştur" → ses seçilir → avatar klibi konuşur; ekrana
dokununca klip yeniden çalar, klip bitince yüz dinlenir. Pakette iki örnek ses var; uygulama
klasörüne kopyalanan her `.wav` (yanında varsa `<ad>.closures.json` ile) listede çıkar.
Ses `SpeechPlayback.kt` içinde bellekten çalınır (`AudioTrack`); gösterilen kare, ses
sisteminin bildirdiği "hangi örnek ne zaman hoparlörden çıktı" bilgisinden bulunur
(`kare = ⌊t · 30⌋`, iOS'taki gibi), yani telefonun ses gecikmesi hesaptan düşülmüş olur.

```bash
adb shell "am start -n com.emrehan.avatarproto/.MainActivity --es speech 01_Chirp3-HD-Leda --ef volume 0"   # sessiz çalar
adb pull /sdcard/Android/data/com.emrehan.avatarproto/files/speech_take.pack out/android/speech/01_telefon.pack
.venv/bin/python tools/compare_speech.py out/android/speech/01_telefon.pack out/device/speech_01.json
```

Günlükte (`adb logcat -s AvatarProto`) saniyede bir `SPEECH heard 4.167 s, frame 125 of 243`
satırı çıkar: sesin neresinde olunduğu ve o an gösterilen kare.

**Sınırları:**

- **Yalnızca emülatörde çalıştırıldı** (4 Aralık'ta telefon bağlı değildi), ses kapalı.
  Ağırlıklar Mac'tekiyle aynı, avatar çiziliyor, kare sesin zamanını izliyor, dokunma
  klibi yeniden başlatıyor. Emülatör saniyede 2–3 kare çizdiği için görüntünün akıcılığı
  ve sesle eşzamanlılığı orada değerlendirilemez.
- **Gerçek telefonda görülmedi ve dinlenmedi:** süre, sesin kendisi ve dudak–ses
  eşzamanlılığı Galaxy A56'da denenmeli.
- Emülatörde sesin saati 8 saniyede toplam yaklaşık 0,5 sn duraksadı (kare de onunla
  birlikte bekledi); bunun emülatörün ses çıkışından kaynaklandığını varsayıyorum,
  doğrulanmadı.
- iPhone uygulaması da aynı gün bu ortak koda geçirildi (yukarıda "Blendshape kontrol
  API'si"); Android'de yüzün ağırlıkları da artık aynı ortak kontrolcüden geliyor.

### Android uygulamasının arayüzü (4 Aralık 2026)

iPhone uygulamasındaki dört ekranlık akışın aynısı (düğme listesi ve metin günlüğü yerine).
Uygulamada görsel kaynak dosyası yok; ekranlar Kotlin'de görünüm sınıflarıyla kurulur
(Compose ya da yeni bir kütüphane eklenmedi).

| Ekran | Dosya | iPhone'daki karşılığı |
|---|---|---|
| Ortak görünüm parçaları (renkler, düğmeler, simgeler, biçimleme) | `ui/Ui.kt` | `Theme.swift` |
| Avatar kitaplığı | `AvatarLibrary.kt` | `AvatarLibrary.swift` |
| Ana ekran | `HomeScreen.kt` | `HomeScreen.swift` |
| Yönlendirmeli video çekimi (21 Aralık) | `CaptureScreen.kt` (`ScanOverlay`), `FilmCamera.kt`, `VideoFrames.kt`, `VideoReader.kt` | `CaptureScreen.swift` (`ScanRing`), `FilmCamera.swift`, `VideoFrames.swift` |
| Oluşturma ilerlemesi | `ProcessingScreen.kt` | `ProcessingScreen.swift` |
| Konuşan avatar | `SpeakingScreen.kt` | `SpeakingScreen.swift` |
| Ekranlar arası geçiş, Mac'ten denetim anahtarları, geliştirici ekranı | `MainActivity.kt` | `ContentView.swift`, `TrueDepthCaptureApp.swift` |

iPhone'dakinden farklı olanlar:

- **Avatarın yeri değişti.** Eskiden tek avatar `<uygulama klasörü>/avatar` içinde durur ve
  her çekimde üstüne yazılırdı. Artık her avatar kendi çekim klasöründe
  (`capture_…/avatar/`, küçük resmi `thumb.png`). Eski tek avatar, ilk açılışta avatarı
  olmayan en yeni çekimin içine taşınır (o çekimden üretilmiş olduğu varsayılarak).
- **Canlı yönlendirme MediaPipe ile.** Ekrandaki kamera önizlemesi saniyede yaklaşık sekiz
  kez küçük bir resme kopyalanır (240×320) ve MediaPipe'ın yüz noktaları bulunur; baş açıları
  noktaların derinlikteki konumundan hesaplanır (göz dış köşeleri arası → sapma; alın–çene
  → yukarı/aşağı). Resim ekranda göründüğü hâliyle alındığı için "sağa dönük" ekranın sağı
  demektir; halkanın dolan yanı telefonun önizlemeyi ayna gibi gösterip göstermemesine bağlı değildir.
- **Eşikler ayrı ayarlandı** (MediaPipe'ın okuduğu değerlere göre): ön görünüm için sapma en
  çok 8°, yan görünüm için 28°–50° (7 Aralık'ta 24°–50° yapıldı; ölçümü "Android'i iPhone ile
  eşitleme" bölümünde). Kayıtlı sekiz fotoğrafta bu hesap ön çekimlerde 1–2°,
  yan çekimlerde 20°–27° okudu; yani eski yan çekimler (istenen ~35° yerine daha az
  dönülmüş) bu eşiği geçmezdi.
- **Adımlar üç tane:** fotoğrafların incelenmesi (yüz noktaları, cilt maskesi, varsa
  normaller; fotoğraf fotoğraf), yüz şekli ve cilt dokusu (ortak C++ kodu, tek çağrı),
  avatarın küçük resmi.
- Dar ve uzun görünümde kameranın geri çekilmesi ortak çizicide (`avatar::composeJob`).

**Mac'ten denetim anahtarları** (`MainActivity.kt` başındaki açıklamada): `--ei capture 1`,
`--es process <çekim>`, `--es speech <klip> [--ef volume 0]`, `--ei selftest 1`, `--ei live 1`,
`--ei perf 180` ve yeni `--es guidetest <klasör>` (yönlendirmenin yüz ölçümünü klasördeki
fotoğraflarda çalıştırır).

**Emülatörde görülenler** (`medium_phone`, ekran görüntüleri `out/android/arayuz/`):

- Ana ekran: canlı avatar, tarih, "…" menüsü, iki düğme, iki avatarlı "Avatarlarım" sırası;
  eski tek avatarın çekim klasörüne taşınması ve küçük resimlerin çizilmesi.
- Çekim ekranı: dairesel önizleme, halka, yönerge; canlı ölçüm çalışıyor (sanal sahnede yüz
  olmadığı için "yüz yok"); "Elle çek" ile ön görünüm alınınca halkanın üst ve alt bölümü
  yeşile döndü ve yönerge ilerledi.
- `guidetest`: kayıtlı A56 fotoğraflarında sapma 1,7° / 27,8° / −25,5°, yüz yüksekliği 0,48
  (Mac'teki ayarla aynı).
- Oluşturma: kayıtlı A56 fotoğraflarından avatar üretildi ve ekran konuşan avatara geçti
  (emülatörde 181 sn; telefonda ölçülmedi).
- Konuşan avatar: sessiz oynatma, süre ve ilerleme, duraklatma simgesi; dar ekranda başın
  tamamı kadrajda.

**Görülmeyenler:**

- **Gerçek telefonda hiçbir ekran görülmedi** (Galaxy A56 4 Aralık'ta elde değildi). 7 Aralık'ta
  A56'da oluşturma, konuşan avatar, akış, video sayfası ve filtreler kamera açılmadan görüldü
  (aşağıdaki "Android'i iPhone ile eşitleme" bölümü); ana ekran ve çekim ekranı hâlâ görülmedi.
- **Otomatik çekim Android'de gerçek bir yüzle hiç çalışmadı:** bekleme süresi, "sabit
  durma" eşikleri, açı eşikleri ve halkanın dolan yanı telefonda denenmeli.
- Hata ekranı, "hiç avatar yok" ekranı, silme onayı, sahne değiştirme, duraklat/sürdür ve
  koyu tema yazıldı ama çalışırken görülmedi.
- Emülatör avatarı çok geç çiziyor (bir dakikaya yakın); telefondaki süre bilinmiyor.

Arayüz değişikliğinden önceki Kotlin kaynaklarının bir kopyası
`out/backup/android-kotlin-20261204-arayuz-oncesi/` altında.

**Derleme notu.** Filament'in hazır Android kütüphaneleri clang 21 ile derlenmiş; bu Mac'te
kurulu NDK'lar en çok clang 20 içeriyor ve bağlama tek bir eksik simgeyle (`std::__hash_memory`)
başarısız oluyordu. `app/src/main/cpp/libcxx_shim.cpp` bu işlevi sağlar. Temiz çözüm clang 21
tabanlı bir NDK kurup bu dosyayı silmektir.

**Android'de henüz olmayanlar:** çekim kılavuzunun ve canlı aynanın gerçek yüzle denenmesi, daha
hızlı ya da daha küçük bir normal modeli ve 449 MB'lık model dosyasının dağıtımı. Android
telefonlarda derinlik sensörü olmadığı için yalnızca fotoğraf yolu kullanılacak.

### Android'i iPhone ile eşitleme (Galaxy A56, 7 Aralık 2026)

4–7 Aralık arasında iPhone uygulamasına eklenenlerin Android karşılıkları yazıldı ve Galaxy A56'da
(SM-A566B, Android 15) önce **kamera açılmadan** denendi; bu bölüm o denemeleri anlatır. Çekim
kılavuzu ve canlı ayna aynı gün sonra kullanıcının onayıyla gerçek yüzle de denendi: aşağıda
"denenmedi" diye yazılanların sonucu bir sonraki bölümdedir ("Android'de kamerayla denemeler").

| Ne | Android'deki yeri | A56'da nasıl doğrulandı |
|---|---|---|
| Ortak çizicideki değişiklikler: ön dişlerin aydınlatılması, dinlenen dudakların kapanması, gözlerin fotoğraftan alınması, kirpikler ve kapak gölgesi | kod ortak (`filament_renderer/`, `core/`); yalnızca dosyalar APK'ya girdi | `--es process capture_20261204_140429`: avatar 18,5 sn'de oluştu, konuşma ekranı açıldı (kahverengi irisler ve kirpik çizgisi ekran görüntüsünde) |
| Canlı katman: dinlenen yüzün ölçülmesi, kaş kazançları, dudak mührü, kaş yüksekliklerinin resimden ölçülmesi, sakin yüzde dinlenmenin yenilenmesi, "Nötrle", "Hareketi kaydet" | `LiveFace.kt`, `AvatarView.kt`, `native.cpp` (`setFaceLiveTable`, `setFaceLiveBrows`, `browHeights`, `restingValue`) | yalnızca `--es livetest`: kayıtlı beş fotoğrafın her birinde 52 değer ve dört kaş yüksekliği ölçüldü. **Canlı yüzle denenmedi** |
| Parça parça gelen ses (akış) | `SpeechStream.kt` (`SpeechStream`, `StreamPlayback`, `ClipStreamer`), `AvatarView.setStream` | sessiz oynatmada: ilk ses ilk parçadan 0,25 sn sonra, hiç bekleme yok, en yavaş parça 18 ms'de kareye döndü; `--ez stall true` ile gönderim 1,5 sn durdurulunca bir kez bekledi ve 8,23 sn'nin tamamını bitirdi |
| Konuşmayı video dosyası yapma | `VideoExport.kt`, `ExportSheet.kt`, `native.cpp` (`createOffscreenRenderer`, `drawFrameYuv`) | 1080×1920, 8,4 sn'lik video 24,6 sn'de (çizim 16,0 sn, kodlama 8,6 sn), 8,3 MB; dosya Mac'te sayısal olarak doğrulandı (aşağıda) |
| Filtreler: blendshape noktaları, tüm değerler, yalnız şekil | `FaceOverlayView.kt`, `native.cpp` (`anchors`); "yalnız şekil" artık ortak çizicide bir iş satırı (`clay 1`) | ses kipinde iki ekran görüntüsü (`--es overlay points`, `--es overlay values --ez clay true`): noktalar yüzün doğru yerlerinde, tablo 55 değeri gösteriyor |
| Çekim kılavuzu: yan çekimde istenen dönüş | `FaceGuide.kt`, `CaptureScreen.kt` | kayıtlı fotoğraflarda ölçüldü (aşağıda). **Yüzle denenmedi** |
| Küçük resimlerin yeniden çizilmesi | `--ei thumbs 1` (`MainActivity.redrawThumbnails`) | telefondaki tek avatarın resmi 0,9 sn'de kirpikli hâliyle çizildi |

**Hız (kirpikler ve kapak gölgesiyle).** `--ei perf 60`, ekranda 1080×2340, 60 sn: ortalama
36,5 kare/sn, en düşük 33, 30'un altında geçen saniye yok, en uzun boşluk 67 ms; ısı "hafif",
bellek en çok 617 MB. 3 Aralık'ta (kirpikler yokken, 3 dakikada) ortalama 43 idi; fark bu ölçümle
kirpiklere mal edilemez (süre ve telefonun o anki durumu farklı; ölçüm sırasında telefon şarjdaydı),
ama 30 kare/sn hedefinin payı daraldı.

**Çekimden avatara (telefonda, bugünkü kodla).** Toplam 18,5 sn: modellerin yüklenmesi 0,34 +
normal modeli 1,29, yüz noktaları 0,11, cilt maskesi 0,82, normaller 8,77, oturtma 0,22, doku 4,57 sn
(3 fotoğraf, derinlik yok, normal modeli işlemcide). 3 Aralık'taki ölçüm 15,2 sn idi.

**Canlı katman.** iPhone'daki `LiveFace.swift`'in karşılığıdır; ölçümü ARKit değil MediaPipe yapar
(küçük önizlemenin 480×640 kopyası, video kipinde). Dinlenme ölçümü, kazançlar
(`browInnerUp` 1,95; `browOuterUp`, `browDown` 1,46) ve dudak mührü tablosu iPhone'dakilerin
aynısıdır; ortak kod hem ARKit'in (`_L`) hem MediaPipe'ın (`Left`) adlarını tanır. Kayıtlar
`<uygulama klasörü>/Kayitlar/canli_…/` altına yazılır (ham değerler, avatarın değerleri, kaş
ölçümleri, 478 nokta ve küçük resimler; yalnızca telefonda durur). Bilinmeyenler: MediaPipe'ın
değerleri ARKit'inkilerle aynı ölçekte değildir, dolayısıyla **kopyalanan kazançların ve mührün bu
telefonda doğru olduğu gösterilmedi**; sakin yüz eşiği (0,12) MediaPipe'ın titreşimine göre
ayarlanmadı; yön (hangi kaş, hangi göz) ve saniyedeki ölçüm sayısı görülmedi.

**Akış.** Ses `AudioTrack` ile akış kipinde çalınır; gelen ses uygulamada tutulur ve ses
sistemine azar azar verilir (çeyrek saniyelik tampon), böylece bekleme hemen başlar. Duyulan an
ses sisteminin kendi zaman damgalarından okunur. Kareler ortak koddan gelir; akışla toplu işlemenin
aynı kareleri verdiği ortak kodun sınamasında gösterilmiştir, telefonda ayrıca karşılaştırılmadı.
Ses kulakla dinlenmedi (denemeler sessizdi).

**Video.** Her kare ekran dışında çizilir, C++ tarafında YUV 4:2:0'a (BT.709, video aralığı)
çevrilip `MediaCodec`'in H.264 kodlayıcısına verilir; ses AAC'ye kodlanır, ikisi `MediaMuxer` ile
`.mp4` olur. Dosya `<uygulama klasörü>/Videolar/` altına yazılır; "Galeriye kaydet" ve "Paylaş"
bir kopyasını telefonun videoları arasına (`Movies/Avatar Prototip`) koyar (uygulamada dosya
paylaşım sağlayıcısı yok, başka uygulamalara o kopya verilir). Çizim sürerken ekrandaki avatar
çekilir, yerinde küçük resmi durur; uygulama arka plana alınırsa video yarıda bırakılır.

- *Dosyanın denetimi (Mac, ffmpeg):* H.264 High, 1080×1920, 30 kare/sn, 252 kare; AAC-LC, tek
  kanal, 16 kHz. Dosyadan çözülen 0, 4, 64 ve 154. kareler telefonda çizilip saklanan aynı karelerle
  karşılaştırıldı: ortalama fark 255'te 2,0–2,2, yüzde 99'luk dilim 5–7.
- *Ses gecikmesi:* A56'nın AAC kodlayıcısı sesi dosyaya 2048 örnek (16 kHz'te 128 ms) geç koyuyor
  ve dosya bunu belirtmiyor; ilk denemede dosyadaki ses klibin 128,0 ms gerisindeydi, yani dudaklar
  sesten önce oynuyordu. Düzeltme: gecikme her videoda ölçülür (kodlanan ses yeniden çözülüp kliple
  üst üste konur), video o kadarını örten sayıda dinlenen yüz karesiyle (30 kare/sn'de 4) başlar,
  sese de ikisini tam buluşturan sessizlik (85 örnek) eklenir. Sonra: dosyadaki ses klibin 133,31 ms
  gerisinde, görüntüde konuşma 133,33 ms'de başlıyor. iPhone'da bu yoktur (orada yazıcı gecikmeyi
  kendisi giderir); Android videosu bu yüzden 4 kare uzundur.
- *iPhone'dan farklar:* aynı klip iPhone 13'te 5,5 sn'de, A56'da 24,6 sn'de hazırlanıyor (kare
  başına çizim ve geri okuma 64 ms). Kare biçimi 1080×1080 iken 15,9 sn.
- *Denenmeyenler:* "Paylaş" ve "Galeriye kaydet" düğmelerine basılmadı; yatay biçim, vazgeçme,
  arka plana alma ve hata ekranı çalışırken görülmedi; ses kulakla dinlenmedi; gecikme ölçümü
  yalnızca bu telefonda ve bu klipte görüldü (ölçülemezse 2048 örnek varsayılır).

**Çekim kılavuzu.** iPhone'un çektiği 14 oturumun fotoğrafları Android kılavuzunun ölçüsünden
(MediaPipe, 240×320) geçirildi. 28 yan fotoğrafta sapma en az 17,3°, onda birlik dilim 19,4°,
ortanca 29,0°, en çok 42,4°; 13'ü 28°'nin, 9'u 24°'nin, 5'i 22°'nin altında. Yani Android'in eski
28° sınırı, avatar üretilmiş yan fotoğrafların yarıya yakınını reddederdi ve kişiden iPhone'un
istediğinden daha çok dönmesini isterdi (iPhone'un kendi sınırı, kendi ölçüsüyle 20°, yaklaşık 23°
gerçek dönüşe denk). Sınır **24°** yapıldı (poz tutulurken 20°); üst sınır 50° (tutulurken 55°).
Ekrandaki ipucu iPhone'daki gibi: "Poz uygun olunca telefon hafifçe titrer; öylece durun, fotoğraf
kendiliğinden çekilir". Ölçülmeyen: MediaPipe'ın duran bir başta ne kadar oynadığı; "sabit durma"
eşikleri (4°, 0,03, 0,04) bu yüzden değişmedi. Bunu ölçmek için `--ei capture 1 --ez guidelog true`
her ölçümü günlüğe yazar (`GUIDEALL` satırları).

**Ekran.** Konuşan avatar ekranı iPhone'daki düzene geldi: üstte geri ve "yeni çekim" simgeleri ile
sahneler, sağda filtre düğmesi; ses panelinde "Ses seç" (klipler ve "Parça parça gelsin (akış)"
anahtarı), oynat/duraklat (akışta durdur), "Video"; canlı panelde "Nötrle" ve "Hareketi kaydet".
Uygulama ekrandan ayrılınca canlı kipte kamera bırakılır.

**Mac'ten denetim anahtarları (yeni):** `--es speech <klip> --ez stream true [--ez stall true]`,
`--es speech <klip> --es video dikey|kare|yatay [--es videoframes 0,4,64]`,
`--es overlay points|values`, `--ez clay true`, `--es livetest <klasör>`, `--ei thumbs 1`,
`--ez guidelog true`. Kamera açanlar `--ei capture 1`, `--ei mirror 1` (`mirrorpictures` verilmezse)
ve `--es cameratest`'tir.

### Android'de kamerayla denemeler ve çıkan dört düzeltme (Galaxy A56, 7 Aralık 2026)

Kullanıcının onayıyla kamera beş kez açıldı: çekim kılavuzu ve canlı ayna ilk kez gerçek bir yüzle
denendi. Çekimler ve kayıtlar yalnızca telefonda ve git'e girmeyen `out/android/a56_7aralik/` altında durur.

| Bulgu (ilk deneme) | Neden | Düzeltme | Sonra |
|---|---|---|---|
| Ayna saniyede 12 ölçüm yapıyor | kamera oturumu çekim ekranınınkiydi: büyük önizleme, 4000×3000 JPEG çıkışı ve her ölçüm için önizlemenin kopyalanması (`PixelCopy`) | aynaya hafif bir oturum: 640×480 önizleme + 640×480 ham resim (`FrontCamera.openLive`); resim Kotlin'de döndürülüp aynalanır | 29,8 ölçüm/sn; resmi almak 7–9 ms, ölçmek yaklaşık 20 ms |
| Avatar saniyede 13 kare çiziliyor | (a) kamera açıkken bu telefonun ekran kartı bizim işimizin 3,4'te birini yapıyor; (b) blendshape'lerin ekran kartında uygulanması karenin yarısına mal oluyordu | blendshape'ler artık işlemcide uygulanıyor (ortak çizici) | kamera açıkken 68 sn'de ortalama 38,5 kare/sn (en düşük 34); kamerasız 80 |
| Göz kırpınca avatarın gözü kapanmıyor | MediaPipe kapalı göz için 1 değil 0,5–0,83 veriyor | göz kapağına, dinlenme değerine göre hesaplanan bir kazanç; ortak kod kapağı 1'de durdurur | kayıttaki kırpmalar avatarda 0,91–1,00 |
| Her kare ekrana yaklaşık 0,65 sn geç çıkıyor | çizim istekleri ekran kartının bitirebildiğinden hızlı geliyor ve sırada birikiyordu | sırada en çok bir kare (`Renderer::setFramesAhead`) | 29 ms, aynı hızda (kamera açıkken 62 ms) |

**Çekim kılavuzu, gerçek yüzle.** Üç fotoğraf da kendiliğinden çekildi; yan fotoğraflar 32° ve 33°
dönüşte alındı; avatar telefonda 17,41 sn'de oluştu (modeller 0,21, normal modeli 1,19, fotoğraflar
0,24, yüz noktaları 0,09, cilt maskesi 0,81, normaller 8,61, oturtma 0,22, doku 4,07 sn). `GUIDEALL`
satırlarından, baş dururken ölçümün oynaması: sapma en çok 1,3°, eğim 1,9°, yatış 0,7°, yüz boyu
0,004, yüz merkezi 0,005. "Sabit durma" eşikleri (4°, 0,03, 0,04) bunun 2–8 katı olduğu için
değişmedi; üç fotoğraf da baş durduktan en az 0,4 sn sonra çekildi ve net. Görülmeyenler: kişi
kendiliğinden 32–33° döndüğü için 24° sınırının yeterli olup olmadığı sınanmadı; istenen 10 sn'lik
kıpırtısız duruş yapılmadı (oynama, çekim sırasındaki kısa duruşlardan ölçüldü).

**Kameranın çizime maliyeti.** Hafif oturum ölçümü hızlandırdı ama çizimi düzeltmedi (11–19 kare/sn).
Kayıtlı resimler ölçülürken kameranın kendisi çeşitli biçimlerde açılıp resimleri atıldı
(`--es cameratest`, her biri 12 sn):

| Kamera | Avatarın çizimi |
|---|---|
| kapalı | 37,6 kare/sn |
| önizleme + ham resimler | 11,1 |
| yalnızca ham resimler | 11,1 |
| yalnızca önizleme | 11,6 |
| ikisi, saniyede 15 kare | 11,9 |
| ikisi, hafif çizim kademesiyle | 14,7 |

Kameranın nasıl açıldığı fark etmiyor. `dumpsys gpu --gpuwork` sayaçlarına göre ekran kartını
yalnızca uygulamamız ve sistem kullanıyor (kamera servisi kullanmıyor), ekran bütün katmanları
donanımda birleştiriyor; yine de kamera açıkken aynı iş 3,4 kat yavaş bitiyor. Uygulamadan
değiştirilemeyen bir telefon davranışı olarak kaldı; elenenler: MediaPipe'ın işlemci yükü (kamerasız,
ölçüm sürerken 40,4 kare/sn), MediaPipe'ı ekran kartında çalıştırmak (daha kötü: 38,9 kare/sn ama
saniyede 11 ölçüm), önizleme boyutu ve kare hızı.

**Blendshape'ler işlemcide.** Filament, ağırlığı sıfır olmayan her şekli her köşe için ve her çizim
geçişinde (gölge haritası, derinlik, renk) ekran kartında topluyordu; izleyici de ses modeli de
51 şeklin neredeyse hepsine küçük bir ağırlık verir. Tam ekranda (1080×2340, kamerasız) şekiller
açıkken 45,9, hepsi sıfırken 82,8 kare/sn ölçüldü. Çizici artık şekilleri kendisi toplar: her şeklin
yalnızca oynattığı köşeler saklanır, ağırlıklar değiştiğinde yeni konumlar hesaplanıp köşe tamponuna
yazılır (`avatar_renderer.cpp`, `Moves`, `move`); Filament'in şekil tamponu kullanılmıyor.

| A56, tam ekran, kamerasız | Önce | Sonra |
|---|---|---|
| Tam görünüm | 45,9 kare/sn | 83,8 (en düşük 81) |
| MSAA'sız + PCF gölge (hafif kademe) | 57,0 | 117,5 (ekran 120'de sınırlıyor) |
| Yalnızca PCF gölge | – | 100,0 |
| Yalnızca MSAA'sız | – | 105,3 |
| Konuşan avatar ekranında kayıtlı resimlerle ayna | 34–38 | 81–92 |

Mac'te dört sınama karesi (768×768) eski yolla piksel piksel aynı çıktı (en büyük fark 0). Kod ortak
olduğu için iPhone da artık böyle çiziyor. iPhone 13'te aynı gün kamerasız denendi (aşağıdaki
"iPhone'da doğrulama"). Ayna ayrıca, çizim iki saniye üst üste 28 kare/sn'nin altında kalırsa hafif
kademeye geçecek biçimde yazıldı (`SpeakingScreen.watchPace`); bu düzeltmeden sonra A56'da hiç
devreye girmedi, yani gerçek bir telefonda çalışırken görülmedi.

**Göz kapağı kazancı.** İlk kayıtta kırpılan göz için MediaPipe 0,48–0,68 verdi. Kazanç her göz için
dinlenme değerinden hesaplanır: `(1 − dinlenme) / max(0,52 − dinlenme, 0,12)`, en çok 4,5
(`LiveFace.lidGains`; 0,52 bu telefonda kapalı gözün ham değeri sayılır). Ortak kontrol katmanı göz
kapağını kazançtan sonra 1'de keser (`control.cpp`; öbür şekiller 1'i geçebilir). İki kaydın ham
değerlerine uygulandığında kapalı gözler 1,00 çıkıyor; göz noktalarından ölçülen kapak açıklığına
göre ortalama fark 0,06–0,12. Dördüncü denemede sabit bir kazanç (2,4) vardı ve kırpmalar avatarda
0,91–1,00 idi; ama gözler dinlenirken 0,38 verdiğinde tek göz kırpma 0,58–0,66'da kalıyordu, kazanç
bu yüzden dinlenmeye bağlandı. Bu son hâli beşinci denemede canlı yüzle denendi (aşağıda).

**Ekrana geç çıkan kareler.** Kayıtlı resimlerle çalışan aynanın ekran kaydında, tablodaki göz
kırpma değeri yükselip düştükten yaklaşık 0,45 sn sonra avatarın gözü kapanıyordu. Çizici artık
bunu ölçüyor (`Renderer::lateness`, Filament'in kare geçmişinden; günlükte `DRAW` satırları):

| Sırada en çok | İstekten ekrana | Hız (12 sn) |
|---|---|---|
| sınırsız (eski) | 620–690 ms | 81,7 kare/sn |
| 2 kare | 43 ms | 77,8 |
| 1 kare (yeni varsayılan) | 29 ms | 78,3 |

Android her yenilemede çizim istiyor (`draw(force = true)`, 3 Aralık kararı); ekran 120 kez sorar,
ekran kartı 80 kare bitirir, aradaki istekler Filament'in komut sırasında bekliyordu. Şimdi `draw`,
yeni kareye başlamadan önce bir öncekinin ekran kartına verilmesini bekler. Ekran kaydında göz
artık değerle aynı karede kapanıyor. Bu gecikme büyük olasılıkla 3 Aralık'tan beri vardı (o zaman
ölçülmedi): ekranda konuşurken dudaklar sesin gerisinde kalıyordu ve ses hiç dinlenmediği için
görülmedi. Video dosyaları etkilenmez (kareler ekran dışında tek tek çizilir). iPhone, Filament'in
"kareyi atla" tavsiyesine uyduğu için aynı sıra orada oluşmaz; iPhone 13'te ölçüldü: ekran kartı
kareyi istekten 16–22 ms sonra bitiriyor (`-perf`, `DRAW` satırları; iOS karenin ekrana çıktığı anı
bildirmiyor).
Üç dakikalık ölçüm sınırla yinelendi (`--ei perf 180`, tam görünüm, kamerasız): ortalama 83,9 kare/sn, yüzde 1'lik dilim 82, 30'un altında saniye yok; en düşük saniye 50 ve en uzun boşluk 291 ms, ikisi de ilk 30 saniyede (sonraki dilimlerde en düşük 82–83); istekten ekrana 24–31 ms; ısı "hafif"ten "orta"ya çıktı (telefon öğleden beri çalışıyordu), bellek en çok 563 MB. Sınırsız hâliyle aynı ölçüm: ortalama 79,7, en düşük 65.

**Son kamera denemesi (dördüncü).** Ayna 68 sn: ortalama 29,8 ölçüm/sn, 38,5 kare/sn çizim, en düşük
34, 30'un altında saniye yok, tam görünümle. 21,2 sn'lik kayıtta (638 ölçüm): avatarın değerleri
saniyede 38, aralıkların ortancası 26 ms, en uzunu 57 ms; baş −22°…31° döndü; avatarın değerleri
izleyicinin yaklaşık 40 ms gerisinde; resimler dik ve eskisiyle aynı yönde aynalı. Çekim ekranı da
yeni kamera koduyla açıldı (`Hazır (fotoğraf 4000×3000)`). Sıra sınırı ve dinlenmeye bağlı kapak
kazancı bu denemeden sonra eklendi.

**Beşinci kamera denemesi (sıra sınırı ve yeni kapak kazancıyla).** Ayna 81 sn: ortalama 30,0 ölçüm/sn
(en düşük 29), 38,8 kare/sn çizim (en düşük 36, en çok 41), 30'un altında saniye yok, tam görünümle;
yani sınır kamera açıkken de hızdan bir şey almıyor. Kareler istekten ortanca 62 ms sonra ekranda
(onda dokuzu 68 ms'nin altında, en çok 73 ms; ekran kartı kareyi 51 ms'de bitiriyor). Kamera açıkken
sınırsız hâlin gecikmesi hiç ölçülmedi. 33,3 sn'lik kayıtta (998 ölçüm, baş −32°…36°):

| Yüzde ne oldu | MediaPipe'ın ham değeri | Avatarın kapağı |
|---|---|---|
| Gözler açık, yüz sakin (dinlenme 0,17 ve 0,18) | 0,17–0,18 | ortalama 0,04–0,05 |
| İki göz hızlı kırpma (9 kez) | 0,61–0,84 | en çok 0,89–0,99 (50 ms'lik izleme hızlı kırpmayı biraz kırpıyor) |
| İki göz kapalı tutuldu (2 kez) | 0,52–0,65 | 1,00 |
| Yalnızca bir göz kapalı (yaklaşık 2 sn) | kapalı göz 0,50–0,57, açık göz 0,27–0,35 | kapalı göz 0,93–1,00, açık göz 0,30–0,36 |
| Yalnızca öbür göz kapalı (1,5 sn) | kapalı göz 0,66–0,73, açık göz 0,33–0,35 | kapalı göz 1,00, açık göz 0,44–0,48 |

Tek göz kırpmada kapanan göz artık tam kapanıyor (sabit kazançla 0,58–0,66'da kalıyordu). Açık kalan
göz avatarda üçte bir ile yarı arası kapanıyor: MediaPipe bir göz kapanınca öbürünün değerini de
yükseltiyor ve kazanç bunu büyütüyor. Göz noktalarına göre o göz gerçekten de kısılıyor (kapak
açıklığı ilk durumda 0,28'den 0,25'e, ikincide 0,18'e iniyor), yani ikinci durumda avatar yaklaşık
doğru, ilkinde gerçekte olandan fazla kısıyor. Düzeltilmedi. Avatarın ekranda gecikip gecikmediği
göze soruldu ama yanıt alınmadı; yukarıdaki gecikme sayaçtan okunmuştur.

**Ekrandan çıkınca donma.** Sıra sınırı denenirken görüldü, ondan bağımsız: avatar çizen bir ekrandan
(konuşan avatar, ana ekran) geri dönülünce uygulama yanıt vermiyordu. Ekran kapanırken çizim iş
parçacığı önce durduruluyor, sonra yüzey kapanırken ondan yanıt bekleniyordu (`AvatarView.shutdown`
ve `surfaceDestroyed`; işlenmiş kodda da böyleydi, ne zamandan beri olduğuna bakılmadı). Artık çizici durdurulurken
serbest bırakılıyor ve yüzey, iş parçacığının bitmesini bekliyor. Telefonda konuşan avatar ekranına
iki kez girilip geri dönüldü: ana ekran avatarıyla geliyor, donma yok.

**iPhone'da doğrulama (iPhone 13, 7 Aralık, kamerasız).** Çizicideki değişiklik ortak olduğu için
iPhone'da da denendi; önce telefonda kurulu eski sürümle, sonra yeni sürümle aynı ölçümler alındı:

| | Eski sürüm (şekiller ekran kartında) | Yeni sürüm (şekiller işlemcide) |
|---|---|---|
| Ekran dışı çizim, 1170×1560 (`-fps`, ev / dış) | 70 / 71 kare/sn | 71 / 72 |
| Ekran dışı çizim, 1170×2532 (ev) | 63 | 63 |
| Büyük başvuru resmi (`-thumbs`, 1170×1463, dinlenen yüz) | – | eskisiyle piksel piksel aynı (en büyük fark 0) |
| 3 dakika ekranda (`-perf … 180`) | 59,6 kare/sn (3 Aralık) | 59,6; en düşük saniye 52, 30'un altında saniye yok, en uzun boşluk 109 ms, ısı "nominal", bellek en çok 266 MB |

Otomatik sınamaların iPhone'luk üçü de geçti (`tests/run.py --iphone`, toplam 21/21): akış ve konuşma
ağırlıkları Mac'le aynı, 8,27 sn'lik video 5,10 sn'de hazır, dosyadaki kareler telefonun çizdikleriyle
255'te 0,8–1,3 farkla aynı. Videonun konuşan üç karesine gözle bakıldı (ağız açılıyor, kirpikler
yerinde). Yani iPhone'da görüntü ve hız değişmedi; A56'daki kazanç orada yok, çünkü iPhone'un ekran
kartı şekilleri zaten ucuza topluyordu. Görülmeyenler: hareketli bir karenin eski sürümle piksel
karşılaştırması (yalnızca dinlenen yüz karşılaştırıldı; hareketli kareler Mac'te karşılaştırılmıştı)
ve ekrandaki avatara gözle bakılması.

Canlı ayna da yeni çiziciyle denendi (kullanıcının onayıyla kamera açıldı, `-open speak -live -drawlog`,
kayıt yapılmadı): 152 sn boyunca ortalama 59,8 kare/sn çizim, en düşük saniye 48 (55'in altında tek
saniye), ekran kartı kareyi istekten ortanca 17 ms sonra bitiriyor (en çok 21 ms). İzleyicinin
değerleri bu sürede çene 0,86'ya, göz kırpma 0,96'ya, gülümseme 0,93'e çıktı, baş −20°…50° döndü;
yani ARKit ile işlemcideki şekil toplama birlikte çalışırken hız düşmüyor. Avatarın yüzü doğru
izleyip izlemediği bu denemede ölçülmedi (kayıt yok); kullanıcı deneme sırasında telefona baktı ve
sonucu uygun buldu ("bence okeydir").

**MediaPipe'ın vermedikleri.** İki kayıtta `cheekPuff` hiç yükselmedi (en çok 0,002); dudak büzme
(`mouthPucker`, `mouthFunnel`) ve ağzın yana kayması ARKit'e göre zayıf geliyor. Düzeltilmedi.
(9 Aralık'ta ölçüldü: bilerek yapılan büzme ve kayma zayıf değil, zayıf olan hafif yuvarlama ve
`mouthFunnel`; bunlar yüz noktalarından ölçülerek kısmen düzeltildi. Aşağıda, "Android aynasında
dudak yuvarlama".)

**Yeni denetim anahtarları:** `--ei mirror 1 --es mirrorpictures <klasör>` (ayna, kamera yerine kayıtlı
480×640 resimlerle; **kamerayı açmaz**), `--ei perf N --es track <klasör> [--ei trackrate 30] [--ez trackgpu true]`
(çizim sürerken ölçüm de çalışsın), `--es quality 'msaa 1;shadowtype pcf'`, `--ei ahead N` (sırada en
çok N kare; 0 sınırsız), `--ei mirror 1 --es mirrorpictures <klasör> --es cameratest both|pictures|preview|both15` (kayıtlı resimler
ölçülürken kamera da çalışır, resimleri okunmadan atılır; **kamerayı açar**).

### Android'de beş görünüm (9 Aralık 2026)

> Aynı gün iki uygulamada da üç görünüme dönüldü (aşağıda, "Üç görünüme dönüş"). Bu bölüm beş
> görünümlü çekimin nasıl taşındığını ve onunla yapılan ölçümleri kayıt olarak tutuyor.

iPhone'da 8 Aralık'ta beş görünüme geçilmişti (ön, her iki yanda bir yakın ve bir uzak; "Kaç
fotoğraf?"); Android üçte kalmıştı. Teknik bir engel yoktu, taşınmamıştı. Şimdi Android çekimi de
beş görünüm alıyor ve dosya adları iPhone'unkilerle aynı (`01_on`, `02_sol`, `03_sol2`, `04_sag`,
`05_sag2`; ilk çevrilen yan hangisiyse o önce). Her görünümde üç kare çekilip en iyisi tutulduğu
için (yukarıda, "Çekimde kalite ölçüsü") bir çekimde 15 kare çekilir, 5'i kalır.

**Ne taşındı.**

| Parça | Dosya | Ne yapıyor |
|---|---|---|
| Adımlar ve kurallar | `FaceGuide.kt` (`advice`), `CaptureScreen.kt` | iPhone'un kuralları: yakın yan 25–38°, uzak yan 45–62° ve yakın çekimden en az 8° ötede; dönüşler ön çekimde okunan değerden sayılır; ikinci yan ilkinin tersi olmak zorunda |
| Halka | `ScanOverlay` (`CaptureScreen.kt`) | Her yan parçanın iki düzeyi var: yakın görünümde çizgiler 24 dp'ye, uzak görünümde 36 dp'ye uzar; sıradaki görünüme yaklaşıldıkça parça uyanır |
| Yönerge | `CaptureScreen.kt` | Uzak adımlarda "Aynı yöne, kulağınız görünene dek çevirin" |
| Doku ayarları | `CapturePipeline.kt` | Üçten çok fotoğrafta, iPhone'daki gibi: doku sınırı 50 mm, çene altı 5 mm, iki bantlı harman (8 doku pikseli), boyun cildi cilt sayılır. Pişirmenin kendisi ortak C++'ta, değişmedi |

**Dönüş okuması değişti.** Android başın dönüşünü iki göz dış köşesinin derinlik farkından
okuyordu. Kayıtlı fotoğraflarda bu okuma, iPhone'un kullandığı okumaya (MediaPipe'ın yüz için
bulduğu poz matrisi) göre tutarsız: 43 yan fotoğrafta oranı 0,87–1,23 (ortanca 1,11); kayıtlı iki
uzak fotoğrafta eski okuma 56° ve 59°, poz matrisi 45° ve 49° veriyor. Poz matrisi iPhone'da yan
fotoğraflarda kameranın gerçek yerinden en çok 4° ayrılmıştı ("Kaç fotoğraf?"). Android
artık dönüşü poz matrisinden alıyor (matris yoksa eski okumaya düşer), böylece iki telefonda
eşikler aynı sayılar. Durağanlık sınırı (iki ölçüm arasında 4°) yerinde kaldı: A56'nın iki ayna
kaydının 328 karesinde poz matrisinin kareden kareye adımı (ortanca 0,30–0,43°) eski okumanınkinden
(0,39–0,55°) büyük değil.

**Yüzün yeri.** Android yüzün yerini yüz noktalarının ortalamasından alır; baş döndükçe bu orta
yüzün baktığı yana kayar. Kayıtlı fotoğraflarda yakın yan görünümlerde ortadan en çok 0,22, iki
uzak görünümde 0,29 ve 0,31 uzakta. "Yüzünüzü ortalayın" sınırı önde 0,25, yakın yanda 0,30,
uzak yanda 0,38 oldu (önceki: hepsinde 0,25; uzak görünüm bununla hiç çekilemezdi).

**Mac'te yapılan denetim.** Kayıtlı tek beş fotoğraflı çekimin kareleri Android'in okumasıyla
(240 × 320'ye küçültülmüş, ayna) okundu: dönüş −1,3°, −29,0°, −49,0°, 30,1°, 44,8°; beşi de kendi
adımının kurallarından geçiyor. Uzak yan için pay dar (45° sınırına karşı 46,1° ve 47,7°).

**Galaxy A56'da, kamera açılmadan.** Kayıtlı beş fotoğraflı çekim (iPhone'la çekilmiş,
derinlik dosyaları olmadan) telefona kondu:

- *Yönlendirme* (`--es guidetest`, artık her adımın alacağı yönergeyi de yazar): dönüş 0,8°,
  28,8°, 48,1°, −32,9°, −48,9° (Mac'te aynı karelerde, işaretsiz: 1,3°, 29,0°, 49,0°, 30,1°, 44,8°;
  en çok 4° ayrı). Beş kare de kendi adımında "Böyle kalın" alıyor.
- *Avatar üretimi* (`--es process`, normal modeliyle, derinliksiz):

  | | Üç fotoğraf (8–9 Aralık ölçümleri) | Beş fotoğraf |
  |---|---|---|
  | Toplam | 20,6 sn | **32,1 sn** |
  | Yüzey normalleri | — | 15,7 sn (fotoğraf başına 3,1) |
  | Cilt maskesi | — | 2,8 sn |
  | Doku pişirme | 4,3–4,7 sn | 8,7 sn |
  | Oturtma | 0,22–0,26 sn | 0,28 sn |
  | Bellek, tepe (PSS) | 1.554 MB (yerel 1.310) | 1.682 MB (yerel 1.381) |
  | Java yığını, tepe | 80 MB | **190 MB** (sınır 256 MB) |

  Doku payı 0,442 (iPhone'da aynı çekim, derinlikle: 0,427); telefonun kendi çiziminde sakal ve
  yanak dokusu yandan kulağa doğru sürüyor. Java yığını sınıra yaklaştı: fotoğraflar ve maskeler
  paket yazılana dek Java belleğinde tutuluyor. Üretim tamamlandı, ama pay az; bu tamponlar yerel
  belleğe alınabilir (yapılmadı).

**Galaxy A56'da gerçek çekim (9 Aralık, bir çekim).** Beş görünümün beşi de alındı; ilk çekimden
sonuncunun kaydına 22,5 sn. Yönlendirmenin saniyede bir yazdığı okumalara göre yakın yan 28–34° ve
34–36°'de, uzak yan 45–50° ve 46–47°'de çekildi; uzak adım bir önceki kayıttan 5,8 sn, ötekiler
2,4–3,6 sn sonra başladı. Avatar 30,0 sn'de üretildi (normaller 14,6, doku 8,7 sn), doku payı 0,468.
Çekimde bir dar yer görüldü: uzak görünümde bir yanda başın eğimi 11–16° okundu (öbür yanda −6…−9°;
sınır 15°, tutarken 20°). Dönük bir baş biraz aşağıdan ya da yukarıdan görüldüğünde göz köşelerinin
çizgisi resimde eğik durur; eğim sınırı yakın yanda 20°, uzak yanda 25° yapıldı (önde 15° kaldı).

**Üç ve beş fotoğraf yan yana, bugünkü çekimlerle (9 Aralık).** iPhone çekiminin üç fotoğrafı (ön
ve iki yakın yan) ayrı bir sınama oturumu olarak telefonda işlendi (5,7 sn, doku payı 0,375, sınır
24 mm) ve iki avatar telefonun çizicisiyle Mac'te (`tools/render_device_avatar.py`), fotoğrafların
açılarından, 70°'den ve profilden çizildi (sayfalar `out/burst/compare/` altında, depoda değil).
Önden ve yakın yandan ikisi aynı görünüyor; uzak yandan, 70°'den ve profilden üç fotoğraflıda sakal
çene köşesinde bitiyor ve yanağın arkası düz ten rengi, beş fotoğraflıda sakal ve yanak dokusu
kulağın önüne kadar sürüyor. Bu, 8 Aralık'taki karşılaştırmanın ikinci bir çekimde aynısıdır (aynı
kişi). A56 çekiminin beş fotoğraflı avatarında da doku kulağın önüne kadar geliyor; iki kusur
görülüyor: çene altında dokunun bittiği yer bir çizgi olarak belli, ve bir yanda çene çizgisinde
kazağın lacivertinden benekler var. Bu değerlendirme sayfalara bakılarak yapıldı.

**A56'da üç ve beş fotoğraf yan yana (9 Aralık).** A56 çekiminin üç fotoğrafı (ön ve iki yakın
yan) aynı yolla telefonda işlendi: 17,8 sn (beş fotoğrafta 30,0 sn), doku payı 0,393 (beşte 0,468).
Sonuç iPhone'dakiyle aynı yönde: önden ve yakın yandan iki avatar aynı görünüyor; uzak yandan,
70°'den ve profilden üç fotoğraflıda sakal çene köşesinde bitiyor ve yanağın arkası düz ten rengi,
beş fotoğraflıda sakal ve yanak dokusu kulağın önüne kadar sürüyor. Beş fotoğraflıda kazanılan
bölgede iki kusur var, ikisi de üç fotoğraflıda yok çünkü o bölge orada düz renk: bir yanda yanağın
arkası ve çene köşesi mavimsi ve sakalda açık benekler var; öbür yanda çene altında dokunun bittiği
yer bir çizgi olarak belli.

**Bu iki kusurun nedeni (9 Aralık).** A56'nın çekirdeğe verdiği paket Mac'e alındı; çekirdek Mac'te
aynı sonucu verdi (doku payı 0,468) ve çekirdeğin geçici bir kopyasına her fotoğrafın ağırlığı ile
rengi yazdırıldı (depodaki kod değişmedi).

- *Mavimsi yanak.* Doku pişirilirken her yan fotoğrafın rengi, örtüştükleri yerde ön fotoğrafa
  kanal kanal eşitlenir (`texture.cpp`, 4. adım). Ön fotoğrafta yüzün iki yanı iki ayrı ışıkta:
  bir yanak sıcak (mavi/kırmızı 0,44), öbürü soğuk (0,76; iPhone'da 0,45 ve 0,72). Baş o yana
  dönükken aynı yanak A56 fotoğraflarında sıcak çıkmış (0,43; iPhone'da 0,54–0,55). Eşitleme bu
  yüzden o yanın iki fotoğrafının mavisini 1,56–1,57 katına çıkarıyor (üst sınır 1,6), kırmızısını
  0,93–0,96'ya indiriyor; iPhone'da aynı kat 1,12–1,18. Öbür yanın fotoğraflarında mavi iki
  telefonda da 0,71–0,77'ye iniyor (o yan turuncuya çekiyor). Sakaldaki açık benekler aynı katla
  mavileşen açık kıllar; giysiden gelen bir şey bulunmadı. Renk üç fotoğraflı avatarda da aynı,
  beş fotoğrafta daha geniş bir alana yayıldığı için görünüyor. Doğrulama: geçici kopyada yalnız
  parlaklık eşitlenince (üç kanala tek kat) mavi ton ve benekler kayboldu. Dönük fotoğrafta yanağın
  neden sıcak çıktığı ayrılmadı (baş dönünce yanağa düşen ışık da, telefonun o karedeki beyaz
  dengesi de olabilir).
- *Çene altındaki çizgi.* Beş fotoğrafta bölge çenenin 5 mm altına kadar iner; çene köşesinin
  altında bu, boyna doğru bir şerit bırakır. A56 çekiminde yan fotoğraflar başın hizasının 1–5°
  altından alınmış (iPhone'da 4–7° üstünden), bu yüzden uzak yan fotoğraf o şeridin tamamını
  görüyor sayılıyor (ağırlık ortancası 0,07); iPhone'da şeridin %24'ü görünüyor (ortanca 0,008).
  Şerit fotoğrafta ince bir dilime düşüyor, yani oradan gelen doku gerilmiş sakal pikselleri; küçük
  ağırlık da örtü hesabında tam sayıldığı için (0,25'lik toplam tam örtü) şerit dokuya giriyor ve
  görünürlüğün bittiği yerde birden kesiliyor.

**İki düzeltme (9 Aralık, ortak çekirdekte: `core/src/texture.cpp`, Python karşılığı
`avatarproto/texture.py`).**

- *Renk.* Yan fotoğraflar ön fotoğrafa artık yalnız parlaklıkta eşitleniyor (üç kanala tek kat);
  renk her fotoğrafın kendisinde kaldığı gibi. Kanal kanal eşitleme, ön fotoğrafın o yandaki
  ışığının rengini bütün başa taşıyordu.
- *Çene altı.* Dokunun alt sınırı artık çene ucunun yüksekliğinde düz bir çizgi değil, çene
  çizgisini izliyor (yüz çevresinin 172–152–397 arası 13 noktası, 5 mm altı; çene köşelerinin
  dışında düz). Çene köşesi çene ucundan 3 cm kadar yukarıda olduğu için eski sınır köşenin altında
  bir şerit bırakıyordu. Ayarın adı ve değeri (`below_chin`, 5 mm) değişmedi.

Kayıtlı 11 çekimde eski ve yeni kod Mac'te yan yana çalıştırıldı (`core/build/capture_cli`; K1–K8
üçer fotoğraf, 7 ve 9 Aralık iPhone çekimleri ve 9 Aralık A56 çekimi beşer fotoğraf). Ölçü: dokuda
iki yanağın rengi arasındaki uzaklık (CIELAB a\*b\*, parlaklık sayılmaz; yan yana 2 seçilebilir),
burnun yanında (205 ve 425. noktalar) ve kulağın önünde (234 ve 454).

| Çekim | Burnun yanı, eski → yeni | Kulağın önü, eski → yeni |
|---|---|---|
| K1 | 5,0 → 1,2 | 0,5 → 0,5 |
| K2 | 24,2 → 8,3 | 0,0 → 0,5 |
| K3 | 14,7 → 5,7 | 7,1 → 3,1 |
| K4 | 9,9 → 3,1 | 0,7 → 0,5 |
| K5 | 20,2 → 4,9 | 4,9 → 1,6 |
| K6 | 8,4 → 5,1 | 1,8 → 0,8 |
| K7 | 13,7 → 4,7 | 5,0 → 2,2 |
| K8 | 22,0 → 7,5 | 13,0 → 5,1 |
| iPhone, 7 Aralık (5 foto) | 18,2 → 1,3 | 44,4 → 16,1 |
| iPhone, 9 Aralık (5 foto) | 17,8 → 2,7 | 45,9 → 17,6 |
| A56, 9 Aralık (5 foto) | 22,8 → 15,0 | 71,3 → 23,4 |

Burnun yanında fark 11 çekimin hepsinde azaldı (ortanca 17,8 → 4,9). Aynı yanağın içi ile dışı
arasındaki fark (ön ve yan fotoğrafın birleştiği yer) 22 yanağın 20'sinde azaldı ya da aynı kaldı;
K8'de bir yanda 0,1, K1'de bir yanda 2,5 arttı (3,6 → 6,1). Çizimlere bakılarak: sekiz kişinin hepsinde bir yanın turuncu,
öbürünün mavimsi görünmesi gitti; K6'da burnun yanında hafif bir renk geçişi kaldı. Denenen bir
ara yol (rengi en çok %10 değiştiren eşitleme) eskisine yakın kaldı (ortanca 13,3), alınmadı.

İki telefonda (kamerasız, bugünkü çekimlerin sınama kopyalarıyla): A56'nın yeni dokusu Mac'in aynı
paketten ürettiğiyle birebir aynı; mavi ton ve çene köşesi altındaki şerit yok, doku payı 0,468 →
0,448, süre 31,4 sn. iPhone'da doku payı 0,429, burnun yanındaki fark 17,5 → 2,9. Sınama takımı
19/19 geçiyor (doku fikstürlerinin beklenen sonuçları Python karşılığıyla yeniden üretildi; C++ ile
fark 255'te 0,004–0,007).

Kalanlar: A56 çekiminde iki yanak arasında hâlâ fark var (15,0), çünkü iki yanın fotoğrafları
kendi aralarında farklı renkte; bu düzeltme onu gidermiyor. O yandaki çene köşesinde sakalda açık
kıllar görünüyor (fotoğrafta da öyle). Telefonlarda önceden üretilmiş avatarlar yeniden
oluşturulana kadar eski dokuyla kalır.

**Henüz yapılmayan.** Kazanç sayıyla ölçülmedi (değerlendirme sayfalara bakılarak yapıldı) ve tek
kişinin tek çekimine dayanıyor. Dayanak dar: uzak görünüm eşikleri tek kişinin iki çekimine ve iPhone'daki
kullanıma dayanıyor. A56'da tek fotoğrafta bırakılan bir çekimin klasörü telefonda kaldı (çekim
ekranından geri tuşuyla çıkılınca silinmiyor olabilir; incelenmedi). iPhone ana ekranındaki "Üç
fotoğraf çekin" yazısı da düzeltildi.

### Üç görünüme dönüş (9 Aralık 2026)

**Karar.** Kullanıcı, iki telefonun bugünkü çekimlerinde üç ve beş fotoğraflı avatarları yan yana
gördükten sonra farkı neredeyse yok buldu ve çekimin üç fotoğrafa inmesini istedi. iPhone ve Android
çekimi artık yine üç görünüm alıyor: ön, bir yan, öbür yan (`01_on`, `02_sol`, `03_sag`; ilk
çevrilen yan hangisiyse o önce). Her görünümde üç kare çekilip en iyisi tutulduğu için bir çekimde
9 kare çekilir, 3'ü kalır (beşte 15 ve 5).

**Yukarıdaki ölçümlerden, üçe karşı beş** (aynı çekimlerin üç fotoğrafı ve beşi; hepsi bu
README'de daha önce kaydedilmiş sayılar, yeni ölçüm değil):

| | Üç fotoğraf | Beş fotoğraf |
|---|---|---|
| Avatar üretimi, iPhone 13 | 5,7 sn | 13,2 sn (7 Aralık çekimi) |
| Avatar üretimi, Galaxy A56 | 17,8 sn | 30,0 sn |
| Fotoğraftan alınan doku payı, iPhone / A56 | 0,375 / 0,393 | 0,429 / 0,468 (çene altı düzeltmesinden sonra A56'da 0,448) |
| Önden ve yakın yandan (28–36°) görünüş | bugünkü iki karşılaştırmada aynı | aynı (8 Aralık'taki karşılaştırmada yakın yandan sakal çene boyunca biraz daha sürüyordu) |
| 48°'den, 70°'den ve profilden | sakal çene köşesinde biter, yanağın arkası düz ten rengi | sakal ve yanak dokusu kulağın önüne kadar sürer |

Yani vazgeçilen şey, başın çok dönük görüldüğü açılarda yanağın arkasındaki ve çene boyundaki
doku. Karşılığında çekim iki adım kısalıyor (A56'da beş görünümlü tek çekim ilk kareden son kayda
22,5 sn sürmüştü; üç görünümlü çekimin süresi ölçülmedi) ve avatar üretimi yaklaşık yarı sürede
bitiyor. Karşılaştırmaların hepsi tek kişinin çekimleriyle yapıldı.

**Ne değişti.**

| Parça | Dosya | Ne oldu |
|---|---|---|
| Adımlar | `FaceGuide.swift` (`CaptureStep`), `FaceGuide.kt` (`FRONT`, `SIDE`, `OTHER_SIDE`, `VIEWS = 3`) | Uzak görünümler ve onlara özgü kurallar (45–62°, yakın çekimden en az 8° öte, daha geniş kadraj ve eğim payı) çıkarıldı |
| Yan görünümün kuralı | aynı dosyalar (`advice`) | Üçe dönüşte değişmedi: 25–38° (tutarken 22–42°), dönüş ön çekimde okunan değerden sayılır, ikinci yan ilkinin tersi olmak zorunda. Karşılaştırmadaki üç fotoğraf bu kuralla çekilmişti. Aynı gün, iPhone'daki gerçek çekimden sonra üst sınır 45° oldu (aşağıda) |
| Halka | `ScanRing` (`CaptureScreen.swift`), `ScanOverlay` (`CaptureScreen.kt`) | Her parçanın yine tek düzeyi var (kısa çizgi 12, dolu çizgi 24); iPhone'da halka inceldiği için kamera dairesi 20 pt'ye kadar daha geniş |
| Yönerge ve yazılar | `CaptureScreen.*`, `HomeScreen.*` | "Aynı yöne, kulağınız görünene dek çevirin" adımı yok; ana ekran "Üç görünüm alınır: önden ve iki yandan"; iPhone'da çekim sonu küçük resimleri yine 54 × 72 |
| Yönlendirme sınaması | `MainActivity.kt` (`--es guidetest`) | Adım yönergesini artık üç fotoğraflı klasörde yazar |

Avatar üretimi değişmedi: boru hattı fotoğraf sayısına bakar, üç fotoğrafta doku sınırı 24 mm ve
tek bantlı harman, üçten çok fotoğrafta 50 mm, çene altı 5 mm ve iki bant (`AvatarPipeline.swift`,
`CapturePipeline.kt`). Telefonlarda duran beş fotoğraflı çekimler bu yüzden eskisi gibi yeniden
işlenebilir ("Avatarı yeniden oluştur", `-process`, `--es process`). Ortak C++ koduna dokunulmadı.

**Denetlenenler.** İki uygulama da derleniyor (iPhone: imzasız `xcodebuild`, telefona kurulmadı;
Android: `assembleDebug`). Galaxy A56'ya kuruldu ve kamera açılmadan, telefonda duran üç fotoğraflı
üç eski çekimde `--es guidetest` çalıştırıldı: dokuz karenin yedisi kendi adımında "Böyle kalın"
alıyor. İkisi almıyor, ikisi de bugünkü kurallardan önce çekilmiş karelerde: 7 Aralık çekiminin
ikinci yanı 23,2° okunuyor (sınır 25°; o gün dönüş göz köşelerinin derinliğinden okunuyordu ve
sınır 24'tü), 4 Aralık çekiminin bir yan karesinde yüzün dikeydeki yeri sınırın (0,75) hemen üstünde okunuyor. Yan görünüm
kuralları bu değişiklikle oynamadığı için bunlar yeni bir durum değil.

**iPhone 13'te gerçek çekim (9 Aralık, bir çekim; kamera onayla açıldı).** Derleme telefona
kuruldu (`tests/run.py --iphone` 22/22) ve kullanıcı üç görünümlü çekimi baştan sona yaptı
(`-open capture`, okumalar konsoldan izlendi; `capture_20261209_155334`):

| | |
|---|---|
| Üç görünüm | üçü de kendiliğinden çekildi: ön (dönüş 3°), bir yan (29–30°), öbür yan (−25…−26°) |
| İlk çekimden sonuncuya | yaklaşık 15 sn (konsolun saniyede bir yazdığı satırlardan sayıldı): ikinci görünüm öncekinden 4 sn, üçüncü 10 sn sonra |
| Her duruşta üç pozlama | 2,0–2,1 sn; en iyi karenin seçimi 0,35–0,40 sn |
| Kare puanları | ön 6,75 / 6,91 / 7,17; yan 7,54 / 7,39 / 7,77; öbür yan **1,55** / 7,47 / 8,37 (ilk kare bulanık, en iyisi kaldı) |
| Avatar üretimi | 4,7 sn |

Görülen dar yer: öbür yanda kişi önce −43…−44°'ye döndü ve orada dört saniye kadar kaldı; çekim
ancak −25°'ye geri dönünce yapıldı. Kurallara göre o duruş iki nedenle kabul edilmiyor: dönüş ön
çekime göre 46–47° (sınır 38°, tutarken 42°) ve yüzün yeri genişliğin 0,16–0,21'inde (yan görünümde
sınır 0,22, tutarken 0,18). Telefonun o sırada hangi yönergeyi gösterdiği kaydedilmedi. Üst sınır
uzak görünümden ayrı dursun diye konmuştu; bu çekim, uzak görünüm kalktıktan sonra gereksiz yere
dar kaldığını gösteriyor.

**Üst sınır 45° oldu (9 Aralık, kullanıcının kararı; iki uygulama).** Yan görünüm artık 25–45°
ister (tutarken 22–49°). 38°'den çok dönmüş başa yüzün yeri için de pay verildi, beş görünümlü
çekimin uzak görünümünde olduğu gibi: iPhone'da kenar payı 38°'de genişliğin 0,22'sinden 45°'te
0,16'sına iner; Android'de ortadan uzaklık sınırı 0,30'dan 0,38'e çıkar. 38°'ye kadar olan
dönüşlerde hiçbir şey değişmedi. İki uygulama derleniyor; iPhone 13'e kuruldu.

Bu sınır yukarıdaki çekimi ancak kıl payı kurtarır: o duruşta dönüş ön çekime göre 45–47° okundu
(konsoldaki dört okuma: 46, 46, 47, 45), yani okumaların çoğu yeni sınırın da 1–2° dışında. Sayaç
bir kez başlarsa pay 49°'ye çıkar, ama başlaması için okumanın önce 45°'in altına inmesi gerekir.
O duruşu rahatça kabul etmek için sınırın 50° olması gerekirdi.

**Aralık yerine hedef açı ve yeni çekim ekranı (9 Aralık, kullanıcının isteği; önce iPhone, aynı
gün Android).** Sınırı bir kez daha oynatmak yerine kural değişti: yan görünümün bir hedefi var (35°,
`FaceGuide.targetTurn`) ve ekran bu hedefi gösteriyor; kişinin açı kestirmesi gerekmiyor.

| Parça | Dosya | Ne yapıyor |
|---|---|---|
| Kapılar | `ScanRing` (`CaptureScreen.swift`) | Halkada her görünümün bir kapısı var: üstte ön, solda ve sağda yanlar. Sırası gelen kapının çizgileri parlak ve uzun; çekilen kapı yeşil kalır, dışında onay imi durur |
| Nokta | aynı | Başın baktığı yönü gösteren beyaz nokta halkada dolaşır: düz bakarken üstte, baş döndükçe o yana kayar; baş 35° dönükken yan kapının tam ortasındadır. Hedefi geçen kişi noktanın kapıyı geçtiğini görür |
| Oklar | `TurnHint` | Yana dönülecekken kamera görüntüsünün kenarında o yönü gösteren oklar; baş 18° dönünce kaybolur |
| Kural | `FaceGuide.advice` | Nokta kapıdayken (35° ± 8°, tutarken ± 11°) poz uygun; kapı ortasından dışa yeşille dolar ve fotoğraf çekilir. Yan görünümde bekleme 0,7 sn'den 0,5 sn'ye indi |
| Takılmama | `CaptureScreen.follow`, `settleSeconds` | Kişi kapının dışında bir yerde 1,2 sn kıpırdamadan durursa ve oradan çekilen fotoğraf kullanılabiliyorsa (22–52°) geri ya da ileri gönderilmez, fotoğraf olduğu yerde çekilir. Bugünkü çekimdeki 46°'de dört saniyelik bekleme bu kuralla çekimle biterdi |
| Yazılar | `CaptureScreen.swift` | Alt satır: "Beyaz noktayı parlak çizgilere getirip durun; fotoğraf kendiliğinden çekilir". Yönerge başlığı yineleyecekse yerine noktanın ne işe yaradığı yazılır |

Ekranın dört hâli (ön, yana dönüş başlarken, kapıda tutarken, hedefi geçmişken) simülatörde
çizilip bakıldı (kamera yok; yer tutucu bir yüzle). Uygulama derleniyor ve iPhone 13'e kuruldu.

**Yeni ekranla iPhone 13'te gerçek çekim (9 Aralık, art arda iki çekim, aynı kişi; kamera onayla
açıldı).** Okumalar konsoldan izlendi (saniyede bir satır, yani süreler ve açılar yaklaşık):

| | Sabahki çekim (25–38° aralığı) | Yeni ekran, 1. çekim | Yeni ekran, 2. çekim |
|---|---|---|---|
| Ön çekimden ilk yana | 4 sn | 5 sn | 5 sn |
| İlk yandan öbür yana | 10 sn (46°'ye gidip geri döndü) | 4 sn | 4 sn |
| Yan görünümlerde okunan dönüş (ön çekime göre) | 26–27° ve 28–29° | 35–37° ve 27–29° | 28–33° ve 30–31° |
| Avatar üretimi | 4,7 sn | – (baştan çekildi) | 4,9 sn |

Hedefi geçip geri dönme olmadı; "takılmama" kuralına gerek kalmadı, nokta iki çekimde de kapıya
girdi. Kullanıcının ekran hakkındaki görüşü alınmadı.

Kullanıcı aynı ekranla üçüncü bir çekim daha yaptı (`capture_20261209_163036`; aralıklar 5 ve 5 sn,
avatar 5,0 sn). **Kaydedilen fotoğrafların açısı** Mac'te, kılavuzun okumasıyla (MediaPipe'ın yüz
pozu) ölçüldü; ikinci çekimin fotoğrafları telefonda kalmamıştı:

| Çekim | Kural | Yan fotoğrafların ön fotoğrafa göre dönüşü |
|---|---|---|
| Sabah (`…155334`) | 25–38° aralığı | 26,3° ve 28,0° |
| Üçüncü çekim (`…163036`) | 35° hedef, kapı 27–43° | 38,3° ve 33,1° |

Hedefli ekranla iki yan fotoğraf hedefe 3,3° ve 1,9° uzakta; aralık kuralında kişi alt sınırın hemen
üstünde durmuştu. Bir kişi, hedefli ekranla ölçülen tek çekim.

**Bu denemede görülen kusur ve düzeltmesi.** İlk çekimde iki yanda da okuma pozlamalar sürerken
değişti (ham okuma 34° → 24° ve 32° → 20°): kişi fotoğraflar çekilirken başını geri çevirmeye başlamış.
Nedeni ekrandı: kapı, bekleme bitince tam yeşile doluyor, sonra üç pozlamanın sürdüğü 2 saniye
boyunca yeniden boşalıyordu; "bitti" ya da "olmadı" diye okunuyordu. Artık kapının dolması bekleme
ile pozlamaları birlikte kapsıyor: bekleme ilk çeyreği doldurur, kalanı fotoğraflar geldikçe dolar
ve kapı ancak son fotoğraf gelince tam dolup onay imini alır. Pozlamalar sürerken başlık
"Kıpırdamayın", alt satır "Fotoğraf çekiliyor · 1 / 3" olur. Derleniyor, iPhone 13'e kuruldu;
kamerayla henüz denenmedi.

**Android'e taşındı (9 Aralık).** Aynı kural ve aynı ekran: `FaceGuide.kt` (`TARGET_TURN` 35°,
`GATE_TURN` 8°, 22–52° kullanılabilir aralık, `settled`), `ScanOverlay` (kapılar, nokta, onay imleri,
oklar) ve `CaptureScreen.kt` (1,2 sn'lik "durdu" kuralı, yan görünümde 0,5 sn bekleme, beklemeyi ve
pozlamaları birlikte kapsayan dolma, "Kıpırdamayın" başlığı). Farklar: dönüşün işareti (Android'de
artı, ekranın sağı) ve bir pozlamanın süresi (dolma adımı 0,4 sn). Halkaya onay imi için yer açıldı
(dairenin kenar payı 52 dp'den 72 dp'ye, tarayıcı alanı en az daire + 132 dp).

Galaxy A56 bağlı olmadığı için telefonda denenmedi. Emülatörde (`medium_phone`, `--ei capture 1`;
sanal sahnede yüz yok) çalıştırılıp ekran görüntülerine bakıldı: ilk açılışta üst kapı parlak, yan
kapılar soluk; "Elle çek" ile iki fotoğraf alınınca üst ve sol kapı yeşil ve onay imli, sağ kapı
parlak; pozlamalar sürerken başlık "Kıpırdamayın"; çökme yok. İlk görüntüde üstteki onay imi
kesiliyordu ve alt yazı sola yaslıydı; ikisi düzeltildi. **Görülmeyenler:** nokta ve oklar (yüz
gerekir), kapının bekleme ve pozlamalarla dolması, "durdu" kuralı.

**İki uygulamada kare hızı tavanı aynı: 60.** Android'de her avatar görünümü ekrandan 60 kare/sn
istiyor (`AvatarView.DEFAULT_FRAME_RATE`, 8 Aralık'tan beri). iPhone'da çizimi süren `CADisplayLink`
artık açıkça en çok 60 kare/sn istiyor (`AvatarScene.swift`); iPhone 13'ün ekranı zaten 60 Hz, bu
satır 120 Hz ekranlı bir iPhone'da da aynı tavanı tutar. Ölçülmüş değerler: konuşan avatar iPhone
13'te 59,6, A56'da 60,0 kare/sn. Tavanın altında kalan tek yer A56'da kamera açıkken canlı ayna:
7 Aralık'ta 38,8 kare/sn ölçülmüştü (kamera açıkken ekran kartı aynı işi 3,4 kat yavaş bitiriyor;
uygulamadan değiştirilemedi) ve 60 sınırından sonra yeniden ölçülmedi.

**Henüz yapılmayan.** Düzeltilmiş dolma kamerayla denenmedi (üç çekim de düzeltmeden önceki
sürümle yapıldı). Pozlamalar sırasında baş dönerse çekim bunu fark etmiyor: kalite ölçüsü keskinliğe bakar, açıya
değil. 1,2 sn'lik "durdu" kuralı gerçek yüzle hiç devreye girmedi. Android'in yeni çekim ekranı
hiçbir telefonda denenmedi ve A56'ya kurulmadı. Üç görünümlü çekim
Galaxy A56'da kamerayla hiç denenmedi. iPhone'daki deneme tek kişinin tek çekimi; avatarın
ekrandaki görünüşü hakkında kullanıcıdan görüş alınmadı.

### Android aynasında dudak yuvarlama: yüz noktalarından ölçüm (9 Aralık 2026)

**Önce bir düzeltme.** Yukarıda ("Android'de kamerayla denemeler") ve "Görülmeyenler"de MediaPipe'ın
dudak büzmeyi ve ağzın yana kaymasını zayıf verdiği yazıyordu. Kayıtlara yeniden bakıldı; bilerek
yapılan büzme ve kayma zayıf değil:

| A56'nın üç ayna kaydı (7 Aralık) | MediaPipe'ın en yüksek değeri | O anda avatara giden |
|---|---|---|
| `mouthPucker` (bilerek büzme) | 0,95 / 0,95 / 0,97 | 0,90 / 0,92 / 0,96 |
| `mouthLeft`, `mouthRight` (ilk iki kayıtta yapılmış) | 0,84–0,91 | 0,81–0,90 |
| `mouthFunnel` | 0,06–0,21 | aynısı |
| `cheekPuff` | en çok 0,002 | aynısı |

**MediaPipe'a karşı ARKit, aynı karelerde (ilk kez).** iPhone'un iki ayna kaydı (7 Aralık) hem
ARKit'in değerlerini hem saniyede beş kadar kamera karesini tutuyor. MediaPipe o 259 karede Mac'te
çalıştırıldı ve değerleri ARKit'in aynı andaki değerlerinin yanına kondu:

| Kanal | ARKit, ortalama / en çok | MediaPipe, ortalama / en çok | Korelasyon |
|---|---|---|---|
| `jawOpen` | 0,20 / 0,96 | 0,10 / 0,78 | 0,98 |
| `mouthSmileLeft` | 0,08 / 0,89 | 0,08 / 0,94 | 0,95 |
| `mouthPucker` | 0,19 / 0,44 | 0,03 / 0,56 | 0,49 |
| `mouthFunnel` | 0,20 / 0,52 | 0,004 / 0,07 | −0,03 |
| `mouthClose` | 0,12 / 0,32 | 0,005 / 0,03 | 0,49 |
| `cheekPuff` | 0,03 / 0,11 | 0,000 / 0,003 | – |

Okuma: çene ve gülümseme iyi izleniyor. `mouthFunnel` (dudakların açık bir "o" yapması) MediaPipe'ta
ölü. `mouthPucker` konuşmadaki hafif yuvarlamada zayıf: ARKit 0,3–0,44 derken MediaPipe çoğu karede
0,03–0,18 veriyor. `cheekPuff` de ölü, ama bu kayıtlarda kimse yanağını şişirmemiş (ARKit kayıtların
tamamında en çok 0,19); şişirmenin yüz noktalarında iz bırakıp bırakmadığı bu veriyle söylenemiyor.
Ağzın yana kayması iPhone kayıtlarında yapılmamış (ARKit en çok 0,22), karşılaştırılamadı.

**Yapılan.** Yuvarlanan dudaklar dinlenen ağızdan dardır ve yüz noktaları bunu gösterir. Ölçüm
kaşlardaki gibi ortak çekirdekte (`core/src/control.cpp`):

- `avc_mouth_measure`: ağız genişliği (61–291. noktalar) ve dudakların ortadaki açıklığı (13–14),
  üç boyutta, göz dış köşeleri arasındaki uzaklığa (33–263) oranla.
- `avc_lip_rounding`: ağız dinlenme genişliğinden %1'den çok darsa yuvarlama sayılır; dudaklar
  kapalıyken `mouthPucker`'a (darlığın 3,5 katı), açıldıkça `mouthFunnel`'a (8 katı; açıklık göz
  uzaklığının onda birine varınca tümü) yazılır. İzleyici ağzın yana çekildiğini söylüyorsa sayılmaz
  (0,4'te biter; yana çekilen ağız da daralır), izleyicinin kendi büzme değerinin bıraktığı pay kadar
  sayılır ve hiçbiri 0,5'i geçmez (ayarlandığı karelerde ARKit dinlenmenin üstünde en çok 0,36 ve
  0,46 vermişti; ötesine güvenilmiyor).
- Android aynası (`LiveFace.kt`) avatara, izleyicinin kendi değeri ile bu ölçümün büyüğünü verir.
  Dinlenme genişliği dinlenen yüz ölçülürken alınır; sonra, izleyicinin değerlerine göre ağız
  sakinken son 45 saniyede en çok bulunduğu genişliği izler (saniyede yarı yol), böylece gülümserken
  ölçülmüş bir dinlenme avatarı sürekli büzük bırakmaz. Genişlik noktaları 0,06 sn gecikmeyle izler.
- iPhone değişmedi (orada izleyici ARKit). Ayna kaydına `mouth.f32` eklendi (genişlik, açıklık,
  dinlenme genişliği, izleyicinin kendi iki değeri); `raw.f32` avatara verilen değerleri tutar.

**ARKit'e karşı ne kazandırıyor** (kazançlar ve bu sayılar aynı 205 kareden: sakin karesi olan tek
kayıt; ARKit değerleri dinlenmenin üstü olarak):

| | Yalnız MediaPipe | Ölçümle |
|---|---|---|
| `mouthPucker`: ARKit'ten ortalama sapma / korelasyon | 0,054 / 0,56 | 0,049 / 0,58 |
| `mouthFunnel`: ortalama sapma / korelasyon | 0,084 / 0,04 | 0,069 / 0,48 |
| ARKit'in yuvarlama dediği 18 karede (büzme + yuvarlama 0,47) avatara giden | 0,13 | 0,20 |
| ARKit'in yuvarlama görmediği 26 karede avatara giden | 0,027 | 0,032 (en çok 0,11) |

Yani kazanç var ama küçük: konuşmadaki hafif yuvarlamada açığın beşte biri kadarı kapanıyor.
Kazançları büyütmek bunu değiştirmiyor (4,5 / 10 ile 0,22): bu karelerde ağız yalnızca %8–9 daralıyor.
Asıl fark belirgin hareketlerde:

**Galaxy A56'da, kamera açılmadan** (`--es mirrortest <kayıt>/pictures`: aynanın ölçümünü bir
kaydın karelerinde, çekildikleri sıra ve zamanla çalıştırır; `MIRRORTEST` satırları). Üç kaydın 389
karesi:

| Yüz ne yapıyor (izleyiciye göre) | Kare | `mouthPucker`, izleyici → avatar | `mouthFunnel`, izleyici → avatar |
|---|---|---|---|
| Sakin | 172 | ortanca 0,00–0,01 → aynı (en çok 0,17) | ortanca 0,00 → 0,00 (en çok 0,17) |
| Gülümseme | 16 | 0,01–0,02 → aynı | 0,00–0,01 → aynı |
| Çene açık, dudaklar "o" (1. kayıt) | 8 | 0,01 → 0,01 | 0,03 → **0,50** |
| Çene açık, ağız geniş (3. kayıt) | 9 | 0,00 → 0,00 | 0,01 → 0,01 (bir karede 0,50) |
| Bilerek büzme (izleyici 0,6'nın üstünde) | 17 | 0,77–0,85 → aynı | 0,01–0,07 → 0,01–0,08 |

Karelere bakılarak (değerlendirme Claude'un): 2. kayıtta 10,3. saniyede ağız belirgin bir "o"
(izleyici `mouthFunnel` 0,04, avatara 0,50); 10,8 ve 11,3'te yuvarlak dudaklarla konuşma (0,00 →
0,36 ve 0,28); 16,0–17,2 arasında baş dönerken dudaklar hafif büzük (izleyici 0,02–0,05, avatara
0,10–0,19). Baş 20°'den çok dönükken, izleyicinin sakin saydığı karelerde eklenen en çok 0,17.

Aynanın tamamı da kamerasız çalıştırıldı (`--ei mirror 1 --es mirrorpictures`, 2. kaydın kareleri,
16 sn): saniyede 30 ölçüm, 59–61 kare/sn çizim (60 sınırında), çökme yok. Sınama takımı 19/19
(`speech_cli` içinde yeni denetim: uydurma bir yüzde, döndürülüp ters çevrilince de, genişlik ve
açıklık; kuralın on durumu). iPhone uygulaması derleniyor.

**Yanak şişirme: yüz noktalarında iz yok (9 Aralık, iPhone 13'te yeni kayıt).** Kullanıcı iPhone
aynasında yanaklarını bilerek şişirdiği 37 saniyelik bir kayıt yaptı (kamera onayla açıldı; 1.111
ARKit ölçümü, 93 kare; ARKit'in `cheekPuff` değeri 1,00'a kadar çıkıyor). MediaPipe aynı 93 karede
Mac'te çalıştırıldı; baş telefona dönükken (|dönüş| < 12°) şişik 24 kare (ARKit > 0,5) ile sakin 37
kare (ARKit < 0,05) karşılaştırıldı:

| Ölçü | Şişikken, sakine göre | Sakin karelerin oynaması | Şişik ile sakini ayırma (çiftlerin yüzdesi; %50 = yazı tura) |
|---|---|---|---|
| MediaPipe'ın `cheekPuff` değeri | 0,000 (hep) | – | – |
| Yüz noktaları: alt yüz genişliği (beş nokta çifti) | +%0,1 … +%0,5 | %2,6–2,9 | %50–60 |
| Cilt maskesi: yüzün burun ile ağız arasındaki genişliği, burun hizasındaki genişliğe oranla | +%2,3 | %1,8 | %85 |
| MediaPipe'ın `mouthPucker` değeri | 0,76 (sakinken 0,17) | – | %93 |

- **Yüz noktaları şişen yanağı izlemiyor.** Fark oynamanın içinde. Her şişik kare 3 saniye içindeki
  sakin karelerle karşılaştırılınca da öyle: ortanca +%1,9 (22 karenin 16'sında daha geniş); sakin
  karelerin kendi aralarındaki fark zaten −%0,8 … +%1,9. Buradan bir ölçü çıkmıyor.
- **Cilt maskesinde zayıf bir iz var.** Çekimin zaten kullandığı bölütleyicinin (`selfie_multiclass`)
  yüz cildi maskesinde yanak hizası şişikken yakındaki sakin karelere göre ortanca %4,0 daha geniş
  (22 karenin 19'unda). Değere çevrilince zayıf kalıyor: ARKit 0,75 derken 0,24; 24 şişik karenin
  7'si 0,2'nin altında, sakin karelerde 0,30'a kadar çıkıyor; baş 12°'den çok dönükken hiç ayırmıyor
  (0,913'e karşı 0,909). Gülümsemeye karşı sınanmadı (gülümseme de yanağı genişletir; bu kayıtta
  yok) ve bölütleyicinin aynada her karede çalışmasının maliyeti ölçülmedi. **Uygulamaya konmadı.**
- **Şişirme Android'de büzme olarak okunuyor.** MediaPipe şişik yanakta `mouthPucker`'ı 0,76 veriyor
  (şişirirken dudaklar da büzülür), yani Android aynasında yanağını şişiren kişinin avatarı
  dudaklarını büzer. Büzme ile şişirmeyi ayıracak bir şey bulunmadı.

Değerlendirme: yanak şişirme MediaPipe ile bu haliyle gelmiyor; yüz noktalarından gelmeyeceği
ölçüldü, maskeden gelen iz ürüne konacak kadar güçlü değil.

**Henüz yapılmayan.** Dudak yuvarlama canlı yüzle, kamerayla Android'de denenmedi; avatarın
ekrandaki ağzına bakılmadı. Hepsi tek kişinin kayıtları; kazançlar hafif yuvarlamalı 205 kareden.
`mouthClose` de MediaPipe'ta ölü (en çok 0,03), dokunulmadı.

## Saç: çekimden saç kabuğu (Mac denemesi, 9 Aralık 2026)

**Neden.** Kullanıcı avatarın kafasını büyük, alnını çok açık buldu ("kafa yapısını koruyamıyoruz").
Ölçüldü: oturtulan kafa, çekimin kendi kamerasından ön fotoğrafın üstüne bindirildi (bugünkü iPhone
çekimi, `capture_20261209_163036`) ve dış hattı kişinin cilt + saç dış hattıyla (bölütleyiciden)
karşılaştırıldı.

| Hiza | Avatarın kafası | Kişi (cilt + saç) |
|---|---|---|
| Kaşlar, genişlik | 127 | 127 |
| Burun altı, genişlik | 119 | 120 |
| Ağız, genişlik | 109 | 109 |
| Kaşların üstünde yükseklik | tepe 68 | saç çizgisi 52, saçın tepesi 91 |

(Birim yaklaşık mm; ölçek kaba, %10 kadar yüksek olabilir, oranlar geçerli.) Yani kafatası büyük
değil: genişlikler tutuyor, tepesi saçın içinde, saç çizgisinin üstünde kalıyor. Büyük görünmesinin
nedeni saçın hiç olmaması: kişide kaşların üstündeki yüksekliğin dörtte üçü açık cilt, gerisi saç;
avatarda tamamı çıplak ten. Fotoğraftan gelen doku da yalnızca yüzün ortasını kaplıyor, ve fotoğraf
yüze 20 cm kadar yakından çekildiği için kafatası fotoğrafta olduğundan küçük görünüyor.

**Yol.** Araştırma raporuna göre fotoğraftan saç teli kurmak telefonda ve ticari kullanımda yok,
hazır saç kütüphanesi de yok. Çekimin kendisi ise bir yüzey için yeterli veri taşıyor: bölütleyici
her fotoğrafta saçı işaretliyor, iPhone'un derinlik sensörü saçın yüzeyini ölçüyor (bu çekimde saç
piksellerinin %99–100'ünde), oturtulan kafatası da altındaki derinin yerini veriyor. Kişinin kendi
saçı, kafa derisinin üstünde bir **kabuk** olarak kuruluyor (`avatarproto/hair.py`, başvuru kodu):

1. **Ne görüldü** (`observe`): her fotoğrafta kafa, o fotoğrafın kamerasından çizilir. Derinin her
   noktasına, üstünde saç mı çıplak cilt mi görüldüğü yazılır. Saç görülen yerde kalınlık, derinin
   kendi derinliği ile sensörün ölçtüğü derinliğin farkıdır (derinin normali boyunca; çıplak ciltte
   aynı fark ölçümün o fotoğraftaki kaymasıdır ve düşülür). Saçın kafatası dış hattının dışına taştığı
   yerde, taşma miktarı en yakın deri noktasına kalınlık olarak yazılır; bu derinlik gerektirmez.
2. **Kabuk** (`shell`): saç olup olmadığı ve kalınlık, fotoğrafların görmediği tepe ve arkaya yüzey
   boyunca yumuşakça taşınır. Derinin üçgenleri normalleri boyunca kalınlık kadar dışarı itilir.
   Kabuk, saçın kenarından bir santim kadar öteye uzanır.
   - *Kısa saç:* ağız hizasının altında saç yok sayılır (ense çizgisi oralarda, hiçbir fotoğraf
     görmüyor).
   - *Sarkan saç:* fotoğraflar ağız hizasının altında, boyun ve omuzların üstünde saç görüyorsa (en
     az 25 deri noktasında) saç uzundur. Sarkan kısmı kabuk taşımaz, ayrı bir **perde** taşır
     (aşağıda, 4. adım); kabuk kısa saçtaki gibi ağız hizasında biter. (`--carried` ve derinliksiz
     çalışmada ilk denenen yol kalır: boyun ve omuzlar da saç taşır, kalınlık 10 cm'ye kadar.)
   - *Kulaklar* (`ear_vertices`: kafanın yanlardaki ince parçaları) saç taşımaz; kulağın dış
     hattından taşan saç (kulağın arkasındaki) kulağa yazılmaz. Fotoğrafların çıplak gördüğü kulak
     arkasıyla birlikte çıplak, saç altında gördüğü kulak tümüyle saç altında sayılır.
   - Yere bakan ve hiçbir fotoğrafın görmediği yerler (çene ve çene kemiğinin altı) çıplaktır.
3. **Doku** (`bake`): kabuğun her parçası rengini onu saç olarak gören fotoğraflardan alır; yalnız
   saçın iyice içindeki piksellerden ve rengi o fotoğraftaki saçın renginden uzak olmayanlardan
   (saçın üstüne düştüğü giysi dokuya girmesin diye). Saçın tam nerede bittiğine de fotoğraflar
   karar verir (dokunun saydamlık kanalında), böylece saç çizgisi ağın üçgenlerini değil
   fotoğraftaki çizgiyi izler. Görülmeyen yerler yanındaki renkle ve görülen saçın dokusundan alınan
   pürüzle dolar. Kabuğun doku haritası kafanınkidir: sol yarıda yüzün haritası (başın önü, boyun
   ve omuzlar da onda; 2048'de milimetrede yaklaşık 7 doku pikseli), sağ yarıda başın arkasınınki.
4. **Perde** (`curtain`, yalnız sarkan saçta ve derinlik varken): saç kulakların ortasından aşağıda
   kafadan ayrılır; orada artık deriye değil, boynun çevresinde kendi yüzeyine oturur. Kafanın dik
   ekseni çevresinde 96 yön ve 5 mm'lik yükseklik adımlarıyla bir ızgara kurulur; her gözde saçın dış
   yüzünün eksene uzaklığı, derinlik sensörünün saç olarak ölçtüğü noktaların ortalamasıdır (üç
   fotoğraftan, kafanın kendi eksenlerinde). Ölçülmeyen yerde: arkada (hiçbir fotoğraf bakmıyor) saç
   vardır, yanlarda görüldüğü en alt hizaya kadar, ve uzaklığı iki yandan taşınır; önde yoktur
   (olsaydı fotoğraflar görürdü). Perde gövdenin dış yüzünün en az 8 mm dışında durur, çenenin
   üstünde yüzün önüne (düz karşının 65° içine) girmez. Dokusu kabuğunki gibi fotoğraflardan alınır
   (`bake_curtain`); haritası çevre × yükseklik, dikişi önde.

```bash
.venv/bin/python tools/hair_shell.py <çekim klasörü> [--no-depth]     # out/hair/<ad>/sheet.jpg, hair_texture.png, notes.json
```

Çekim klasörü telefonun `device_fit.pack` dosyasını taşımalı (oturtulan kafa, kameralar, derinlik).
`--no-depth` derinliği kullanmaz: Android'deki gibi, kalınlık yalnız dış hattan gelir.

**Kullanıcının çekiminde ölçülenler.**

| | Derinlikle | Derinliksiz |
|---|---|---|
| Saç taşıyan deri noktası (kafanın 14.062 noktasından) | 1.147 | 1.147 |
| Kalınlığı bir fotoğraftan ölçülen nokta | 673 | 332 |
| Tipik kalınlık / en çok | 7,1 mm / 26,5 mm | 17,0 mm / 27,2 mm |
| Saç dokusunun fotoğraftan gelen payı | %44 | %42 |

Derinlikten gelen kalınlık üç fotoğrafta ortanca 4,1–5,8 mm; dış hattan taşma (90. yüzdelik) 18–23
mm. Fotoğrafların açısından çizilince iki sonuç birbirine çok yakın görünüyor.

**Gözle (değerlendirme Claude'un; sayfalar `out/hair/` altında, depoda değil).** Kullanıcının
çekiminde, fotoğrafların çekildiği açılardan avatar saçla belirgin biçimde daha çok kişiye benziyor:
saç çizgisi yerinde, yanlardaki kısa kesimin dokusu geliyor, kafa artık büyük ve alın açık
görünmüyor. Kusurlar: alnın ortasında saç çizgisi aşağı doğru küçük bir sivrilik yapıyor
(fotoğrafta yok); arka ve tepe düz, koyu bir başlık (hiçbir fotoğraf görmüyor); ense çizgisi düz
bir kesik.

Sekiz kişide (`out/people8/sessions/K1…K8`; saç taşıyan nokta 1.079–8.015, tipik kalınlık 6,6–16,8
mm, dokunun fotoğraftan gelen payı %30–47):

| Saç | Kişiler | Sonuç |
|---|---|---|
| Kısa | K1, K2, K4, K5, K8 (ve kullanıcı) | Kişinin saç kesimi gibi okunuyor; saç çizgisi düzgün, kulaklar temiz |
| Kabarık | K3 | Biçim tutuyor ama topak ve tepede abartılı |
| Uzun, omuza inen | K6, K7 | Perdeyle: önden ve yanlardan saç yüzün iki yanından omuzlara dökülüyor ve uzun saç gibi okunuyor; arkası düz renkli, kulak hizasında basamak var |

Perdenin ölçüleri: K6'da 1.041 göz ölçüldü, 1.839 gözde saç var, ağız hizasının 35 mm üstünden 153
mm altına; saçın dış yüzü eksenden ortanca 117 mm. K7'de 1.062 / 1.859 göz, 160 mm altına, 110 mm.
Perde dokusunun fotoğraftan gelen payı %21 ve %18 (arkası görülmüyor).

**Kullanıcının gördüğü kusurlar ve düzeltmeleri.**

- *Kulağın üstünde leke (K1).* Fotoğrafta kulağın arkasındaki saç, kulağın dış hattından taşıyor
  görünüyordu; bu, kulağa "saç şu kadar kabarık" diye yazılıyor ve kulağın üstüne koyu bir parça
  biniyordu. Kulaklar artık işaretleniyor ve saç taşımıyor.
- *Uzun saç kısa çıkıyordu (K6, K7).* Kabuk yalnızca kafa derisine oturuyordu ve ağız hizasının
  altını yok sayıyordu; sarkan saç kulak hizasında bir başlığa dönüşüyordu. İlk düzeltme sarkan saçı
  boyun ve omuzlara taşıttı: önden uzun saç gibi okundu, yandan ve arkadan boyundan dışarı itilmiş
  topaklar oldu (ve kabuğun tepeden açılmış doku haritası boyna inince kendi üstüne katlandığı için
  harita kafanınkine çevrildi). Kullanıcı bunu yeterli bulmadı; sarkan saç artık perdeyle kuruluyor.
- Yol üstünde giderilenler: perdenin gövdenin içinden geçmesi (arkada kareler hâlinde ten
  görünüyordu), yüzün önünde duran perde parçaları (perde kulak üstünden değil ortasından başlıyor,
  yüzün önüne girmiyor), yanaktaki saç yaması (kaşların altında, yüzün önünde saç taşınmıyor),
  çenenin altındaki saç şeridi, saç dokusuna giren giysi rengi.

**Kalan kusurlar.** Uzun saçta: perdenin başladığı kulak hizasında, başlıkla perde arasında bir
basamak (arkadan belirgin); perdenin alt kenarı tırtıklı; K6'da yanakta küçük bir benek ve saçın
alt uçlarında giysinin kırmızısından iz; arka tek renk. Perde tek kat bir yüzeydir: saçın kalınlığı
ve telleri yok. Herkeste: arka ve tepe düz renkli (hiçbir fotoğraf görmüyor), kısa saçta ense
çizgisi düz bir kesik. Derinliksiz telefonda (Android) perde kurulamaz; orada sarkan saç için ilk
yol (boyun ve omuzların taşıması) kalır.

**Henüz yapılmayan (9 Aralık'taki durum).** Ortak çekirdeğe ve telefonların çizicisine taşınması
bir gün sonra yapıldı (aşağıdaki bölüm). Ölçümün doğruluğu bilinen bir saçla sınanmadı (sentetik
bir sınama yazılmadı). Değerlendirme küçük resimlere bakılarak yapıldı, dokuz kişi.

### Saç telefonlarda: ortak çekirdek ve ortak çizici (10 Aralık 2026)

Saç artık çekimden avatara giden yolun bir adımı: iki telefon da avatarı saçıyla üretiyor ve
çiziyor. Yöntem yukarıdakiyle aynı; yeni olan, onun ortak C++ koduna ve Filament çizicisine
taşınması.

| Parça | Dosya | Ne yapar |
|---|---|---|
| Çekirdek | `core/src/hair.cpp`, `core/include/avatar_core_hair.h` | `avatarproto/hair.py`'nin birebir karşılığı: `avc_add_hair` fotoğrafları, bölütleyicinin üç güven haritasını (saç, yüz cildi, beden cildi) ve varsa derinliği alır; kabuğu, sarkan saçta perdeyi ve dokularını avatar klasörüne yazar |
| Tek çağrı | `core/src/capture.cpp` | `avc_avatar_from_capture` gözlerden sonra saçı ekler (Android bu yoldan gelir). Saç başarısız olursa avatar saçsız kalır, işlem durmaz |
| Çizici | `filament_renderer/avatar_renderer.cpp`, `materials/hair.mat` | Avatarın `hair` satırlarını okur; her parça kendi ağı ve dokusuyla çizilir. Mac, iPhone ve Android aynı kodu kullanır |
| iPhone | `ios-capture/Sources/AvatarPipeline.swift` | Gözlerden sonra `avc_add_hair`; işleme ekranında yeni adım: "Saç hazırlanıyor" |
| Android | `CapturePipeline.kt`, `native.cpp` | Çekim paketine beden cildi haritası eklendi; gerisi ortak kodda |

**Avatar klasörüne eklenenler.** `hair_shell.u8` (kabuğun ağı) ve `hair_shell.rgba` (2048 × 1024
doku, 8,4 MB); sarkan saçta ayrıca `hair_curtain.u8` ve `hair_curtain.rgba` (1024 × 512, 2,1 MB).
`avatar.job` sonuna parça başına bir satır: `hair <ağ> <köşe> <indis> <doku> <en> <boy>`. Ağ dosyası
sırayla konumları, normalleri, doku koordinatlarını, her köşenin birlikte hareket ettiği avatar
köşesini ve üçgenleri taşır. Saç bulunmayan kafada (tıraşlı, ya da bölütleyici saç görmedi; sınır 30
deri noktası) dosya ve satır yazılmaz. Daha önce üretilmiş avatarlar olduğu gibi çizilir (saçsız);
saç için çekimin yeniden işlenmesi gerekir.

**Çizimde.** Malzeme ışıklı, iki yüzlü ve maskeli: dokunun saydamlığı yarımın altındaysa piksel
atılır, yani saç çizgisi fotoğraflardan gelen çizgidir (4 örnekli kenar yumuşatmada kenar
örneklere göre yumuşar). Kabuğun her köşesi, kafa derisindeki karşılığı olan avatar köşesine
bağlıdır ve onun blendshape kaymalarını alır: kaşlar kalkınca alın derisi oynadığı kadar kabuk da
oynar, deri kabuğun içinden çıkmaz. Perde hiçbir köşeye bağlı değildir, yerinde durur. Saç gölge
düşürür ve gölge alır. `showhair 0` satırı saçı çizdirmez (karşılaştırma için).

**Başvurudan bilerek ayrılan üç yer** (ikisi çekirdekte, biri iki tarafta):

- *Sınıflar güven haritalarından.* Telefonlar bölütleyicinin altı sınıf arasından yaptığı seçimi
  değil, üç güven haritasını tutuyor. Bir piksel, güveni yarımın üstünde olan sınıftandır. Mac
  denemesi de buna çevrildi (`hair.classes_from_confidence`), böylece Mac'teki sonuç telefondakiyle
  aynı girdiden çıkıyor. Saç taşıyan nokta sayısı bununla az değişti: kullanıcının çekiminde
  1.147 → 1.149, K6'da 3.826 → 3.846 (öteki yedi kişide önceki sayıyla karşılaştırılmadı).
- *Geniş bulanıklaştırmalar.* Fotoğrafların görmediği yerlerin rengini dolduran beş geniş
  bulanıklaştırma (en genişi 120 doku pikseli) başvuruda gerçek Gauss; çekirdekte art arda üç kutu
  ortalaması. Maliyeti genişlikle artmıyor; telefonda saniyeler yerine saniyenin onda biri.
- *Yumuşak taşıma.* Görülmeyen yerlere taşıma başvuruda doğrudan çözülüyor, çekirdekte yinelemeyle
  (eşlenik gradyan, yüzeyin Laplace matrisi üstünde).

**Çekirdek başvuruyu tutuyor mu?** `tools/compare_hair.py` ikisine aynı fotoğrafları, kameraları,
derinliği ve güven haritalarını verir. Dokuz çekimde (kullanıcı ve K1–K8), derinlikle ve derinliksiz,
18 çalıştırma:

| Ölçü | En kötü değer (18 çalıştırma) |
|---|---|
| Yalnız birinin saç koyduğu deri noktası | 0 (hepsinde aynı noktalar) |
| Kabuk kalınlığı farkı, noktaların %95'inde | 0,09 mm |
| Kabuk kalınlığı farkı, en çok | 2,2 mm (K6 derinliksiz, tek nokta; derinlikle en çok 1,4 mm, K1) |
| Dokuda yalnız birinin saç dediği piksel (saç piksellerine oranla) | on binde 1,6 |
| Saç rengi farkı, ortalama | 6,8 / 255 (kabuk), 9,2 / 255 (perde) |
| Perde yüzeyi farkı, en çok (K6, K7) | 0,05 mm |
| Perde kararı (var / yok) | hepsinde aynı |

Renk farkı, görülmeyen yerlerin doldurulmasından geliyor (kabuk dokusunun %53–73'ü, perdeninkinin
%79–81'i; kutu ortalaması ve rastgele pürüz). Tek noktadaki milimetrelik farklar, başvurunun kafayı grafik yongasıyla, çekirdeğin
kendi döngüsüyle çizmesinden: üçgenin tam kenarındaki piksel iki tarafa da düşebiliyor.

**Telefonlarda.**

| | iPhone 13 | Android |
|---|---|---|
| Nasıl denendi | Kamerasız `-process` ile kullanıcının çekimi yeniden işlendi | Emülatörde (`medium_phone`), aynı çekim klasörü `--es process` ile işlendi |
| Saç | Kabuk; 1.152 nokta, tipik 7,1 mm, en çok 25,9 mm | Kabuk; 1.166 nokta |
| Saç adımının süresi | 0,69–0,75 sn | Emülatörde 2,2 sn (telefonu temsil etmez) |
| Bütün işleme | 5,3 sn (bunun 0,7 sn'si saç) | Emülatörde 39 sn |
| Çizim | Telefonun kendi çizdiği resim (`device_render.png`) saçlı | Emülatörün çizdiği resim ve konuşma ekranı saçlı |

Mac'te aynı çekimde 1.149 nokta: üç sonuç arasındaki küçük fark, her platformun bölütleyicisinin
haritalarından ve fotoğrafı kendi açmasından geliyor. Mac'te saç adımı 0,32–0,41 sn.

iPhone 13'te ekran dışı çizim hızı (`-fps`, 300 kare, kaşlar ve ağız oynarken):

| Çözünürlük | Sahne | Saçlı | Saçsız |
|---|---|---|---|
| 1170 × 1560 | ev / dış | 75 / 72 | 74 / 76 |
| 1170 × 2532 (tam ekran) | ev / dış | 60 / 60 | 63 / 64 |

Tam ekranda saç 3–4 kare götürüyor; ekrandaki tavan 60 olduğu için sınırda kalıyor. Kısa saçla
ölçüldü (3.153 üçgen); perdeli uzun saç (yaklaşık 13.000 üçgen) telefonda ölçülmedi.

```bash
./core/build.sh                                                         # core/build/hair_cli ve saçı da ekleyen capture_cli
.venv/bin/python tools/compare_hair.py <çekim klasörü> [--no-depth]     # çekirdek ile Python başvurusu, sayılarla
.venv/bin/python tools/hair_avatar.py <çekim klasörü>                   # telefonun yoluyla avatar + saçsız/saçlı sayfa: out/hair_phone/<ad>/sheet.jpg
xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -process <çekim> [-hair 0]
adb shell am start -n com.emrehan.avatarproto/.MainActivity --es process <çekim>
```

Şablon paketi bir dizi kazandı (`skin_extra_tris`: başın arkasının üçgenleri); paket yeniden
üretilip iki uygulamanın kaynaklarına kopyalanmalı, `hair.filamat` da öteki malzemeler gibi
derlenmeli (aşağıda, iPhone ve Android kurulum komutları). Eski paketle saç adımı hata verir ve
avatar saçsız kalır.

**Gözle (değerlendirme Claude'un; sayfalar `out/hair_phone/` altında, depoda değil).** Dokuz kişinin
avatarı telefonun yoluyla Mac'te üretilip Filament'le çizildi. Önden ve 35° yandan kısa saçlı altı
kişide saç kişinin kendi kesimi gibi okunuyor ve avatar saçsız hâline göre belirgin biçimde daha çok
kişiye benziyor; sahne ışığı saçı ciltle aynı ışıkta gösteriyor. Kaşlar tam kalkıkken (kullanıcının
avatarı, 1280 pikselde alın yakından, önden ve 30° yandan) saç çizgisinde yırtılma ya da deri çıkması
görülmedi. Yandan bakınca uzak şakakta, kabuğun kenarında bir iki piksellik koyu bir çizgi var
(kabuğun iç yüzü). Kusurlar Mac denemesindekilerle aynı, çünkü yöntem
aynı: arkadan bakınca düz koyu bir başlık ve ensede çentikli düz bir kesik; uzun saçta (K6, K7)
arkada doldurma basamaklarının renk kuşakları, kulak hizasında basamak, perdenin tırtıklı alt
kenarı ve yanak yanında birkaç koyu parça. Avatar telefonda önden ve yandan gösterildiği için ilk
grup görünen alanın dışında kalıyor; uzun saçtakiler önden de görülüyor.

**Denenmeyenler.** Gerçek Android telefonda (Galaxy A56 bağlı değildi): süre, kare hızı ve ekranda
görünüş ölçülmedi. Android'in kendi çekimiyle (derinliksiz) saç: yalnız Mac'te, iPhone çekimlerinin
derinliği kapatılarak görüldü; derinliksiz yolda sarkan saç perde yerine boyun ve omuzlara taşınıyor
ve bu, gerçek bir Android çekiminde hiç görülmedi. iPhone'da konuşma ekranı açılıp bakılmadı
(telefonun ekran dışı çizimi görüldü). Kamerayla yeni bir çekim yapılmadı. Uzun saçın telefondaki
süresi ve hızı ölçülmedi. Saçsız (tıraşlı) bir kafa denenmedi: eldeki dokuz kişinin hepsinin saçı var.

### Kullanıcının değerlendirmesi ve ardından yapılanlar (10 Aralık 2026)

Kullanıcı saçı telefonun çizimiyle görünce **çok kötü** buldu: gerçekçi değil ve fotoğraftaki saçın
aynısı değil; nedenlerden biri olarak da çekimi gösterdi (fotoğraflar saçı yeterince görmüyor). Yukarıdaki
"Gözle" paragrafındaki değerlendirme (Claude'un) fazla iyimserdi. Bunun üzerine üç şey yapıldı.

**1. Deneme: saçı katmanlı teller olarak çizmek (geri alındı).** Tek yüzey yerine saçın yüzeyi 16 kez
üst üste çizildi (Filament'te aynı ağın çoğaltılması, her katman kalınlığın bir payı kadar dışarıda);
her katmanda yalnız o yüksekliğe ulaşan teller görünüyordu. Teller tepeden aşağı akan, kökten uca
yükselen dar şeritlerdi; renk fotoğraflardan yumuşatılarak, ışık saça özgü biçimde (tel boyunca
gerilmiş parlama) geliyordu. Mac'te kullanıcının çekiminde bakıldı: saç hacimli ve telli göründü,
kenarı tüylendi; ama teller fazla düz ve uzundu (gerçek saç kısa ve kıvırcık), tepe gri bir pusla
kaplandı, şakaktaki kısa kesim saman rengi şeritlere döndü. Kullanıcı **önceki saçı daha iyi buldu**;
deneme koddan çıkarıldı (çekirdek, çizici ve malzeme önceki hâline döndü, 20 denetim yine geçiyor).
Denemenin gösterdiği bir şey kaldı: fotoğraftan alınan saç rengi kirli. Dokunun yalnız saç çizgisine
yakın dar bir şeridi fotoğraftan geliyor, gerisi ortanca renkle doluyor; şakaklarda ten rengi ve arka
planın açık rengi dokuya sızıyor, ortanca renk de gerçek saçtan açık ve gri.

**2. Maske kulağa kadar: üç fotoğrafta doku sınırı 24 mm yerine 65 mm.** Kullanıcının gözlemi: cilt
dokusu (maske) yanlarda kulağa kadar gelmiyor, yüzle saç arasında düz tenli bir bant kalıyor ve saç
oraya oturamıyor. Üç fotoğraflı çekimde doku yalnız yüzün kendisinden alınıyordu (bir yüz noktasına
24 mm); sakal çenenin ortasında kesiliyor, yanak kulağa doğru düz ten rengine dönüyordu. Sınır 50 ve
65 mm ile denendi (`tools/hair_avatar.py --reach`), dokuz kişide, başın iki yanı 60° ve 90°'den yakından
çizilerek:

| Sınır | Kullanıcının çekiminde fotoğraftan gelen doku payı | Yandan görünen |
|---|---|---|
| 24 mm | 0,374 | Sakal çenenin ortasında bitiyor, yanağın arkası düz ten |
| 50 mm | 0,386 | Sakal çene boyunca kulağa yaklaşıyor |
| 65 mm | 0,389 | Sakal ve yanak dokusu kulağın önüne kadar geliyor |

65 mm ile sekiz kişide de aynı: sakallı kişilerde sakal kulağın altına kadar sürüyor; kulaklarda ve
boyunda bozulma görülmedi (değerlendirme Claude'un, 560 piksellik karelerde). Yüzün yan fotoğrafta az
dönen tarafı daha az kazanıyor: kullanıcının çekiminde yanlar 35° ve 21,5° dönmüş, 21,5°'lik tarafta
kazanç belirgin biçimde az. Sekiz kişide yan açılar 21–40° arasında. Hedef açılı çekim (35°) iki yanı
da iyi tarafın durumuna getirmeli; bu yeni bir çekimle sınanmadı.

İki uygulamada üç fotoğrafın varsayılanı artık 65 mm (`AvatarPipeline.sideReach`,
`CapturePipeline.SIDE_REACH_M`); yüzün ötesinde olduğu için boyun cildi cilt sayılıyor ve çene
çizgisinin 5 mm altından aşağısı alınmıyor (beş fotoğraflı çekimdeki kurallar). Beş fotoğraflı
çekim 50 mm'de kaldı (65 mm'den sonra uzak yan fotoğraflar kulakları bulanık getirmişti). Mac'teki
`tools/eval_people.py` ve `tools/hair_avatar.py` da telefonların yeni varsayılanını kullanıyor.

Bedeli: iPhone 13'te doku pişirme 2,5 sn'den 5,1 sn'ye, bütün işleme 5,3 sn'den 8,0 sn'ye çıktı
(kamerasız `-process`, ikinci çalıştırma). Android derlendi; telefonda denenmedi.

**3. Araştırma: lisansı ticari kullanıma uygun saç modeli var mı?** Kullanıcının isteğiyle ayrı bir
araştırma yapıldı; raporu depo kökünde `reports/Ticari lisanslı 3D saç modelleri.md` (depoya girmiyor).
Sonuç: kişinin fotoğraflarından saç üreten ve kodu, ağırlıkları, eğitim verisi birlikte ticari kullanıma
açık hazır bir model yok; saça özel modellerin hiçbiri telefonda çalışmıyor. Lisansı bugün temiz olan
tek yol hazır saç kütüphanesi (MakeHuman'in CC0 saçları; satın alınan saç kartı paketleri).

**4. Deneme: hazır saç kütüphanesi (`tools/library_hair.py`, yalnız Mac).** Bu deneme kullanıcının
isteğiyle kenara alındı: aracı ve araştırma raporu bu dalda değil, `prototype-hair` dalında duruyor
(10 Aralık 2026); bu dalda saç yine fotoğraflardan yapılıyor. Aşağısı denemenin kaydıdır. Kullanıcının izniyle
MakeHuman'in iki CC0 paketi indirildi (`makehuman_system_assets_cc0.zip` 281 MB, `hair01_cc0.zip`
228 MB; `assets/makehuman/` altında, depoya girmiyor; 35 saç modeli, her dosya CC0 olduğunu kendi
başlığında yazıyor). Bir MakeHuman saçı uzayda duran bir ağ değil: dosyası (`.mhclo`) her saç köşesini
MakeHuman'in taban gövdesinin üç köşesine bağlar (ağırlıklar ve kafanın eni, boyu, derinliğiyle
ölçeklenen bir kayma). Araç taban kafanın köşelerini kişinin oturtulan kafasına taşır, sonra saçın kendi
kuralını uygular:

1. Taban kafa paketten kurulur: `male_generic` gövde ağı köşelerinin çoğu için hangi taban köşesi
   olduğunu söyler (taban gövdenin 13.380 köşesinden 11.193'ü; kalanı pakette yok).
2. İki kafa yüzlerinden üst üste konur: MakeHuman kafasının resmindeki MediaPipe noktaları ile
   oturtulan kafadaki aynı noktalar bir dönme, ölçek ve yer verir (kullanıcının çekiminde 336 nokta,
   ölçek 1,071; noktalar arası kalan fark ortanca 3,5 mm, %95'i 8,7 mm).
3. Kafatasında her taban köşesi kafanın ortasından yönünü korur, o yönde oturtulan kafanın uzaklığını
   alır. Kulakların altında bu, düz üst üste koymaya geçer.
4. Saçın dokusu kişinin saç rengine boyanır: fotoğraflarda saçın iyice içindeki piksellerin ortanca
   rengi (bu çekimde 72, 65, 63); dokunun en açık telleri o renk, gerisi daha koyu.

Sonuç çizicinin `hair` satırı biçiminde yazılır ve telefonların çizicisiyle çizilir; modeller 0,9–3,2
bin köşe. Kullanıcının çekiminde altı kısa model denendi (`short01`–`short04`, `afro01`,
`cortu_short_messy_hair`), bugünkü fotoğraftan yapılan saçla ve fotoğrafın kendisiyle yan yana.

Gözle (değerlendirme Claude'un; sayfa `out/hair_phone/<çekim>/library_hair_with_photo.jpg`): hazır
saçlar kafaya oturuyor ve her açıdan, arka ve tepe dahil, saç gibi görünüyor; fotoğraftan yapılan
saçın arkadaki düz koyu başlığı ve ensedeki kesiği yok. Ama **hiçbiri kişinin kendi saçı değil**:
kullanıcının saçı kısa, kıvırcık ve şakaklarda kısalan bir kesim; en yakın model (`short01`) düz telli
ve şakakları dolu. `short03`'ün perçemi gözü kapatıyor, `afro01`'in dokusu maskeli çizimde beyaz
benekli çıkıyor, `cortu_short_messy_hair` çizgi film tarzı. Küçük kusurlar: kulak memesinin yanında
kulağın içinden geçen birkaç tutam, `short04`'te tepede pakette olmayan taban köşelerine bağlı
üçgenlerin düşmesiyle açılan iki küçük delik.

Bilinen eksikler: taban ağın beşte biri pakette olmadığı için uzun saç modelleri (tabanın yardımcı
geometrisine bağlı olanlar) bu yolla kullanılamıyor; tam taban ağ (`base.obj`) MakeHuman'in kaynak
deposunda, indirilmedi. En yakın modelin fotoğraftan kendiliğinden seçilmesi yazılmadı (modeller elle
verildi). Saç kafayla birlikte katı duruyor (avatar köşelerine bağlanmadı). Telefonlara taşınmadı.

```bash
.venv/bin/python tools/hair_avatar.py out/captures_iphone/<çekim>                     # önce avatar: out/hair_phone/<çekim>/
# yalnız prototype-hair dalında:
.venv/bin/python -I tools/library_hair.py out/captures_iphone/<çekim> --avatar out/hair_phone/<çekim> [--hair short01 short02 ...]
```

### Saç: videodan Object Capture ile (Mac denemesi, 10 Aralık 2026)

Kullanıcının önerisi: saç için kişinin başının etrafında arka kamerayla bir video çekilsin, karelerinden
Apple'ın Object Capture'ı (RealityKit, `PhotogrammetrySession`) saçın 3B modelini çıkarsın. Mac'te denendi,
bir kişide (K3; video iPhone 16 arka kamera, 1080×1920, 60 kare/sn, 23 sn, başın etrafında bir tur ve
üstten bakış). Aynı kişinin üç fotoğraflı çekimi üç gün öncesinden; saç o gün biraz farklı olabilir.

Adımlar:

1. `tools/video_frames.py`: video eşit parçalara bölünür, her parçanın en net karesi alınır (117–127 kare).
   İstenirse her kare için kişi maskesi de yazar (telefonların bölütleyicisi; kenar 4 piksel içeri çekilir).
2. `tools/object_capture.swift`: karelerden OBJ model ve dokusu, her karenin kamerasının yeri.
   M5 Pro'da 75–137 sn; tam ayrıntıda 100 bin üçgen, 4096² doku.
3. `tools/hair_from_capture.py`: model avatarın kafasına oturtulur, saçı ayrılır, çizicinin saç
   biçiminde (`scan` satırı) yazılır ve telefonların çizicisiyle çizilir.
   - **Oturtma.** Modelin ölçeği ve yönü yok. Yüzün göründüğü bir karenin kamerasından modelin resmi
     çizilir, MediaPipe'ın noktaları modelin yüzeyine geri okunur ve oturtulan kafadaki aynı noktalarla
     üst üste konur; sonra önden çizilen resimlerle yinelenir, en son iki yüz yüzeyi birbirine kaydırılır
     (ölçekli ICP). K3'te 336 noktayla ortanca 2,6 mm; yüzeyler arası ortanca 1,4 mm, %90'ı 4,7 mm.
   - **Renk.** Model ile avatar aynı yüzü ayrı kamera ve ışıkta gösteriyor; yüzün ortanca renginin oranı
     saç dokusuna yalnız parlaklık olarak uygulanır (K3'te 1,22). Kanal başına kazanç (0,85 / 1,31 / 1,45)
     saçın gri parıltılarını yeşile boyadığı için bırakıldı (`--gain colour` ile hâlâ seçilebilir).
   - **Saçı ayırma.** Oturtulan modelin her yönden 74 resmi bölütleyiciye verilir; her köşe, kendisini
     gören resimlerin ortalamasını alır. (Videonun kareleri bunun için kullanılmıyor: başın oynadığı
     karelerde kare ile model üst üste gelmiyor.) Saç ile gerisi arasındaki kesik dokunun alfasından geçer.
   - **Saç çizgisi.** Bölütleyicinin kenarı gerçeğin birkaç milimetre yanından geçen düz bir çizgi:
     bukleleri kesiyor, aralarındaki teni saçta bırakıyor. Kenarın çevresindeki bir kuşakta (içeri 12 mm,
     dışarı 6 mm) kararı dokunun kendi rengi veriyor: bu saçın renginde olan doku pikseli kalır, bu tenin
     renginde olan gider. İki renk modelin kendisinden öğrenilir (kenardan 2 cm içerideki saç; oturtulan
     yüzün teni). Yarı saç yarı ten pikseller en yakın saç rengini alır, yoksa her bukle ten rengiyle
     çevrelenir.
   - **Kafatası.** Oturtulan kafanın tepesi ve arkası tahmin; ölçülen saçın içinden dışarı çıkabiliyor
     (K3'te tepede iki delik). Oralarda saç kafatasının 2 mm üstüne kaldırılır (871 köşe, ortanca 3,3 mm,
     en çok 10,6 mm).
   - **Çizim.** Taranmış saçın kendi malzemesi var (`materials/hairscan.mat`, avatarın `scan` satırı;
     fotoğraftan yapılan saçın `hair` satırı ve `hair.mat` değişmedi). İki farkı var, ikisi de aşağıda
     "Çizimde bulunanlar" başlığında anlatılıyor: doku sahnenin ışığıyla değil çekildiği gibi gösterilir,
     ve kenar kesilmez, arkasındakinin üstüne alfayla serilir.

**Object Capture'a ne verildiği sonucu belirledi** (aynı video):

| Girdi | Sonuç |
|---|---|
| Bütün kareler, maskeyi Object Capture bulur, orta ayrıntı | Saç tam; tepe önde arka plandan beyaz bir yama |
| Bütün kareler, tam ayrıntı | Aynı yama, tepede çentik |
| İlk 2,4 sn atılmış, tam ayrıntı | Tepeye duvar parçaları yapışmış, önde saçta büyük boşluk, yüz iki parça |
| Kendi kişi maskemiz, tam ayrıntı | **Temiz**: arka plan yok, saç tam (117 karenin hepsi yerleşti, 115 sn) |
| Yalnız kafa maskesi (saç, yüz, boyun), tam ayrıntı | 117 karenin 47'si yerleşmedi; model eksik |

| Kendi kişi maskemiz, 234 kare, tam ayrıntı | 117 kareliyle aynı görünüm; 417 sn (3,6 kat) |
| Kendi kişi maskemiz, 234 kare, ham (`raw`) ayrıntı | 107 bin üçgen: tam ayrıntıdan fazlası yok; 286 sn |

Videoda kişi ilk iki saniyede başını oynatıyor (kare ile modelin üst üste bindirilmesinde görülüyor).
Object Capture sahnenin durduğunu varsayıyor; saçın ince telleri arasından görünen arka planı da saça
katıyor. İkisine karşı işe yarayan, kişi maskesini kendimizin vermesi oldu.

Kare sayısını iki katına çıkarmak ya da en yüksek ayrıntıyı istemek bu videoda bir şey kazandırmadı:
biçimin ve dokunun ayrıntısını videonun çözünürlüğü (1080×1920; başta piksel başına yaklaşık 0,3 mm)
sınırlıyor. Daha fazlası daha iyi bir çekimden gelir (aşağıda "En iyi çekim").

**Çizimde bulunanlar** (ikinci tur, aynı gün; "en iyisini yapalım" isteği üzerine):

- **Saçın arkadan ve yandan simsiyah görünmesi ışıktan değil ton eğrisindendi.** Sahneler resmi
  `pbrNeutral` eğrisiyle bitiriyor; bu eğri koyu bir rengin en küçük kanalını x'ten 6,25·x²'ye indiriyor
  (0,08'in altında). Koyu saçın telleri tam bu aralıkta: dokuda arka tarafın telleri var (ortanca 23/255),
  çizimde 4/255'e düşüyordu. Taranmış saçın malzemesi rengi eğrinin alacağı kadar yükseltiyor; sonuç
  dokunun çekildiği hali. (Fotoğraftan yapılan koyu saç da aynı eğriden geçiyor; ona dokunulmadı.)
- **Doku ışıklandırılmıyor, olduğu gibi gösteriliyor.** Taranmış doku saçın rengi değil, saçın çekildiği
  andaki görüntüsü: koyu saç tellerinde parlayan ışıkla görünür ve o parıltı dokunun içinde. Renk diye
  ışıklandırılınca sahnenin ışığının zayıf olduğu her yerde kararıyor. Bedeli: saç sahnenin ışığına
  tepki vermiyor (üç sahnede de aynı parlaklıkta; `out/hair_video/K3/today/scenes.jpg`).
- **Kenar alfayla seriliyor, iki geçişte.** Tek geçişte (derinlik yazarak) ince bir kenar, üçgenleri önce
  geldiğinde arkasındaki bukleyi gizliyor, kafa derisi soluk bir çizgi olarak görünüyordu. Şimdi önce
  saçın dolu kısmı (alfa ≥ 0,95) derinlik yazarak, sonra tamamı derinlik yazmadan çiziliyor.
- **Denendi, bırakıldı: dış çizgiye dağınık tel katmanları.** Ağ, normalleri boyunca 4–12 mm dışarı üç
  kez daha çizildi; her katman yalnız dış çizgide ve dokunun parlak tellerinde görünüyordu. Sonuç tel
  değil, başın çevresinde halkalar halinde kopuk çizgicikler oldu; koddan çıkarıldı.

**Karşılaştırma** (sayfa `out/hair_video/K3/today/hair_person.jpg`; satırlar: videonun kareleri, üç
fotoğraftan bugünkü saç, aynı videoyla bugünkü yöntem, Object Capture). "Bugünkü yöntem, aynı videoyla":
kafa derisinin üstündeki kabuk (`avatarproto/hair.py`), başın etrafından 10 kareyle, kameraları Object
Capture'ın verdiği yerlerden.

Sayıyla: her saç videonun karelerinin kendi kamerasından çizilir; kapladığı pikseller, bölütleyicinin o
karede saç dediği piksellerle karşılaştırılır (kesişim / birleşim; 1 = aynı), baş durduktan sonraki 35 karede.

| Saç | Ortanca | En kötü onda bir |
|---|---|---|
| Üç fotoğraftan (bugün telefonların yaptığı) | 0,71 | 0,65 |
| Aynı videoyla, bugünkü yöntem (kabuk) | 0,87 | 0,82 |
| Aynı videoyla, Object Capture | 0,81 | 0,78 |

Gözle (değerlendirme Claude'un):

- **Object Capture** kişinin saçına en çok benzeyen: bukleler, şakaklar, kulak çevresi, ense ve tepe
  gerçek biçimiyle; arka ve üst uydurma değil. İkinci turdan sonra teller her yandan seçiliyor (önce
  arkası ve yanı simsiyahtı) ve saç çizgisi yumuşak. Kalan eksikleri: dış çizgi temiz bir çizgi (dışa
  taşan ince teller yok; sayının kabuğunkinden düşük olması bundan), saç gerçeğinden biraz daha toplu,
  çok yakından bakınca doku yumuşak, parıltılar sahneyle değişmiyor. Ayrıca perçemin altında avatarın
  kendi alın dokusunda soluk bir yama görünüyor: üç fotoğrafta orayı saç örttüğü için ten dokusu orada
  doldurulmuş; saçın değil yüz dokusunun eksiği.
- **Bugünkü yöntem aynı videoyla**: dış çizgiyi en iyi tutan o (kalınlığı karelerdeki dış çizgiden
  alıyor), arkası artık fotoğraftan. Ama biçim düz bir kask; alında dokuda delikler var, bukle yok.
- **Üç fotoğraftan**: arkası düz siyah başlık, ense kesik; üçünün en zayıfı.

Ağırlık: Object Capture saçı 31,6 bin köşe, 55,7 bin üçgen, 4096² doku (ham 64 MB); kabuk 2,6–2,8 bin
köşe, 2048×1024 doku. Telefon için ağın ve dokunun küçültülmesi gerekir; denenmedi.

**Telefonlar.** Apple'ın belgelerine göre iOS'ta Object Capture LiDAR'lı aygıt ister (iPhone 12 Pro ve
sonraki Pro'lar, A14 ve üstü) ve aygıtta yalnız düşük ayrıntıda (`reduced`) kurar; yükseği için kareler
Mac'e aktarılır ([WWDC23](https://developer.apple.com/videos/play/wwdc2023/10191/),
[Scanning objects using Object Capture](https://developer.apple.com/documentation/realitykit/scanning-objects-using-object-capture)).
Test telefonu iPhone 13'te LiDAR yok; Android'de Object Capture yok. Yani bu yol bugün ya bir Mac'te
(sunucu) ya da yalnız Pro iPhone'larda çalışır; telefonda `isSupported` denenmedi.

**En iyi çekim** (yöntemin gereği; bu videoda eksik olanlardan çıkarıldı, henüz denenmedi):

- Videoyu başka biri çeker; kişi oturur, bir noktaya bakar ve çekim boyunca başını, yüzünü oynatmaz.
- Arka kamera, 4K, 30 ya da 60 kare/sn; pozlama ve odak kilitli (kare kare değişen pozlama dokuda leke
  olur). Bu videonun çözünürlüğü 1080×1920'ydi; 4K piksel başına ayrıntıyı ikiye katlar.
- Yavaş hareket: bulanık kare işe yaramaz. Başın çevresinde üç tur: göz hizasında, yukarıdan 30–40°
  aşağı bakarak, ve tepeden. Her tur 15–20 sn. Baş karenin büyük kısmını doldurur, saçın tamamı karede.
- Işık yumuşak ve her yönden (pencere önü ya da aydınlık bir oda); tek yönden sert ışık saçın bir yanını
  parlak, öbür yanını kara bırakır ve bu dokuya işlenir.
- Arka plan sade ve saçtan farklı renkte; hareket eden bir şey olmasın.

Bilinen eksikler: tek kişi, tek video. Saç avatarın köşelerine bağlı değil (ifadelerle oynamaz).
Çekirdeğe ve telefonlara taşınmadı; `hairscan` malzemesi telefonlar için derlenmedi. Kafanın oynadığı
kareler kendiliğinden bulunmuyor (`--still-after` elle verildi). Uzun saç denenmedi. Dış çizgideki ince
teller ve tellerin sahneyle değişen parıltısı üçgen ağı ve tek dokuyla verilemiyor; bunları veren bilinen
yöntem saçı binlerce yarı saydam noktayla (3D Gaussian splatting) tutmak, denenmedi.

```bash
.venv/bin/python tools/hair_avatar.py <üç fotoğraflı çekim> --out out/hair_video/<ad>/today     # avatar ve bugünkü saç
.venv/bin/python tools/video_frames.py <video> out/hair_video/<ad>/frames --count 120 --masks person
swiftc -O tools/object_capture.swift -o out/bin/object_capture
out/bin/object_capture out/hair_video/<ad>/frames out/hair_video/<ad>/oc --detail full --masks out/hair_video/<ad>/frames/masks
.venv/bin/python tools/hair_from_capture.py out/hair_video/<ad>/oc --frames out/hair_video/<ad>/frames \
    --avatar out/hair_video/<ad>/today --texture 4096 --name person --shell --still-after 2.4
```

### Avatar: tek videodan (Mac denemesi, 10 Aralık 2026)

Kullanıcının önerisi: kişi üç fotoğraf yerine tek bir video versin; karelerinden kişinin 3B modeli çıkarılsın
ve avatarın kaynağı o olsun (kişinin hemen her açıdan görüntüsü). Mac'te denendi, bir kişide (U1; kişi
telefonu kendi tutup başının çevresinde gezdirmiş: ön, iki yan, alttan, tepeden; arkadan kare yok;
1080×1920, 60 kare/sn, 28 sn).

Avatarı yine telefonların ortak kodu yapıyor (oturtma, ten dokusu, gözler); değişen ona verilen şey:

1. `tools/video_frames.py --masks head` ve `tools/object_capture.swift`: 140 kare, **yalnız baş** maskeleri
   (saç, yüz, boyun), Object Capture modeli (hepsi yerleşti; 70 sn; 21,4 bin köşe, 42,9 bin üçgen, 2048² doku).
2. `tools/avatar_from_video.py`:
   - Model, yüz noktalarıyla şablonun kafasına oturtulur (ölçeği ve yönü oradan; 336 noktayla ortanca 2,9 mm).
   - Önden ve iki yandan (0°, ±35°) **bizim seçtiğimiz bir kamerayla çizilir**: dokusu olduğu gibi bir resim
     ve aynı kameradan her pikselin uzaklığı. Bunlar telefonun üç fotoğrafının ve derinlik haritalarının
     yerine geçer. Kamera bizim olduğu için merceği bilinir, resim ile derinlik tam üst üste gelir; ve
     modeldeki yüz tek bir yüzdür (videonun üç ayrı karesinde kişi her birinde başka bakıyor olabilir).
   - Resimler, MediaPipe noktaları, maskeler ve derinlikler bir telefonun yazacağı paketle ortak koda verilir
     (`core/build/capture_cli`; oturtma 0,1 sn).
   - **Kafanın yüz dışındaki biçimi de modelden alınır.** Ortak kod teni ölçülen derinliğe yalnız yüz
     noktalarının çevresinde (30 mm, en çok 6 mm) çeker; telefonun derinlik haritası fazlasına yetmez. Model
     ise bütün kafa: çene altı, çene, yanakların yanı ve boyun da modelin yüzeyine getirilir (köşe kendi
     normali boyunca modelin tenini arar; kayma bütün köşeler için birlikte ve pürüzsüz çözülür). Modelin
     saç olduğu yerde kafa tahmin edilen biçimini korur; kulaklar, göz çevresi, ağız çevresi ve burun
     delikleri yerinde tutulur.
   - **Ten dokusu yeni biçimin üstünde, modelin altı bakışından yeniden yapılır** (`core/build/avatar_cli`):
     ön, ±35°, ±70° (yanaklar kulağa kadar) ve alttan (çene altı; önden hiçbir resim orayı görmez). Model
     bitmiş kafanın üstüne oturtulduğu için her resmin kamerası tam bilinir. Alttan bakış olduğundan
     telefonların "çene çizgisinin 5 mm altından aşağısı alınmaz" kuralı 30 mm'ye çıkarıldı: sakal çenenin
     altında sürüyor. Üçten çok resim olduğu için ortak kodun iki bantlı harmanı açık
     (`texture_detail_sigma` 8). `avatar_cli`'ye çekim paketindeki doku ayarlarını okuması eklendi.
3. `tools/hair_from_capture.py`: saç aynı modelden (yukarıdaki bölüm).

**Maskeye kimin girdiği sonucu belirledi.** İlk denemede maskede bütün kişi vardı. Object Capture maskenin
gösterdiğini tek bir katı cisim sayıyor; kişi başını geriye atıp çevirdiğinde baş gövdeye göre oynuyor ve
modelde gerçek çenenin altında öne taşan ikinci bir çene (sakallı bir raf) oluştu. Avatar hem biçimini hem
dokusunu oradan aldı: çene altında gri bir bant, soluk bir yama ve sarkan bir kütle (kullanıcı "çene maskı hiç
olmamış" dedi). Yalnız baş maskesiyle modellenen şey baştır; çene, çene altındaki sakal ve boyun doğru
çıktı. (Saç denemesindeki K3 videosunda baş maskesi 47 kareyi yerleştirememişti; orada kamera uzaktaydı ve
baş karenin küçük bir kısmıydı. Bu videoda 140 karenin hepsi yerleşti.)

**Yan ve alt bakışlarda doku önce kaymış göründü** (çift dudak, kulağın önünde çizgili leke). Kameralar
doğruydu; neden göz kapağı noktalarıydı. Ortak kod her resimde göz açıklığını, gözün 16 kapak noktasının
çevrelediği alanın içinde boyuyor. MediaPipe'ın bakmadığı resimlerde noktaları kafanın kendi noktalarından
izdüşürüyoruz ve bu 16 noktanın yalnız 6–8'inin kafada yeri var (`binding.valid`); ötekiler rastgele yere
düşüp alanı resmin yarısına yayıyordu. Yeri olmayan noktalar kendi gözünün sağlam noktalarının ortasına
alınınca düzeldi.

**Saç ile kafanın birleşmesi** (kullanıcı: "saç tam kafaya oturmuyor, kafa ile saç ayrı duruyor"). İki neden
vardı, ikisi de yanları kısa kesilmiş saçta belirgin (`out/hair_video/U1/avatar_head/temple_compare.jpg`,
üstte önce, altta sonra):

- *Tıraşlı bölge opak bir yamaydı.* Bölütleyici oraya saç diyor, ama doku orada çoğunlukla ten; saçın malzemesi
  dokuyu ışıklandırmadan gösterdiği için fotoğraftaki açık ten, avatarın kendi teninin üstünde ayrı bir parça
  gibi duruyordu, kenarında koyu bir çizgiyle. Artık kenardan 30 mm içeriye kadar kararı renk veriyor (önce
  12 mm'ydi) ve saçın içinde iki renk arasındaki doku pikseli "altından ten görünen kısa saç" sayılıyor: tenin
  renginden saçın rengine giden yolun neresindeyse o kadar saç. O kadar saydam ve saçın kendi rengiyle
  çizilince avatarın teninin üstünde fotoğraftaki gölge olarak duruyor; kısa kesilmiş yanlar kişideki gibi
  silinerek bitiyor. "Yol"un nasıl ölçüldüğü üç denemede oturdu (kullanıcı ikincisinde "seyrek yerleri
  tamamen silmişsin" dedi; `sides_after.jpg` videonun kareleriyle yan yana):
  1. Yalnız açıklıkla, yüzün ortasının tenine göre: şakağın gölgedeki çıplak teni de saç sayıldı, bölütleyicinin
     kenarıyla biten gri bir film oldu.
  2. Buna karşı yolun ilk üçte biri atılınca kısa saçın kendisi gitti.
  3. Şimdiki: açıklık ve iki renk kanalı birlikte, **hemen yanındaki çıplak tenin rengine göre** (en yakın altı
     çıplak ten köşesinin ortanca rengi). Soluk kafa derisinin üstündeki kısa saç yanağa göre pek koyu değil ama
     daha gri; gölge ise teni koyultur, grileştirmez. Saçın kenarından içeri ilk 12 mm'de kademeli devreye giriyor.
- *Kafa saçın altında tahmindi.* Biçim adımı yalnız çıplak tene bakıyordu. Artık saçın altında da modele uyuyor:
  saçın seyrek olduğu yerde (rengiyle anlaşılıyor; modelin 8.933 saç köşesinin 1.163'ü) yüzey kafanın
  kendisidir ve kafa oraya gider; gür olduğu yerde kafa saç yüzeyinin en az 2 mm altında tutulur. Ölçülen saç,
  tahmin edilen kafatasına göre değil, kafatası ölçülen saça göre yer değiştiriyor.

**Gözler** (kullanıcı: "hâlâ doğal değil"; `out/hair_video/U1/avatar_head/eyes_compare.jpg`: videonun
kareleri, önce, sonra). Avatarın gözleri şablonunki kadar açıktı: iris bütünüyle görünüyor, altında ak kalıyor,
bakış şaşkın duruyordu. Neden: ifade şekilleri şablonun, her kişide aynı; oturtma yalnız kimliği çözüyor ve
kapağın dinlenme yüksekliği kimlik tabanında yok. Kişinin kapak açıklığı (iki kapağın arası / gözün eni,
MediaPipe noktalarıyla) videonun yüze karşıdan bakan karelerinde ölçülür (daha açık olan dörtte biri: bazı
karelerde kişi aşağı bakıyor ya da kırpıyor); avatar artan göz kırpma dozlarıyla çizilip aynı yolla ölçülür
ve ikisini eşitleyen doz bulunur. U1'de kişi 0,242, avatar 0,305; doz 0,36. Doz avatarın satırlarına `rest
eyeBlinkLeft 0.365` diye yazılır; çizici gelen ağırlığı `doz + (1 − doz) × ağırlık` olarak uygular, yani göz
kırpma 1'de göz yine tam kapanır (ortak çizicide yeni bir satır; verilmezse hiçbir şey değişmez). Üst kapak
artık irisin üstünü örtüyor, gözdeki iri pencere yansımaları da kapağın altında kaldı.

**Yüz ve saç dışında kalan ten** (kullanıcı: "kalan yerleri cilt tonuyla renklendiriyoruz, gerçekçi olmuyor").
Ortak kod boynu ve başın arkasını (`M_BackHead` parçası, kendi dokusu yok) tek düz tonla, kulakları da
resimlerin erişemediği yerde yine o tonla bırakıyor. Bir deneme yazıldı (`--skin-beyond`): avatarın her doku
pikseli, modelin yüzeyinde kendisine en yakın yerin rengini alır (6 mm içindeyse, aynı yöne bakıyorsa ve
bölütleyiciye göre tense). Sonuç yetmedi ve **varsayılan olarak kapalı**: boynun ve başın arkasının yalnız
%6'sı renklendi (avatarın boynu şablonun ince boynu, modelin boynuna oturmuyor; baş maskeli model de boynun
ancak üstünü içeriyor) ve renklenen yerler boyunda turuncu ve soluk yamalar olarak çıktı. Kulaklar hiç
alınmadı: avatarın kulakları şablonun, kişinin değil; modelden renklendirilince yama yama oldular. Bunun
gerçekçi olması için önce boynun ve kulakların biçimi modele oturtulmalı, video da boynu ve kulakların
arkasını göstermeli; yapılmadı.

**Kulak ve çevresi** (kullanıcı, kulağın yakın görüntüsüyle: "bu kısım kafaya doğru oturmamış";
`out/hair_video/U1/avatar_head/ear_compare.jpg`, üstte önce, altta sonra; modelin kulağı `ear_model.jpg`).
İki şey var: avatarın kulağı şablonun kulağı (yeri, boyu, kıvrımları kişinin değil), ve kulakla boyun yanağın
yanında başka bir kafanın parçası gibi duruyor.

- *Ton artık yerel* (`tone_by_place`, her zaman açık). Ortak kod resimlerin erişmediği teni yüzün ortanca rengiyle
  dolduruyor. Bu videoda yüzün bir yanı sıcak lambada, öbür yanı pencere ışığında; iki yanak ayrı renkte, ortanca
  renk de soluk yanağın yanında turuncu kalıyor. Artık kafanın her köşesinin bir tonu var: resimlerin eriştiği
  düz tenin (sakal, kaş, gölge hariç) rengi, oradan ağ üzerinde eşit yayılıyor ve birkaç santimetre sonra tek tona
  dönüyor (14.062 köşenin 4.427'si böyle tenin üstünde; ötekilerde ton tek tondan ortanca 14, en çok 63 / 255
  ayrılıyor). Ortak kodun resimleri tona kattığı kuşakta tonun payı da aynı şekilde değişiyor; düz tonla çizilen
  `M_BackHead` parçası bunun için kendi resmini alıyor. İlk hali (her doku pikseli için en yakın ten örneklerinin
  ortalaması) köşeli lekeler verdi; ağ üzerinde yayma bunu giderdi.
- *Kulağın biçimi artık kişinin* (`fit_ears`, her zaman açık; `--template-ears` şablonun kulağını bırakır;
  `ear_compare.jpg`: üstte model, ortada önce, altta sonra). İki adım: kulak önce tek parça olarak (dönme, boy,
  kayma) modelin kulağına taşınır; sonra köşe köşe modelin yüzeyine bırakılır, komşu köşelerin kaymaları birbirine
  benzer tutularak (önce sıkı, sonra gevşeyerek). Kaymalar kulakla birlikte çevresindeki üç halka ten için
  birlikte çözülür ve en dış halkada sıfırdır; kulak kafaya basamaksız bağlanır. U1'de iki kulak: modele
  uzaklık 2,7 / 2,3 mm → tek parça 1,3 mm (boy × 0,70 ve 0,73: şablonun kulağı kişininkinden çok büyük) →
  bırakılınca 0,8 / 0,7 mm (ortanca); en çok kayan köşe 8 mm.
  İlk deneme (yalnız tek parça taşıma, kafaya bağlandığı yerde bir santimetrede harmanlanarak) kulağı
  bağlantıda buruşturmuştu.
- *Kulağın rengi doğrudan modelden* (`ear_colour`). Resimlerden yansıtınca (doku erişimi kulaklara uzatılıp iki
  bakış eklenince) kulak lekeli çıktı: kulak baştan sona kıvrım ve kenar, birkaç yandan resim üstünde anlaşamıyor.
  Kulak modelin üstüne bir milimetrenin altında oturduğu için her doku pikseli modelin en yakın ten noktasının
  rengini alıyor (4 mm içinde), modelin ortanca ten rengiyle avatarın tonuna getirilerek; çevredeki üç halkada
  dokunun kendi rengine geçiyor.
- *Bir hata bulundu ve düzeltildi:* bu araçtaki üç renklendirme adımı (`tone_by_place`, `ear_colour`,
  `--skin-beyond`) avatarın doku haritasını dikey ters okuyordu (avatarın doku koordinatları resmi yukarıdan
  aşağı sayıyor, buradaki uv çizimi aşağıdan yukarı). Kulağın rengi boyna yazılınca ortaya çıktı. Yerel tonun
  önceki halindeki kenar çizgileri de bundandı; `--skin-beyond` denemesinin boyundaki yamaları da büyük olasılıkla
  (düzeltmeden sonra yeniden denenmedi).

Ardından (kullanıcı: "saçın arkası haricinde kalanları da yap"):

- *Kulağın çevresindeki saç.* Avatarda saç kulağın 2 cm kadar üstünde bitiyordu; son kısım (kulağın üstündeki açık
  tıraş, favori) "yolun" ancak küçük bir kısmı kadar koyu ve o payla çizilince avatarın teninde görünmüyordu.
  Seyrek ucun payı biraz yükseltildi (pay = (yol / 0,9)^0,7) ve saçın kenarından 8 mm'de devreye giriyor (12 idi).
  Saç artık kulağa kadar açılarak iniyor; videonun saçıyla örtüşme 0,71'den 0,76'ya çıktı.
- *Kulağın üst kökündeki iz.* Kulağın rengi çevresindeki üç halkaya da taşınıyordu; kulağın üstünde model saç
  olduğu için tene iz bırakıyordu. Artık yalnız bir halka, yarı payla.
- *Göz kapakları mor çıktı, düzeltildi.* Doku haritası doğru okununca yerel ton göz ve burun deliği açıklıklarına
  da uygulandı (ortak kod oraları da tonla boyuyor); göz çevresinin gölge rengini alan kapaklar morardı. Yerel
  ton artık yalnız yüzün çevresindeki dolguya uygulanıyor (dokunun kenarına değen dolgu).
- *Boyun dokusu (`--skin-beyond`) düzeltmeden sonra yeniden denendi:* yine köşeli yamalar; kapalı kaldı. Avatarın
  boynu modelin boynuna oturmadan olmuyor.

- *Çene altında çift sakal şeridi* (kullanıcı, videodan bir kareyle: "bu aralık normal mi"). Alttan bakış
  eklenince çene altından doku alma sınırı 5 mm'den 30 mm'ye çıkarılmıştı. Avatarın boynu modelin boynuna
  oturmadığı için çene altındaki sakal boynun üstüne ikinci bir şerit olarak düştü, üstünde çıplak bir boşlukla.
  Telefonların 5 mm kuralına dönüldü; sakal çene çizgisinde bitiyor. Yukarıdaki "30 mm" anlatımı artık geçerli
  değil.

Kalan: saçın arkası boş (videoda arkadan kare yok). Favori ile sakal arasında kulağın önünde hâlâ ince bir
boşluk var. Boyun ve omuzlar düz tonda; çene altında sakal yok. Ağız açılınca dişler grimsi yeşil ve tek blok
gibi görünüyor (bakılmadı).

**Saç ile kafanın ayrılmaması** (kullanıcı: "en önemli işlerden biri saçın kafaya tam oturması ve asla birbirinden
ayrılmamaları"). Ayrılma üç yerden geliyordu: saç ile kafa iki ayrı yüzey; saç kafayla birlikte hareket etmiyor
(saç dosyasındaki bağ alanı boştu); kısa saç ayrı ağda yarı saydam çizildiği için altından düz ten rengi kafa
derisi görünüyordu. Üçü de `tools/hair_from_capture.py`'de, varsayılan olarak açık (`--no-scalp` eskisini verir):

1. *Kısa saç kafa derisine işleniyor* (`paint_scalp`). Kafa derisinin her doku pikseli (`M_Face`, `M_BackHead`),
   kendi normali boyunca 3 cm içinde hemen üstündeki saç yüzeyinin rengini ve "ne kadar saç" değerini alır; bu
   değerle derinin renginin üstüne serilir. Gür saçın altında deri saç rengindedir; kısa saçı deri taşır, tıraşlı
   bir kafadaki gibi. Resimler derinin kendi resimlerinin yanına yazılır (`<parça>_scalp.rgba`), avatarın satırları
   onlara çevrilir; derinin kendi resimleri değişmez. Parçaların kenarlarının ötesi en yakın iç pikselin rengiyle
   doldurulur (yoksa yüz parçası ile başın arkası parçasının birleştiği yerde açık bir çizgi çıkıyordu). U1'de
   448 bin doku pikseli saç oldu.
2. *Saç ağı yalnız hacimli yerde.* Saç yüzeyinin kafadan yüksekliği 1,5 mm'nin altındaysa saçı deri taşır, 4 mm'nin
   üstündeyse ağ, arada biri ötekine geçer. Ağ saçının %92'sini tutuyor.
3. *Saç kafaya bağlı.* Her saç noktası en yakın deri noktasına bağlanır; çizici onu o noktanın bütün blendshape
   hareketleriyle oynatır (kaş, alın).
4. *Ölçülüyor* (`check_hold`, sonuç `lay.json`'da `hold`). Deriye 5 mm'den yakın saç noktaları (kenar ve kısa saç,
   U1'de 2.935 nokta; durgunken deriden ortanca 2,3 mm) için, 55 blendshape'in her biri tam ağırlıkta: deri
   çizicinin oynattığı gibi, saç bağıyla; saçın deriden uzaklığının değişimi. U1'de en çok 0,81 mm (mouthSmileLeft);
   bağsız olsaydı 1,6 mm (browInnerUp).

Sonuç (`sides_after.jpg`, `ear_after.jpg`): kulağın üstünde ve önünde saç ile kulak arasında çıplak ten kalmadı;
yanlardaki kısa kesim videonun karelerindeki gibi tene karışarak bitiyor. "Videonun saçıyla örtüşme" sayısı
0,76'dan 0,61'e düştü, ama o sayı yalnız saç ağının piksellerini sayıyor; deriye işlenen saç ona girmiyor, bu
yüzden artık bu yöntemle karşılaştırılamaz.

Ardından (kullanıcı, kulağın arkasından bir kareyle: "hâlâ buradaki sorun çözülmemiş"): kulağın hemen üstü ve
arkası şablonun düz ten renginde kalıyordu. Üç neden ve düzeltmesi (`paint_scalp`, `ear_colour`):

- Kulağın üstündeki saç o kadar kısa ki bölütleyici saç demiyor; yalnız "saç" denen yer boyandığı için orası
  boyanmıyordu. Artık yüzün resimlerinin yapmadığı her deri pikseli (`M_Face_reached.u8`, `tools/avatar_from_video.py`
  yazar) model 3 mm içindeyse (6 mm'de sönerek) saç olsun olmasın modelin kendi rengini alıyor. Renk modelin
  ham dokusundan (saç dokusunda saçın yanındaki ten pikselleri saç rengine çevrilmiş), resimlerin de modelin de
  gösterdiği tene göre kanal başına bir kazançla (U1'de 1,00 / 1,01 / 1,06).
- Başın arkasında modelin üçgenleri büyük; nokta bulutunun arasına düşen doku pikselleri "orada bir şey yok"
  sayılıp benek benek kalıyordu. Yandaki aralık artık üçgenin boyuna göre.
- Kulağın kafaya bakan arka yüzü (başın arka parçasında) ve kulak kökünün arkası videoda hiç görünmüyor. Kulağın
  arka yüzü artık kulağın önünün en yakın yerinin rengini alıyor; boyanın ulaşmadığı öteki aralıklar en yakın
  boyalı yerin rengini (uzayda, iki parça arasında; 15 mm'den 30 mm'ye sönerek). Saç kulağın kökü dahil kulağa kadar
  boyanabiliyor; yalnız kulağın kendisi saçsız.

Sonuç: `frame_ears.jpg` (videodan iki kulak), `behind_ear.jpg`. Kalan: kulağın arkasında, başın kenarında saç
ağının arka kenarı ince koyu bir şerit gibi görünüyor (modelin bittiği yer).

Kalan: saç ağının bittiği yerde ağ (ışıklandırılmadan, fotoğraftaki gibi çiziliyor) ile deriye işlenen saç
(sahnenin ışığıyla aydınlatılıyor) arasında hafif bir parlaklık farkı var. Kulağın arkasında, ensede modelin
verisi olmadığı için deriye kırmızımsı bir şerit işlendi. Saçın arkası boş.

**İkinci video (U2, aynı kişi, 11 Aralık 2026).** 78 sn, kamera çoğunlukla sabit, kişi başını kendi çeviriyor;
oda daha karanlık (kareler U1'in yarısı kadar net). Aynı komutlar, hiçbir ayar değişmeden: 146 kare, hepsi
yerleşti (58 sn); model başın arkasının iki yanını da görüyor, ensenin tam ortasında dikey bir şerit eksik.
Oturtulan yüz modelden ortanca 0,5 mm; kulaklar 3,3 / 2,0 mm'den 0,7 mm'ye; saç kenarı ifadelerde en çok 0,54 mm.
İlk çıktıdaki iki kusur düzeltildi (`paint_scalp`):
- *Boynun önünde gri V lekesi:* modelin ten rengi boyuna da işleniyordu (yaka gölgesindeki boyun). Artık yalnız
  kulak memelerinin en alt noktasının 5 mm üstünden yukarısına, 10 mm altında sönerek.
- *Saçın arka-yanında kırmızımsı kahve lekeler:* kafaya yakın duran gür saç deriye işleniyordu; deri malzemesi
  boyananı ten gibi aydınlatıyor (alt yüzey saçılması, kırmızılaşma). Gür saç (alfa 0,75'ten büyük) artık her
  durumda saç ağında; deri yalnız seyrek saçı taşıyor. Kafadan 6 mm'den uzak duran saçın arası da derinin dolgusuyla
  değil saçla dolduruluyor.

**Saçın ışığı** (kullanıcı: "saçta ışıktan kaynaklı turunculuklar"). Videonun karelerinden biriyle aynı açıdan,
CIELAB (OpenCV ölçeği: a, b 128 çevresinde) ile ölçülerek (`sides_light.jpg`, `light_compare.jpg`: üç sahnede öncesi
ve sonrası alt alta):

| | Video | Önce | Sonra |
|---|---|---|---|
| Saç kütlesi L / b | 53 / 129 | 65 / 134 (açık, mavimsi gri) | 59 / 134 |
| Şakaktaki geçiş L / b | 83 / 136 | 59 / 153 (koyu, turuncu) | 59 / 151 |
| Yanak L / b (karşılaştırma) | 155 / 145 | 129 / 152 | 129 / 152 |

Turunculuğun dört kaynağı bulundu ve düzeltildi:
- *Saç ağı ışıklandırılmıyordu* (çekildiği gibi gösteriliyordu); sahnenin ışığına tepki vermediği için yüzün
  üstünde ayrı duruyor, odanın ışığını taşıyordu. `hairscan.mat` artık sahneyle aydınlatılıyor (mat: pürüzlülük
  0,7, yansıma 0,2; parlak yüzey odanın ışığını saçın üstüne gri bir parlama olarak koyuyordu) ve rengin %60'ı
  çekildiği gibi ekleniyor (`ownLight`, çizicide `own`).
- *Deriye işlenen saç ten gibi aydınlatılıyordu:* deri malzemesi altına kırmızı saçılma ekliyor. Deri dokusunun
  alfası artık "ne kadar deri" (yüzden yapılan avatarlarda her yerde 255, değişiklik yok); saç olan yerde saçılma
  yok, daha mat, aynı %60 çekildiği gibi (`skin.mat`, `HAIR_OWN_LIGHT`). Saçın çevresindeki kafa derisi de
  (15 mm içinde ya da bölütleyicinin biraz da olsa saç dediği yerde) böyle sayılıyor.
- *Kulak kökünün çevresi kulak rengindeydi:* kulağın iki halkası "kulak" sayılıp başın arka parçasında kulağın
  pembe-turuncu rengiyle dolduruluyordu; saç geçişinin olması gereken bant tam o. Artık yalnız kulağın kendisi.
- *Modelin dokusu yere göre farklı ışıkta:* Object Capture dokuyu farklı ışıkta çekilmiş karelerden harmanlıyor
  (bu videoda bir yan sıcak lambaya dönük; bir şakak b 155, öteki 145). Modelin renkleri artık yüz dokusuyla
  örtüştüğü yerlerdeki orana göre yer yer düzeltiliyor (2 cm'lik ağırlıkla; yakında örtüşme yoksa tek kazanç),
  saç ağının dokusu dahil.

Kalan: şakaktaki geçiş videodakinden hâlâ koyu ve sıcak (yanak da öyle: sahnelerin ışığı genel olarak videodaki
ofisten sıcak). Bu değişiklikler yalnız Mac'te; `skin.mat` ve `hairscan.mat` telefonlar için derlenmedi.

**Saç ayrı bir 3B dosya olarak** (`tools/export_hair.py <avatar klasörünün üstü> <Object Capture klasörü>`):
`hair.usdz` (Mac'te ve iPhone'da Quick Look ile açılır, döndürülür) ve `hair.glb` (Blender, tarayıcı görüntüleyiciler).
Metre, Y yukarı, yüz +Z'ye bakıyor. İki parça, avatarda çizildiği gibi: saç ağı (dokusu ve kesiği alfada) ve
deriye işlenen kısa saç (derinin saç altındaki üçgenleri, işlenmiş resim ve alfa olarak "ne kadar saç",
`<parça>_scalp_hair.u8`; deri gelmesin diye). Doku çekildiği ışığı taşıdığı için glTF'te ışıksız
(`KHR_materials_unlit`), USDZ'de mat ve kendi ışığıyla. U2'de saç ağı 11.712 köşe, 20.874 üçgen; kısa saç
2.613 üçgen; dosyalar 6 MB. Dosya geri okunup çizilerek denetlendi (`hair_export_views.jpg`); Quick Look ile
açılması bu Mac'te otomatik denenemedi (önizleme aracı takıldı).
`out/hair_video/U2/avatar_head/` (`sides_after.jpg`, `check.jpg`, `avatar_talk.mp4`, `hair.usdz`, `hair.glb`).

**Video** (kullanıcının isteği: her geliştirmenin sonunda avatarın mimikli bir konuşmayla oynadığı, kameranın
sağa sola döndüğü bir video). `tools/avatar_video.py`: yüzü yalnız uygulamanın kendi ses → blendshape yolu
oynatır. Her WAV için `core/build/speech_cli` ortak konuşma kodunu (ağ ve ardından denetleyici) çalıştırır;
ağırlıklar avatarın kendi şekil sırasıyla gelir (`assets/core/render_ict/blendshapes.txt`): ağız, ve
denetleyicinin eklediği göz kırpma, kaş, gülümseme ve bakışlar. WAV verilmezse uygulamanın on örnek klibinden
yüzün en çok oynadığı üçü kullanılır. Kamera başın çevresinde 9 saniyede bir ±55° döner ve başın tamamı,
saçıyla ve boynun bir kısmıyla, her açıda kadrajda kalacak kadar geride durur (U1'de 1,35 m; sahnelerin kendi
kamerası telefonun yakın yüz görünümü, 1,05 m, saçın üstünü kesiyordu; `--distance` ile elle verilir). Telefonların
çizicisiyle kare kare çizilir, ffmpeg ile sesle birleştirilir (720×720, 30 kare/sn, 25 sn; M5 Pro'da yaklaşık
2 dakika). `out/hair_video/U1/avatar_head/avatar_talk.mp4`.

İlk sürümü yanlıştı (kullanıcı: "blendshape hiç olmamış, bizim modeli kullanmıyor musun?"). Hazır ağırlık
paketlerinin 55 sütunu testlerin 18 isimlik listesiyle eşlenmişti: yalnız ilk 18 sütun, yanlış isimlerle
kullanılıyordu; `jawOpen` ve öteki ağız şekilleri hiç gelmiyordu ve yüzü neredeyse tamamen araca elle yazılmış
bir mimik dizisi oynatıyordu. Şimdi sütunlar avatarın sırasıyla okunuyor, paket her seferinde `speech_cli` ile
yeniden üretiliyor ve sütun sayısı tutmazsa araç duruyor. Elle yazılmış mimikler yalnız `--more-expressions`
ile eklenir (modelin kullanmadığı şekilleri de oynarken görmek için); varsayılan olarak kapalı.

Sonuç (sayfa `out/hair_video/U1/avatar_head/hair_scan.jpg`: videonun kareleri; avatar, ortak kodun
resimlerden yaptığı saçla; avatar, modelin saçıyla. Çene yakından: `out/hair_video/U1/avatar_head/neck.jpg`.
Aynı videonun üç karesiyle bugünkü yöntem: `out/hair_video/U1/avatar_frames/hair_scan.jpg`. Kişi maskeli ilk
deneme: `out/hair_video/U1/avatar_video/`):

| | Aynı videonun üç karesi (bugünkü yöntem, derinliksiz) | Videonun modeli |
|---|---|---|
| Oturtulan yüz, modelin yüzeyinden (ortanca / %90) | 1,5 mm / 3,9 mm | 0,5 mm / 4,0 mm |

- Biçim adımında 2.487 köşe 1 mm'den, 547 köşe 5 mm'den fazla kaydı (en çok 13,7 mm). Gözle (değerlendirme
  Claude'un): üç kareli avatar aynı kişinin daha zayıf, genel bir hali; modelden gelen belirgin biçimde
  daha çok o kişi (kaş çıkıntısı, burun, dudaklar, sakalın biçimi, çene).
- Biçim adımının ilk halinde burun kanadında yırtık çıktı (burun deliklerinin içi de modele çekiliyordu);
  burun delikleri yerinde tutulunca düzeldi.
- Saç önden, yandan ve tepeden modelin saçı (19,4 bin üçgen). **Arkası delik**: kişi videoyu kendisi
  çektiği için başının arkası hiçbir karede yok.

Bilinen eksikler: tek kişi, tek video. Avatar videodaki kişiden hâlâ daha ince duruyor: çene hizasında yarı
genişlik modelde 41 mm, avatarda 30–36 mm (biçim adımı çenenin en altına tam ulaşmıyor), boyun da ince. Ten
rengi karelerdekinden açık. Kapak açıklığı tek bir sayıyla ve iki göze birden uygulanıyor; kapağın biçimi
(kıvrımı, iki göz arasındaki fark) hâlâ şablonun. Videoda kişi çoğu karede aşağı baktığı için ölçülen açıklık
karşıya bakarkenkinden biraz düşük olabilir. Alındaki saç çizgisi yer yer düz kesik. Boyunda sakalın bittiği yerde doku birkaç milimetrelik
soluk bir kenarla düz tene geçiyor. Kafatasının saçın altındaki biçimi hâlâ tahmin. Baş kıpırdamadan,
başkasının çektiği ve arkayı da gören bir videoyla ("En iyi çekim") denenmedi. Yalnız Mac'te; Object
Capture'ın telefon kısıtları yukarıdaki gibi.

Çizicide: çenenin boyuna düşen gölgesinin kenarı basamaklı (gölge haritası kameradan 5 m'ye kadar olan
derinliğe yayılıyor). Avatarın satırlarına isteğe bağlı `shadowfar <metre>` eklendi (verilmezse 5, eskisi
gibi); 1,6–1,8 ile basamaklar yaklaşık üçte birine iniyor ama kenar yine sert. Sahnelere yazılmadı.

```bash
.venv/bin/python tools/video_frames.py <video> out/hair_video/<ad>/frames --count 150 --masks head
out/bin/object_capture out/hair_video/<ad>/frames out/hair_video/<ad>/oc --detail full --masks out/hair_video/<ad>/frames/masks
.venv/bin/python tools/avatar_from_video.py out/hair_video/<ad>/oc --frames out/hair_video/<ad>/frames --out out/hair_video/<ad>/avatar
.venv/bin/python tools/hair_from_capture.py out/hair_video/<ad>/oc --frames out/hair_video/<ad>/frames \
    --avatar out/hair_video/<ad>/avatar --texture 2048 --name scan
.venv/bin/python tools/avatar_video.py out/hair_video/<ad>/avatar out/hair_video/<ad>/avatar/avatar_talk.mp4 \
    --scan out/hair_video/<ad>/oc --scene ofis
```

## Mac uygulaması (Avatar Stüdyo, `mac-app/`)

Mac, iPhone ve Android aynı C++ çekirdeği ve aynı Filament çizicisiyle çalışıyor; Mac uygulaması, bir
değişikliğin ilk sonucunu telefonlara taşımadan görmek için. Telefonların ortak dosyaları olduğu gibi
kullanılıyor: `core/src` (oturtma, doku, konuşma, yüz denetleyicisi), `filament_renderer/avatar_renderer.cpp`,
iPhone uygulamasının `FilamentBridge.mm`, `FaceController.swift`, `SpeechDriver.swift` ve `Audio/` (Core ML
yolunun mel kodu). Mac'e özel olan: ekranlar, Metal görünümü (`NSView` + `CAMetalLayer`, ekran yenilemesine
bağlı), kamera ve iki Python aracı.

Üç iş:
- **Videodan avatar.** Video seçilir ya da pencereye bırakılır; uygulama `tools/mac_make_avatar.py make`'i
  çalıştırır ve adımlarını gösterir: kareler (`video_frames.py --masks head`), Object Capture
  (`out/bin/object_capture`, yoksa derlenir), yüz ve kafa (`avatar_from_video.py`), saç
  (`hair_from_capture.py --no-sheet`), son dokunuşlar (avatarın işi modelin saçını çizer, kitaplık için küçük
  resim, saç ayrıca `hair.usdz` / `hair.glb`). Kitaplık `out/mac_app/avatars/<klasör>/`'de (kişi resimleri
  depoya girmez; yol boşluksuz olmalı, çizicinin iş dosyası yolları sözcük sözcük okuyor). Var olan bir avatar
  `mac_make_avatar.py adopt <avatar_from_video çıktısı> <Object Capture klasörü> <kitaplık klasörü>` ile eklenir.
  Her aracın süresi üretim ekranında canlı akar (başlangıcıyla), çıktı satırları da kaçıncı saniyede
  geldiklerini gösterir. Süreler avatarın klasöründe saklanır (`timings.json`) ve avatarın "Ayrıntılar" penceresinde durur (listede sağ tık ya da üstteki ⓘ).
  Birbirini beklemeyen araçlar aynı anda çalışır: iki Object Capture modeli, yüz (ikinci model sürerken), iki saç. Ağır doku
  hesapları çekirdeklere bölünür (`avatarproto/spread.py`); çıktı tek çekirdektekiyle bayt bayt aynıdır. İkinci model yalnız
  tepe saçını verdiği için başın dik olduğu bölümden yarı kare alır (`video_frames.py --sparse`).
- **Ağ görünümü.** Avatarın üstündeki seçici: "Avatar", "Avatar + ağ", "Ağ", "Noktalar". Çizici ağı avatarın kendi
  vertex'lerinden çizer (`Renderer::setMeshView`, `mesh.mat`), yani ifadelerle ve başla birlikte hareket eder; yanında parça
  parça vertex ve üçgen sayıları durur (`meshParts`). Malzemesi yalnız Mac paketinde. Araçlarda: işe `meshview 1|2|3` satırı.
- **Örnek seslerle konuşma.** Uygulamanın on örnek sesi (ve istenen bir WAV) `mel2blendshape.mlpackage` ile
  (Core ML; uygulama paketine derlenir) ya da ortak C++ yolu (`core/src/speech.cpp`, telefonların bugün
  kullandığı) ile blendshape'e çevrilir ve sesle birlikte oynatılır (`SpeechPlayback`, sesin saati).
- **Mac kamerasıyla canlı.** Mac'te ARKit yüz takibi yok; Android'deki gibi MediaPipe yüz modeli
  (`ios-capture/Resources/face_landmarker.task`) ve 52 blendshape değeri, `tools/live_face_helper.py` ile:
  uygulama kameranın resmini (640×360, aynalanmış) yardımcıya verir, yardımcı değerleri ve baş dönüşünü
  (Android'deki gibi göz köşelerinden) döndürür; bir resim yoldayken kameranın ötekileri atlanır. Değerler
  ortak denetleyiciye aynalamadan gider (resim zaten aynalanmış), kaş kazançları ve dudak kapatma Android'le
  aynı; ilk bir buçuk saniye (ve "Dinlenme yüzü" düğmesi) dinlenme yüzü sayılır.

Ekranda ayrıca: sahne (ofis, ev, dış), uzaklık, elle döndürme, salınım, baş ve boyun (aşağıda); o an çizilen en güçlü blendshape'ler;
dışa aktarma (saçı Quick Look'ta açma, `tools/avatar_video.py` ile konuşma videosu).

```bash
cd mac-app && xcodegen generate
xcodebuild -project AvatarStudio.xcodeproj -scheme AvatarStudio -configuration Debug -derivedDataPath build build
open build/Build/Products/Debug/AvatarStudio.app
```

Denenenler (11 Aralık 2026): uygulama derleniyor ve açılıyor; U2 avatarı ortak çiziciyle canlı çiziliyor;
Core ML ile örnek ses (242 kare, mel 97 ms, model 609 ms) sesle birlikte oynuyor, blendshape paneli canlı;
canlı yardımcı videodan bir kareyle 52 değer döndürüyor (gidiş-dönüş 4,6 ms). Kamerayla canlı kip bu
oturumda açılmadı (kullanıcı deneyecek). Uygulama projeye bağlı: Python ortamı (`.venv`) ve araçlar
`Info.plist`'teki proje yolundan çalıştırılıyor (`AVATAR_PROTOTYPE_ROOT` ile değiştirilebilir); yalnız Apple
Silicon (Filament'in Mac kitaplıkları arm64). `ios-capture/Sources/SpeechDriver.swift`'te yalnız iOS'a ait ses
oturumu satırları `#if os(iOS)` içine alındı (iPhone'da değişiklik yok).

### Performans kartı ve yan panel (14 Aralık 2026)

Kullanıcı arayüzde süreçlerin ne kadar bellek tükettiğini görmek istedi; yan paneldeki tasarım sorununun da
çözülmesini istedi.

- **Yan panel.** Kartlar pencerenin sağ kenarını aşıyor ve kesiliyordu: "21° so…", "150 bin l…", "Sıfırla".
  `LabeledContent` satırları etiket, kaydırıcı ve değeri kendi istedikleri genişlikte diziyordu.
  - Artık her kaydırıcı ortak bir satır (`SliderRow`, `UI/Theme.swift`): etiket 92 pt, kaydırıcı kalan yer,
    değer sağda 68 pt.
  - Panel 360 pt. "Uzaklık" ve "Döndür" de değerlerini gösteriyor.
  - "Sıfırla", "Açıları sıfırla" adıyla açı kaydırıcılarının altında.
- **Performans kartı** (Sahne kartının altında, saniyede bir; `Sources/ProcessMeter.swift`):
  - **Uygulama ve çizici:** bellek (son dakikanın çizgisiyle) ve işlemci.
  - **Çizim:** kare hızı (çizgisiyle), kare başına işlemci süresi (denetleyici, ağırlıklar, çizicinin çizim
    çağrısı), bir karenin istenmesinden GPU'nun bitirmesine (`avatar::Renderer::lateness`).
  - **Yanında çalışanlar:** MediaPipe yardımcısı (canlı kipte, saniyedeki ölçüm sayısıyla), konuşma videosu
    üretimi, videodan avatar yapımı. İkisinde alt süreçler de toplanıyor.
  - **Son konuşma klibi:** kare sayısı, mel ve model süreleri, hangi yolla.
- **Nasıl ölçülüyor.** Değerler sistemden okunuyor (`proc_pid_rusage`, Etkinlik Monitörü'nün okuduğu yer):
  - Bellek fiziksel ayak izi; Apple silicon'da GPU'nun arabellek ve dokuları da içinde.
  - İşlemci, son okumadan beri bir çekirdeğin yüzdesi. Süreler Apple silicon'da makine zaman birimiyle geliyor,
    zaman tabanıyla çevriliyor.
  - Avatarın ve konuşmanın kendi koduna ölçüm eklenmedi (8 Aralık'taki karar telefonlar içindi: ölçüm Xcode'un
    araçlarıyla). Telefon uygulamaları değişmedi.
- **İlk okumalar** (U2, Ofis sahnesi, bu Mac): uygulama 530–552 MB, işlemci bir çekirdeğin %32–52'si; 112–120
  kare/sn (ekran 120 Hz); kare başına 0,3–0,6 ms işlemci; GPU'nun bitirmesi 6,4–10 ms. Konuşma videosu
  üretilirken kart onu "2 süreç, 34 MB" olarak gösterdi.
- **Aynı gün, kullanıcının ikinci ekran kaydından sonra.**
  - **60 kare/sn.** Mac ekranın yenilemesiyle 120 kare/sn çiziyordu; telefonlar en çok 60 (iPhone 30–60,
    Android 60 Hz). Kullanıcı bütün platformlarda aynı olmasını istedi. Mac'in çizim döngüsü artık 30–60,
    tercih 60 (`preferredFrameRateRange`). Konuşmanın değerleri saniyede 30 kare.
  - **Sürüklerken genişleyen panel.** Bir kaydırıcı sürüklenirken panelin içeriği panelden geniş açılıyor, iki
    yandan kesiliyordu. Dikey `ScrollView` içeriğini kendi genişliğine tutmuyor. Sütunun genişliği artık sabit
    (332 pt); Işık kartının açıklaması da sarıyor.
  - **Uzaklık sürüklenirken.** Kameranın uzaklığı çiziciye iş dosyasıyla verildiği için her değişiklikte avatar
    baştan yükleniyordu. Kayıtta kare hızı 27'ye indi, bellek 705 MB'a çıktı. Artık kaydırıcı çeyrek saniye
    durunca bir kez yükleniyor.
  - Uygulamada: kart 60 kare/sn gösteriyor, kare başına 0,7 ms işlemci; panel pencerenin içinde. Kullanıcı
    denedi: "daha iyi oldu".
- **Bellek: yüklemeden sonra işlemcide kopya tutulmuyor** (aynı gün; ortak çizici, Mac + iPhone + Android).
  Kullanıcı 520–620 MB'ı fazla buldu. `footprint` ile dağılım (U2, Ofis, Retina pencere): GPU belleği ~306 MB,
  ekrana giden yüzeyler 37 MB, işlemci tarafı (malloc) ~140 MB.
  - **Ne vardı.** Çizici dosyalardan okuduklarını avatar yüklü kaldıkça tutuyordu, oysa GPU'ya verildikten
    sonra kullanılmıyorlar. Bunlar: dokular (yüz ve saç 2048²), saçın ve kirpiklerin dosyaları, oda ışığı
    dosyaları ve her şeklin her noktayı ne kadar oynattığı (16,5 MB).
  - **Ne değişti.** Yükleme bitince `flushAndWait` ile Filament'in bunları kopyaladığından emin olunuyor, sonra
    bırakılıyor (`Impl::letGo`).
  - **Ne kalıyor.** Dinlenme şekli ve yüzey yönleri (blendshape'ler her karede bunları oynatıyor), şekillerin
    seyrek hareketleri, saçın dinlenme şekli.
  - **`anchors()`.** Telefonların süzgeçleri her karede kullanıyor. Her şeklin kendi noktasının yönü ve
    şekillerin o noktayı oynatması yüklemede ayrıca saklanıyor (55 × 55 × 3 sayı).
  - **Denetim.** Eski ve yeni çizici U2'nin 39 karesini bayt bayt aynı çizdi; `anchors()` çıktısı da aynı.
    Testler 20/20; Mac, iPhone (imzasız) ve Android derlendi.
  - **Mac'te ölçüm** (aynı avatar, sahne ve pencere; yeniden açılıştan 25 sn sonra, üç okuma): 533 → 484–490 MB.
    Malloc Large 64 → 22 MB; GPU belleği değişmedi (306 MB).
  - Telefonlarda ölçülmedi; aynı kopyalar orada da bırakılıyor.
  - **Kalan büyük pay GPU'da.** Retina pencerede 4 kat kenar yumuşatmalı çizim yüzeyleri ve dokular. Mac'e
    özel bir çözünürlük ya da yumuşatma ayarı yapılmadı.

### Blendshape'leri elle deneme (14 Aralık 2026)

Kullanıcı istediği blendshape'e istediği değeri verip avatarda nasıl çalıştığına bakmak istedi.

- **Yer.** Yan paneldeki "Blendshape'ler" kartının altında açılır "Elle dene" bölümü
  (`mac-app/Sources/UI/AvatarStudioView.swift`: `WeightsCard`, `ManualShapes`, `ShapeGuide`).
- **Seçmek.** "Blendshape ekle" menüsünde şekiller yüz bölgesine göre alt menülerde: Kaşlar, Gözler, Yanaklar,
  Burun, Çene, Ağız. 55 şekil tek listede ekranın altından taşıyordu. Eklenen şekil menüde soluk görünüyor.
- **Değer.** Her eklenen şeklin 0–1 kaydırıcısı, kaldırma düğmesi ve ne yaptığını anlatan bir satırı var
  ("Left/Right" kişinin kendi solu/sağı). "Hepsini 0 yap", "Hepsini 1 yap", "Temizle".
- **Nasıl uygulanıyor.** Her karede denetleyicinin verdiği ağırlıkların üstüne yazılıyor
  (`FaceInputs.manual`, `AvatarRenderView.swift`). Seçilen şekil konuşmanın, canlı yüzün ve göz kırpmanın
  verdiği değerin yerine geçiyor; geri kalan yüz oynamaya devam ediyor.
  - "Yalnız bunlar çizilsin" açıkken öteki bütün ağırlıklar 0; şekil tek başına görünüyor.
  - Değer, denetleyicinin dudak dolgusu gibi düzeltmelerinden sonra konuyor: çiziciye ham değer gidiyor.
- **Görünürlük.** Elle değer varken tuvalde turuncu "Elle N blendshape" etiketi; üstteki canlı listede o şekiller
  turuncu.
- **Denendi** (U2): `browInnerUp`, `jawOpen`, `mouthSmileLeft`, "Yalnız bunlar", kaydırıcı, "Temizle".
  `jawOpen` 1'de ağzın içinde dişler hemen hiç görünmüyor (bilinen açık).
- Yalnız Mac uygulaması; ortak C++ kodu ve telefonlar değişmedi.

### Baş ve boyun: başı boyun üstünde çevirmek (11 Aralık 2026)

Önceden avatarın boynu hiç oynamıyordu: telefonlarda ve Mac'te "baş dönüşü" kameranın başın etrafında
dönmesiydi (`setYaw`), baş, boyun ve omuzlar birlikte. Şimdi ortak çizicide `setHeadPose(yaw, pitch, roll)`
var (`filament_renderer/avatar_renderer.h`); omuzlar yerinde kalır, baş boynun üstünde döner:
- **İki eklem.** Baş omurganın tepesinde (kulak memeleri hizasında, kafanın yarısı geride) ve boyun
  omuzların üstünde (boynun dibinde). Dönüş ikisine paylaşılır: sağa-sola dönüşün %55'i, başı öne-arkaya
  eğmenin %40'ı ve yana yatırmanın %35'i baş ekleminde, kalanı boyunda. Böylece boyun tek bir yerden
  kırılmaz, boyunca bükülür ve burulur.
- **Her noktanın payı.** Başın payı, ensedeki kafatası tabanından çene altına inen bir çizginin üstünde 1,
  çizginin 1,5 cm çevresinde 1'den 0'a iner. Boynun payı da o çizgiden omuzların üstüne doğru 1'den 0'a
  iner, boynun yanlarında (omuzlarda) sıfırdır. Bir nokta önce kendi payı kadar baş ekleminde, sonra kendi
  payı kadar boyun ekleminde döner. Baş eklemi boyunla birlikte gider, omurgada olduğu gibi.
- **Neler başla gider.** Gözler, dişler, kirpikler ve saç da aynı paylarla döner; yüzeyin yönleri de
  döner, böylece ışık ve gölge doğru düşer. İşlem işlemcide, blendshape'lerin hemen ardından yapılır.
  Paylar 64 basamaktır, eklemlerin dönüşleri poz başına bir kez hesaplanır.
- **Yerler gözlerden ölçülür.** Gözlerin ortası esas alınır ve göz arası uzaklığa göre ölçeklenir (şablonda
  6,2 cm). Ortak topolojideki her avatarda çalışır; avatar dosyalarında değişiklik gerekmez.

**Kullanım:**
- **İş dosyası.** `turn <yaw> <pitch> <roll>` satırı, ardından gelen `frame` satırlarının duruşunu verir.
  `tools/render_device_avatar.py` buna göre kareyi `(kamera açısı, ağırlıklar, (yaw, pitch, roll))` olarak
  alır.
- **Video.** `tools/avatar_video.py --head`, konuşurken başı yavaş ve düzensiz dalgalarla oynatır: sağa-sola
  40°, öne-arkaya 18°, yana 12°.
- **Köprü.** `FilamentBridge` `setHeadYaw:pitch:roll:` ile iPhone ve Mac'te kullanılabilir. Telefon
  uygulamaları henüz çağırmıyor.

**Mac uygulamasında:**
- **"Baş ve boyun" kartı.** Sağa-sola (±80°), aşağı-yukarı (±45°) ve yana yatırma (±40°) kaydırıcıları.
- **Konuşurken baş hareketi.** "Konuşurken başını oynatsın" açıkken baş, videodaki dalgalarla kendiliğinden
  oynar: konuşurken tam, susarken üçte bir; geçişler yumuşak. "Hareket" kaydırıcısı miktarı %20–150 arasında
  ayarlar. Kaydırıcıların değeri bunun üstüne eklenir; kameradaki kişinin yüzü öne geçince bu hareket söner.
- **Dışa aktarma.** "Videoda baş da oynasın" açıkken konuşma videosu `--head --swing 35` ile üretilir.
- **Canlı kipte.** "Kamerada başımı izlesin" açıkken kişinin baş duruşu avatarın başını çevirir; kapalıyken
  eskisi gibi kamera döner.
  - **Duruşun ölçülmesi.** Duruş yüz noktalarından ölçülür (`tools/live_face_helper.py`, `head`): göz
    köşesinden göz köşesine bir eksen, çeneden alna bir eksen. Dinlenme yüzüyle birlikte dinlenme duruşu da
    ölçülür ve ondan farkı uygulanır; kamera tam karşıda olmasa da sorun olmaz.
  - **Yumuşatma.** Duruş kareden kareye yarı yarıya yumuşatılır.
  - **Doğrulama.** İkinci videonun karelerinde sağa-sola açı eski göz köşesi ölçümüyle aynı çıktı (ör. −67,6°
    ve −67,7°). Yukarı bakan karelerde öne-arkaya açı eksi, aşağı bakanlarda artı.

**Sınırlar:**
- **Çene altı ve ense.** Baş dönünce o alanlar daha çok görünüyor. Orada doku resimlerin ulaşmadığı ten
  rengiyle doldurulmuş, biraz turuncu duruyor; bu, saçın ışığından gelmiyor, dokunun kendisi.
- **Büyük açılar.** Çok büyük açılarda (80°'nin üstü) boynun önü gergin görünüyor.

### Baygın gözler (11 Aralık 2026)

Kullanıcı Mac uygulamasının canlı kipinde gözlerin "her an kapanacakmış gibi" baygın durduğunu söyledi. İki
neden bulundu.

**1. Dinlenmedeki kapak payı yanlış ölçülmüştü.**
- **Ne oluyordu.** `rest_lids`, kişinin göz açıklığını düz karşıdan çekilmiş karelerden ölçüp avatara
  dinlenmede bir miktar `eyeBlink` veriyor. Ancak elde tutulan telefonla çekilen videoda kişi çoğu karede
  ekrana, yani merceğin altına bakıyor; üst kapak da gözle birlikte iner. Bu yüzden ölçüm 0,279 çıktı ve
  avatara %15 kapak kapatma verildi.
- **Ne değişti.** Artık yalnız merceğe bakan, göz kırpmayan kareler sayılıyor: MediaPipe'ta iki gözün
  `eyeLookDown` ve `eyeLookUp` değerleri 0,15'in, `eyeBlink` değeri 0,2'nin altında olmalı. Bunlardan açık
  uçtaki değer alınıyor (90. yüzdelik), çünkü bir kare kapağı hiçbir zaman olduğundan yukarıda göstermez.
- **Gerekçe.** Kişinin merceğe bakan kareleriyle yan yana konunca, ortanca değerle (0,281) bile avatarın
  kapağı kişininkinden aşağıda kaldı. İkinci videoda 19 düz karenin 8'i merceğe bakıyor; değerleri 0,248 ile
  0,304 arasında.
- **Sonuç.** Kapak payı %15'ten %5'e indi.

**2. Canlı kipte aşağı bakış göz kapağına iki kez sayılıyordu.**
- **MediaPipe tarafı.** MediaPipe'ın `eyeBlink` değeri göz aşağı bakınca yükseliyor. Videonun karelerinde
  `eyeLookDown` 0,75 iken `eyeBlink` 0,5, `eyeLookDown` 0,1 iken `eyeBlink` 0,1.
- **Avatar tarafı.** Avatarın kendi `eyeLookDown` şekli de üst kapağı indiriyor; 0,7'de göz neredeyse kapalı.
  Kişi yalnız kameranın altındaki ekrana baktığında ikisi birlikte avatarın gözünü kapatıyordu.
- **Ne değişti.** Mac uygulamasında (`LiveCamera.swift`) kapağa yalnız aşağı bakışın açıklamadığı kadarı
  gidiyor: `eyeBlink − 0,5 × eyeLookDown`, her göz için ayrı. Dinlenme yüzü de bu değerlerden ölçülüyor.
  Ayrıca aşağı bakışın kazancı 0,5; bu oranda göz aşağı baktığı belli olur ama açık kalır.
- **Telefonlar.** Bu iki ayar şimdilik Mac'te; Android de MediaPipe kullandığı için aynısını alabilir.

### Kaşlar iki yanda eşit (11 Aralık 2026)

Kullanıcı sağ kaşın sol kaş kadar kalkmadığını söyledi. Avatarın kaş şekilleri iki yanda eşit (en çok 8,6 mm);
fark, şekillere giden değerlerdeymiş.

- **Konuşma.** Ses modeli sol dış kaşı sağdakinin iki katı kaldırıyor: paketteki 10 klipte `browOuterUpLeft` en
  çok 0,31–0,38, `browOuterUpRight` 0,17–0,19. `config/speech_model.txt` artık iki yanın ortalamasını iki kaşa da
  veriyor (`map` satırları, 0,6 + 0,6); `browDown` için de aynısı geçerli. Şimdi iki kaş da en çok 0,29–0,34'e
  çıkıyor. Ayar dosyası iPhone'a ve Android'e de kopyalandı. `tools/avatar_video.py` artık bu dosyayı
  `speech_cli`'ya veriyor; daha önce vermiyordu.
- **Canlı kip (Mac).** MediaPipe'ın kaş değerleri de iki yanda eşit yükselmiyor. Telefonlar her kaşın yüksekliğini
  yüz noktalarından ölçüyor (`avc_brow_heights`); Mac bunu yapmıyordu. Artık `live_face_helper.py` 478 noktayı da
  gönderiyor. `LiveCamera` kaş yüksekliklerini ortak kodla ölçüyor, dinlenme yüzündekini (ortanca) çıkarıyor ve
  `setLiveBrows` ile kontrolcüye veriyor; telefonlarda olduğu gibi, hangi kaş kalktıysa onu gösteriyor.

### Boyundaki kırışıklar ve çene altındaki diş (11 Aralık 2026)

Kullanıcı boyunda kırılmalar gördü: ortadan inen bir çizgi, yanlarda kıvrımlar, gırtlakta bir tümsek ve çenenin
altında koyu, sivri bir leke. Vertex sayısı bunların nedeni değil; nedeni üç ayrı şey.

- **Boyunun şekli.** Şablonun kendi boynu pürüzsüz. Ortak kodun kişiye uydurduğu şekil, şablon ortalaması ile
  100 kimlik şeklinin karışımı. Yüzde bu karışım kişinin kendisi, ama boyunu hiçbir resim ölçmüyor. Kimlik
  şekilleri tarandıkları kişilerin boyun ayrıntılarını (gırtlak, kaslar, kıvrımlar) taşıyor ve büyük ağırlıklarla
  karışınca bunlar boyna geliyor. Taramaya oturtma (`reshape`) boynu yalnız 0,5 mm oynattığından suçlu o değildi.
  Artık `smooth_neck` var: çenenin 5 mm altından aşağıya (30 mm'den sonra tam) kafanın şablondan farkı ağ üstünde
  yumuşatılıyor. Boyun bu kişinin genişliğini ve eğimini koruyor, tümsekler gidiyor (841 vertex, ortanca 3,5 mm, en çok 9,5 mm oynama). Doku
  da bundan sonra, yumuşamış şekil üstünde yapılıyor.
- **Çene altındaki diş.** Bu bir doku sorunu. Ortak kod resimleri çene çizgisinin 5 mm altında kesiyor. Sakalın
  koyu ucu orada dolgu rengine sert ve tırtıklı bir kenarla bitiyordu. `tone_by_place` artık çenenin altında resmin
  kendisini de yerin tonuna doğru soldurur, aynı mesafede (dokunun %7'si). Çenenin altı artık taramadan
  boyanıyor; aşağıdaki "Boğazın altı videodan" bölümüne bakın.
- **Eksenler.** Kodun bu kısmında yukarı yön +Z (şablonun eksenleri: X sağ, Y arka, Z yukarı). İlk denemede Y
  kullanıldığı için boyun yumuşatması yalnız 100 noktaya değmişti.
- **Çene gölgesi.** Düz renkli çizimdeki keskin kenar, çenenin boyna düşen gölgesi. Bu doğru bir gölge; kenarının
  sertliği sahnenin ışığına bağlı.

### Boğazın altı videodan (11 Aralık 2026)

Kullanıcı: videoda çenenin altını da çekmişti ama avatarda orası boştu; yukarı bakınca boğaz düz ten rengi
görünüyordu. Kişinin sakalı çenenin altını boğaza kadar kaplıyor. Taramanın boynu çenenin yaklaşık 45 mm altına
iniyor; altında kazak var. Avatarda bu bölge boş kalıyordu, çünkü avatarın boğazı taramanın 7–10 mm dışındaydı
(aşağıda 35 mm'ye kadar). Taramaya oturtma (`reshape`) yalnız ten sayılan yerlere ve 20 mm'ye kadar bakıyor;
sakalı ten saymıyor. Ortak kodun resim sınırı da (çene çizgisinin 5 mm altı) tam bu yüzden konmuştu. Artık iki
adım var:

- **`fit_under_chin`.** Çenenin 10 mm üstünden aşağıda her nokta taramanın en yakın yerine çekiliyor (sakal ya da
  ten, 40 mm içinde, aynı yöne bakan, taramanın kesik kenarından 10 mm uzak). Kaymalar üç boyutta, birlikte ve
  pürüzsüz çözülüyor; esnemeye ve bükülmeye karşı dirençli. Yüz ve taramanın erişmediği yerler (kesik kenarın
  karşısı, 25 mm'den uzak yerler) yerinde tutuluyor; bu tutma ağ üstünde yumuşakça yayılıyor. U2'de 765 nokta
  taramaya ortanca 0,9 mm'ye geliyor; en çok kayma 9,8 mm. Denenip bırakılanlar:
  - her noktayı kendi normali boyunca itmek: boğazın içbükey yerinde noktalar sıkıştı, deri katlanıp yırtıldı;
  - tutmasız üç boyutlu alan: omuzları 8 cm yukarı çekti;
  - taramanın en alçak noktasına göre tutmak: o nokta ensede, önde sakal sert bir çizgiyle bitti.
- **`neck_colour`.** Yüz parçasının çene altındaki her doku pikseli, taramanın dokusunu en yakın yüzey noktasının
  kendi doku koordinatında okuyor (4 mm içinde tam, 8 mm'de sıfır). Seyrek örnek noktalarından okumak bulanık
  sonuç vermişti. Rengin işlenmesi:
  - Payın kenarı doku üstünde 6 mm kadar yumuşatılıyor.
  - Taramanın bölgesel renk tonu (boynun bir yanındaki lamba sarısı) çıkarılıyor; parlaklık ayrıntısı kalıyor.
  - Aşağı bakan yüzeyler odanın gölgesi kadar (×1,14) aydınlatılıyor.
  - Sakal, çene çizgisindeki örtüşme şeridinde resimlerin parlaklığına getiriliyor (U2'de ×1,6). Bu kazanç
    yalnız koyu tonlara uygulanıyor; açık tenli boyun yanları bundan ağarmıştı.
  - Taramanın kesik kenarına 10–35 mm kala ve yüz parçasının doku kenarına 10 mm kala renk yerin tonuna dönüyor.

Kalan: boynun yanları ve arkası ayrı bir parça (`M_BackHead`, 512 piksellik ton resmi); oraya taramadan renk
gelmiyor.

### Çene altı: çene çizgisi boyunca, yalnız sakal (11 Aralık 2026)

Kullanıcı aynı videodan Mac uygulamasında avatarı yeniden üretti; çene altında maske iyi oturmamıştı. Görülen üç şey:
- yanda çene çizgisindeki sakalla alttaki sakal arasında bulanık bir ten şeridi;
- alttaki sakalın sert bir çizgiyle bitmesi;
- boynun yanında kenarı belirgin, açık renkli bir leke.

Nedenleri ve düzeltmeler (`tools/avatar_from_video.py`):
- **Bölge.** Bölge çene ucunun yüksekliğinde yatay bir düzlemle sınırlanıyordu. Yanlarda çene çizgisi, köşelerine
  doğru 4 cm'ye kadar yükseliyor. Arada kalan yer resimlerin kenardan görülüp bulanmış haliyle kalıyordu.
  - Artık sınır, yüz noktalarındaki çene çizgisi (`JAW_LINE`, ortak kodun `texture.cpp`'sindekinin aynısı)
    boyunca: `jaw_height` her yatay konumda çene çizgisinin yüksekliğini verir.
  - `fit_under_chin` çizginin 10 mm üstünden, `neck_colour` 2 mm üstünden başlar.
- **Okuma yeri.** Her doku pikseli taramada kendisine en yakın yere bakıyordu. Avatarla tarama arasında
  mesafe olan yerlerde bu, bir şeridin piksellerini taramanın tek bir çizgisine topluyor ve sakal sürünmüş
  görünüyordu.
  - Artık her köşe noktası kendi normali boyunca, iki yönde 20 mm içinde, aynı yöne bakan bir tarama
    yüzeyiyle kesiştiriliyor (Möller–Trumbore, yakındaki üçgenlerle hepsi birden).
  - Piksellerin taramadaki yeri, köşelerinkinin arasından ikinci bir doku çizimiyle bulunuyor.
  - U2'de yüzün 9409 noktasından 7959'u taramada bulundu.
- **Yalnız sakal.** Taramanın çıplak teni olduğu gibi konunca boynun tonundan ayrılıyor, açık renkli ve
  kenarlı bir leke kalıyordu.
  - Artık taramadan yalnız, yaklaşık 2 mm çevresiyle birlikte ten tonundan koyu olan yerler alınıyor; sakalın
    seyrek kenarı kendiliğinden yumuşak bitiyor.
  - Çıplak tende avatarın kendi tonu kalıyor.
  - Parlaklık eşitlemesi artık çene çizgisi boyunca ve yalnız sakal üstünde ölçülüyor.

Dikkat edilecek bir şey: çizici, doku çiziminde normalleri bir uzunluğuna getiriyor. Bu yüzden "bulundu mu"
işareti iki kanalda taşınıp oranından okunuyor; sıfır vektörle denendiğinde NaN çıktı ve boyun siyaha döndü.

### Çene altı sakalında silinme (11 Aralık 2026)

Kullanıcı, IMG_1183 videosunda boğazdaki sakalı iyi bulmadı: özellikle sol yanda, çene çizgisinin altında sakal
silinmiş gibiydi. Tarama ve avatar aynı kameralardan düz ışıkla yan yana çizildi (taramanın kendi dokusu; ortak
kodun dokusu, `neck_colour`'dan önce ve sonra). Taramada çene altı sakalı koyu, sık ve keskin. Sorun taramada
değil, aktarmadaydı. Üç neden:

- **Çene çizgisinin altında boş bant.** Ortak kodun resimleri çizginin 5 mm altında bitiyor. Taramanın payı ise
  çizginin 2 mm üstünden 8 mm altına kadar yavaşça artıyordu; üstüne kenar yumuşatması (6 mm) da biniyordu. Pay
  ancak çizginin 15 mm kadar altında tamamlanıyordu. Arada ne resim ne tarama vardı, ten rengi kalıyordu.
  - Artık pay çizginin 4 mm üstünde başlıyor, 2 mm altında tamamlanıyor. Çizginin üstünde resimler ve tarama
    aynı sakalı gösteriyor, bu yüzden geçiş dikiş bırakmıyor.
  - Kenar yumuşatması (artık 4 mm) yalnız dış kenarlara uygulanıyor; çene çizgisi tarafına uygulanmıyor.
- **Soluk, pul pul sakal.** Taramanın sakalı resimlerin parlaklığına getiriliyor (IMG_1183'te ×1,6). Bu kazanç
  her pikselin kendi koyuluğuna göre veriliyordu: koyu kıllar, aralarındaki açık tenden fazla aydınlanıyordu.
  Kılların dokusu yassılaşıyor, sakal pul pul ve soluk çıkıyordu.
  - Artık kazanç sakalın 2 mm çevresindeki koyuluğuna göre veriliyor; kıllar ve aradaki ten birlikte aydınlanıyor.
  - Hiçbir piksel ten tonunun onda dokuzunu geçmiyor (yumuşak bir dirsekle). Bu sınır olmadan sakalın
    ucunda kıllar arasındaki ten ağarıyor, sakalın çevresinde açık bir saçak kalıyordu.
- **Boğazda dişli kenar.** Taramanın erişildiği yer (normal boyunca bulundu mu, ne kadar yakın, kesik kenardan
  uzaklık) piksel piksel avatarın üçgenlerini izliyordu; sakalın alt kenarı diş diş bitiyordu. Artık bu pay
  doku üstünde yaklaşık 2 mm bulanıklıkla yumuşatılıyor.

İki kütüphane avatarı (U2, IMG_1183) yeni kodla yeniden yapıldı.

### Kulak arkasındaki açık halka (11 Aralık 2026)

İkinci videonun avatarında sol kulağın üstünde ve arkasında, saçın bittiği yerde açık turuncu bir halka
vardı; sağ kulakta yoktu ve sahne değişse de kalıyordu.

**Neden:** halka yüz dokusunda değil, kafanın arka dokusundaydı (`M_BackHead`). Saç boyama adımı saçın
çevresindeki şeridi de ışık bakımından "saç" sayıyordu: dokunun alfa kanalındaki saç payı, `near_hair`.
Saç kendi ışığıyla çizilir (gölge onu karartmaz, `skin.mat`'te `HAIR_OWN_LIGHT`). Bu yüzden o şeritteki ten
renkli doku, gölgede kalan tarafta parlıyordu.

**Düzeltme** (`hair_from_capture.py`):
- **Saç payı artık rengine bakıyor.** Saçın çevresindeki şerit, ışıkta ancak rengi saça benzediği ölçüde saç
  sayılıyor. Benzerlik kırmızılıkla ölçülüyor: `(R−B)/R`. Ten bu avatarda 0,48, saç 0,25; yarı yoldan
  itibaren tam saç sayılıyor.
- **Şakaklardaki geçiş korunuyor.** Şakaklardaki kısa saç geçişi gri olduğu için saç sayılmaya devam ediyor.
- **Kulak çevresinin rengi** (`avatar_from_video.py`, `ear_colour`). Kulağın çevresindeki halka artık
  modelin o noktadaki rengini alıyor; saç olsa da. Önceden yalnız modelin teninden seçiliyordu.

**Sonuç:** halka iki kulakta da kalktı, ön ve şakaklar değişmedi. Kitaplıktaki U2 bununla yeniden yapıldı
(`out/hair_video/U2/avatar_ring/`).

### Gözler bakışla dönüyor (14 Aralık 2026)

Kullanıcı, elimizdeki blendshape değerlerinde göz hareketi olup olmadığını sordu; varsa onların da oynatılmasını istedi.

- **Değerlerde ne var.** Ses modelinin 52 çıktısında gözün 14 kanalı var: `eyeBlink`, `eyeSquint`, `eyeWide` ve sekiz
  bakış kanalı (`eyeLookUp/Down/In/Out`, iki göz). Hepsi avatara zaten ulaşıyordu.
- **Neden görünmüyordu.** ICT şablonunun `eyeLook` şekilleri yalnız göz çevresindeki deriyi oynatıyor. Örneğin
  `eyeLookDown` üst kapağı 7,7 mm indiriyor, ama göz kürelerinin hiçbir köşe noktası bu şekillerde kımıldamıyor.
  Yani bakış değeri gelse de göz hep düz karşıya bakıyordu. Bu, canlı kip için de geçerliydi (ARKit, MediaPipe).
- **Ne değişti: çizici (`filament_renderer/avatar_renderer.cpp`, Mac + iPhone + Android ortak).**
  - Her göz küresi, `eyeCoordinates`'in zaten oturttuğu kürenin merkezi etrafında bir bütün olarak döndürülüyor.
  - Dönüş, o gözün kendi `eyeLook` ağırlıklarından geliyor. Ağırlık 1'de göz kendi yanına (`Out`) 30°, burna
    doğru (`In`) 30°, yukarı 25°, aşağı 30° dönüyor.
  - ARKit ve MediaPipe ağırlıkları açıya çevirmiyor. Bu açılar, gözün baş dönmeden rahatça gidebildiği aralığın
    içinde seçildi (yana ~45°, aşağı ~35°, yukarı ~30°).
  - İris, gözün çerçevesi (ışık) ve ortam gölgesi gözle birlikte dönüyor. Kirpikler ve kapağın gölgesi kapağa
    ait olduğu için yerinde kalıyor.
  - Göz dönüşü baş ve boyun dönüşünden önce uygulanıyor; böylece göz başla birlikte de dönüyor.
- **Konuşma (`config/speech_model.txt`).**
  - Model sessizlikte bile yukarı ve avatarın soluna bakıyor: `eyeLookUp` 0,23 ve 0,22, `eyeLookOutLeft` 0,14,
    `eyeLookInRight` 0,12. Bu, modelin öğrendiği kişilerin bakışı; avatarın bakması gereken yer değil.
  - Konuşurken bakış buradan yalnız birkaç yüzde oynuyor.
  - Ayar dosyasına `offset <şekil> <değer>` satırı eklendi (`core/src/speech.cpp`, bütün klip ve akış).
  - Bakış artık iki sayı olarak alınıyor: yukarı (`Up − Down`) ve avatarın soluna (`OutLeft − InLeft`,
    `InRight − OutRight`). Her biri iki gözün ortalaması, yani gözler birlikte dönüyor.
  - Sessizlikteki değer (yukarı 0,189, sola 0,088; 2 sn sessiz WAV) bu iki sayıdan çıkarılıyor. Böylece avatar
    dinlenmede karşıya bakıyor; modelin kendi hareketi olduğu gibi (kazanç 1) kalıyor.
  - Akışla bütün klip yine birebir aynı (fark 0).
  - Ayar dosyası iPhone'a ve Android'e kopyalandı; Mac uygulaması iPhone'unkini kullanıyor.
- **Ne kadar hareket.** Paketteki 10 klipte modelin bakışı yukarı/aşağı −2,3° ile +2,4°, yana −0,6° ile +1,3°
  arasında (%98'i ±1,8° içinde). Konuşmanın vurgularında göz hafifçe kalkıyor. Bu küçük bir hareket: model bakış
  için ayrı bir şey (bakışı kaydırma, başka yere bakma) üretmiyor.
- **Denetlenenler.**
  - Mac'te avatar dört yöne ve yandan bakan kamerayla çizildi; iris her seferinde doğru yöne gidiyor.
  - Konuşma videosu çizildi: `--more-expressions` ile, elle yazılmış bakışlar da var
    (`out/hair_video/IMG_1183_eyes/avatar_eyes.mp4`).
  - Mac, iPhone (imzasız) ve Android uygulamaları derleniyor. Telefonlara kurulmadı, telefonda denenmedi.
  - Canlı kipte gerçek bir yüzle denenmedi.
- **Mac uygulamasının Core ML yolu.**
  - Mac uygulamasında varsayılan konuşma yolu "Core ML (mlpackage)". Bu yol ağdan sonrasını Swift'te kendisi
    yapıyordu ve `speech_model.txt`'yi okumuyordu. Bu yüzden ne kaş eşitlemesi (11 Aralık) ne de bakış düzeltmesi
    orada geçerliydi; göz dönmeye başlayınca avatar konuşurken yukarı ve sola bakacaktı.
  - Ağdan sonraki şekillendirme ortak koddan ayrı bir işleve alındı: `avc_speech_shape` (`core/src/speech.cpp`,
    `shape_clip`). Bu işlev ayar satırlarını, çene kazancını, sınırı, yumuşatmayı ve M/B/P kapanmasını yapıyor.
  - Core ML yolu (`SpeechDriver.swift`, Mac ve iPhone) artık ağı Core ML ile çalıştırıp şekillendirmeyi bu
    işleve bırakıyor; iki yol yalnız ağda ayrılıyor.
  - `speech_cli` bunu her klipte kendisi denetliyor: ağın puanları `avc_speech_shape`'ten geçince bütün klibin
    kareleriyle birebir aynı çıkıyor (fark 0, M/B/P kapanmaları dahil).
  - Mac uygulaması yeniden derlenip yeniden açıldı. Core ML yolunda klip çalarken göz düz karşıya bakıyor.
- **Canlı kipte göz kapanmıyordu (Mac).**
  - Kullanıcı Mac'in canlı kipinde gözünü kapattığında avatarın gözünün yarı açık kalıp aşağı baktığını gösterdi.
    Sorun göz dönüşüyle görünür olmuştu.
  - Kullanıcının videosu IMG_1183 MediaPipe ile ölçüldü: 3405 kare. Kapalı gözler, kapak noktaları arası en dar
    %3, şöyle çıktı:
    - `eyeBlink` 0,43–0,70 (ortanca 0,53), yani 1'e hiç varmıyor;
    - `eyeLookDown` 0,34–0,80 (ortanca 0,55), yani MediaPipe kapalı gözü aşağı bakıyor sanıyor.
  - Mac kapaktan aşağı bakışın yarısını düşüyordu (11 Aralık, "Baygın gözler"). Kapağa kalan değer 0,17–0,40
    oluyordu. Android'deki kapak kazancı Mac'te hiç yoktu. Göz dönmezken yarı açık kapağın arasında beyaz
    görünüyordu; aşağı dönen gözde iris tam o aralığa geldi ve göz açık gibi göründü.
  - **Ne değişti.**
    - `LiveCamera.swift`: aşağı bakışın yarısı yerine dörtte biri düşülüyor (`blinkPerLookDown` 0,25).
    - Kapağa Android'deki gibi kişinin dinlenme değerine göre bir kazanç veriliyor (`lidGains`): kapak değeri 0,33'e
      ulaşınca göz tam kapanıyor. 0,33, videodaki kapalı karelerin alt çeyreği.
    - Çizicide kapak kapandıkça bakış sönüyor: `eyeBlink` 0,35'ten 0,85'e kadar yumuşakça, kapalı gözde bakış hiç
      kalmıyor (Mac + iPhone + Android ortak).
  - **Videoda sonuç.**
    - Kapalı karelerin yarısında avatarın gözü tam kapanıyor; onda dokuzunda en az %73 kapalı.
    - Kişinin gözü açık, aşağı bakarken (`eyeLookDown` > 0,5) kapak ortanca %0–22 iniyor.
    - İki durumu bu değerler tam ayıramıyor: aşağı bakan karelerin en kapalı onda biri avatarda da kapanıyor.
  - Mac'te çizilerek denendi. Kullanıcı Mac'in canlı kipinde denedi ve gözlerin artık kapandığını, düzgün
    çalıştığını söyledi ("Gözler artık kapanıyor, düzgün çalışıyor", 14 Aralık 2026).

### Dişler gösterilince dudaklar (14 Aralık 2026)

Kullanıcı Mac'in canlı kipinde dişlerini gösterdi (dişler kapalı, dudaklar açık). Avatar yalnız üst dişlerini az
gösterdi; alt dudak alt dişleri örttü.

- **Neden.** MediaPipe bu yüzü üst dudak kalkmış diye okuyor, alt dudağın inişini neredeyse görmüyor.
  - Kullanıcının ekran görüntüsündeki kamera karesi: `mouthUpperUp` 0,76–0,80, `mouthLowerDown` 0,14–0,19,
    `jawOpen` 0,04.
  - Aynı anlarda hem ARKit değeri hem kamera karesi olan üç iPhone ayna kaydı (7 ve 9 Aralık, 352 kare) MediaPipe
    ile yeniden okundu. Dişlerin gösterildiği karelerde ARKit `mouthUpperUp` 0,41, `mouthLowerDown` 0,76 ve
    dudaklar 16 mm açık; MediaPipe aynı karelerde 0,85, 0,14–0,22 ve `jawOpen` 0,04.
  - Avatar bu değerlerle dudaklarını yaklaşık 8 mm az açıyordu. Dişler kapalıyken (MediaPipe `jawOpen` < 0,1)
    ARKit'in ölçtüğü dudak aralığı ile avatarınki arasındaki eksik ortanca 7,8 mm.
- **Ne ölçülebiliyor.** Dudakların ortadaki aralığı yüz noktalarından (`avc_mouth_measure`, 13–14. noktalar)
  ARKit'in kendi ağıyla ortalama 1,6 mm farkla ölçülüyor: göz dış köşeleri arası uzaklığın her biri 83,6 mm (aynı
  352 karede doğru oturtma). Üst ve alt dudağı ayrı ayrı noktalardan ölçmek denendi (burun altı–üst dudak, alt
  dudak–çene ucu); ARKit ile korelasyonu 0,10 ve 0,21 çıktı, kullanılmadı.
- **Ne değişti (ortak kontrol kodu, `core/src/control.cpp`).**
  - `avc_controller_set_live_lip_opening`: avatarın her şeklinin dudakları kaç mm açtığı. Çizici bunu zaten
    ölçüyordu; artık `avatar::Renderer::lipOpening` ile veriyor.
  - `avc_controller_set_live_lips`: kişinin dudak aralığı, dinlenmedeki aralığın üstü.
  - Canlı katman, avatarın dudaklarını izleyicinin değerleriyle ne kadar açtığını hesaplıyor. Kişininkinden azsa
    eksik `mouthLowerDownLeft/Right`'a ekleniyor (en çok 1).
  - Bu yalnız çene neredeyse kapalıyken: canlı `jawOpen` 0,05'te tamamı, 0,15'ten sonra hiç. Çene açıkken eksik
    kayıtlarda bir yöne bakmıyordu (−12 ile +16 mm); orada değişiklik yok.
- **Mac.** `LiveCamera` dudak aralığını yardımcının gönderdiği 478 noktadan ölçüyor; dinlenme aralığını dinlenen
  yüz ölçülürken alıyor (kaşlardaki gibi).
- **Ekran görüntüsündeki değerlerle.**
  - Kişinin aralığı göz uzaklığının 0,186'sı, yaklaşık 15,5 mm. Avatarın şekilleri yaklaşık 8,6 mm açıyordu.
  - Alt dudak inmesi 0,16'dan 1'e çıkıyor ve iki sıra diş de görünüyor (Mac'te çizildi).
- **Sınama.** `speech_cli` içinde öz-denetim: yapılan eksik, çene açıkken ve görüntü yokken hiçbir şey, üst sınır 1.
  `tests/run.py` 20/20.
- **Denenmeyen.** Canlı kipte gerçek yüzle henüz denenmedi. Android aynası da MediaPipe kullanıyor ve
  `avc_mouth_measure`'ı zaten ölçüyor, ama ona bağlanmadı. iPhone'da gerek yok (ARKit alt dudağı veriyor).
  Ayar tek kişinin kayıtlarına dayanıyor.
- **Diş etleri (aynı gün, kullanıcının ikinci ekran görüntüsünden sonra).** Kullanıcı gülümserken üst dişlerin
  arasında kırmızı diş eti uçlarının göründüğünü söyledi. Diş eti parçası yeşile boyanarak bakıldı: görünen, dişlerin
  arasına inen diş eti uçları; ağız biraz açıkken de dil aydınlık, düz bir kırmızı yüzey gibi görünüyordu. Kullanıcının
  kendi kamera karelerinde gülümserken diş eti hiç görünmüyor, üst dudak diş eti çizgisini örtüyor.
  - **Neden 1: üst dudak fazla kalkıyor.** Aynı üç ARKit kaydında, MediaPipe'ın `mouthUpperUp` değeri 0,15'in üstünde
    olan 23 karede ARKit ≈ 0,46 × MediaPipe (doğru oturtma; ortalama sapma 0,26'dan 0,08'e iniyor). MediaPipe 0,17
    derken ARKit 0,15, 0,47 derken 0,30, 0,83 derken 0,36 veriyor. Avatarın şekli dudağı birim başına 3,9 mm,
    ARKit'in ağı 5,0 mm kaldırıyor. Mac canlı kipinde `mouthUpperUp` kazancı artık 0,6 (`LiveCamera.avatarGains`;
    0,46 × 5,0 / 3,9). Aradaki boşluğu yukarıdaki düzeltme alt dudakla dolduruyor. Gülümsemede bu doğru yönde:
    dişler kapalı gülümseme karelerinde ARKit alt dudağın dinlenmenin 0,38–0,48 üstüne indiğini veriyor ve
    dudaklar 15,5 mm açık.
  - **Neden 2: diş eti ve ağzın içi dişler kadar aydınlık.** Ortak çizicide (`setWeights`) diş etinin önü ve
    ağzın arkası en çok 0,55 ışık alıyor (önceden 0,85, dişlerle aynı). Dişlerin ön yüzü değişmedi.
  - Kullanıcının iki ekran görüntüsündeki değerlerle önce/sonra çizildi (`out/live/teeth/dis_eti_*.jpg`):
    gülümsemede diş eti görünmüyor; diş göstermede birkaç küçük, koyu nokta kalıyor.
  - Canlı kipte gerçek yüzle henüz denenmedi. Android'e kazanç verilmedi.
- **Açık.**
  - Dişlerin rengi tek düze ve gerçek dişlerden açık. Kullanıcının karelerinde dişler ağzın köşelerine doğru
    kararıyor; avatarda öyle değil.
- **Gülümserken göz kapanıyordu (aynı gün).** Kullanıcı dişlerini çok açınca avatarın özellikle sağ gözünün
  kapanacak gibi olduğunu söyledi; ikinci ekran görüntüsünde de gülümseyip aşağı bakarken gözleri kısıktı, avatarınki
  tam kapalıydı (MediaPipe: `eyeBlink` 0,36–0,39, `eyeLookDown` 0,57–0,58, `eyeSquint` 0,59–0,74).
  - Neden: gülümseme alt kapakları itiyor, MediaPipe bunu kırpma okuyor. Aynı üç ARKit kaydında ARKit'in açık
    gördüğü (`eyeBlink` < 0,35) gülümseyen gözler (`mouthSmile` > 0,5) Mac'in kapak değerinde 0,12–0,31 veriyordu;
    kapak kazancıyla bu, avatarın gözünü kapatmaya yetiyordu. Kapanan, MediaPipe'ın daha yüksek okuduğu göz.
  - Değişiklik (`LiveCamera.lidsApartFromGaze`): kapaktan o tarafın gülümsemesinin 0,3'ü de düşülüyor
    (`blinkPerSmile`). Gülümseyen açık gözler 0–0,08 veriyor; kapalı gözler (gülümseme 0) ve sakin açık gözler aynı.
    Kayıtlarda yalnız 6 kapalı göz karesi var; gülümserken göz kırpma ayrıca sınanmadı.
- **Dişler kenetliyken avatarın dişleri ayrılıyordu (aynı gün, kullanıcının ekran kaydından).**
  - Kayıtta (34 sn) dudakların gözler arası uzaklığın 0,12'sinden çok açık olduğu her karede kullanıcının dişleri
    kenetli. MediaPipe o karelerde `mouthUpperUp` 0,78–0,89 ve `jawOpen` 0,08–0,21 veriyor.
  - Avatarın çenesi bu yüzden açılıyor, dişleri ayrılıyor ve aralarında ağzın kırmızı içi görünüyordu. Dudakları
    kişininkinin yarısı kadar açıktı: 11 mm'ye karşı 21 mm.
  - **Mac.** `LiveCamera.jawApartFromBaredTeeth`: üst dudak bu kadar kalkmışken çeneden en çok 0,25 düşülüyor
    (üst dudak 0,8'de tamamı, 0,4'ün altında hiç). ARKit kayıtlarında geniş açılan ağızlar (`jawOpen` 0,4–0,9)
    yine açılıyor.
  - **Dolgu sırası (ortak kontrol kodu).** Dişler kapalıyken eksik aralık önce alt dudağa (en çok 1), sonra üst
    dudağa gidiyor. Üst dudak en çok 0,8'e kadar: şablonda üst dudağın iç kenarı ön diş eti çizgisinin 6,6 mm
    altında, `mouthUpperUp` iki yan birlikte 8,2 mm kaldırıyor. Çene açıksa eksik çeneye gidiyor.
  - ARKit kayıtlarında dudak aralığı ortalama 2,2 mm sapıyor; 8 mm'den çok açıkken 4,5 mm (yalnız alt dudakla
    9,6 mm). Kullanıcının kenetli karelerinde avatarın çenesi kapalı (0).
- **Diş eti kişiye göre (aynı gün; önce dişler uzatılmıştı, kullanıcı fazla uzun buldu).**
  - Şablonun dişleri kökleriyle birlikte tam: üst ön kesici 27,6 mm, kronu yaklaşık 10 mm (diş ondan sonra daralıyor).
    Alt ön kesici 23,6 mm. Ama diş eti orta çizgide üst kesiciden yalnız 5,8 mm, alttan 4,4 mm açıkta bırakıyor.
    Gerçek bir kişide bu 9–10 ve 8–9 mm.
  - İlk düzeltme dişleri kesici ucundan dikeyde 1,5 ve 1,4 kat uzatıyordu. Kronlar da uzadı ve kullanıcı dişleri
    çok uzun buldu. O geri alındı.
  - **Ortak çizici (`retractGums`).** Dişler olduğu gibi kalıyor. Dişlere yakın diş eti kesici uçtan uzaklaştırılarak
    geri çekiliyor: bir dişe 2 mm yakında tamamı, 8 mm'den uzakta hiç. Dil ve damak yerinde kalıyor. Hedef, iş
    dosyasındaki `teeth <üst> <alt>` satırı: kesici uçtan diş eti çizgisine, orta çizgide mm. Satır yoksa tipik
    yetişkin değerleri (9,0 ve 7,5). `teeth 0 0` şablonun diş etini çizer (karşılaştırma için).
  - **Ölçüm (`tools/teeth_from_video.py`).** Kişinin dişlerini kameraya göstererek kapalı tuttuğu karelerden
    yapılıyor: yüz kameraya dönük, `jawOpen` < 0,3, dudaklar gözbebekleri arası uzaklığın 0,15'inden çok açık.
    - Ağzın ortasında dar bir şeritte üst dudağın kenarı, dişlerin birleştiği koyu çizgi ve alt dudağın gölgesi
      bulunuyor. Pikseller gözbebekleri arası uzaklıkla mm'ye çevriliyor (görüntüde iris merkezleri, avatarda göz
      kürelerinin merkezleri).
    - Karelerin 80. yüzdeliğine 0,5 mm ekleniyor. 5'ten az uygun kare varsa hiçbir şey yazılmıyor.
    - Kullanıcının ekran kaydında (52 kare): üst 10,0 mm, alt 9,7 mm. Mac kitaplığındaki iki avatara (U2,
      IMG_1183) yazıldı.
    - Avatarı yapan `IMG_1183.MOV`'da dişler hiç görünmüyor (0 kare).
  - **Mac'te avatar yaparken (`tools/mac_make_avatar.py`).** Diş ölçümü ilk adım. Dişlerin gösterildiği saniyeler
    videonun son kısmındaysa (%60'tan sonra) 3B modele girmiyor (`tools/video_frames.py --end`). Ölçüm avatar
    bitince iş dosyasına yazılıyor.
  - Uygulamanın çekim ipuçlarına yeni madde: "En sonda 2–3 saniye kameraya bakın ve dişleriniz birbirine değerken
    geniş gülümseyin".
  - Önce/sonra `out/live/teeth/dis_eti_olculen.jpg`; video `out/hair_video/IMG_1183_teeth/avatar_U2_teeth_measured.mp4`.
    Mac uygulamasının "Videodan yeni avatar" akışı yeni adımlarla baştan sona çalıştırılmadı (yalnız araçlar tek tek
    sınandı).
  - Kullanıcı sonuca baktı: "tamamdır bu iyi gibi" (14 Aralık 2026).
- **Alt dudak.** Dudak dolgusunda `mouthLowerDown` artık 1,4'e kadar çıkabiliyor (önceden 1). 1'de alt dişler
    üsttekilerin altında ince bir şerit kadardı; 1,3–1,5 arası çizildi, şekil bozulmuyor.
  - **Sonuç.** Kayıttaki kenetli diş karesinin değerleriyle iki sıra diş de görünüyor ve diş eti görünmüyor
    (`out/live/teeth/disler_uzatildi_once_sonra.jpg`). Konuşma videosu yeni dişlerle çizildi
    (`out/hair_video/IMG_1183_teeth/avatar_teeth.mp4`). Canlı kipte gerçek yüzle henüz denenmedi.
- **Dişlerin rengi (aynı gün).** Kullanıcı dişleri aşırı beyaz buldu.
  - Ölçüm: kayıttaki 33 karede kullanıcının dişleri yanağının 0,94'ü parlaklıkta ve aynı sıcak tonda. Avatarda
    (eski renk 0,84 0,80 0,72) dişler yanağın 1,75 katı parlaktı ve neredeyse nötr beyazdı (doygunluk 0,10, yanak 0,38).
  - Koyulaştırmak denendi (0,50–0,62 doğrusal, kırmızı ile yeşil yakın): sahnelerin soğuk ışığında dişler zeytin
    grisi çıktı.
  - Diş hekimliğinin renk skalasından (VITA) B1, A1, A2, A3 çizildi. B1 ile A1 doğal, A2 ve A3 bu ışıkta fazla
    sarı. Seçilen renk ikisinin arası: doğrusal 0,88 0,78 0,61 (`parts.txt`, `avatarproto/template.py`).
    Doygunluk 0,22.
  - **Çizici artık sabit renkli parçaların rengini avatarın iş dosyasından değil şablonun `parts.txt`'sinden
    alıyor**: dişler, diş eti ve dil, göz bebekleri ve akları. Bu renkler zaten her avatarda şablonun kopyasıydı.
    Böylece eski avatarlar da yeniden yapılmadan yeni rengi alıyor.
  - Önce/sonra `out/live/teeth/dis_rengi_once_sonra.jpg`; video `out/hair_video/IMG_1183_teeth/avatar_teeth_ivory.mp4`.
- **Dişler hâlâ uzun görünüyordu (aynı gün, kullanıcının Mac canlı kip ekran görüntüsü).**
  - Ekran görüntüsünde avatarın üst dudağı diş eti çizgisine kadar kalkmış, üst dişler kesici uçtan diş etine
    kadar (yaklaşık 10 mm) görünüyordu. Kullanıcının kendi dudağı aynı anda dişlerinin bir kısmını örtüyordu.
  - **Diş eti çizgisi neden indirilmedi.** U2 aynı sırıtmayla dört diş eti değeriyle çizildi (üst 10,0 / 8,2 /
    7,5 mm ve şablon). Üst dudak 0,8'de 8,2 mm ve altında dişlerin arasında kırmızı diş eti görünüyor.
    Kullanıcı bunu daha önce istememişti.
    - Videodaki kareler: üstte medyan 7,7 mm, %80'lik dilim 9,4 mm. Diş eti ölçümü değişmedi.
  - **Ne değişti (ortak kontrol kodu, `core/src/control.cpp`).** Dudak aralığı tamamlanırken üst dudak en çok
    0,8 yerine 0,5'e kaldırılıyor (`LIP_UPPER_MOST`). 0,8 diş eti geri çekilmeden önce konmuştu. Diş eti 10 mm'ye
    çekildikten sonra dişin tamamını açıyordu. 0,5'te dudak diş eti çizgisinin yaklaşık 4 mm altında kalıyor.
    - Alt dudak yine 1,4'e kadar iniyor.
    - Dudakların aralığı bunlarla yetmezse eksik kalıyor. Çeneye verilmiyor; çene kapalıyken dişler ayrılmasın diye.
  - Kendi denetimine bir durum eklendi: üst dudak 0,2'den başlayınca 0,5'te duruyor.
  - Önce/sonra `out/live/teeth/ust_dudak_siniri_once_sonra.jpg` (0,35–0,8 arası da çizildi). Değişiklik yalnız
    canlı kipte etkili. Konuşma videosu bu yoldan geçmediği için yeni video çizilmedi. Kullanıcı canlı kipte
    denedi: "oldu".
- **Burun yana kıvrılınca kanadın üstünde koyu leke (aynı gün, kullanıcının Mac canlı kip ekran kaydı).**
  - Burnu sağa ya da sola kıvırınca MediaPipe `mouthRight`/`mouthLeft` veriyor. Şablonun bu şekilleri burun
    deliğinin içini, dışındaki kanat derisinden 1 mm'ye kadar daha çok yana oynatıyor (U2'de iç yüzey 3,6 mm,
    kanat 2,4–3,4 mm). İçerideki koyu yüzey ince kanat duvarını geçip kanadın üstünde keskin kenarlı, kahverengi
    bir leke olarak görünüyordu.
  - Mac kitaplığındaki iki avatarda da çıkıyor; şablonun sorunu. Ekrandaki noktalar kameradan geriye
    izlenerek bulundu. Saç ağının burun çevresinde noktası yok.
  - **Ortak çizici (`Impl::nostrilsWithWings`, Mac + iPhone + Android).** Yüklemede, burun çevresinde ortam
    gölgesi (`ao.u8`) koyu olan deri noktaları her şekilde dışarıdaki en yakın dört deri noktasıyla birlikte
    hareket ediyor (uzaklıkla ağırlıklı). Gölge 160 ve üstüyse nokta dış deri sayılıyor, kendi hareketi kalıyor.
    100 ve altında tamamen çevresininki, arada karışım. 538 iç, 508 dış nokta.
  - **Denetim.** 55 şeklin her biri iki yandan çizildi (U2): değişen yalnız `mouthLeft`/`mouthRight`'ın lekesi;
    öbürlerinde burun deliğinin içinde birkaç piksel.
    - Dinlenme karesi aynı. C++ sürümü Python denemesiyle piksel piksel aynı.
    - Testler 20/20; Mac, iPhone (imzasız) ve Android derlendi.
  - Önce/sonra video `out/live/nose/burun_yana_once_sonra.mp4`: burun bir yandan öbürüne, kamera sağa-sola
    dönüyor. Kullanıcı canlı kipte denedi: "oldu".
- **Boyun ve omuz derisi (aynı gün; `tools/skin_detail.py`).** Kullanıcı boyun ve omuzlardaki düz rengi
  gerçekçiliği öldüren şey olarak gösterdi.
  - **Ne vardı.** Fotoğrafların ulaşmadığı deriye (boyun, gırtlak, omuzlar, başın arkası) yerine göre değişen tek
    bir ton veriliyordu (`tools/avatar_from_video.py`, `tone_by_place`). O tonda tek bir gözenek yoktu; yüzün
    fotoğraf derisinin yanında plastik gibi duruyordu.
  - **Ne yapılıyor.** Kişinin kendi alnındaki temiz deriden iki bant alınıyor:
    - **İnce doku:** 3 mm'den ince olan (gözenekler, ince lekeler).
    - **Hafif renk dalgalanması:** 3–14 mm arası; alının ışığını ve kırışıklarını da taşıdığı için üçte bir
      güçle.
    - Fotoğrafların ulaşmadığı yere, gerçek boyutunda (mm) seriliyor. Boyunda bir doku pikseli yatayda 0,10 mm,
      dikeyde 0,33 mm deriye karşılık geliyor; parçalar her yerde buna göre ölçekleniyor. Boyalı saçın
      üstüne konmuyor.
  - **Neden alın, neden olduğu gibi kopyalanmıyor.** İlk denemeler:
    - Yanaklardan alınan doku boyunu ve omuzları sakal gölgesi gibi kısa koyu çizgilerle doldurdu (yanaklarda
      tıraşlı sakal kökleri var).
    - Alından kopyalanan parçalar ise kırışıklıkları kıl gibi çizgiler olarak taşıdı.
    - Bu yüzden gerçek parçalar kopyalanmıyor. Onların frekans dağılımı (her yönde aynı yapılarak), değer
      dağılımı ve renk payıyla rastgele fazlı bir doku üretiliyor (Galerne ve ark.). Parçalar bundan alınıp
      paylarının karesi bire tamamlanacak biçimde harmanlanıyor (Heitz ve Neyret); böylece doku zayıflamıyor.
  - **Dosyalar.** Kaynak dokular değişmiyor: `M_Face_skin.rgba` ve `M_BackHead_skin.rgba` yazılıyor, iş dosyası
    onlara yönleniyor. `skin.json` kaynağı tutuyor, böylece araç yeniden çalıştırılınca kendi çıktısından başlamıyor.
  - **Akış.** `tools/mac_make_avatar.py` artık küçük resimden önce bu adımı çalıştırıyor. Mac kitaplığındaki iki
    avatara (U2, IMG_1183) uygulandı.
  - **Sonuç.** Önden, yandan ve arkadan çizildi; ense ile yüz parçası arasında yeni bir dikiş yok.
    - Önce/sonra `out/live/neck/boyun_derisi_once_sonra.jpg`.
    - Konuşma videosu (baş boyun üstünde dönüyor, kamera ±70°): `out/hair_video/U2_skin/avatar_neck_skin.mp4`.
  - **Kullanıcının ilk sürüme bakışı (aynı gün):** "öncekinden daha iyi oldu ama sanki sürekli leke var gibi".
    - Katmanlar ayrı ayrı çizildi. İnce doku alnın kaş ve saç çizgisine yakın kenarlarındaki kılları da
      taşıyordu; boyunda kısa koyu çizgiler, sakal gibi duruyordu. Renk dalgalanması 0,3 güçte yumuşak lekeler
      bırakıyordu.
    - **Düzeltme.** İnce doku artık alnın ortasından alınıyor: temiz derinin 8 mm içinden (`INSIDE_MM`).
      Parçaların en sakin %60'ı kullanılıyor; değerler ±2,2 standart sapmada kırpılıyor.
    - Renk dalgalanması 0,15 güçte ve yine alnın tamamından (bu ölçekte kıl yok).
    - Ortadaki alın dokusu daha zayıf (U2'de 0,011'e karşı 0,016), bu yüzden varsayılan güç 1,5.
    - İki avatara yeniden uygulandı. Üç aşama yan yana: `out/live/neck/boyun_derisi_once_ilk_yeni.jpg`.
      Video: `out/hair_video/U2_skin/avatar_neck_skin_alin_ortasi.mp4`.
  - **Telefonlarda (aynı gün; `core/src/skin_grain.cpp`).** Aynı adım ortak C++ koduna taşındı; iPhone ve Android
    avatarı pişirdikten sonra boyuna, omuzlara ve başın arkasına kişinin deri dokusunu seriyor.
    - **Nerede.** `avc_add_skin_grain` (`core/include/avatar_core_avatar.h`), `avc_write_avatar`'dan sonra
      çalışıyor. `M_Face.rgba`'yı yeniden yazıyor; başın arkası için `M_BackHead.rgba` (1024 × 1024, tonun
      üstüne doku) yazıp iş dosyasındaki `M_BackHead` satırını ona yönlendiriyor. Önceden başın arkası tek renkti.
    - **Fotoğrafların payı.** Doku pişirme (`avc_bake_texture`) artık her doku pikselinde fotoğrafların payını
      da veriyor (`avc_texture.reached`, 0–255); Python'daki `M_Face_reached.u8`'in karşılığı. Doku pişirmenin
      kendisi değişmedi (Python'la karşılaştırma testi aynı).
    - **Kim çağırıyor.** `avc_avatar_from_capture` (Android ve Mac'teki `capture_cli`), iPhone'da
      `AvatarPipeline.swift` (gözlerden sonra, saçtan önce; yeni süre satırı "Deri dokusu"). Başarısız olursa
      avatar düz tonla kalır, işlem durmaz. Çekim paketinde `skin_grain` (float32) gücü verir; 0 kapatır.
    - **Mac yolu.** `tools/avatar_from_video.py` `capture_cli`'ye `skin_grain 0` veriyor: orada düz ton rengiyle
      bulunup yere göre tona çevriliyor, doku sonra `tools/skin_detail.py` ile seriliyor. İki kez serilmiyor.
    - **Python'dan farkı.** Yöntem aynı, sayılar bit bit aynı değil: kendi rastgele sayıları (aynı tohumla her
      seferinde aynı doku, iPhone ve Android'de aynı dağılım), alın parçalarının spektrumu ikinin kuvvetine
      dolgulanarak ölçülüyor, geniş bulanıklıklar (çevre parlaklığı, renk dalgalanması) dört kat küçük resimde.
    - **Python'la karşılaştırma** (`tools/compare_skin_grain.py`; kisi2 fikstürü, aynı avatar üç kez: dokusuz,
      C++, Python). Alındaki temiz deri ikisinde de aynı: 98.446 doku pikseli (0,145 mm), dokunun gittiği yer
      aynı: 3.156.543 piksel. Boyun ve omuzlarda (2,4 milyon piksel) serilen dokunun:

      | | C++ / Python |
      |---|---|
      | Güç (log std) | 1,00 |
      | İnce doku (3 mm altı) | 0,98 |
      | Renk dalgalanması (3–14 mm) | 1,04 |
      | Spektrum (311 pencere, log korelasyon) | 0,9998 |
      | Değer dağılımı (yüzdelikler, en çok fark) | 0,16 std |
      | Renk payı (en çok fark) | 0,009 |

      Fotoğrafların tam ulaştığı hiçbir piksel değişmiyor. (Python bu piksellerin bir kısmını float→uint8 kesmesiyle
      1 aşağı çekiyor; C++ yuvarlıyor.)
    - **Süre.** Mac'te yaklaşık 1 sn (2048'lik yüz + 1024'lük başın arkası). Telefonda ölçülmedi.
    - **Test.** `tests/run.py` yeni denetim "skin grain": yukarıdaki karşılaştırma sınırlarla (güç ±%15, ince doku
      ±%15, dalgalanma ±%25, spektrum korelasyonu ≥ 0,99 …), ulaşılan piksellerin değişmemesi, aynı tohumla aynı
      çıktı, başın arkası resminin iş dosyasında olması. `avatar_cli`'ye isteğe bağlı güç argümanı eklendi; her
      çalışmada `M_Face_reached.u8` da yazıyor.
    - **Sonuç.** K2'nin iPhone çekiminden, telefonun yaptığı gibi (`capture_cli`) önce/sonra:
      `out/live/neck/telefon_K2_boyun_once_sonra.jpg` (önden, iki yandan, arkadan, baş yukarıda). Konuşma videosu
      (baş dönüyor, kamera ±70°): `out/live/neck/telefon_K2_boyun_derisi.mp4`.
    - Testler 21/21; Mac uygulaması, iPhone (imzasız) ve Android (`assembleDebug`) derlendi. Telefonlarda henüz
      çalıştırılmadı.
  - **Açık.**
    - ~~Dokuda yalnız renk var; derinin ışığa göre kabarıp çöken pürüzü (normal haritası) yok.~~ 23 Aralık 2026'dan beri var ("Cildin normal ve pürüz haritası").
    - Önceden de olan iki şey: çene altında sakalın koyu, keskin bitişi ve kulak hizasında yüz ile ense
      parçaları arasındaki yatay ton farkı.
- **Açık.**
  - Dişler ağzın köşelerine doğru kararmıyor; kullanıcının karelerinde kararıyor. (23 Aralık'ta yapıldı: "Tavşan dişi".)
  - Ağız açıkken (`jawOpen` 0,3–0,5) hiç diş görünmüyor; önceden de böyleydi. Gerçek bir "a"da üst dişlerin ucu
    genelde görünür.
  - Yandan bakışta ağzın uzak köşesinde, ağız açılınca, sakal dokusuyla boyanmış gri bir iç deri parçası görünüyor;
    önceden de vardı.

### Ağız açıkken dişler (14 Aralık 2026)

Kullanıcı yan paneldeki "Elle dene" ile `jawOpen`'ı 1 yaptı: ağzın içinde ön dişler hiç görünmüyordu, yalnız dil ve
köşelerde birkaç yan diş.

- **Neden** (U2'nin orta çizgisinden kesitle ölçüldü):
  - Şablonun `jawOpen`'ı üst dudağı da aşağı çekiyor. Üst kesicilerin ucu çene kapalıyken dudağın en alt
    noktasının 1,5 mm altında, 0,3'te 0,7 mm, 1'de 1,1 mm üstünde (örtülü).
  - Alt kesiciler her açıklıkta alt dudağın yalnız 1,1 mm üstünde ve dudağın yaklaşık 7 mm gerisinde. Biraz
    yukarıdan bakan kamerada dudak bunu da örtüyor.
  - Şablonun kendi yüzü de aynı (1,7 mm); kişiye uydurmadan gelmiyor. İkinci avatar (IMG_1183) da aynı.
  - Gerçekte ağız açıldıkça dişler daha çok görünür. Dudaklar gevşek ve aralıkken üst kesiciler erkekte ortalama
    1,9 mm, kadında 3,4 mm görünür (Vig ve Brundo 1978).
- **Ne yapıldı** (ortak çizici, `teethWithLips`, Mac + iPhone + Android):
  - Yalnız `jawOpen` şeklinde ağzın içi dudakları izliyor. Üst dişler, diş eti ve damak aşağı; alt dişler, diş
    eti ve dil yukarı iniyor/çıkıyor.
  - Miktar avatarın üstünde ölçülüyor: `jawOpen` 1'de orta çizgide üst kesicilerin 2,5 mm, alt kesicilerin 3 mm
    görünmesi için ne gerekiyorsa (en çok 6 mm). U2: üst 3,6 mm aşağı, alt 1,9 mm yukarı; IMG_1183: 3,6 ve 1,7.
  - Bir köşenin alt sıranın hareketindeki payı, `jawOpen`'ın onu ne kadar oynattığına göre (retractGums gibi);
    üst sıranınki kalanı.
  - Çene kapalıyken, gülümsemede ve öteki şekillerde hiçbir şey değişmiyor. `jawOpen` 0 olan pozlar eski
    çiziciyle bayt bayt aynı. Gülümserken diş uzunluğu (üst dudak sınırı 0,5) bozulmuyor.
- **Denetlenenler.**
  - C++ çıktısı Python denemesiyle piksel piksel aynı.
  - Testler 21/21. Mac uygulaması, iPhone (imzasız) ve Android derlendi; telefonlarda denenmedi.
  - Önce/sonra: `out/live/teeth/agiz_acik_disler_once_sonra.mp4` ve `.jpg`.
- **Açık.** Orta açıklıkta (0,5) alt dişler hâlâ az görünüyor: dil ve alt dudak önünde. Bu, gerçek yüzlerde de
  çoğu kez böyle.

### Ağız köşesindeki gri iç deri (15 Aralık 2026)

Ağız açıkken yandan bakınca uzak köşede gri, soğuk parlayan küçük bir deri parçası görünüyordu; dudakların iç yüzü de
ten rengindeydi.

- **Neden** (köşe yakından çizilip pikselin altındaki üçgenler bulundu):
  - Yüzün meshi dudaklardan ağzın içine devam ediyor ve rengini yüz dokusundan alıyor. Doku ağız kapalıyken çekilen
    karelerden yapıldığı için köşedeki gölge ve sakal oraya gri-kahve bir leke olarak işlenmiş. Hiçbir karenin
    görmediği yer düz ten rengiyle dolu.
  - Çizici yüzü dinlenme hâlinin normalleriyle aydınlatıyor. Köşedeki kıvrım ağız açılınca 100 dereceden fazla
    dönüyor; eski normalle kameraya arkası dönük sayılıyor ve bu açıda yüzey odayı en çok yansıtıyor. Gri parlama bu.
- **Ne yapıldı** (ortak çizici, Mac + iPhone + Android; avatarı yeniden yapmak gerekmiyor):
  - `mouthLining`: ağzın iç yüzü, şablonun kapanma değerlerinden (`ao.u8`, 100 ve altı tam, 200'de 0) ve ön dişlerin
    arkasından başlayan komşulukla bulunuyor. Burun delikleri ve göz kapakları ayrı kalıyor.
  - Bu yüzey kişinin kendi dudak rengini alıyor (`lipColor`: dokuda dudakların orta bölümünün ortanca rengi).
    `skin.mat`'a `lipColor` parametresi eklendi; derinde yansıma ve doğrudan ışık kısılıyor.
  - `foldTurns`: yalnız bu yüzeyin normalleri ifade her değiştiğinde oynamış meshten yeniden hesaplanıyor.
- **Denenip bırakılan.** Normal düzeltmesini dudağın dışına taşırmak: dudaklar içeri çekilince (`mouthRoll`) köşede
  beyaz bir parıltı çıkardı. Düzeltme bu yüzden iç yüzde bitiyor.
- **Denetlenenler.**
  - İki avatar, sekiz ağız şekli, önden ve başı dönükken yandan. Yüzde değişen pikseller yalnız ağızda.
  - Testler 21/21. Mac uygulaması, iPhone (imzasız) ve Android derlendi; telefonlarda denenmedi.
  - Süre: Mac'te çok küçük bir resimde kare başına 0,71 → 0,94 ms (yüzün çerçeveleri artık her ifadede yeniden
    gönderiliyor). Telefonda ölçülmedi.
  - Önce/sonra: `out/live/corner/agiz_kosesi_once_sonra.mp4` ve `.jpg`.
- **`skin.mat` değişti:** `skin.filamat` iOS ve Android için yeniden derlenmeli (komutlar yukarıda); eski dosyada
  `lipColor` yok ve yeni çizici onunla açılmaz.
- **Açık.** Sol köşenin dış kıyısında, ağız çok açıkken, dokudan gelen çok küçük kahverengi bir kırışık kalıyor.

### Kirpik telleri ve gözün üstünden kayan kapak (15 Aralık 2026)

Kullanıcı kirpiklerin göz çevresine oturmadığını söyledi. İki ayrı neden vardı.

**Kapak gözün içindeydi.** Korneanın tepesi göz merkezinden 17,0 mm, kişiye oturtulan kapağın derisi yer yer 14,4 mm
uzakta. İris alt kapağın önüne taşıyordu: dinlenirken siyah bir tırtık, aşağı bakışta ve yarı kapalı gözde belirgin.
Çizici (`slideLids`) artık her pozda, şekiller ve bakıştan sonra, göz küresinin içinde kalan kapak derisini göz
merkezinden dışarı doğru kürenin 0,35 mm önüne taşıyor; kornea bakışla döndüğü için çıkıntı da kapakta onunla geziyor.
Kirpikler ve kapak gölgesi bağlı oldukları deriyle birlikte kayıyor. Göz açıklığının genişliği değişmiyor.

**Kirpikler karta çizilmiş resimdi.** Önden bakınca üst kartlar kenarından görünüyor, göze inen bir tarak gibi duruyordu;
kapalı gözde ikinci bir çizgi çıkıyordu. Yerine `tools/export_lashes.py` her kapakta 120 ayrı tel üretiyor. Her tel kapağın
kenarından çıkıyor ve şablonun kartlarından birinin üstünde ilerliyor: eğrisi, boyu ve sıklığı eski kirpiklerinki. Göz
kuyruğunda kartlar aşağı sarkıyor; oradaki teller kat kat farklı açıyla yukarı açılıyor. Kapak kenarında yumuşak koyu bir
çizgi var. Tel kapakla birlikte iner ve döner; hareketi de kartlardan alır. `lash.mat` teli her açıdan kameraya dönük çizer;
pikselden ince olanı bir piksel genişliğinde ve o kadar saydam çizer.

**Denenip bırakılan:** kullanıcının yakın çekim videosundaki kendi kirpiklerine göre daha düz, sık ve koyu teller (üstte 165,
altta 64). Kullanıcı eski görünümü daha güzel, kapağa oturuşu ise çok iyi buldu: oturuş kaldı, görünüm eskiye döndü.

**Bakılanlar.** Yedi avatar; dinlenen, yarı ve tam kapalı, açılmış, aşağı bakan göz, gülümseme, 35° ve 60° yandan
(`out/lashes/once_sonra.mp4`). Hazır avatarları yeniden yapmak gerekmiyor. Testler 21/21; üç uygulama derlendi. Mac'te kare
başına yaklaşık 0,2–1,8 ms ek süre (ölçüm dalgalı). `lashes.u8` 1,5 → 6,0 MB.

Sınırlar: teller herkeste aynı; kişinin kendi kirpiği ölçülmüyor. Tam kapalı gözün iç yarısında iki kapak arasında ince bir
aralık kalıyor (önceden de vardı). Telefonlarda çalıştırılmadı, hızı ölçülmedi. Dosyalar değişince telefonların kaynak
klasörlerine de kopyalanmalı (yukarıdaki `cp` satırları); eski `lashes.u8` ile yeni çizici avatarı açmaz.

### Yarı açık ağızda kenetli dişler, Mac canlı kip (15 Aralık 2026)

Kullanıcının ekran kaydında ağız yarı açıkken avatar dişlerini kenetliyordu. MediaPipe, üst dudak kalkıkken yarı açık
ağzı da kenetli dişleri de neredeyse kapalı çene olarak okuyor (`jawOpen` 0,03–0,11); 14 Aralık'taki düzeltme ikisini
ayıramayıp çeneyi sıfırlıyor, açıklığın tamamını dudaklara veriyordu.

İkisini resmin rengi ayırıyor (`avc_mouth_teeth`, `core/src/control.cpp`): dudakların arasında, ağzın ortasındaki dokuz
çizgide diş olmayan en uzun parça. Diş, tenden en çok 0,08 daha kırmızıdır ((R−G)/R); dil, dudak ve dişlerin arkasındaki
karanlık daha kırmızı. `avc_controller_set_live_teeth` avatarın çenesini en az bu kadar açıyor; Mac'teki çene indirimi
yalnız dişler bitişikken uygulanıyor.

| Kayıt | Ölçülen diş aralığı | Çene, önce → sonra |
|---|---|---|
| Kenetli dişler (IMG_1209, 1,3–7,2 sn) | 0,0–0,1 mm | 0 → en çok 0,02 |
| Yarı açık (ekran kaydı, 14,6 sn) | yaklaşık 9 mm | 0 → 0,38 |
| Gülümseme (1,7 sn) | 0 mm | 0 → 0 |

**Üst dişler uzun görünüyordu (aynı gün, kullanıcının ekran görüntüsü).** Dişlerin eni doğruydu (aynı göz mesafesinde
kişide 180, avatarda 173 piksel), görünen boyu değildi (49'a karşı 77). Yüz 14 karede avatara oturtulunca üst dişlerin
kenarı yüzde fazla aşağıda da çıkmadı: sebep üst dudak. Şablonun gülümsemesi dudağı kendisi kaldırıyor (1'de 3,5 mm),
üstüne MediaPipe'ın `mouthUpperUp`'ı biniyordu. Dişi kısaltmak yerine: `avc_mouth_teeth` görünen üst dişin boyunu da
ölçüyor, `avc_controller_set_live_upper_teeth` her şeklin kaç mm diş açtığını biliyor (`Renderer::upperTeeth`) ve üst dudak
avatar kişi kadar diş gösterecek yere geliyor. Yalnız üst sıra görünüyorsa alt dudak o sıranın kenarında duruyor.

| Görünen üst diş, kişiden farkı (ortalama) | Önce | Sonra |
|---|---|---|
| Ekran kaydı (gülümseme, yarı ve çok açık ağız) | +4,0 mm | +1,2 mm |
| Yakın çekim (çoğu kenetli dişler) | +2,8 mm | +0,3 mm |

Kalan fark ağız çok açıkken: üst dudak şablonun gülümsemesinden aşağı indirilmiyor.

**Avatar dişlerini göstermekte çekiniyordu (aynı gün, kullanıcının ikinci kaydı).** Kamera açılınca ilk 1,5 saniyedeki yüz
sıfır sayılıyor; kişi o sırada dişleri görünerek gülümsüyorsa her gülümseme o kadar eksik çıkıyordu. Kayıttaki avatarın
dudak aralığını en iyi bu açıklıyor (dinlenirken dudaklar 6–8 mm açık), ve bu başlangıçla oynatınca aynı görüntü çıkıyor.
Artık yalnız sakin yüz sıfır sayılıyor (`LiveCamera.calmMost`, dudaklar en çok 3 mm açık). Baştan gülümseyen birinde ölçüm
sınırlı kullanılıyor ve bir saniyelik sakin yüz görülünce kendiliğinden yenileniyor; o ana kadar tuvalde bir uyarı duruyor.

| Dudak aralığı, mm (kayıttan altı an) | 2,4 sn | 3,2 | 4,8 | 8,0 | 9,6 | 11,2 |
|---|---|---|---|---|---|---|
| Sakin başlangıç | 5,4 | 6,5 | 16,7 | 15,6 | 8,6 | 6,6 |
| Gülümseyen başlangıç, önce | 2,0 | 2,2 | 9,3 | 8,7 | 2,7 | 3,1 |
| Gülümseyen başlangıç, sonra | 5,1 | 6,0 | 14,1 | 13,0 | 6,1 | 6,1 |

Sınırlar: tek kişi, iki kayıt. Dışarı çıkarılan açık renkli dil diş sanılabiliyor (çeneyi o an izleyicinin kendi değeri
açıyor). Telefonların canlı kipi bu ölçümü kullanmıyor.

### Kendi dişleri ve dili, yakın çekim videodan (Mac denemesi, 15 Aralık 2026)

Kullanıcının önerisi: dişleri ve dili gösteren bir videodan Object Capture ile model çıkarıp avatarın ağzına koymak.

**Object Capture: biçim kullanılamadı.** 114 karenin hepsi yerleşti (baş, ağız ve yalnız diş maskesiyle üç deneme), ama
dişler görünürken kameranın açısı yalnız 8–16° değişiyor. Çıkan şey üst diş, alt diş ve dudağın tek parça bir perdesi:
ağız açılamaz, yandan çöker. Saç için yeten yöntem burada yetmiyor; ağzın içi geniş açıdan görülemiyor.

**Yerine (`tools/own_teeth.py`):** şablonun 32 ayrı dişi kalıyor (çeneyle oynuyor, yandan ve arkadan dolu); her çenenin
altı ön dişi yerini, enini, kesici kenarını ve görüntüsünü videonun en net karesinden alıyor. Dil biçimini koruyor,
görüntüsünü dilin dışarıda olduğu kareden alıyor.

- Dişler renkle diş etinden, en dar yerlerinden birbirinden ayrılıyor. Kullanıcıda üst orta kesiciler 8,7 mm.
- Renk: ortalama şablonun fildişi tonu (kullanıcı 14 Aralık'ta onayladı); dişten dişe ve diş içindeki fark kişinin.
- Çizici: `mouth.mat` artık doku alabiliyor (avatarın `part M_Teeth` / `M_GumsTongue` satırındaki resim). Dokusu olmayan
  avatarların resmi bayt bayt aynı (iki avatar, dört poz).

Sınırlar: tek kişi, tek video. Dilin dış çizgisi elle işaretlendi (`--tongue`). Köpek dişinin arkasındaki dişler şablonun,
yalnız renkleri kişinin. Dilin biçimi ve diş aralarındaki diş eti uçları kişiden değil. Telefonda denenmedi.

```bash
.venv/bin/python tools/own_teeth.py <video> <avatar klasörü> <yeni avatar klasörü> --name "..." --tongue dil.json --sheet ayrilan.jpg
```

## Saç: iki modelden (15 Aralık 2026)

Kendini çeken kişi tepesini başını eğerek gösteriyor; kısa ve dik duran saç o sırada öne dökülüyor. Object Capture başı tek
katı cisim saydığı için bütün videodan kurulan modelde perçem yassı bir yumruya dönüyor, şakakta da farklı ışıklı karelerin
birleştiği açık bir çizgi kalıyordu. Yalnız başın dik olduğu bölümden (ilk 36 sn, 200 kare, `--sensitivity high`) kurulan
modelde ön ve yanlar iyi, ama tepe yok.

`tools/join_hair.py` ikisini birleştirir. Saçlar baş tepesi ortada olan bir diske açılır (dikişsiz); her modelin kafatasından
yüksekliği ve rengi orada karşılaştırılır:
- Ön ve yanlar dik modelden olduğu gibi. Tepe bütün videonun modelinden; yüksekliği ve rengi ilkine uydurulur.
- **Hiç görünmeyen arka tahmindir:** yükseklik çevresinden enseye pürüzsüz iner, ton yandaki saçın yukarıdan aşağı değişimini
  izler, teller çizilir. (Yandan doku kopyalamak denendi; kenarları belli oluyordu.)
- Dik duran saça sinen duvar aydınlığı azaltılır, teller çizilir; kulak arkasında kafadan ayrık duran parçalar kırpılır.

```bash
V=<video>; O=out/<ad>
.venv/bin/python tools/video_frames.py $V $O/dik/frames --count 200 --masks head --end <başın eğildiği saniye>
.venv/bin/python tools/video_frames.py $V $O/sik/frames --count 300 --masks head
out/bin/object_capture $O/dik/frames $O/dik/oc --detail full --masks $O/dik/frames/masks --sensitivity high     # sik için de
.venv/bin/python tools/avatar_from_video.py $O/dik/oc --frames $O/dik/frames --out $O/dik/made
cp -R $O/dik/made $O/tepe_made
.venv/bin/python tools/hair_from_capture.py $O/dik/oc --frames $O/dik/frames --avatar $O/dik/made --name scan --texture 2048 --no-sheet
.venv/bin/python tools/hair_from_capture.py $O/sik/oc --frames $O/sik/frames --avatar $O/tepe_made --name tepe --texture 2048 --no-sheet
.venv/bin/python tools/join_hair.py $O/dik/made/avatar $O/dik/oc --crown $O/tepe_made/avatar --crown-capture $O/sik/oc
.venv/bin/python tools/mac_make_avatar.py adopt $O/dik/made $O/dik/oc out/mac_app/avatars/<ad> --name "<ad>"
```

**Uygulamanın düğmesinde.** "Videodan yeni avatar" (`mac_make_avatar.py make`) yukarıdakileri kendisi yapar:
- `tools/head_bends.py` başın öne eğildiği bölümleri bulur (kişinin düz bakışına göre; ayrıntısı "Uzun saç" bölümünde).
  En az 3 sn eğik ve iki yanı da görülen 12 sn dik bölüm varsa iki model kurulur; yoksa eskisi gibi tek model.
- Adımlardan biri olmazsa ya da saç uzunsa (kulak memesinin 35 mm altına iniyorsa) bütün videonun modeliyle devam eder.
- Çizilen tellerin ve koyulaştırmanın gücü, saça sinen duvar aydınlığına göre: düz yatan saçta yalnız ipucu kadar.

**Parlak saç kararmasın (24 Aralık 2026, Mac).** `kisi2-v2-tam`ın geriye taranmış saçı avatarda neredeyse siyah çıkıyor, tutamları kayboluyordu;
yüz doğru olduğu hâlde kişi kendine benzemiyordu.
- *Neden.* "Saça sinen duvar aydınlığı", ön saçın başın en koyu saçından ne kadar parlak olduğuna bakılarak ölçülüyordu. Arka hiç çekilmezken bu
  tutuyordu. Ense de çekilince en koyu değer onun gölgesi oldu (255'te 2; IMG_1220'de 29) ve bütün açık tonlar duvar sayıldı: en parlak beşte bir,
  parlaklığının üçte birine indi.
- *Ölçü* (`wall_light`). Duvarın ışığı her şeyin üstüne biner: teller arasındaki koyuluklar da açılır, ya da açık tonlar renksizdir. İkisi de yoksa açık
  olan saçın kendi parlamasıdır; dokunulmaz, üstüne çizilen teller de üçte bire iner.
- *Tepe.* Karartmanın gizlediği bir kusur göründü: baş dikken görülmeyen ön tepe, dik modelde düz bir leke. Orada artık bütün videonun modelindeki
  gerçek teller var. Ensenin siyah saçı da artık "leke" sayılıp yerine tel çizilmiyor (bu kişide uydurulan alan 134 cm²'den 0'a).
- *Sonuç* (videonun kamerasından, tel ayrıntısı): `kisi2-v2-tam` 3,3 → 7,7 (videoda 8,0), `kafa-videosu-v5-tam` 2,9 → 5,2 (6,6). IMG_1268 ve 1270 de
  düzeldi; IMG_1217, 1220, 1221 ve 1222 neredeyse aynı kaldı. `tests/run.py --only "joined hair"`.
- *Kalan.* `kisi2-v2-tam`ın saçı videodakinden bir tık açık (L 21,2; videoda 18,6). Telefonların kodu: "Parlak saç, ortak C++".

İki videoyla baştan sona denendi: yeni kişi 9 dk 19 sn, ana avatarın videosu (IMG_1183) 8 dk 38 sn. Ana avatarda arkadaki delik
kapandı; perçem dokusu eski tek modelinkinden biraz daha yumuşak. Kitaplıktaki IMG_1183 avatarlarına dokunulmadı.

## Uzun saç ve yüzün modeli (23 Aralık 2026)

Uzun saçlı dört videoda (IMG_1267, 1269, 1271, 1273) saç delikli ve parçalı, ikisinde yüz kaymış çıkıyordu. Nedenler ve değişenler:

**Yüz.**
- *Eğik baş.* `head_bends.py` sınırı herkes için 18°'ydi. IMG_1273'teki kişi düz bakarken de 15° ölçülüyor; bir yana dönüşü "eğik" sayılıp
  atılıyor, kalan karelerden kurulan modelde yüz ortadan kayıyordu. Sınır artık kişinin ilk 3 saniyedeki duruşunun 10° altı (18–30° arası).
  Yüzün görünmediği bölüm yalnız yanındaki yüz aşağı ya da öne bakıyorsa eğik sayılır; profil ve arkadan çekim artık dik bölümde kalıyor.
- *Hangi model.* Object Capture bazen yüzün karelerini yanlış üst üste bindiriyor (çift burun kanadı, çift ağız kenarı) ve bunu bildirmiyor.
  `tools/model_likeness.py` modeli karelerin kamerasından çizip yüzü küçük pencerelerde kareyle karşılaştırır (1: aynı). Bozuk model 0,06;
  kısa saçlıların dik modeli 0,82–0,92. Yüz dik modelden alınır; bütün videonunki 0,03'ten çok daha iyiyse ondan.
- *Üçüncü model.* İkisi de 0,78'in altındaysa çenenin yukarıda olduğu saniyeler de çıkarılıp yüz için bir model daha kurulur (yaklaşık 2,5
  dakika daha). IMG_1273'te 0,70'ten 0,84'e, IMG_1271'de 0,73'ten 0,86'ya çıktı.

**Saç** (`hair_from_capture.py`; uzun saç: kulak memesinin 5 cm altındaki pay %8'den çok).
- Saçı işaretleyen resimler başın 20 cm kadar altında bitiyordu; aşağısı hiç görülmediği için saç sayılmıyor, delik deşik kesiliyordu.
  Orası artık daha uzaktan çizilen resimlere soruluyor.
- Başın arkasında saçın içinde duran (toka, kurdele) saçla birlikte kalır; önce kesiliyor, yerinde kafa görünüyordu.
- Omuzda 9 mm'den dar ya da kıyafet renginde kalan parçalar atılır. Uçlar düz kesik yerine son 4 cm'de tel tel seyrelir.
- Saç ayrımı videodaki gibi kalır; kısa yanlar için yazılmış boyama uzun saçta yalnız kenardaki 16 mm'de.
- Kısa saçta kulak memesinin 5 cm altında "saç" kalmaz: siyah yaka, boyunda çizgiler bırakıyordu.

**Deri dokusu.** Kâkül altındaki alından alınan doku tellerin gölgesini de taşıyordu, boyun benekli çıkıyordu; gücü artık en çok 0,020.

Kısa saçlı üç kişide (IMG_1220, 1264, 1268) saç adımının sonucu eskisiyle aynı (en çok %0,05 piksel fark). Kalan kusurlar: IMG_1267'de saç
çizgisinin bir yanında, modelden gelen küçük bir basamak; omuzlarda yer yer koyu parçalar. Object Capture her çalışmada biraz farklı sonuç
verdiği için sayılar da oynar.

**Telefonda (ortak C++, 23 Aralık 2026).** Uzun saçlı dört avatarın arkası keldi: arkadan çekilen kareler hiç kullanılmıyordu.
- *Kareler.* `avc_film_choose_top` yüzün görünmediği kareleri ikiye ayırır: baş eğik (sınır kişinin duruşuna göre) ve baş yana ya da arkaya dönük.
  İkisi toplam 40 kare. `avc_film_choose_links` aralarına en çok 200 bağ karesi seçer (0,2 sn'de bir, yüzün kaybolduğu anda 0,1): 0,8 sn arayla
  bir kareden ötekine 10–30 ortak nokta kalıyordu, 0,2 sn arayla 110–650. Bağ karesinin resmi tutulmaz, yalnız noktaları (0,4 MB).
- *Kameralar* (`head_track.cpp`). Zincir takılınca o ana kadarkiler birlikte çözülüp yeniden denenir; başlangıç, en çok ortak noktası olan
  kameradan; yandan ve arkadan kareler videonun başındaki yan karelerle de eşleştirilir. Merceğin ilk tahmini kareleri yerleştiremezse
  üç başka tahmin denenir (IMG_1269: 48 karenin 19'u yerine 45'i).
- *Saç.* Uzun saçın yüzeyi bütün yönlerden ölçülür (tepe için eğik baştan 6 kare); hiç görülmeyen yere saç çizilir, kel kalmaz.
- *IMG_1270* üç kareli yola, saçsız düşüyordu: dönüş 20–26° yukarıdan çekilmiş, kod önden kare bulamıyordu. Artık başka yükseklikler de
  denenir; vazgeçilirse nedeni avatarın `timings.json` dosyasına yazılır.
- *Kapalı gözler* (IMG_1269): göz küresi kapağın önüne taşınca kapak ölçüsü değişmiyor, en yüksek kapanma veriliyordu; öyleyse ölçü kullanılmaz.

Altı videoda önce `make_cli` ile Mac'te, 24 Aralık'ta iPhone 16'da denendi (`-process`, arka arkaya). Altısı da bütün videodan ve saçlı çıktı;
uygulama kapanmadı (bellek ayrıca ölçülmedi). Tepeden ve arkadan yerleşen kareler ve toplam süre (parantezde önceki sürüm):

| Video | Kareler | Süre |
|---|---|---|
| IMG_1267 | 38/38 | 252 sn (201) |
| IMG_1268 | 33/39 | 223 sn (199) |
| IMG_1269 | 18/40 | 215 sn (85) |
| IMG_1270 | 31/39 | 196 sn (önce üç kareli yola düşüyordu) |
| IMG_1271 | 39/39 | 325 sn (211) |
| IMG_1273 | 38/38 | 283 sn (194) |

Önceki süreler uygulamanın ekranından, yenileri ekransız ve arka arkaya alındı; fark yaklaşıktır.

**Kurdele, saç uçları, tam boy (24 Aralık 2026, ortak C++).**
- *Kurdele.* Yüz ayırıcısı saça takılanı "kıyafet" ya da "diğer" sayıyor, maskeden düşüyordu. `avc_maker_add` artık bu iki sınıfı da alır: saça
  yapışık, tene değmeyen, saçın üst yarısındaki küçük parça saçla birlikte kalır (`with_worn`). Çok koyu ve nötr renge saçın tonu verilmez;
  siyah kurdele kahverengiye dönüyordu.
- *Tam boy.* Sırta inen saç omuzda bitiyordu: önden bakan karelerde önünde kıyafet var, yüzey ölçümü orayı boşluk sayıp kesiyordu. Kıyafetin olduğu
  piksel artık "bilinmiyor" (`AVC_SCAN_COVERED`), yalnız uzun saçın ölçümünde.
- *Turun kapanması* (`close_round`). Koyu, düz saçta izlenen noktaların bir kısmı kamerayla kayan parıltı; IMG_1269'da arkadan dolaşan tur 25–40° eksik
  kalıyor, son kareler yanlış yere oturuyordu. Turun sonu, videonun başındaki aynı yanı gören karelerle eşleştirilip fark bütün tura dağıtılır. Yalnız
  6°'den büyük ve küçük bir düzeltmeden belirgin iyi (1,4 kat nokta) olunca. Altı videodan yalnız bunda devreye giriyor.
- *Yamalar ve uçlar.* Hiçbir karenin görmediği, kenarı açık yüzey atılır (alında ve uçlarda düz renkli pullar bırakıyordu); saçla çevriliyse doldurulur.
  Saça değmeyen küçük adalar atılır. Uçlar, altında gerçekten saç kalmayan yerde son 3 cm'de tel tel seyrelir.
- Uzun saçın parçası 48.000 üçgen (kısa saçta 36.000).
- iPhone 16'da altı video yeniden yapıldı: IMG_1267 312 sn, 1268 242, 1269 292, 1270 286, 1271 396, 1273 331 (arka arkaya, telefon sıcakken). Uygulama
  kapanmadı; bellek ayrıca ölçülmedi. Kalan: IMG_1267'de alında, saça bitişik küçük bir çıkıntı ve omuzda dağınık parçalar; kıvırcık uçlarda yer yer
  delik. Android derleniyor, telefonda denenmedi.

**Kısa saç, çepeçevre (24 Aralık 2026, ortak C++).** Başı her yandan çekilmiş kısa saçlı avatarların ensesinde boyundan ayrılıp sarkan bir parça,
kulak arkasında dümdüz kesik saç vardı. Nedenler ve çözümler:
- *Tek yüzey* (`all_round`, `head_make.cpp`). Kısa saçta ön ayrı, arka ayrı yüzeyden alınıp bir kapakla birleştiriliyordu; kulak altında yalnız ensenin
  ortası kalıyordu. Karelerin arasında 40°'den geniş boşluk yoksa artık saçın hepsi, uzun saçtaki gibi, tek yüzeyden alınır. Yanlar ve arka tek turdan
  gelir (`of_another_take`): başka anda çekilmiş karelerde saç başka türlü duruyordu.
- *Kopan tur* (`mend_leap`, `head_track.cpp`). `kisi2-v2-tam`da saç telleri 45,8. saniyede bir karede değişiyor, zincir orada kopuyor; kamera 0,4 saniyede 41°
  sıçrıyor, arkadaki kareler 18°'ye kadar kayıyordu. Öncesinden ve sonrasından üç kat hızlı, fazlası 10°'yi geçen adım, öteki adımların hızına indirilir,
  fark tura yayılır. Aynı kamera hareketiyle üretilmiş ikinci videoya göre hata 2–8°'ye indi.
- *Kapanan turun ortası* (`centre_round`). `close_round`un kayması tura düz oranla yayılınca aradaki kareler başın yanında kalıyordu (IMG_1270'te 34 mm).
  Kareler başın dış çizgisinin ortasına göre yana kaydırılır. IMG_1269'da kurdele ve sağ yan da düzeldi. `mend_leap`ten sonra uygulanmaz: orada bozdu.
- *Temizlik* (yalnız bu yolda). 1,5 mm'den fazla çıkan ya da çöken yerler düzeltilir (`smooth_back`), bağlı olmayan kırıntılar ve kulağın kenarındaki pullar
  atılır, ense çizgisi yumuşatılır, saç başın yuvarlağına göre ışık alır, kıvrımlarda ters dönen
  üçgenler çevrilir (gri lekeler bundandı), kulakla saç arasında gerilen üçgenler çizilmez (`drop_stretched`).
- *Ölçü.* Saçın alt ucu kulaktan kulağa: önce 35–122 mm oynuyordu, şimdi 1–13 mm (iPhone'daki ikisinde 122 → 1 ve 39 → 4). IMG_1220, 1221, 1267 ve 1271 birebir aynı.
- *Kalan.* IMG_1270'in tepesinin arkasında bir çıkıntı ve üstte birkaç açık leke (öncekinde de çıkıntı vardı). IMG_1268 ve 1270 telefonda yeniden yapılmadı.
  Android'de denenmedi. Telefonda süre 119–126 sn (arka arkaya).

**Parlak saç, ortak C++ (24 Aralık 2026).** Mac'teki düzeltmenin (`tools/join_hair.py`, "Parlak saç kararmasın") telefon hâli, `head_hair.cpp`.
- `wall_light`: saça duvar ışığı sinmiş mi; tellerin arası da açık mı, ya da açık tonlar renksiz mi. İkisi de değilse `clean_edge` ve `darker` parlak tellere
  dokunmaz. Eskiden ölçü başın en koyu saçıydı; ense de çekilince siyah çıkıyor, parlak saçta tutamların yerinde koyu kızıl lekeler kalıyordu.
- Ensenin siyah saçı "leke" sayılıp yerine tel çizilmiyor. Mac'teki tepe lekesi kuralı alınmadı: o leke Object Capture'ın modeline özgü, telefonun
  yüzeyinde yok; denendiğinde IMG_1217'nin perçemini yırttı.
- Videonun kamerasından, `make_cli` ile (parlaklık L / tel ayrıntısı): `kisi2-v2-tam` 13,8 / 3,8 → 18,7 / 5,5 (videoda 18,6 / 8,0),
  `kafa-videosu-v5-tam` 15,9 / 3,6 → 18,8 / 4,6 (21,4 / 6,6). IMG_1268 de düzeldi; IMG_1217, 1221 ve uzun saçlı 1269 gözle aynı.
- Tel ayrıntısı Mac'inkinden az (5,5'e karşı 7,7).

**Hızlandırma (24 Aralık 2026, ortak C++).** iPhone 16, aynı altı video, `-process`, arka arkaya:

| Video | Önce | Şimdi |
|---|---|---|
| IMG_1267 | 311 sn | 88 sn |
| IMG_1268 | 241 sn | 88 sn |
| IMG_1269 | 291 sn | 100 sn |
| IMG_1270 | 286 sn | 117 sn |
| IMG_1271 | 396 sn | 160 sn |
| IMG_1273 | 331 sn | 141 sn |

- *Derinlik eşleştirme* (`head_scan.cpp`, sürenin çoğu). Her deneme için beş komşu kareye de bakılıyordu; erken vazgeçme kuralı hiç işlemiyordu
  (ortalama 4,96 kare). Artık her piksel en iyi üç komşusunu hatırlar, önce onlara bakılır, tutmayan düzlem hemen bırakılır. Örnekleme NEON ile
  dörder dörder; tam boyda piksellerin yarısı hesaplanır, kalanı komşularından seçer. Mac'te bu adım 3,3 kat hızlı. Ölçülen yerlerde yüzey, rastgele
  başlangıcı değiştirmek kadar oynuyor (IMG_1220'de ortanca 0,04–0,06 mm); fark yalnız hiçbir karenin görmediği arka duvarda.
- *İki yüzey, tek derinlik* (`avc_scan_memory`). Saçın yüzeyi, başınkiyle ortak karelerin derinliğini yeniden hesaplamaz (48 karenin 20'si, 32'nin 17'si).
- *Kameralar.* Deri yamalarının arandığı yerler tam piksel aralıklı: örnek örnek, bütün yerler birden hesaplanır. Nokta eşleştirme `udot` ile (işlemcide yoksa eski yol).
- *Köprü.* Yüzü görünen ama yerleşemeyen kareler, zincir tıkanınca araya alınır (IMG_1268'de bir nokta eksik diye altı kare düşüyordu). Baştan alınınca
  IMG_1269'u bozdu; onun için yalnız tıkanınca.
- *İplikler.* Deri dokusunun işleri küçük parçalara bölündü: telefonun çekirdekleri eşit hızda değil.
- *Denendi, bırakıldı.* Uzak kare çiftlerine önce en güçlü 900 noktayla bakmak: IMG_1271'in arkasını açtı (39 karenin 13'ü), geri dönüşlü hâli de
  kazandırdığından çok harcadı.
- *Kalan.* IMG_1269'da arkaya dönüş tek bir yerleşmiş kareyle başlıyor; birkaç kare farklı seçilince zincir o noktada kuruluyor ya da hiç kurulmuyor
  (Mac'te ara karelerin %12'si atılınca üç denemenin ikisinde koptu; eski kod da aynı yerde kopuyor). Bu turda telefonda 40 karenin 18'i yerleşti (önce 27),
  kurdelenin ortasında çizilmiş saç var. Bilinen nokta sınırını 18'den 14'e indirmek işe yaramadı. Android telefonda denenmedi, bellek ölçülmedi.

## Islak göz (15 Aralık 2026)

Göz akının cilası zayıf ve pürüzlüydü (clear coat 0,22, pürüzlülük 0,30): yansıma dağılıyor, beyaz mat plastik gibi
duruyordu. Gerçek gözde beyazı parlatan, üstündeki gözyaşı tabakasının yansımasıdır. Hepsi ortak çizicide, avatar yeniden
yapılmadan:

- **`eye.mat`:** tabaka bütün gözde (clear coat 1,0; pürüzlülük korneada 0,04, beyazda 0,16). Beyazın üstünde yüzeyi hafif
  dalgalı, yoksa porselen gibi duruyor. Korneanın dibindeki sığ olukta tabaka korneaya doğru yatık (`groove`, 0,28 radyan):
  irisin yanındaki parıltı oradan gelir. Göz akı 1,7 kat açıldı ve renginin yarısı nötre çekildi (fotoğraftaki değer kapak
  gölgesini de içeriyor, çizici o gölgeyi ayrıca çiziyor); köşelere doğru hafif pembe.
- **`tear.mat`:** alt kapakla göz küresi arasındaki nem çizgisi (0,55 mm), kapak gölgesinin kabuğu üstünde. Kendi rengi yok,
  yalnız yansıttığı çizilir.
- **`lidback.mat`:** yandan bakınca dış köşede kapakla küre arasından kafanın boş içi görünüyordu (siyah bir kırıntı; eskiden
  de vardı). Aynı kabuk kürenin 4 mm arkasında pembe, nemli doku olarak çiziliyor.
- Son iki malzeme yoksa o parçalar atlanır.

Bakılan: iki avatar, dört sahne, önden ve iki yandan, yarı kapalı göz. Ofis sahnesinde göz akının yanağa göre parlaklığı
0,41'di; ara ayarda (1,45 kat) 0,65 ölçüldü, son ayar ayrıca ölçülmedi. Testler 22/22. Telefonda denenmedi.

## Islak diş (16 Aralık 2026)

Dişler yalnız kendi yüzeyiyle çiziliyordu (pürüzlülük 0,3, cila yok): kuru, tebeşir ya da alçı gibi duruyordu (kullanıcı).
Ağzın içi hep ıslaktır; dişi diş gibi gösteren, üstündeki tükürük tabakasındaki küçük, keskin yansımalardır. Ortak çizicide,
avatar yeniden yapılmadan:

- **`mouth.mat`:** tabaka bir clear coat. Miktarı `wet`, pürüzlülüğü `film` (çizici veriyor): dişlerde 1,0 / 0,06, diş eti
  ve dilde 0,7 / 0,2 (yumuşak doku; dilin yüzeyi tüylü). Yüzeyi 1–3 mm'lik sığ dalgalarla hafif eğik, yoksa porselen gibi;
  dalgalar dişin uv'sinde, dişle birlikte hareket ediyor. Daha kısa ve dik dalgalar yansımayı buruşuk jelatine çeviriyordu.
- Tabaka yalnız ağza giren ışığı yansıtır: miktarı `shade` ile azalır (dudaklar kapalıyken ve boğazda hiç). Ağzın içinin
  speküler ortam gölgesi de açıldı (`specularAmbientOcclusion : simple`), Mac'te ve telefonda aynı olsun diye.
- Eski `mouth.filamat` ile de çalışır (`wet` yoksa verilmez).

Bakılan: IMG_1183 (kendi dişleri), ev ve ofis sahneleri, gülümseme önden ve yandan, açık ağız. Testler 22/22; Mac, iPhone
(imzasız) ve Android derlendi. Telefonda denenmedi. Önce/sonra görseli ve videosu: `out/wet_teeth/`.

## Duygular ve boşta canlılık (16 Aralık 2026)

Yüz denetleyicisinin yeni katmanı (`core/include/avatar_core_control.h`, `avc_controller_set_mood`): bir duygu ve yüzün
boşta kendi canlılığı. `avc_controller_create_face` yığınında `AVC_FACE_MOOD` (3); konuşmanın üstüne eklenir, canlı yüzün ve
göz kırpmanın altında kalır. Duygu verilene kadar kapalıdır, hiçbir şey eklemez: eski davranış ve testler aynı. Duygular
arasındaki geçiş: "Duygu geçişleri" (aşağıda).

- **Duygular** (`AVC_MOOD_NEUTRAL … SURPRISED`): FACS'teki temel duygu tariflerinden, dinlenen bir yüz olarak okunsun diye uçlarda
  değil. Mutlu: AU6 + AU12 (gülümseme, yanak, kısık göz); üzgün: AU1 + 4 + 15 + 17, kapaklar ağır, bakış aşağıda; kızgın: AU4 +
  5 + 7 + 9 + 23/24; şaşkın: AU1 + 2 + 5 + 26. Nötrün kendi ifadesi yok. Şiddet 0–1.
- **Canlılık** (her duyguda, duygunun kendi ölçüsüyle): nefes (burun kanatları, `noseSneer`), kaşların ve dudak köşelerinin
  yavaş kıpırtısı, bakışlar. Saatten ve sabit bir tohumdan hesaplanır: aynı anlar aynı yüzü verir. 17 Aralık'tan beri bakışlar,
  göz kırpma ve baş "Bekleme"nin (aşağıda); eski rastgele bakışlar kaldırıldı.
- **Konuşurken:** çene ve dudakların açılması, bastırılması, yuvarlanması konuşmanın; köşeler ve yanaklar üçte iki duygunun.
  Göz kırpma geniş açılmış ya da kısılmış gözü de kapatır.
- Bu rigde `noseSneer` üst dudağı da kaldırıyor (birim başına 3 mm): kızgın yüzde 0,3'te bastırılmış dudaklar dişlerin üstünde
  aralanıyordu; 0,14'e indi ve biraz `mouthClose` eklendi.
- **Mac uygulaması:** yan panelin başında "Duygu" kartı (`mac-app/Sources/UI/MoodCard.swift`): beş çizili yüz, şiddet, ve
  hepsini kapatan anahtar (önceki davranış). Uygulama Neutral ile açılır.
- **Araçlar:** `core/build/mood_cli` (duyguları zamanla denetleyiciden geçirir; `core/build.sh`) ve `tools/avatar_video.py --moods
  "neutral:5,happy@0.7:5" [--silent]`.

Bakılan: IMG_1183, beş duygu önden ve 25°'den, konuşmasız ve konuşurken video; Mac uygulamasında beş düğme. Testler 22/22.
Telefon uygulamalarında düğme yok, denenmedi. Bu avatarda mutlu ifade hafif kalıyor. Görsel ve videolar: `out/moods/`.

## Konuşurken baş hareketi (16 Aralık 2026)

Avatar ses dosyasıyla konuşurken başını konuşmaya göre oynatır (`avc_controller_head_pose`, ortak denetleyicide): sapma
(yana dönüş), eğim (aşağı) ve yatma derece olarak, `avatar::Renderer::setHeadPose` için. Konuşma klibinin kendisinden
hesaplanır: çene ve alt dudak açıklığı son 0,7 sn'nin ortalamasını aştığında vurgu sayılır ve baş o hecede hafifçe eğilir;
ses sürdükçe yavaş dönüş, eğim ve yatma dalgaları genişler. Klibin ilk yarım saniyesinde girer, son 0,6 sn'sinde çıkar;
klip çalmıyorken 0 (sessizken başı bekleme oynatır, aşağıda). Vurgu ve ses beş noktada, ±0,1 sn'de ortalanır: tek kareden bakınca sakin baş bile
saniyede 36° ile eğiliyordu.

| Tarz | Dönüş | Eğim | Yatma | Tempo | Vurguda eğilme | Hecelerle zıplama | Vurguda sallama | Çene |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Calm | 6° | 2,5° | 2,5° | 0,6 | 1,8° | – | – | 1° aşağı |
| Happy | 12° | 4,5° | 7° | 1,0 | 3,5° | 0,6° | – | 1,5° yukarı |
| Excited | 19° | 7° | 8° | 1,5 | 6° | 1,8° | 1,5° | 2° yukarı |
| Super Excited | 28° | 10° | 11° | 2,1 | 9° | 3,2° | 4° | 3° yukarı |

Bir örnek klipte en hızlı eğilme: Calm 14°/sn, Happy 30, Excited 51, Super Excited 116; Super Excited'in dönüşü 146°/sn'ye
çıkıyor (vurgudaki sallama).

- **Mac uygulaması:** "Konuşurken baş" kartı (`mac-app/Sources/UI/HeadMotionCard.swift`): dört tarz, "Hareket" miktarı (%25–150),
  kapatma anahtarı. Önceki "Konuşurken başını oynatsın" anahtarı ve sabit dalgalar (40°, 18°, 12°; susarken üçte biri)
  kaldırıldı. Ses yarıda durdurulursa baş uygulamada yumuşakça yerine döner. Dışa aktarılan konuşma videosu seçili tarzı
  kullanır (`tools/avatar_video.py --head-style calm|happy|excited|super`).
- `core/build/mood_cli` baş pozlarını da yazar (`[<clip.f32> [<tarz> <head.f32>]]`); bir klip verildiğinde çıktı klip kadar
  sürer.
- **Yumuşatıldı (17 Aralık 2026).** Kullanıcı konuşma başını da ani buldu. Aynı iki ses dosyasıyla ölçüm: Super Excited
  saniyede 146°'ye, ivmesi 1800 °/sn²'ye çıkıyordu; Happy'de bile eğilmenin ivmesi 557 °/sn²'ydi. Değişiklikler:
  - Vurgu 0,2 yerine 0,4 sn'lik pencerede ölçülüyor (dokuz nokta, ortası ağır). Bunu dengelemek için eğilme 1,5 katı.
  - Hecelerle zıplama saniyede 2,3 yerine 1,5 kez, vurguda sallama 3,1 yerine 2 kez.
  - Poz kritik sönümlü bir yaydan geçiyor; tarz canlandıkça daha çevik (ω: Calm 3,5, Happy 4, Excited 5, Super Excited 6).
    Klip baştan başlayınca, atlayınca ya da tarz değişince yay yeniden kuruluyor.

  Sonuç (en yüksek hız / en yüksek ivme): Calm 5 °/sn / 20 °/sn², Happy 14 / 57, Excited 32 / 93, Super Excited 63 / 232.
  Dönüş genişlikleri büyük ölçüde korundu (yana 9, 18, 29, 43°); eğilme biraz azaldı. Video:
  `out/head_styles/bas_tarzlari_yumusak.mp4`.

Bakılan: IMG_1183, aynı iki ses dosyasıyla dört tarz yan yana (`out/head_styles/bas_tarzlari.mp4`). Testler 22/22; üç
uygulama derlendi. Uygulamada sesle denenmedi; telefonlarda düğme yok.

## Bekleme: iki dakikalık boşta davranış (17 Aralık 2026)

Bir duygu seçiliyken avatar, karşısındakini bekleyen biri gibi davranır. İki dakikalık turlar halinde (`AVC_IDLE_SECONDS`);
her tur o duygu için ayrı üretilir, ilk tur hep aynıdır, sonrakiler birbirinden farklıdır (tohum: duygu ve tur no). Ortak
denetleyicide, duygu katmanının içinde (`core/src/control.cpp`, "waiting"); telefonlar da aynı kodu kullanır.

- **Bakış:** çoğu zaman karşıdakine bakar ve onun gözleriyle ağzı arasında 1–2°'lik küçük adımlarla gezinir. Ara sıra başka
  yere bakar: yana kısa bir bakış (8–18°, 0,5–1,4 sn), uzağa (16–32°, 1,4–4 sn; bazen bir yandan öbür yana), aşağı (düşünür
  gibi, 10–20°) ya da yukarı. Gözler önce gider: süre 21 ms + derece başına 2,2 ms. Baş 30–100 ms sonra yola çıkar ve
  0,3–0,8 sn sürer; geniş bakışlarda dönüşün çoğunu (%60 kadar) baş üstlenir. Baş dönerken gözler yuvasında geri döner
  ve hedefte kalır (vestibülo-oküler refleks). Gözler 25° yana, 20° yukarı, 24° aşağı ile sınırlı.
- **Göz kırpma:** düzensiz aralıklarla (çarpık bir dağılım; hiçbiri 0,9 sn'den önce gelmez). Kapanma yaklaşık 75 ms, açılma
  165 ms sürer. Geniş bakış değişimlerinde çoğu zaman bir kırpma da gelir; arada bir iki kırpma üst üste, bazısı yarım.
  Duygu seçiliyken bekleme kırpmaları, sabit 3,2 sn'lik kırpma katmanının yerini alır. Konuşma çalarken konuşmanın kendi
  kırpmaları geçerli olur.
- **Yüzün küçük anları:** hafif gülümseme (çoğu zaman karşıdakine dönerken), kaşları kısa kaldırma, dudakları bastırma ya da
  ıslatma (içe alma), yutkunma, iç çekme, tek yana gülümseme, uzağa bakarken gözleri kısma. Ayrıca duygulara özgü anlar
  var: üzgünken kaşların içi kalkar, kızgınken burun kırışır, şaşkınken gözler açılır. Bu anlar duygunun ifadesinin üstüne,
  1'e kadar kalan pay ölçüsünde eklenir.
- **Baş:** hiç tam durmaz. Bir dereceye yakın yavaş salınır, nefes alırken çene biraz kalkar, yarım dakikada bir duruşunu
  değiştirir (birkaç derece dönük ya da eğik, çene yukarı ya da aşağı). Tur sonundaki duruş bir sonraki turun başındakidir.
  `avc_controller_idle_head_pose`, konuşmanın baş pozuna eklenir.
- **Konuşurken:** bakış karşıdakine, bekleme başı dinlenme konumuna döner (yaklaşık yarım saniyede). Konuşmanın baş
  tarzı devreye girer; yüzün küçük anları susar.

| Duygu | Karşıdakine bakma | Başka yere bakış (yana / uzağa / aşağı / yukarı) | Kırpma / dk (ölçülen) | Baş dönüşü (ölçülen) | Ayrıca |
| --- | --- | --- | --- | --- | --- |
| Neutral | 3,5–9 sn | %30 / 35 / 22 / 13 | 18,5 | −24° … +18° | ara sıra gülümseme, dudak |
| Happy | 3–8 sn | %35 / 35 / 15 / 15 | 20 | −22° … +19° | dönüşte sık gülümseme ve kaş; çene yukarı, daha eğik |
| Sad | 1,8–4,5 sn | %10 / 20 / 62 / 8 | 17,5 | ±5°, aşağı 11° | yavaş; iç çekme, yutkunma, iç kaş |
| Angry | 6–14 sn | %55 / 30 / 15 / 0 | 13 | −11° … +8° | uzun dik bakış; dudak bastırma, burun |
| Surprised | 2–5 sn | %50 / 38 / 6 / 6 | 14 | −16° … +22° | hızlı; kaş kaldırma, göz açılması |

Ölçüm: her duygunun ilk turu, `core/build/mood_cli`'den (`neutral:120 - none head.f32`). En hızlı baş dönüşü 63°/sn
(neutral) ile 104°/sn (surprised) arasında, tipik (%95) 12–20°/sn.

- **Mac uygulaması:** "Duygu" kartında "Bekleme" bölümü (`mac-app/Sources/UI/MoodCard.swift`): tur no ve süre (0:37 / 2:00),
  avatarın şu an ne yaptığı ("Aşağı bakıyor, düşünür gibi · dudaklarını bastırıyor"), turun planı üç şeritte (bakış, yüz,
  baş) ve oynatma çizgisi. Anahtarın adı artık "Bekleme ve duygu". Bekleme başı, konuşma başına ve elle verilen başa
  eklenir; kamera yüzü izlerken susar.
- **API** (`avatar_core_control.h`): `avc_controller_idle_head_pose`, `avc_controller_idle_time` (turdaki saniye ve tur no),
  `avc_controller_idle_beats` (bir duygunun bir turundaki bakışlar, anlar ve duruşlar).
- **Araçlar:** `mood_cli` artık bekleme başını da yazar (`[<clip.f32>|- [<tarz>|none <head.f32>]]`); `tools/avatar_video.py
  --moods` videoda başı bekleme hareketiyle oynatır.

Bakılan: IMG_1183, beş duygu iki dakika konuşmasız (`out/idle/`); en geniş dönüşlerde kare kare göz ve baş sırası; Mac
uygulamasında Bekleme bölümü. Testler 22/22; üç uygulama derlendi. Konuşmaya geçiş uygulamada sesle denenmedi; telefonlarda
düğme yok.

## Duygular sıfırdan: kas grupları ve performans (17 Aralık 2026)

Kullanıcı, sabit pozlar arasında yumuşak geçişleri (iki deneme: önce 0,3–1,3 sn, sonra 2,5 katı ve güçlü gürültü) hâlâ
robot gibi buldu ve duyguları blendshape'lerden sıfırdan kurmamızı istedi. Önceki sabit duygu pozları ve şekil şekil
geçiş kaldırıldı. Yerine (`core/src/control.cpp`, "feelings"):

- **Kas grupları (FACS AU):** 18 kas grubu bu rigin şekillerine eşlendi:
  - Kaş: AU1 (iç kaş), AU2 (dış kaş), AU4 (kaş indirme).
  - Göz: AU5 (üst kapak açma), AU6 (yanak kaldırma), AU7 (kapak sıkma), AU43 (kapak düşmesi).
  - Burun ve dudak: AU9 (burun kırıştırma), AU10 (üst dudak), AU12 (dudak köşesi çekme), AU14 (gamze), AU15 (köşe
    indirme), AU17 (çene kaldırma), AU20 (dudak germe), AU23 (dudak sıkma), AU24 (dudak bastırma).
  - Ağız açıklığı: AU25 (dudak aralama), AU26 (çene düşmesi).

  Her grubun sol ve sağ yanı ayrı.
- **Her duygu bir performans:** Her kas kendi gecikmesi ve yükselme süresiyle tepeye çıkıyor, tepede kalıyor, sonra
  duygu sürdükçe tuttuğu daha hafif düzeye iniyor.
  - Mutlu: önce köşeler, 0,25 sn sonra yanaklar ve gözler. Tepede dudaklar aralanıyor, kaşlar hafif kalkıyor; sonra
    daha yumuşak bir gülümseme.
  - Üzgün: önce iç kaşlar, sonra kapaklar, en son ağız köşeleri ve çene; 2–2,6 sn'de.
  - Kızgın: kaşlar hemen iniyor; önce bir an göz açılıp dik bakış, sonra kapaklar sıkılıyor, burun ve üst dudak
    kalkıyor, dudaklar bastırılıp sıkılıyor.
  - Şaşkın: kaşlar ve kapaklar 0,35 sn'de kalkıyor, çene arkadan düşüyor; 1 sn kalıp şaşkın, meraklı bir yüze iniyor.
- **Bütün yüz birlikte dalgalanıyor:** Duygu 6,5 ve 2,9 sn'lik iki yavaş dalgayla toptan kabarıp yumuşuyor; her kas
  ayrıca biraz kendi başına oynuyor. Yüzün bir yanı önde; bu fark yavaşça değişiyor.
- **Duygunun kendi anları:**
  - Mutlu: 5–12 sn'de bir gülümseme yeniden kabarıyor; dörtte birinde sessiz bir gülme (çene ve baş saniyede 4 kez).
  - Üzgün: 6–14 sn'de bir keder dalgası; iç kaşlar ve çene kalkıyor, çene titriyor, baş iniyor.
  - Kızgın: 5–11 sn'de bir kabarma; burun, üst dudak ve bastırılan dudaklarda.
  - Şaşkın: 3,5–8 sn'de bir yeniden bakış.
- **Geçiş:** Eski duygu bırakılıyor; her kas kendi süresinde gevşiyor (1–3 sn). Yüz 0,4–0,9 sn dinlenip yeni duyguya
  geçiyor; şaşkınlık beklemiyor. İki duygunun pozu artık karışmıyor. Geçişle birlikte göz kırpma ve baş hareketi geliyor.
- "Geçiş süresi" ve "Gürültü" kaydırıcıları bu performansı ölçekliyor: süreler, kasların dağınıklığı, dalgaların ve
  anların gücü.
- Bekleme davranışı (bakışlar, kırpma, küçük anlar, baş) önceki gibi sürüyor.

Ölçüm (`mood_cli`, Neutral → Happy → Sad): gülümseme 1,5 sn'de 0,8'e çıkıyor, 5 sn'de 0,6'ya iniyor, 9,5. sn'de
0,88'e yeniden kabarıyor. Üzgüne geçince gülümseme 2 sn'de bırakılıyor; iç kaşlar ondan sonra kalkıyor. Testler 22/22;
üç uygulama derlendi. Video: `out/idle/duygu_performans.mp4`.

**Baş yumuşatıldı (17 Aralık 2026).** Kullanıcı baş hareketlerini çok ani buldu. Ölçüm (`mood_cli`, 2 dk): bekleme
başı saniyede 63–104°'ye, ivmesi 313–584 °/sn²'ye çıkıyordu. Değişiklikler:

- Baş bakışın ardından 0,08–0,25 sn sonra yola çıkıyor ve 20°'lik dönüşü 1,4 sn'de yapıyor (önceden 0,55 sn).
- Geniş bakışlarda başın payı %62'den %50'ye, kısa bakışlarda %25'ten %12'ye indi; gerisini gözler yapıyor.
- Duygu jestleri daha yavaş ve küçük; şaşkınlıkta geri çekilme 3,5° yerine 2,5°.
- Gülme sallanması sivri `|sin|` yerine yumuşak bir dalga, saniyede 2 kez.
- Bütün bekleme başı sonunda kritik sönümlü bir yaydan geçiyor (ω = 4,5/sn, yaklaşık 0,4 sn'de yolun çoğu). Hiçbir
  dönüş ya da jest sarsıntıyla başlayıp bitmiyor. Gözler süzülmüş başa göre hedefte kalıyor.

Sonuç: en yüksek hız 3–27 °/sn (tipik %95: 1,5–12), en yüksek ivme 5–51 °/sn². Baş hâlâ 15–20° dönüyor. Konuşurken
baş tarzlarına dokunulmadı. Video: `out/idle/duygu_performans_yumusak_bas.mp4`.

**Gözler yumuşatıldı (17 Aralık 2026).** Kullanıcı gözlerin de çok ani döndüğünü söyledi. Ölçüm (`mood_cli`, 2 dk):
gözler saniyede 435–677°'ye varan sıçramalar yapıyordu, dakikada 20–26 kez. Gerçek göz böyle sıçrar; ama 30–60
kare/sn'de bu bir ya da iki kare demek, göz yerinden ışınlanmış gibi görünüyordu. Değişiklikler:

- Sıçrama süresi 21 ms + derece başına 2,2 ms yerine 80 ms + 6 ms (`saccade_time`): 20°'lik bakış 0,2 sn sürüyor.
- Karşıdakine bakarken göz–ağız arasındaki küçük adımlar 0,9–2,6 sn yerine 2–5 sn'de bir, ±1° içinde.
- Başka yere bakışlar küçüldü: yana 6–13°, uzağa 12–24°, aşağı 8–15°, yukarı 5–10°.
- Gözün erişimi sert bir sınırda durmuyor, yumuşakça yaklaşıyor (`tanh`): yana 22°, yukarı 17°, aşağı 21°.

Sonuç: gözün en yüksek hızı 146–213 °/sn, hızlı sıçramalar dakikada 0–10. Göz 20°'yi geçmiyor (önceden zamanın %5'i).
Video: `out/idle/bekleme_yumusak_goz.mp4`.

**Sınır:** Bu rigde ifadeye bağlı kırışık yok: göz kenarı, burun–dudak çizgisi, alın çizgileri oluşmuyor.
Gülümseme bu yüzden hâlâ hafif okunuyor.

## İki ses modelinin karşılaştırması (17 Aralık 2026)

Uygulamanın modeli (`ios-capture/Resources/mel2blendshape.mlpackage`, 52 çıktı, ham değer) ile yeni çok avatarlı model
(`~/Desktop/blendshape-dataset/17-12-2026-mel2blendshape-multiavatar-model`, 51 çıktı, avatar başına 0–1'e normalize,
sync v3 videolarından MediaPipe etiketiyle eğitilmiş). İkisinin girdisi aynı: mel `[1, 80, 16, 1]`, aynı mel ayarları.

```bash
.venv-convert/bin/python tools/compare_speech_models.py      # out/speech_models/summary.json ve grafikler
```

Mel, `core/src/speech.cpp` gibi hesaplanıyor; eski modelin burada çıktısı iPhone'un kendi çalıştırmasından en çok 0,0027 farklı.

**1. Etiketli test klipleri** (redhead, yeni modelin eğitimde görmediği 30 klip, 6095 kare). Pearson r; kayma = modelin
etiketten kaç kare önde gittiği; beceri = her modele en iyi kazanç ve kaydırma verildikten sonra klipler arası çapraz
1 − MSE/MSE(ortalama).

| Kanal | r eski | r yeni | en iyi kayma eski / yeni (r) | beceri eski / yeni (kendi kaymasında) |
|---|---|---|---|---|
| JawOpen | 0,11 | 0,42 | +4 (0,30) / +1 (0,47) | 0,09 / 0,23 |
| MouthPucker | 0,22 | 0,55 | +3 (0,34) / +1 (0,60) | 0,11 / 0,34 |
| MouthFunnel | 0,10 | 0,36 | +4 (0,24) / +1 (0,39) | 0,06 / 0,15 |
| MouthLowerDownLeft | 0,20 | 0,47 | +5 (0,44) / +2 (0,53) | 0,20 / 0,29 |
| MouthUpperUpLeft | 0,08 | 0,50 | +5 (0,27) / +2 (0,56) | 0,07 / 0,28 |
| MouthSmileLeft | 0,18 | 0,59 | +5 (0,34) / +2 (0,64) | 0,13 / 0,42 |
| MouthStretchLeft | −0,04 | 0,32 | +6 (−0,01) / +2 (0,35) | 0,00 / 0,13 |
| MouthClose | 0,14 | 0,29 | +3 (0,21) / +2 (0,34) | 0,05 / 0,09 |
| MouthRollLower | 0,11 | 0,06 | +2 (0,13) / +2 (0,13) | 0,02 / 0,01 |
| MouthPressLeft | 0,05 | 0,18 | −1 (0,05) / +2 (0,23) | −0,01 / 0,05 |

Etiketler yeni modelin eğitildiği türden (aynı video üreticisi, aynı MediaPipe), bu yüzden bu tablo yeni modele ev
sahibi avantajı veriyor. Korelasyon ölçekten bağımsız, ama hareket tarzı ondan bağımsız değil.

**2. Bağımsız ölçüt: M/B/P'de dudak kapanması** (uygulamanın 11 klibi, 71 kapanma, `*.closures.json`). Kapanmanın ±100 ms
içindeki en küçük çene açıklığı, konuşmanın rastgele anlarındaki aynı ölçüye bölünüyor (düşük = daha net kapanıyor).

| | eski | yeni |
|---|---|---|
| Kapanma oranı, kaymasız | 1,04 (kapanmıyor) | 0,46 |
| Kapanma oranı, modelin en iyi kaymasında | 0,71 (+5 kare) | 0,44 (+3 kare) |
| Kapanan M/B/P (çene, konuşmanın %15'inin altında), kaymasız / kaymayla | %61 / %83 | %79 / %79 |
| Sessizlikte çene (konuşmadaki 90. yüzdeliğe göre) | 0,06 | 0,14 |
| Çene ile ses yüksekliği r | 0,43 | 0,43 |

**Sonuç:** Yeni model ağız kanallarında belirgin olarak daha doğru: hem kendi türündeki etiketlere, hem bağımsız M/B/P
kapanmasına göre. Eski model ayrıca ~4–5 kare (~150 ms) erken gidiyor. Yeni modelin zayıf yanları: sessizlikte ağzı eskisinden
biraz daha açık bırakıyor; MouthRoll/Press zayıf (iki modelde de). Göz ve kaş kanalları iki modelde de sesle ilgisiz, karşılaştırılmadı.
Grafikler: `out/speech_models/labelled_*.png` (etiket ve iki model, her biri kendi ölçeğinde) ve `closures_*.png`.

### Yeni model uygulamalarda (17 Aralık 2026)

Yeni model artık telefonların ve Mac uygulamasının modeli; eskisi karşılaştırma için duruyor.

| Ne | Yeni | Eski (v1) |
|---|---|---|
| Core ML | `ios-capture/Resources/mel2blendshape.mlpackage` (dosya adı aynı kaldı) | `assets/models/speech_v1/mel2blendshape.mlpackage` |
| Çıktı adları | `ios-capture/Resources/blendshape_names.json` (51 ad, avatarın yazımıyla: `jawOpen`) | `assets/models/speech_v1/blendshape_names.json` |
| Ortak C++ paketi | `assets/core/speech_model.pack` (iPhone ve Android kopyaları da) | `assets/models/speech_v1/speech_model_v1.pack` |
| Ayar dosyası | `config/speech_model.txt` (iPhone ve Android kopyaları da) | `config/speech_model_v1.txt` |

```bash
R=ios-capture/Resources
.venv-convert/bin/python -I -c "import json; n=json.load(open('<yeni model>/model/blendshape_names.json'))['blendshape_names']; json.dump({'blendshape_names':[k[0].lower()+k[1:] for k in n]}, open('$R/blendshape_names.json','w'), indent=2)"
.venv-convert/bin/python tools/export_speech_model.py --check      # 23 adım, 51 çıktı; Core ML'den en çok 0,0023 fark
cp assets/core/speech_model.pack config/speech_model.txt $R/ && cp assets/core/speech_model.pack config/speech_model.txt android-app/app/src/main/assets/
```

**Ayar dosyası** (`config/speech_model.txt`, kodda değişiklik yok):

- **Ağız:** model değerleri her avatar için 0–1'e ölçeklenmiş öğrendi. Ağız kanalları MediaPipe ölçeğine geri çevriliyor
  (kazanç = altı avatarın p1–p99 aralığının ortalaması, iki yan eşit), sessizlikte verdiği değer çıkarılıyor (ağız dinlenmede 0).
- **Çene:** ağın ölçeğinde bırakıldı; `jaw_opening_mm 3,2`. Uygulamanın 11 klibinde konuşmanın 95. yüzdeliğinde çene
  eskisi kadar açılıyor (12,6 mm).
- **Gözler ve kaşlar bırakıldı:** ses bunlar hakkında bir şey söylemiyor; ağ dinlenmede gözleri yana çeviriyor
  (`eyeLookOutLeft` 0,58) ve kapakları yarı indiriyordu. Göz kırpma, bakış ve kaşlar denetleyicinin (bekleme, duygu).
- **Hemen hiç oynamayan kanallar bırakıldı** (MediaPipe aralığı 0,05 tabanında): `mouthClose`, `jaw` yanları, `mouthLeft/Right`,
  `mouthFrown`, `cheek*`, `noseSneer*`. `mouthClose` M/B/P kapanmalarından geliyor.

**Doğrulama:** ortak C++ ile Mac'te Core ML aynı klipte en çok 0,0024 farklı. Mac uygulamasında iki yol da (Core ML ve
Ortak C++) yeni modelle konuşuyor (242 / 243 kare). `tests/run.py`'nin iPhone kaydıyla karşılaştıran sınaması eski modelin
kaydı olduğu için v1 paketiyle çalışıyor; telefonda yeni modelle kayıt alınmadı.

**Video:** `out/speech_models/video/eski_yeni_yan_yana.mp4` (IMG_1183 avatarı, uygulamanın üç klibi, kamera iki yana dönüyor;
M/B/P dosyası verilmeden, modelin kendisi). `tools/avatar_video.py --speech-model <pack> --speech-config <txt>` eski modelle de çizer.

**Açık kalan:** Yuvarlak ünlüler yeni modelde daha zayıf (`mouthFunnel` en çok ~0,1, `mouthPucker` 0,34; eskisinde 0,29 / 0,96);
MediaPipe ölçeği ARKit'inkinden düşük olabilir. Gerekirse kazanç bu dosyadan artırılır.

### İki ağ Mac uygulamasında, uzun bir sesle (17 Aralık 2026)

> 25 Aralık 2026: uygulamalarda ağ seçimi yok, yalnız tcb3 var (kullanıcının kararı); `prepare`in `model:` parametresi de kalktı. Eski ağların dosyaları
> `assets/models/speech_v1`, `speech_v2` ve `config/`de durur: `tests/run.py` ve `tools/speech_compare_video.py` kullanır. Aşağısı o günün kaydı.

Mac uygulamasının konuşma kartında **Yeni ağ / Eski ağ (v1)** seçimi var. Eski ağ yalnız ortak C++ koduyla çalışır;
seçilince Core ML kapanır. Uygulama paketine `assets/models/speech_v1/speech_model_v1.pack` ve `config/speech_model_v1.txt`
eklendi (yalnız Mac). `SpeechDriver.prepare(..., model:)` paketteki `<model>.pack` / `<model>.txt` adını alır; telefonlarda
varsayılan `speech_model`, davranış aynı.

`out/mac_app/sounds/` (depoda değil) klasöründeki `.wav` dosyaları her açılışta klip listesinin başında çıkar. Yanında
`<ad>.closures.json` varsa M/B/P kapanmaları da uygulanır; "Ses dosyası aç…" ile açılan dosyada da aynısı geçerli.

```bash
ffmpeg -i ses.mp3 -ac 1 -ar 16000 -c:a pcm_s16le out/mac_app/sounds/ses.wav                  # uygulamanın okuduğu biçim
/opt/anaconda3/bin/python tools/align_bilabials.py out/mac_app/sounds out/mac_app/sounds/ses.wav   # M/B/P zamanları
```

**Deneme:** ElevenLabs "Roger" sesi (23 s, İngilizce, şaşkınlıkla biten bir konuşma, 16 M/B/P), IMG_1220 avatarı (K1).
Mac uygulamasında iki ağ, ortak C++ ile oynatıldı; pencere `screencapture -v -l <pencere>` ile kaydedildi.

- Her kayıtta avatar alanı kesildi ve oynatma çubuğunun belirdiği kareden başlatıldı.
- Hizalama, ağız içi karanlığı ile ses yüksekliği arasındaki gecikmeyle doğrulandı: yeni ağda 0 kare, eskide 2 kare önde
  (eski ağ önceki ölçümde de erken).
- Sonuç 4K (3840×2160, sol eski, sağ yeni, özgün mp3 sesi): `out/speech_models/roger/roger_eski_yeni_4k.mp4`, 1080p kopyası yanında.

Aynı seste iki ağın kendi çıktısı (`compare_speech_models.py`'nin kapanma ölçütü, M/B/P katmanı olmadan):

| | Eski (v1) | Yeni |
|---|---|---|
| Kapanma oranı, gecikmesiz (küçük iyi) | 1,01 | 0,95 |
| Kapanmaların kapalı olanı, gecikmesiz | %38 | %56 |
| Çene–ses yüksekliği r | 0,49 | 0,47 |
| Sessizlikte çene (konuşmaya göre) | 0,20 | 0,14 |
| Konuşmada oynama (p95−p5): `jawOpen` / `mouthPucker` / `mouthSmile` / `mouthUpperUp` | 0,10 / 0,80 / 0,15 / 0,01 | 0,31 / 0,32 / 0,55 / 0,36 |

Bu ses iki ağın da eğitim dağılımından uzak. M/B/P'de ağzı kendiliğinden kapatmakta ikisi de zayıf; uygulamada kapanma
dosyası bunu kapatıyor. Eski ağ ağzı çoğunlukla büzerek oynatıyor (`mouthPucker` 0,80). Yeni ağ çene, gülümseme, üst dudak
ve alt dudakla daha çok kanal kullanıyor. Grafik: `out/speech_models/roger/closures_roger.png`.

### Yeni konuşma modeli: tcb3 (23 Aralık 2026)

Uygulamaların konuşma ağı değişti: nedensel bir TCN (1,5 milyon ağırlık), 50 ms ileriyi duyar, girişi 125 mel karesi, çıktısı 51 blendshape.
Paket `assets/models/speech_tcb3/` altında (model, referans klipler, yapanın kullanım notu `KULLANIM.md`). Mac, iPhone ve Android uygulamaları bunu
kullanır; ana uygulamaya dokunulmadı.

| | Yeni (tcb3) | 17 Aralık ağı |
|---|---|---|
| Ortak C++ paketi | `assets/core/speech_model.pack` | `assets/models/speech_v2/speech_model_v2.pack` |
| Ayar dosyası | `config/speech_model.txt` | `config/speech_model_v2.txt` |
| Core ML | `ios-capture/Resources/mel2blendshape.mlpackage` (ad aynı, içi yeni) | `assets/models/speech_v2/` |

```bash
.venv-convert/bin/python tools/export_speech_model.py assets/models/speech_tcb3/model ios-capture/Resources/blendshape_names.json assets/core/speech_model.pack
.venv/bin/python tests/run.py --only "reference outputs"      # C++ ile paketin kendi beklenen çıktıları
.venv/bin/python tools/speech_compare_video.py <avatar> <ses.wav> <video.mp4> --scene galeri      # eski ve yeni yan yana, 4K, bedensiz
```

- **Ne yapmıyoruz.** Yapanın notuna uyuldu: çıktıya kazanç, yumuşatma ve M/B/P kapanma katmanı eklenmez (`jaw_opening_mm 0`, `smooth_ms 0`,
  `closures 0`). İki istisna dişler için: aşağıda "Tavşan dişi". Ağ yalnız çene ve ağzın 23 şeklini oynatır; göz, kaş, yanak ve burun denetleyiciden gelir (28 `map X -` satırı).
- **Doğruluk.** C++ paketin iki referans klibinde en çok 0,0000013 sapıyor; parça parça gelen ses bütün kliple birebir aynı kareleri veriyor.
- **Core ML ile C++.** 16 kHz klipte ortalama fark 0,00006, en çok 0,007. 24 kHz klipte (`11_af_heart_3`) kare başına en büyük fark ortanca
  0,013, tek karede en çok 0,12: iki yol sesi 16 kHz'e farklı süzgeçle indiriyor, fark yalnız en üst mel bantlarında.
- **Gecikme.** Ağın ileriyi duyma payı yaklaşık 210 ms'den 50 ms'ye indi. 29 saniyelik klipte ağ Mac'te komut satırından 126 ms sürüyor.
- **Dudaklar** (IMG_1220, 11 klip, 71 M/B/P): aralık 0,5 mm'nin altına 17 Aralık ağında tek başına %82, kapanma katmanıyla %100, tcb3'te tek başına
  %100 iniyor. Ağız konuşurken daha açık: aralığın ortancası 1,3 mm'den 3,7 mm'ye çıktı. Dişler fazla görünüyordu: aşağıda "Tavşan dişi".
- **Bilinen fark.** Kareden kareye değişim eskisinden sert (0,0095'e karşı 0,0031), çünkü yumuşatma yok.
- **Notta çelişki.** `KULLANIM.md` bütün şekiller için ×1,74, `config.json` ×1,84 diyor. `config.json` esas alındı; referans çıktılar onunla tutuyor.
- **Kart.** "Konuşma" kartında üç ağ seçilir: yeni, 17 Aralık, ilk ağ. Eski ikisi yalnız ortak C++ ile çalışır.
- **Telefonlarda denendi** (23 Aralık 2026, ortak C++ kodu, kamera açılmadan). Klip: `01_Chirp3-HD-Leda`, 8,2 sn.

  | | iPhone 16 | Galaxy A56 |
  |---|---|---|
  | Avatarın ağırlıkları, Mac'e göre en büyük fark | 0 | 0,0000005 |
  | Bütün klip (mel + ağ) | 91 ms | 376 ms |
  | Gelen sesin 0,1 saniyesi (`11_af_heart_3`) | ortalama 2,0 ms, en çok 2,2 ms | en çok 25 ms, ses hiç beklemedi |

  - A56'da avatar akan sesle konuşurken saniyede 47–54 kare çizildi.
  - iPhone'un Core ML yolu (yalnız karşılaştırma için) C++'tan en çok 0,015 sapıyor ve klibin son iki karesini vermiyor: ana uygulamadan
    kopyalanan ses kodu sondaki 0,07 saniyeyi almıyor. Çıktısındaki "closures" okunan zamanlamaların sayısıdır; bu ağda uygulanmaz.

#### Tavşan dişi (23 Aralık 2026)

Yeni ağla dişler çok uzun ve önde duruyordu (kullanıcı, Mac'te ve telefonda). Dişlerin kendisi değişmemişti: orta kesici 9 mm eninde. Üst dudak
fazla kalkıyordu. IMG_1220, 11 klip:

| | 17 Aralık ağı | tcb3, önce | tcb3, şimdi |
|---|---|---|---|
| Görünen üst diş, dudaklar aralıkken ortalama | 4,1 mm | 6,6 mm | 4,2 mm |
| En çok | 6,4 mm | 12,8 mm | 5,6 mm |
| 5 mm'den çok göründüğü kareler | %12 | %52 | %1 |
| Alt kesici üsttekinin önüne en çok | geçmiyor | 5,0 mm | 0,3 mm |
| Dudak aralığı, ortanca | 3,4 mm | 5,8 mm | 4,1 mm |

- **Neden.** Ağ başka yüzlerle eğitilmiş; aynı sayılar bizim şablonda dudağı daha çok kaldırıyor. Birim başına açılan diş: `mouthFunnel` 5,4 mm,
  `mouthShrugUpper` 5,3, `mouthUpperUp` 4,2 ve 3,5, `mouthRollUpper` 1,6. Alt dudağı indiren `mouthLowerDown` ise hep 0, yani yalnız üst sıra
  görünüyor. `jawForward` ş, ç ve c'de 1'e çıkıyor; şablonda bu 8,9 mm.
- **Ne yapıldı** (`core/src/speech.cpp`, `TeethLimit`; üç uygulamada aynı). Sayılar `config/speech_model.txt`'nin sonunda:
  - `teeth 3.2 3 5`: 3 mm'ye kadar dokunulmaz, oradan yumuşakça 5 mm'ye yaklaşır. Kareler tek tek hesaplanır, gecikme eklemez.
  - `bares`: fazlası önce yalnız dudağı kaldıran şekillerden, yetmezse `mouthFunnel`'dan alınır. `mouthFunnel` alt dudağı da indirdiği için o
    açıklığı çene verir.
  - `map jawForward jawForward 0.35`: alt dişler en çok üst dişlerle uç uca gelir.
- **Arka dişler** (`mouthDepth` ve `mouth.mat`, ortak çizici). Köpek dişinden geriye doğru yanağın gölgesine giriyor: üst dişler 25 mm'de, alt
  dişler 18 mm'de tam gölgede. Önce alt azı dişi ağız köşesinde, dilin yanında gri-yeşil bir leke gibi duruyordu.
  - Yalnız koyultmak yetmedi: fildişi rengi koyulunca griye dönüyor. Oraya gelen ışık yanaktan ve dilden sektiği için kızıllaştırılıyor
    (`bounce`) ve derine indikçe odayı daha az yansıtıyor. Ön dişler, dişeti ve dil değişmedi.
  - **`mouth.filamat` telefonlar için de derlenmeli** (komutlar yukarıda); uygulamaların derlemesi bunu yapmaz. Unutulursa
    `tests/run.py --only "compiled ones"` söyler.
  - Video: `out/speech_models/tcb3/dis/agiz_kosesi_once_sonra.mp4` (`speech_compare_video.py ... --renderer <eski çizicinin klasörü> --mouth`).
- **Sınır.** Milimetreler IMG_1220'de ölçüldü ve ayar dosyasında sabit. Şablon ortak olduğu için başka avatarda yakın olması beklenir, ölçülmedi.
  Gülümseme ve elle verilen değerler sınırlanmaz. `mouthFunnel`'ın ortalaması 0,20'den 0,12'ye indi: "o" ve "u"da dudak biraz daha az öne çıkıyor.
- **Video:** `out/speech_models/tcb3/dis/disler_once_sonra.mp4` (`speech_compare_video.py ... --before <eski ayar dosyası> --mouth`).

**Dudak dişin üstüne iniyor (24 Aralık 2026).** Dişler hâlâ hemen her kelimede fazla görünüyordu (kullanıcı). Yukarıdaki sınır yalnız dudağı kaldıran
şekilleri kısabiliyor; IMG_1220'de dudak hiç kalkmasa da dişin 3,2 mm'si açıkta. `avc_controller_set_speech_teeth` (`control.cpp`) konuşma katmanında
ağız açıldıkça üst dudağı dinlenme yerinin de altına indirir (`mouthUpperUp` en çok 2,5 mm karşılığı eksiye iner), kaybolan açıklığı çene verir. 1 mm'ye
kadar dokunmaz, 2,4 mm'ye yumuşakça yaklaşır. Sayılar her avatarda çizicinin ölçtüğüdür (`upperTeeth`, `lipOpening`), sabit değil.

| 11 klip, ağız açıkken | Dinlenirken açık diş | Görünen üst diş, ortalama | En çok | Ağzı doldurma payı |
|---|---|---|---|---|
| IMG_1220 | 3,2 mm | 3,8 → 2,1 mm | 5,5 → 3,0 mm | %83 → %51 |
| IMG_1183 | 1,6 mm | 2,8 → 2,0 mm | 4,6 → 2,3 mm | %63 → %47 |
| IMG_1271 | 2,0 mm | 3,3 → 2,1 mm | 5,1 → 2,7 mm | %72 → %51 |
| IMG_1269 | 0,4 mm | 1,9 → 1,6 mm | 3,9 → 2,3 mm | %42 → %36 |
| IMG_1267 | 0,5 mm | 2,0 → 1,7 mm | 4,4 → 2,5 mm | %45 → %39 |

- Dudakların kapanması ve ağız açıklığı değişmiyor. Gülümseme, duygular ve canlı kamera dişi önceki gibi gösterir. Üç uygulamada ve video çıktısında aynı.
- Çizicinin `export` satırı bu ölçüleri `doses.txt`'ye de yazar; `speech_cli`'ye sekizinci değişken olarak verilir.
- Video: `out/speech_models/tcb3/dis2/on_disler_once_sonra.mp4` (`speech_compare_video.py ... --mouth --uncovered`).

## Avatar 3B dosya olarak, blendshape'leriyle (`tools/export_avatar_glb.py`, 18 Aralık 2026)

Bir avatarı başka araçlarda kullanmak için tek bir glTF dosyasına (`.glb`) yazar. Blender, Unity, Unreal, three.js ve
çoğu 3B aracı bu dosyayı açar. Ölçüler metre, Y yukarı, yüz +Z'ye bakıyor.

```bash
.venv/bin/python tools/export_avatar_glb.py out/mac_app/avatars/<klasör> out/mac_app/avatars/<klasör>/avatar_blendshapes.glb [--no-hair]
```

- **Tek ağ, "avatar":** yüz ve başın arkası (fotoğraf dokularıyla), gözler (göz akı, kişinin iris resmiyle iris,
  göz bebeği), dişeti ve dil, dişler, saç parçaları.
- **55 blendshape:** ARKit'in 52 adı, artı `browInnerUpLeft/Right` ve `cheekPuffLeft/Right`. Her parça aynı hedefleri
  taşır; Blender'da tek nesnede 55 şekil anahtarı olarak gelir. 1 değeri, şeklin uygulamaların 1'de çizdiği hâlidir.
- **Uygulamaların çizdiği ağ, şablonunki değil.** Renderer'a `export <klasör>` iş satırı eklendi. Avatar yüklenince
  renderer'ın kişiye uydurduğu ağı yazar: dişetleri, dişlerin dudakla uyumu, burun delikleri ve her poza eklenen
  dozlar. Telefonlarda bu satır kullanılmıyor, çizim değişmedi.
  - Dudak mühürü (her poza eklenen `mouthClose`, IMG_1220'de 0,059) ve işin `rest` dozları dinlenme şekline işlendi.
  - Göz küreleri: renderer `eyeLook` şekilleri için küreyi ayrıca döndürüyor (dışa ve içe 30°, yukarı 25°, aşağı 30°).
    Bu dönüş `eyeLook` hedeflerine düz hareket olarak işlendi.
  - Saç, bağlı olduğu derinin köşesiyle birlikte hareket ediyor.
  - Normallerin değişimi de hedeflerde (her şeklin yüzeyinden hesaplanıyor). Hedefler seyrek (sparse) tutuluyor.
- **Malzemeler:** ten dokusu fotoğraftan. Parça renkleri sRGB'den doğrusala çevrildi; göz akı ise çevrilmedi, çevrilince
  gri çıkıyordu. Ağzın içi derinlikle kararıyor (köşe rengi). Saç ışıksız (`KHR_materials_unlit`), kesim 0,1; 0,35'te
  saç çizgisinde, saçın altına boyanmış deri bir şerit gibi görünüyordu.
- **Dosyada olmayanlar:** göz kapağının küre üzerinde kayması, ağız içinin açıklığa göre kararması, boynun dönmesi,
  kirpikler, derinin ışığı.

**Deneme:** IMG_1220 avatarı (K1), `out/mac_app/avatars/IMG_1220_20261216_112647/avatar_blendshapes.glb` (40 MB,
depoda değil). Blender 4.4'te açıldı: tek nesne, 55 şekil anahtarı, 12 malzeme. On iki pozda çizildi: dinlenme,
`jawOpen`, gülümseme, göz kırpma, sola ve yukarı bakış, kaşlar, `mouthPucker`, `mouthFunnel`, yandan, `noseSneer` +
`mouthFrown`. Hepsi beklendiği gibi hareket ediyor; gözler dönüyor, dişler görünüyor.

## Sahne ve ışık (Filament)

Avatar, ürün için seçilen çizim motoru Filament ile (Apache-2.0) çizilir; aynı motor kodu iOS ve
Android'de de çalışır. Mac'te ekran dışı çizim yapan küçük bir C++ programı (`filament_renderer/`)
avatarı `avatar_data/` dizilerinden yükler.

```bash
# Bir kez: Filament SDK'sı (45 MB) ve HDRI'lar
mkdir -p assets/filament && curl -sSL -o assets/filament/filament-mac.tgz \
    https://github.com/google/filament/releases/download/v1.81.0/filament-v1.81.0-mac.tgz
tar -xzf assets/filament/filament-mac.tgz -C assets/filament
# assets/hdri/ altına Poly Haven'dan (CC0) 2k HDRI'lar: reading_room, small_empty_room_1, urban_courtyard_02
./filament_renderer/build.sh

# Üç sahne ön ayarında durağan görüntüler -> out/kisi/scenes.png
.venv/bin/python tools/scene_sheet.py out/kisi

# Sesle oynatma, Filament ile (ict avatarlarında varsayılan); solda aynı kare SceneKit ile
.venv/bin/python speak.py out/kisi klip.wav --clamp --smooth-ms 36 --closures out/closures \
    --scene ev --compare-to scenekit --out-name audio_filament
```

**Sahne ön ayarları** (`avatarproto/filament_scene.py` içinde `PRESETS`): `ev`, `ofis`, `dis`, `studyo`. Her biri tek bir
kayıttır: yüzü aydınlatan ve aynı zamanda bulanık arka planı oluşturan HDRI, tek yumuşak gölgeli ana ışık,
pozlama ve ton eşleme. Ön ayar değiştirmek yalnızca bu değerleri değiştirir; malzeme çeşidi gerekmez.

**Uygulananlar** (araştırma raporundaki sıralamaya göre):

| Teknik | Durum |
|---|---|
| Arka planla uyuşan ışık (HDRI hem ışık hem fon) | Var |
| Dokudaki pişmiş ışığın azaltılması | Var: yüzey normaline bağlı yumuşak gölgelenme fotoğraf başına çıkarılır (`run.py --keep-photo-lighting` kapatır) |
| Nötr ton eşleme (Khronos PBR Neutral) | Var |
| Gözler: ayrı malzeme, ıslak parıltı (clear coat) | Var; iris ve göz bebeği düz renk, kornea kırılması yok |
| Pişirilmiş ortam kapanması | Var: avatar üretilirken köşe noktası başına hesaplanır (`ao.u8`) |
| Yumuşak cilt modeli | Var: ciltaltı saçılması kendi gölgelendirmemizle (`skin.mat`, 11 Aralık 2026; aşağıda) |
| Portre kamerası (85 mm eşdeğeri, 1,05 m) | Var |
| 4x MSAA, yumuşak ana ışık gölgesi (PCSS) | Var |
| Ağız içi: çene açıklığına bağlı koyulaşma | Var |
| SSAO, TAA, ekran uzayı SSS, çalışma anı alan derinliği | Bilerek kapalı (mobil maliyeti yüksek) |
| Normal ve pürüz haritası, gözenekler | Var: açılışta kişinin kendi resminden üretilir (`skin_surface.h`, 23 Aralık 2026; aşağıda) |
| Film greni, vinyet, renk LUT'u | Yok (vinyet ve parlama parametreleri var, kapalı) |

**Ciltaltı saçılması (subsurface scattering, 11 Aralık 2026).** Cilde giren ışık birkaç milimetre ötede çıkar;
kırmızı en uzağa gider (kan). Önceki Filament `subsurface` modeli bunu yalnız çok az veriyordu: cilt mat, kil gibi
duruyordu, ışığın gölgeye döndüğü yer gri bir çizgiydi, kulaklar arkadan gelen ışıkta kızarmıyordu.
`filament_renderer/materials/skin.mat` artık `lit` modeli ve kendi ışık hesabıyla (`customSurfaceShading`) çiziyor:

- **Ana ışık:** her renk gölge sınırının ötesine sarkıyor, en çok kırmızı. Sınır yumuşak ve sıcak oluyor. Yüzeyin
  sıkı kıvrıldığı yerlerde (burun, dudak, kulak, göz kapağı) daha çok sarkıyor; kıvrım ekranda normalin dönüş
  hızından okunuyor. Gölge haritasının kenarı da aynı şekilde yumuşuyor. Parlaklık iki loblu: geniş bir lob ve
  ciltteki yağdan gelen daha keskin bir lob.
- **Odanın ışığı (HDRI, ışığın büyük kısmı):** Filament'in dokuz küresel harmonik katsayısı üzerinde aynı
  bulanıklaştırma yapılıyor. Yönle değişen bantlar kırmızıda en çok zayıflatılıyor; fark Filament'in kendi
  dağınık ışığına ekleniyor (`postLightingColor`).
- **İnce yerler:** kulak ve burun kanatları arkadaki ışığı geçiriyor. Odanın ışığı için Filament'in
  `diffuseTransmission`'ı, ana ışık için ileri saçılma kullanılıyor. Kalınlık köşe noktası başına bir kez
  hesaplanıyor: `tools/export_core.py thickness` → `assets/core/render_ict/thickness.u8`. Her noktadan başın içine
  bir ışın atılıyor; katman yalnız arkasında 8 mm boşluk varsa ince sayılıyor. Kapaklar göz küresinin, dudaklar
  dişlerin üstünde kaldığı için onlar kalın sayılıyor; göz çevresi 12 mm boyunca kalın. Çizici dosyayı köşe
  rengi alfasına yüklüyor; dosya yoksa her yer kalın kalıyor.
- **Ayar:** sahnelerin `skin` satırındaki kalınlık 0,8'den 0,4'e indi (`SKIN` ve üç sahne dosyası, telefon
  kopyaları dahil). Saçılmanın oranı 1 − kalınlık.
- **Maliyet:** Mac'te 1080 px'te kare başına eskisinden yavaş değil (5,6–5,9 ms, eskisi 6,7 ms ve üstü). Filament'in
  `subsurface` modeli bundan ağırdı. Telefonda ayrıca ölçülmedi.
- **Telefonlar:** `skin.filamat` iOS (`-p mobile -a metal`) ve Android (`-a opengl -a vulkan`) için derlendi.
  `thickness.u8` `ios-capture/Resources` ve Android `assets` altına kopyalandı; iOS ve Mac proje dosyaları
  `xcodegen` ile yeniden üretildi.

**Cildin normal ve pürüz haritası (23 Aralık 2026).** Cildin rengi vardı ama yüzeyi düzdü: alındaki ve burundaki
parlama tek parça, sütlü bir leke gibi duruyordu. `filament_renderer/skin_surface.h` avatar açılırken cildin kendi
resminden ikinci bir resim üretiyor (kırmızı ve yeşil: yüzeyin eğimi, mavi: pürüz). Dosyası yok; önceden yapılmış avatarlar da alıyor.

- **Kabartma.** Resmin 1 mm'den ince ayrıntısı: koyu nokta çukur, açık nokta tümsek. Videodan gelen resimde gözenekler soluk
  olduğu için, insanlarda bulundukları yere (burun, yanağın burna yakın yanı, alın, çene) milimetrede bir küçük çukurlar ekleniyor;
  yerleri hep aynı. Bu ek gözenekler kişinin kendi gözenekleri değil.
- **Pürüz.** Burun, alın, elmacık kemikleri ve dudaklar daha yağlı, yani daha parlak; yanak ve boyun daha mat. Yerler şablonun,
  her avatarda aynı. Sakal ve kaş, ayrıntının gücünden tanınıyor; daha pürüzlü sayılıyor ve kabartmaları kısılıyor.
- **Çizim** (`skin.mat`). Parlama kabartmayı tam, mat ışık üçte bir izliyor: cildin altından geçen ışık yumuşamış çıkar.
  Eğim ekrandaki komşu piksellerden yüzeye oturtuluyor (Mikkelsen 2010); köşe noktalarına yeni veri gerekmedi.
- **Telefonda 16 bit.** İlk sürümde iPhone 16'da cilt gri çıktı, A56'da ve Mac'te doğruydu: eğim hesabındaki çarpımlar metre
  cinsinden milyonda birdi ve 16 bitlik sayıda sıfıra yuvarlanıyordu. Hesap `highp` ve milimetreyle yapılıyor. Telefon
  testi bunu görmemişti (yalnız videoyu çizilenle karşılaştırıyordu); şimdi yüzün ten renginde olduğuna da bakıyor.
- **Maliyet.** 2048 piksellik harita Mac'te 0,2 saniyede çıkıyor. A56'da kare hızı 43–44'ten 41–42'ye indi.
- **Ayar.** İş dosyasında `relief <güç>`: 1 olağan, 0 haritasız. Güç dört değerle bakılarak seçildi; bunun 1,7 katında cilt
  portakal kabuğuna benziyor.

**Stüdyo sahnesi ve gölgeler (11 Aralık 2026).** Dördüncü sahne `studyo` ("Stüdyo"), gölgeleri görmek için. Oda
ışığı kısık (IBL 7000), tek ve sert bir ana ışık sol üst ön köşeden geliyor (yön `0.55 -0.75 -0.37`, 75000 lux).
Gölge kenarı daha keskin (`shadow_softness` 0,6). Ofis'in HDRI'sını kullanıyor; `export_core.py scenes` aynı
HDRI'lı sahnelerde ışık görüntülerini tekrar yazmıyor, bu yüzden uygulamalara yalnız `studyo.scene` ekleniyor. Üç
uygulamanın sahne listesinde de var. Bu sahne iki eski kusuru ortaya çıkardı; ikisi de düzeltildi:

- **Gölgede tırtıklı açık lekeler** (yanak, alın, boyun). Filament gölge haritasını yalnız ışığa dönük yüzeyde
  okuyor; ışığa sırtını dönen yerde görünürlük 1 kalıyor. Eski `subsurface` modeli ve ilk SSS sürümü, gölge sınırının
  ötesine gölgesiz ışık ekliyordu; bu sınırın iki yanı çelişiyordu. Şimdi gölge haritası yalnız Lambert payını
  karartıyor; sınırın ötesine taşan saçılma payı gölgeden bağımsız ve sürekli.
- **Gölge kenarında basamaklar** (çenenin boyna düşürdüğü gölge). Harita, kameranın 5 m derinliğe kadar gördüğü
  her yere yayılıyordu (`stable`): noktalar ~2,5 mm aralıklıydı. Artık avatarın olabileceği kutuya oturuyor (dinlenme
  şeklinin kutusu, her yandan 20 cm pay; `reach`, çizilen parçaların sınır kutusu). Noktalar milimetrenin altında.
  Kutu ışığa göre sabit, LiSPSM kapalı; kamera dönerken gölge kenarı kıpırdamıyor. Diğer üç sahnede görüntü
  neredeyse aynı (ortalama fark 0,3/255).

**Işığı elle ayarlama (Mac uygulaması, 11 Aralık 2026).** Avatar Stüdyo'nun "Işık" kartı o anki sahnenin
ışığını avatar çizilirken değiştirir:
- ana ışığın yönü (başın çevresinde; 0 önden, eksi resmin solu, artı sağı), yüksekliği, şiddeti (lüks) ve renk
  sıcaklığı (K);
- gölge açık/kapalı ve gölge kenarının yumuşaklığı;
- oda ışığı (HDRI şiddeti). Arka plan da bununla açılıp kararır: Filament, dolaylı ışık varken gökyüzü
  görüntüsünü onun şiddetiyle çizer.

Ortak çizicide `avatar::Lighting` ve `Renderer::lighting()` / `setLighting()` bunu yapar; sahne yeniden kurulmaz,
cildin saçılması yeni ışığa uyar. Telefonlar da aynı işlevi çağırabilir (`FilamentBridge` `setLighting:`); şimdilik
yalnız Mac'te panel var. Ayarlar sahne başına saklanır (UserDefaults). "Sahnenin ışığı" dosyadaki ışığa döndürür.
"Değerleri kopyala", ışığı sahne dosyası satırları olarak panoya koyar; beğenilen ışık bununla bir sahneye ya da
`PRESETS`'e yazılabilir. "Konuşma videosu üret" ayarlı ışıkla çizer: uygulama sahne dosyasını bu ışıkla geçici
bir dosyaya yazar, `avatar_video.py --scene` sahne adı yerine `.scene` dosyası da kabul eder.

**Hız (Mac, ekran dışı, diske okuma dahil):** 640×640'ta 301 kare/sn, 1080×1080'de 93 kare/sn. Bunlar
masaüstü GPU rakamlarıdır; telefon performansı hakkında bir şey söylemez.

**Bilinen kusurlar:** boyunda köşe noktası başına AO'dan gelen basamaklı gölge; ağız açıkken ağız
köşesinde alt dişlerin görünmesi (ICT diş geometrisi); alnın üstünde fotoğraftaki saç çizgisinin izi;
cilt tonu sıcak ön ayarda fazla doygun.

## M/B/P dudak kapanması

Model dudak kapanması üretmiyor (`mouthClose` hiç 0,02'yi geçmiyor), bu yüzden
kapanma ayrı bir katman olarak ekleniyor. Ses önceden üretilmiş TTS olduğu için
kapanma anları ses üretilirken bir kez bulunur ve sesle birlikte küçük bir dosya
olarak gönderilir; telefonda ek model çalışmaz.

```bash
# 1) Ses üretilen yerde, bir kez: M/B/P aralıklarını bul (torch + transformers ister, telefona girmez)
/opt/anaconda3/bin/python tools/align_bilabials.py out/closures /ses/klasoru/*.wav

# 2) Oynatırken: kapanma katmanını uygula
.venv/bin/python speak.py out/kisi klip.wav --clamp --smooth-ms 36 \
    --closures out/closures --compare-to no-closures --out-name audio_mbp

# 3) Ölç: her M/B/P aralığında dudaklar 1 mm'nin altına iniyor mu?
.venv/bin/python tools/lip_opening.py out/kisi audio_mbp /ses/klasoru out/closures
```

- **Hizalama (`align_bilabials.py`):** wav2vec2 her harfe bir zaman verir; gerçekten
  söylenen M/B/P harfleri seçilir ("ph" ve sessiz b/p telaffuz sözlüğüyle elenir) ve
  her biri yakındaki yüksek frekans enerji çukuruna oturtulur. Çıktı: `<klip>.closures.json`.
- **Katman (`avatarproto/lips.py`):** Kapanma aralığına 70 ms kala başlar, 50 ms sonra
  biter. Dudakları ayıran şekilleri söndürür, çeneyi yarı yarıya kaldırır ve kalan
  açıklığı `mouthClose` ile kapatır. Gereken `mouthClose / jawOpen` oranı rig'den
  hesaplanır (bu şablonda 1,12). Yumuşatmadan sonra uygulanır ki bir iki karelik
  kapanma bulanıklaşmasın.
- **Ölçülen (10 klip, 52 kapanma):** katman olmadan 3/52 kapanmada dudaklar 1 mm'nin
  altına iniyordu (ortanca 2,7 mm); katmanla 52/52 (ortanca 0,1 mm).
- **Doğrulanmayan:** Ölçüm, katmanın verilen anlarda dudakları kapattığını gösterir;
  bu anların sesteki gerçek M/B/P ile ne kadar örtüştüğü dinlenerek kontrol edilmedi.

## Otomatik sınamalar (`tests/`, 4 Aralık 2026)

Ortak kodun bütün denetimleri tek komutla çalışır; hiçbiri kalmazsa çıkış kodu 0'dır:

```bash
.venv/bin/python tests/run.py                    # bu Mac'in denetleyebildikleri (boş bir Mac'te yaklaşık yarım dakika)
.venv/bin/python tests/run.py --iphone <UDID>    # ayrıca bağlı ve kilidi açık bir iPhone'un denetleyebildikleri
.venv/bin/python tests/run.py --only stream      # adında "stream" geçenler (derleme her zaman çalışır)
.venv/bin/python tests/run.py --list
```

Her satır neyin ölçüldüğünü ve tutulduğu sınırı yazar. Üç tür denetim var:

| Tür | Ne gerekir | Neyi denetler |
|---|---|---|
| `[repo]` | Yalnızca bu depo (Python ortamı ve derleyici) | Ortak C++ kodu derlenir ve **ikinci, bağımsız bir uygulamayla** karşılaştırılır: `tests/reference.py` ses yolunun tamamını NumPy'da yeniden yazar (16 kHz'e çevirme, mel, ağ, eşleme, çene kazancı, sınırlama, yumuşatma, M/B/P). Girdi, uydurma bir ağ ve uydurma kliplerdir. Çekimin fotoğraf kalite ölçüsü de aynı yolla, uydurma fotoğraflarda denetlenir |
| `[files]` | Depoda olmayan dosyalar (şablon, gerçek ses modeli, paketteki klipler, `out/` altındaki örnekler) | Oturtma ve doku pişirmenin Python başvurusuyla, gerçek ses modelinin iPhone'un Core ML yoluyla aynı sonucu vermesi. Dosya yoksa denetim atlanır ve nedenini yazar (`--require-files` atlamayı hata sayar) |
| `[iphone]` | Bağlı, kilidi açık iPhone; uygulama kurulu | Uygulama telefonda arayüzsüz çalıştırılır, ürettiği burada denetlenir |

**Denetimler:**

| Denetim | Sınır | Bugünkü değer |
|---|---|---|
| `[repo]` Derleme uyarısız | 0 uyarı | 0 |
| `[repo]` Ses: C++ ile NumPy başvurusu (16 kHz kapanışlı ve kapanışsız, 22,05 kHz, 48 kHz) | mel 0,0005; ağ çıktısı ve avatar ağırlığı 0,00001 | mel 0,00006; ağırlık 0,0000003 |
| `[repo]` Akış: parça parça verilen klip, toplu işlemeyle aynı kareler (12 klip × 3 parçalama) | fark tam 0; hiçbir kare öngörülen gecikmeden uzun beklemez | 0 |
| `[repo]` WAV: 8/16/24/32 bit, kayan noktalı, tek ve çift kanal | okunan örnekler yazılanla tam aynı | aynı |
| `[repo]` Kontrol: klip + göz kırpma, canlı katman, ayna yönü, eklenen kareler | beklenen ağırlıktan 0,00002; eklenenle bütün arasında fark 0 | 0,000002; 0 |
| `[repo]` Canlı katmanda kaşlar: tek iç kaş değerinin dış kaşlara göre paylaşılması, kazançlar | beklenen ağırlıktan 0,0001 | 0,0000001 |
| `[files]` Canlı kazançlar: uygulamadaki kaş kazançları, ARKit ağı / avatar şekli ölçümüyle (`out/live/arkit_shapes`) | %3 | %0,7 |
| `[repo]` Ayar dosyası: eşleme başvuruya uygun; dört tür hatalı dosya reddedilir | 0,00001; dördü de hata verir | 0,0000004; dördü de |
| `[files]` Oturtma: C++ ile Python (`out/core_fixture`) | köşe başına 0,1 mm | 0,05 mm |
| `[files]` Gözler: C++ kafasında her göz küresinin yatay dönmesi | 0,05° | 0,0000006° |
| `[files]` Dudaklar: çizicinin dinlenme aralığı ölçümü ve eklediği `mouthClose`, Python'la | 0,01 mm; 0,0005 | 0,000004 mm; 0,00000004 |
| `[files]` Kirpikler: bağlar şablona uygulanınca şablondaki yer; avatarda yalnızca göz şeridi değişir | 0,01 mm; resmin %3'ü, satırların %22–52'si | 0,0000005 mm; %0,3, %35–40 |
| `[files]` Doku: C++ ile Python | fotoğraftan gelen bölgede ortalama 0,05/255 | 0,005/255 |
| `[files]` Göz resmi: fotoğraftan okunan iris ve göz akı rengi, C++ ile Python; ayrıca iris yarıçapı 4,8–7,2 mm, gözbebeği koyu, göz akı 215/255'ten parlak değil | resim 1/255; renk 0,01/255; yarıçap 0,0001 | 0; 0,0001; 0,0000008 |
| `[files]` Saç: C++ ile Python (`out/` altındaki en yeni iPhone çekimi ve uzun saçlı K6) | aynı noktalar (%1); kalınlık noktaların %95'inde 0,2 mm, en çok 2 mm; doku saydamlığı %1; renk 15/255 (perde 20/255) | 0 nokta; 0,005 mm, 0,05 mm; yüz binde 0,5; 4,6/255 (perde 7,7/255) |
| `[files]` Gerçek model: paketteki 10 klibin akışı ile toplu işlemesi | fark tam 0 | 0 |
| `[files]` Gerçek model: C++ ile iPhone'un Core ML yolu (kayıtlı sonuç) | ortalama 0,0003; en çok 0,01 | 0,00006; 0,0026 |
| `[iphone]` Akış telefonda: parçalar ile bütün klip | fark tam 0; 0,1 sn'lik ses en çok 20 ms | 0; 2,5 ms |
| `[iphone]` Ses telefonda: Mac ile aynı ağırlıklar | 0,000001 | 0 |
| `[iphone]` Video telefonda: çizilen kareler, eşit aralıklı zaman, klibin sesi | kare farkı ortalama 3/255, renk kayması 1/255, zaman sapması 0,0001 sn, ses kayması 5 ms | 0,8–1,4/255; 0,26/255; 0,0000007 sn; 0 ms |

4 Aralık'ta Mac'teki 13 denetimin ve iPhone 13'teki 3 denetimin hepsi geçti. Denetimlerin ürettiği
dosyalar `out/tests/` altına yazılır (depoya girmez).

**Sınamalar hatayı yakalıyor mu?** Ortak koda tek tek, bilerek 17 küçük hata sokuldu ve her
seferinde bütün denetimler yeniden çalıştırıldı:

| Hata sokulan yer | Denenen | Yakalanan |
|---|---|---|
| Ses yolu (mel, ağ, yeniden örnekleme, yumuşatma, kapanış, ayar dosyası, WAV okuma, akış) | 9 | 9 (hepsi `[repo]` denetimleriyle) |
| Kontrol katmanı (göz kırpma, klip karesi, eklenen kareler) | 3 | 3 |
| Oturtma | 3 | 2 |
| Doku | 2 | 1 |

Yakalanmayan ikisi, eldeki örneklerde hiç devreye girmeyen kod yolları:

- Oturtmanın serbest yüzey adımındaki kayma sınırı (6 mm): örneklerde hiçbir köşe bu kadar
  kaymıyor, sınır değişse de sonuç değişmiyor.
- Doku rengini eşlerken çift sayıda değerin ortancası: örneklerde sonucu ölçülür biçimde
  değiştirmiyor.

Bu deneme iki şeyi de düzeltti: 4 Aralık'ta bulunan akış hatasını başta yalnızca gerçek
kliplerle çalışan denetim yakalıyordu (uydurma klibin uzunluğu hatayı tetiklemiyordu; artık bir
mel karesi arayla sekiz uzunluk deneniyor), ve `--only` ile seçim yapılınca kod yeniden
derlenmediğinden eski program sınanıyordu (derleme artık her çalıştırmanın ilk adımı).

**Kapsam dışında kalanlar:**

- Çizim (Filament): çizilen resmi kayıtlı bir resimle karşılaştıran denetim yok.
- iPhone ve Android uygulamalarının ekranları, kamera, çekim yönlendirmesi, canlı ayna.
- Android: telefona bağlı denetimler yalnızca iPhone için yazıldı.
- Oturtma ve dokunun başvurusu aynı yöntemin Python'daki hâlidir; yöntemin kendisinin doğruluğu
  (milimetre ölçümleri) `tools/eval_*.py` ile ayrıca ölçülür, bu komutun parçası değildir.
- `[files]` denetimleri yalnızca dosyaların bulunduğu bu Mac'te çalışır; depoyu yeni indiren
  biri `[repo]` denetimlerini çalıştırabilir, ötekiler atlanır.
- Sürekli tümleştirme (her gönderimde kendiliğinden çalıştırma) kurulmadı.

## Doğrulama araçları

```bash
# Avatarı SceneKit'te açıp blendshape pozlarını çizer
swift tools/scenekit_check.swift out/kisi/avatar.scn out/kisi/scenekit

# Kayıtlı bir blendshape dizisini avatarda oynatır
swift tools/scenekit_play.swift out/kisi/avatar.scn take.json out/kisi/frames
.venv/bin/python tools/frames_to_video.py out/kisi/frames out/kisi/take.mp4

# Gerçek şekli bilinen sentetik kişi üretir ve oturtmayı milimetre olarak ölçer
.venv/bin/python tools/make_synthetic.py --seed 1 --out out/synth1
.venv/bin/python tools/eval_synthetic.py out/synth1
.venv/bin/python tools/diagnose.py        # hatanın kaynağını ayrıştırır (synth1..6 gerekir)

# Gerçek insanların taranmış kafalarında ölçer (FaceScape "TU models" klasörü ister)
.venv/bin/python tools/eval_facescape.py ~/Downloads/facescape_trainset_801_847 --sheet

# Gerçek stüdyo fotoğraflarında ölçer (FaceScape "multi-view" fotoğraf klasörü ister)
.venv/bin/python tools/fsmview.py ~/Downloads/fsmview_trainset --sheet     # ön / sol / sağ kamerayı seçer
.venv/bin/python tools/eval_fsmview.py ~/Downloads/fsmview_trainset --shapes "$HOME/Downloads/fsmview_trainset 2"
.venv/bin/python tools/eval_ceiling.py ~/Downloads/fsmview_trainset --shapes "$HOME/Downloads/fsmview_trainset 2"   # sonucu ne sınırlıyor?

# Çekimin kalite ölçüsü gerçek fotoğraflarda bulanık kareyi net olandan ayırıyor mu? (yalnızca sayılar)
.venv/bin/python tools/eval_quality.py out/captures_iphone

# Saç: Mac denemesi (Python), çekirdeğin onunla karşılaştırması, telefonun yoluyla saçlı avatar
.venv/bin/python tools/hair_shell.py out/captures_iphone/<çekim>
.venv/bin/python tools/compare_hair.py out/captures_iphone/<çekim>
.venv/bin/python tools/hair_avatar.py out/captures_iphone/<çekim>

# Birden çok kişinin iPhone çekiminde (klasörde kişi başına bir oturum): oturtmanın görmediği derinliğe
# uzaklık; sonra her kişinin avatarı, altı pozda çizimi ve rig ölçüleri
.venv/bin/python tools/eval_no_david.py out/people8/sessions --out out/people8/no_david
.venv/bin/python tools/eval_people.py out/people8/sessions --out out/people8/avatars
```

## Nasıl çalışır

**Varsayılan şablonla (`ict`, telefonların kullandığı yol).** Avatar sıfırdan taranmış bir kafa
değildir; hazır bir kafa şablonunun kişiye uydurulmuş hâlidir:

1. **Yüz noktaları:** Her fotoğrafta MediaPipe 478 nokta bulur; şablonun aynı noktaları bilinir.
2. **Kimlik çözümü:** Şablonun 100 istatistiksel "kimlik" katsayısı ve her fotoğrafın kamera pozu,
   şablonun noktaları fotoğraflardaki noktalara (ve varsa yüzey normallerine, derinliğe) en iyi
   uyacak biçimde çözülür. Çıkan şey şablonun bu kişiye en yakın hâlidir; köşe sayısı ve bağlantısı
   hiç değişmez.
3. **Serbest yüzey (yalnızca derinlik varken):** Cilt, ölçülen derinliğe doğru yumuşakça kaydırılır;
   kimlik katsayılarının anlatamadığı ayrıntı buradan gelir.
4. **Doku:** Cildin her pikseli fotoğraflardan alınır (`texture.py`, telefonda `core/src/texture.cpp`);
   fotoğrafların görmediği yerler kişinin ten rengiyle dolar.
5. **Blendshape'ler:** Kişinin yüzünden çıkarılmaz. Şablonla birlikte gelir (her şekil için köşe
   başına bir kayma) ve kimlikten bağımsızdır; her avatara aynı 55 şekil, aynı kaymalarla eklenir.
   Bu yüzden kişinin kendi gülüşü ya da göz kırpışı değil, şablonunki oynar.
6. **Saç, dişler, göz küreleri, omuzlar:** Şablonunkilerdir; saç hiç yoktur.

**İlk şablonla (`male_base`):**

1. **Eşleme (bir kez):** Şablon bilinen kameralardan çizilir, MediaPipe çalıştırılır,
   her yüz noktası üçgenlenip şablon yüzeyine bağlanır (`binding.py`).
2. **Oturtma:** Her fotoğrafın kamera pozu (PnP) ve noktaların 3D konumu
   (çok görünümlü üçgenleme) dönüşümlü çözülür (`fit.py`).
3. **Esnetme:** Nokta kaymaları yumuşak bir uzay dönüşümüne (RBF) çevrilir; tüm
   köşe noktaları bundan geçer. Gözler ve dişler katı kalır.
4. **Blendshape aktarımı:** Her blendshape hedefi aynı dönüşümden geçirilir; böylece
   şablonda birbirine değen yerler (göz kapakları, dudaklar) yeni yüzde de değer.
5. **Doku:** Cilt dokusunun her pikseli fotoğraflara yansıtılır; görünmeyen yerler
   kişinin ten rengine uyarlanmış şablon dokusuyla dolar. Göz rengi fotoğraftan alınır.

## Ölçülen sonuçlar (2 Aralık 2026)

### Şablon karşılaştırması (`tools/eval_templates.py`, altışar sentetik kişi)

"Geri kazanılan": şablon ile gerçek yüz arasındaki farkın oturtma sonrası giderilen kısmı.

| Şablon ve test kişileri | Serbest esnetme | Kimlik tabanı |
|---|---|---|
| `ict`, kimlik modlarından örneklenen kişiler (2,5 mm fark) | %14 | %22 |
| `ict`, rastgele yumrularla deforme kişiler (4,3 mm fark) | %24 | %16 |
| `male_base`, rastgele yumrularla deforme kişiler (4,4 mm fark) | %36 | — |
| `ict`, kimlik tabanı, kusursuz 2D noktalarla | — | %87 |

Yorum: şablonu değiştirmek geometri doğruluğunu tek başına artırmıyor; sınırlayan hâlâ MediaPipe
noktaları (kusursuz noktalarla aynı çözücü %87 veriyor). ICT'nin kazancı başka yerde: bütün parçalar
hazır, blendshape aktarımı yok, her iki cinsiyet için tek şablon, pürüzsüz SceneKit görüntüsü ve
küçük dosya. `ict` ile `male_base` satırları doğrudan karşılaştırılamaz: ICT'nin cilt dokusu
olmadığı için test görüntüleri düz renkli.

### Yüzey normali terimi (`tools/eval_normals.py`, ICT şablonu, altışar sentetik kişi)

Yüz noktaları özelliklerin görüntüdeki yerini verir ama aradaki yüzeyin eğimini vermez. Her
fotoğraf için Microsoft'un DAViD modeliyle (MIT) piksel başına yüzey normali tahmin edilip
oturtmaya eklenir (`run.py --normal-weight`, varsayılan 2; 0 kapatır).

| Normal kaynağı | Kimlik modlarından kişiler | Derinlik ekseni | Rastgele deforme kişiler | Derinlik ekseni |
|---|---|---|---|---|
| Yok (yalnızca yüz noktaları) | %22 | %24 | %16 | −%2 |
| DAViD tahmini (çizimlerde ort. 6,3° hata) | %39 | %43 | %18 | %6 |
| Kusursuz normal (üst sınır) | %56 | %66 | %23 | %25 |

- Kazanç, yüz ICT'nin kimlik uzayına benzediği ölçüde gelir; uzayın ifade edemediği şekillerde
  (rastgele deforme kişiler) normaller de az şey katar.
- DAViD buradaki düz renkli çizimlerde 6,3° hata yapıyor; yayınlanmış gerçek yüz ölçümlerinde bu
  16–17° civarında, dolayısıyla gerçek fotoğraftaki kazanç daha küçük beklenmeli.
- Gerçek fotoğrafta (tek kişi) gerçek şekil bilinmediği için kazanç ölçülemedi. Gözlenen: iki
  oturtma yüzde ortalama 0,86 mm ayrışıyor (en çok derinlikte), avatar yüzeyi ile DAViD
  normalleri arasındaki açı 10,2°'den 9,0°'ye iniyor.
- Maliyet (Mac, CPU): normal tahmini fotoğraf başına 0,5 sn; oturtma 0,5 sn'den 3,9 sn'ye çıkıyor.

Kurulum: `uv pip install --python .venv/bin/python onnxruntime` ve DAViD deposundaki
`normal-model-vitb16_384.onnx` dosyası (449 MB) `assets/models/david_normal_vitb16_384.onnx` adıyla.
Dosya yoksa hat uyarı verip yalnızca yüz noktalarıyla devam eder.

### İlk şablonla ayrıntılı ölçüm (`male_base`)

Altı sentetik kişi (şablonun rastgele deforme edilmiş, farklı tenli halleri), üçer fotoğraf:

| Ölçüm | Sonuç |
|---|---|
| Yüz şekli hatası, şablon → oturtulmuş | 4,41 mm → 3,03 mm (farkın %31'i geri kazanıldı) |
| Mükemmel 2D noktalarla aynı hat | 4,41 mm → 0,59 mm (%87) |
| Sağ-sol / yukarı-aşağı yönünde yakalanan fark | gerçeğin ~%45–50'si |
| Derinlik yönünde yakalanan fark | gerçeğin ~%15'i |
| Toplam süre (Mac) | ~5 sn + 2–3 sn `.scn` dönüşümü |

Yorum: esnetme ve üçgenleme iyi çalışıyor; sınırlayan şey MediaPipe noktalarının
kişiye özgü şekli, özellikle derinliği, tam izlememesi. Daha fazla fotoğraf bunu
düzeltmiyor (3, 5 ve 9 fotoğraf aynı sonucu verdi).

### Taranmış gerçek kafalar (`tools/eval_facescape.py`, FaceScape, 46 kişi, 3 Aralık 2026)

FaceScape'in "TU models" indirmesi ham fotoğraf değil, kişi başına milimetre ölçekli
kayıtlı tarama + 4096 px doku verir. Araç her kafayı kendi çizicimizle telefon gibi
çeker (ön, ~35° sol ve sağ, 36 cm, 1080×1440; derinlik 1/3 çözünürlükte, 0,7 mm
gürültülü) ve oturtulan yüzü taramanın yüzeyiyle karşılaştırır (benzerlik hizalamasından
sonra ortalama uzaklık). Şekil ve cilt gerçek, kamera benzetimdir.

| Yöntem | Ortalama | Ortanca | Şablona göre kazanç | Şablondan iyi |
|---|---|---|---|---|
| Ortalama şablon (oturtma yok) | 2,18 mm | 2,13 mm | — | — |
| Yalnızca landmark | 1,88 mm | 1,87 mm | %14 | 41 / 46 |
| Landmark + normal (DAViD) | 1,42 mm | 1,38 mm | %35 | 45 / 46 |
| + derinlik | 0,72 mm | 0,72 mm | %67 | 46 / 46 |
| + derinlik + serbest yüzey (yumuşaklık 8) | 0,43 mm | 0,43 mm | %80 | 46 / 46 |

Puan yalnızca bir kameranın ölçebileceği ciltte hesaplanır (aşağıda "Tavan ölçümü" ve
"Burun sorunu"). İlk ölçümde şablonun burun deliği içi, dudak arkası ve göz yuvası köşe
noktaları da sayılıyordu; taramada o yüzeyler olmadığı için bütün yöntemler daha kötü ve
birbirine daha yakın görünüyordu (o hâliyle 2,47 / 2,21 / 1,92 / 1,34 / 1,10 mm).

- Sıralama ve kazançlar sentetik kişilerdekine yakın (sentetikte yüzey kazancı
  landmark / + normal / + derinlik için %17 / %35 / %58 idi).
- Oturtulan kafa taramadan ortalama %6–9 küçük çıkıyor. Derinlik yalnızca kabartma
  olarak kullanıldığı için boyut şablondan geliyor; taramaların gerçek boyutta olup
  olmadığı da doğrulanmadı. Şekil puanını etkilemez.
- Sınırlar: taramalarda göz çevresi mozaikli ve göz yuvaları boş (veri kümesinin
  gizlilik işlemi; araç basit göz küreleri koyar), herkes bone takıyor, görüntüler
  fotoğraf değil çizim (kamera gürültüsü ve gerçek ışık yok). 832 numaralı kişinin
  nötr taraması yok.
- Veri "yalnızca ticari olmayan araştırma" lisanslıdır ve depoya konmaz; kişi başı
  görüntüler `out/facescape_eval/` altında kalır (yayımlanamaz).

### Gerçek stüdyo fotoğrafları (`tools/eval_fsmview.py`, FaceScape multi-view, 20 kişi, 3 Aralık 2026)

FaceScape'in "multi-view" indirmesi kişi başına ~55 kalibre, mozaiksiz stüdyo fotoğrafı
verir (1–359 numaralı kişiler). `tools/fsmview.py` her kişi için ön ve ±35°'ye en yakın
üç kamerayı seçer: hangi kameranın önde olduğu veride yazmadığı için başın yönü
MediaPipe + kalibrasyonla bulunur, yan ya da baş aşağı monte kameraların görüntüsü dik
çevrilir, "fc2_save" adlı makine görüşü kameraları (dosyası başka kişiyi gösterebiliyor)
elenir. Seçilen kameralar gerçekte ön 0° ± 7°, yanlar 28°–44° arasında.

**Şekil** (`--shapes` ile; oturtulan yüz ile kişinin taraması arasındaki ortalama uzaklık,
benzerlik hizalamasından sonra). Fotoğraflar gerçek; derinlik yöntemlerine verilen
derinlik haritası taramadan, aynı üç kameradan üretilir (1/3 çözünürlük, 0,7 mm gürültü).

| Yöntem | Ortalama | Ortanca | Şablona göre kazanç | Şablondan iyi |
|---|---|---|---|---|
| Ortalama şablon (oturtma yok) | 1,83 mm | 1,69 mm | — | — |
| Yalnızca landmark | 1,60 mm | 1,56 mm | %13 | 17 / 20 |
| Landmark + normal (DAViD) | 0,97 mm | 0,95 mm | %47 | 20 / 20 |
| + derinlik (benzetim) | 0,58 mm | 0,58 mm | %68 | 20 / 20 |
| + derinlik + serbest yüzey (yumuşaklık 8) | 0,35 mm | 0,33 mm | %81 | 20 / 20 |

(Yalnızca bir kameranın ölçebileceği ciltte; ilk ölçümdeki 2,21 / 2,00 / 1,61 / 1,31 /
1,19 mm puanlama hatasını içeriyordu.)

**Kamera pozu.** Kalibrasyon üç kameranın birbirine göre gerçek dönüşünü verir; oturtma
bunu yalnızca yüzden bulur.

| Yöntem | Ön–yan dönüş hatası (ortalama) | Ortanca | En kötü |
|---|---|---|---|
| Ortalama şablon (oturtma yok) | 4,14° | 3,90° | 11,21° |
| Yalnızca landmark | 2,56° | 2,46° | 6,38° |
| Landmark + normal | 2,65° | 2,63° | 4,97° |
| + derinlik (benzetim) | 2,35° | 1,87° | 5,30° |

- Sıralama sentetik kişilerde ve çizilmiş taramalarda görülenle aynı. Gerçek fotoğrafta
  normal terimi çizimdekinden daha çok kazandırıyor (%47; çizilmiş taramalarda %35).
- Yalnızca landmark 20 kişinin 3'ünde ortalama şablondan kötü.
- Milimetreler göz bebekleri arası 63 mm varsayımıyla hesaplanır (düzeneğin koordinatları
  birimsizdir ve ölçek kişiden kişiye değişir: 0,19–0,38 m/birim görüldü). Kişi başı
  birkaç yüzde sapabilir; yüzdeler bundan etkilenmez. FaceScape deposundaki
  `Rt_scale_dict.json` ile kesinleştirilebilir (indirilmedi).
- Fotoğraflar telefon değil uzun odaklı DSLR (dikey görüş açısı ~10–14°, selfie'de ~52°,
  mesafe 1,5–2 m); perspektif farklı. Gerçek TrueDepth verisi yok.
- Taramanın fotoğraflarla örtüştüğü çizilerek doğrulandı (`out/fsmview_check/scan_overlay.jpg`).

### Derinlik varken DAViD gerekli mi? (iPhone, 4 Aralık 2026)

Soru: TrueDepth'li iPhone'da normal modeli (DAViD, uygulama paketinde 216 MB) çıkarılırsa ne
kaybedilir? Derinliği olan bir çekimi oturtmanın üç yolu karşılaştırıldı; üçünde de ardından
serbest yüzey adımı var:

| Yol | Ne kullanır |
|---|---|
| DAViD (bugünkü) | Yüz noktaları + derinlik + her fotoğraf için DAViD'in tahmin ettiği normaller |
| Normalsiz | Yüz noktaları + derinlik |
| Derinlikten normal | Yüz noktaları + derinlik + derinlik haritasının kendisinden hesaplanan normaller (`avatarproto.normals.normals_from_depth`: derinlik yüzde 2,5 mm üzerinden ortalanır, komşu noktalardan yüzeyin iki teğeti alınıp çarpılır) |

**Taraması bilinen 20 kişi** (`tools/eval_fsmview.py --no-david-study`; gerçek stüdyo fotoğrafları,
derinlik taramadan benzetimle üretilir):

| Yol | Yüz: taramaya ortalama uzaklık | Yüzün çevresi (şakaklar, yanlar, kulaklar, çene altı) |
|---|---|---|
| Oturtma yok (ortalama şablon) | 1,83 mm | 2,71 mm |
| DAViD | 0,35 mm | 1,85 mm |
| Normalsiz | 0,36 mm | 1,86 mm |
| Derinlikten normal | 0,36 mm | 1,85 mm |

Kişi bazında DAViD'e göre fark yüzde en çok 0,03 mm (normalsiz, 20 kişinin 18'inde 0,02 mm içinde);
yüzün çevresinde ±0,2 mm ve ortalaması sıfır (yöne göre değil, rastgele).

**iPhone 13 ile çekilmiş 14 gerçek çekim** (`tools/eval_no_david.py`; tarama yok, o yüzden iki ölçü):

| Ölçü | DAViD | Normalsiz | Derinlikten normal |
|---|---|---|---|
| Oturtmanın görmediği bir çekimin derinlik haritasına uzaklık (her çekim sırayla dışarıda bırakılır) | 1,67 mm | 1,66 mm | 1,64 mm |
| DAViD'den iyi çıkan çekim sayısı | — | 8 / 14 | 11 / 14 |
| Bitmiş kafanın yüz yüzeyi, DAViD'li kafaya göre (ortalama / en çok ayrışan %5) | — | 0,18 / 0,46 mm | 0,18 / 0,50 mm |

**Telefonda süre ve boyut** (iPhone 13, aynı çekim, `-process <oturum> [-nonormals]`):

| | DAViD ile | DAViD olmadan |
|---|---|---|
| Çekimden çizilmiş avatara | 6,1–6,4 sn | 4,2–4,7 sn |
| Bunun DAViD'e giden bölümü | model yükleme 0,55–0,70 sn + normaller 1,38 sn + oturtma 0,19 sn | oturtma 0,07 sn |
| Uygulama paketi (hata ayıklama derlemesi) | 412 MB | 196 MB (hesap: DAViD pakette 216 MB tutuyor) |

Telefonun iki çizimi yan yana: `out/no_david/phone_compare.jpg` (yüz neredeyse aynı; fark başın dış
çizgisinde, kulaklarda ve boyunda).

**Sonuç.** Derinlik varken DAViD ölçülebilir bir şey katmıyor: taramalı veride fark 0,01 mm, gerçek
çekimlerde 0,01–0,03 mm ve DAViD'in aleyhine. Derinlikten hesaplanan normaller de derinliğin
kendisinden öte bir şey katmıyor (aynı bilgi). Derinlik sensörü olmayan telefonda durum başka:
orada normaller hatayı 1,60 mm'den 0,97 mm'ye indiriyor ve tek kaynak onlar.

**Bu ölçümün gösterdiği başka bir şey.** Yüzün çevresi (şakaklar, kulaklar, çene altı) üç yolda da
taramadan yaklaşık 1,9 mm uzakta; ortalama şablonun 2,7 mm'sinden yalnızca %30 iyi. Oturtmanın
normal ve derinlik terimleri yalnızca yüz noktalarının yakınındaki cilde bakıyor; başın geri
kalanı kişiden ölçülmüyor, şablonun istatistiğinden geliyor.

**Sınırlar:**

- Taramalı veride derinlik benzetim (0,7 mm gürültü, eksiksiz); gerçek TrueDepth haritasında
  boşluklar var. Gerçek çekimlerdeki ölçüm aynı sonucu veriyor ama orada gerçek şekil bilinmiyor.
- "Dışarıda bırakılan çekim" ölçüsü gerçek kullanımdan zor bir durum (üç derinlik haritasından
  yalnızca ikisi kullanılır); uzaklığın 1,7 mm olması bundandır, yöntemler arasındaki fark anlamlıdır.
- 14 çekimin kaç ayrı kişiye ait olduğu bilinmiyor.
- Derinliğin bozuk ya da eksik geldiği bir çekimde (gözlük, güçlü güneş ışığı) DAViD yedek olurdu;
  o durum ölçülmedi.
- Yüzün çevresi (kulaklar, başın dış çizgisi) iki yolda birbirinden görünür biçimde farklı çıkıyor;
  hangisinin kişiye daha yakın olduğu ölçülemedi (taramalı veride ikisi de 1,9 mm).

**Uygulanan (4 Aralık).** iPhone uygulamasından DAViD çıkarıldı: `AvatarPipeline.run` artık normal
istemiyor (`useNormals` varsayılanı `false`), `project.yml` modeli pakete koymuyor, ilerleme
ekranındaki "Yüzey ayrıntısı" adımı kalktı. iPhone 13'te aynı çekim 4,1 sn'de avatara dönüyor
(DAViD ile 6,1–6,4 sn), paket 196 MB (412 MB idi). Kod yolu duruyor: modeli yeniden pakete koyan
bir derlemede `-process <oturum> -normals` ile karşılaştırma yapılabilir. Mac'teki Python hattı ve
Android değişmedi; ikisi de normalleri kullanmaya devam ediyor. Yeni hâliyle üretilen avatar
telefonda elle henüz denenmedi.

### Sekiz kişiyle iPhone çekimleri (`tools/eval_people.py`, 7 Aralık 2026)

İş planı "10 kişiden 8'i elle düzeltme gerektirmeyen bir avatar alsın" diyor; bugüne dek kendi
çekimlerimizle doğrulama tek kişiyleydi. 3–7 Aralık'ta iPhone 13 uygulamasıyla sekiz ayrı kişi
çekildi: kişi başına üç fotoğraf, TrueDepth derinliği ve telefonun o an ürettiği kafa ile doku.
Kişiler burada K1…K8 diye anılır; fotoğraflar, adlar ve üretilen avatarlar depoda değildir
(`out/people8/`, git dışında).

Bu kişilerin taraması yok, yani gerçek şekilleri bilinmiyor. Tarama gerektirmeyen ölçüler toplandı:

- `tools/eval_no_david.py`: oturtulmuş yüzün, oturtmanın görmediği bir çekimin derinlik haritasına
  uzaklığı (her çekim sırayla dışarıda bırakılır).
- `tools/eval_people.py` (yeni): avatarı çekimden telefondaki ortak C++ koduyla yeniden üretir
  (`core/build/capture_cli`; normalsiz, iPhone'un 4 Aralık'tan beri yaptığı gibi), kişinin ön
  fotoğrafının yanında altı pozda çizer (dinlenen, soldan, sağdan, göz kapalı, gülümseme, konuşma)
  ve oturtulmuş kafada rig'i milimetreyle ölçer: göz kapakları dinlenirken ve `eyeBlink` 1 iken ne
  kadar aralık, iç dudaklar dinlenirken ne kadar aralık ve çizicinin onları kapatmak için eklediği
  `mouthClose`, `jawOpen`'ın ağzı ne kadar açtığı; telefonun kendi kafası ile burada üretilen
  arasındaki uzaklık; bir yanağın öbüründen ne kadar sarı olduğu (CIELAB b*; yan yana 2 birim
  seçilebilir), ön fotoğrafta ve dokuda.

| | Görülmemiş derinliğe uzaklık | Ortalama yüzden uzaklık (katsayı rms) | Kapak aralığı, dinlenirken → `eyeBlink` 1 (sol / sağ, mm) | İç dudak aralığı → eklenen `mouthClose` | Telefonun kafası ile buradaki (ortalama / %95) | Yanaklar arası b* farkı (ön fotoğraf / doku) |
|---|---|---|---|---|---|---|
| K1 | 2,05 mm | 0,65 | 8,2 → −1,3 / 8,2 → −1,2 | 0,31 mm → 0,013 | 0,24 / 0,62 mm (N) | 1 / 2 |
| K2 | 1,63 mm | 0,66 | 7,7 → −2,1 / 8,3 → −0,8 | 2,05 mm → 0,058 | 0,04 / 0,10 mm | 31 / 27 |
| K3 | 2,18 mm | 0,71 | 7,4 → −2,2 / 7,9 → −1,5 | 0,73 mm → 0,024 | 0,05 / 0,12 mm | 17 / 15 |
| K4 | 1,18 mm | 0,55 | 8,2 → −1,4 / 8,2 → −1,2 | 0,76 mm → 0,025 | 0,17 / 0,45 mm (N) | 8 / 12 |
| K5 | 1,87 mm | 0,59 | 9,3 → −0,3 / 9,0 → −0,2 | 1,05 mm → 0,032 | 0,07 / 0,18 mm | 21 / 20 |
| K6 | 2,28 mm | 1,02 | 7,7 → −1,4 / 8,5 → −0,7 | 0,65 mm → 0,022 | 0,21 / 0,60 mm (N) | 6 / 11 |
| K7 | 1,55 mm | 0,79 | 7,5 → −2,2 / 8,4 → −1,0 | 0,51 mm → 0,018 | 0,06 / 0,17 mm | 19 / 17 |
| K8 | 1,66 mm | 0,69 | 8,2 → −1,5 / 9,0 → 0,0 | 0,43 mm → 0,016 | 0,15 / 0,40 mm (N) | 22 / 22 |

(N): o oturumda telefon henüz tahmin edilmiş normalleri kullanıyordu (3–4 Aralık çekimleri).
Kapak aralığında eksi sayı, üst kapağın alt kapağı o kadar geçtiğini gösterir.

**Şekil ve rig (ölçüm):**

- Görülmemiş derinliğe uzaklık ortalama 1,80 mm (ortanca 1,77; kişiler arasında 1,18–2,28). Önceki
  14 çekimde 1,66 mm idi; aynı düzey. En uzak kişi K6, ortalama yüzden en uzak olan da o.
- Aynı sekiz kişide üç yol: DAViD normalleriyle 1,80 mm, normalsiz 1,80 mm, derinlikten normalle
  1,78 mm; normalsiz yol 8 kişinin 4'ünde DAViD'den iyi. 4 Aralık'ta DAViD'i iPhone'dan çıkarma
  kararını sekiz kişi de destekliyor.
- Göz kırpma sekiz kişinin sekizinde gözü kapatıyor. Şeklin yolu sabit (şablonun 9,5 mm'lik
  aralığını 0,1–0,3 mm'ye indirir); oturtulmuş yüzlerde aralık 7,4–9,3 mm olduğu için üst kapak alt
  kapağı 0–2,2 mm geçiyor. 448 piksellik çizimlerde göze batmıyor; düzeltilmedi.
- Dudaklar dinlenirken 0,3–2,1 mm aralık çıkıyor; çizici 0,013–0,058 `mouthClose` ekleyerek
  kapatıyor ve dinlenen pozda sekiz ağız da kapalı çiziliyor. `jawOpen` 1 iken ağız 31,9–32,8 mm açılıyor.
- Telefonun ürettiği kafa ile aynı çekimden Mac'te üretilen: telefonun da normalsiz çalıştığı dört
  kişide ortalama 0,04–0,07 mm (%95: 0,10–0,18 mm); normalleri kullandığı dört kişide 0,15–0,24 mm
  (%95: 0,40–0,62 mm; "Derinlik varken DAViD gerekli mi?" bölümündeki 0,18 / 0,46 mm ile aynı düzey).
  Kalan 0,04–0,07 mm'nin nedeni ayrıştırılmadı.

**Gözle, ilk üretimde (çizimlere bakılarak; değerlendirme Claude'un):**

- Sekiz kişinin sekizinde yüz tanınıyor; sakal, bıyık, kaş ve ruj dokuya geçmiş.
- **Yüze düşen saç cilt dokusuna geçiyordu.** K6'da alına ve yüzün iki yanına inen saç telleri koyu
  çizgiler olarak ciltte duruyordu (açık kusur); K7'de şakakta, yandan bakınca görülen bir saç izi;
  K3'te alnın üstünde perçemin gölgesi (hafif). Aynı gün düzeltildi, aşağıda.
- **Doku çekim ışığını taşıyor.** Sekiz kişinin beşinde ön fotoğrafta bir yanak öbüründen 15 b*
  birimden çok daha sarı (K2'de 31) ve doku bunu taşıyor (aynı beş kişide 15–27); çizimde yüzün bir
  yanı sıcak, öbür yanı mavimsi görünüyor. Fark fotoğrafın kendisinde olduğuna göre kaynağı çekimin
  yapıldığı yerin ışığı (bir yandan sıcak, öbür yandan soğuk), üç çekimin birbirini tutmaması değil.
  Avatar hangi sahnede çizilirse çizilsin bu fark kalır.
- **Baş dönükken açık ağzın köşesinde buruşuk beyaz bir leke** (konuşma pozu: `jawOpen` 0,45, baş
  14° dönük), sekiz kişide de. Dişler mora boyanıp çizilerek doğrulandı: yan ve arka dişler. Dudaklar
  15 mm aralıkken çizici ağzın içini %72 aydınlatıyor; gerçek ağızda yanağın gölgesinde kalan dişler
  parlak çıkıyor. Kişiye değil rig'e ve çiziciye ait; önden bakışta iki köşede küçük kalıyor. Düzeltilmedi.
- Alındaki doku sınırı (fotoğraftan gelen cilt ile düz ten rengi arasındaki çizgi) sekiz kişide de
  görülüyordu; aşağıdaki düzeltme onu yalnızca saçın kestiği yerde yumuşattı. Kel baş duruyor
  (saç ertelendi).

**Düzeltme: yalnızca saç (7 Aralık, `core/src/texture.cpp` ve `avatarproto/texture.py`).**
Neden: cilt maskesi (MediaPipe'ın yüz cildi olasılığı) saç sınırında yumuşak ve biraz geniş; doku
ağırlığı bu olasılıkla çarpılıyordu, ama harmanlama ağırlıkları toplamına böldüğü için, başka bir
fotoğrafın daha iyi görmediği yerde 0,2 ağırlıklı saç rengi de tam renk olarak dokuya giriyordu.

*İlk deneme geri alındı.* Aynı gün önce cilt maskesi her yerden yüz yüksekliğinin %5'i kadar içeri
çekilip sertleştirildi (`9a43964`). Saç gitti, ama çene ve yanaktaki sakal da kırpıldı; kullanıcı
karşılaştırma sayfasında bunu gördü ve "yalnızca saça odaklanmalıydık" dedi. O yol bırakıldı; cilt
maskesi yine olduğu gibi kullanılıyor.

*Şimdiki hâli.* Aynı bölütleyicinin (`selfie_multiclass`) ayrı bir **saç sınıfı** var: yalnızca
başın saçını işaretliyor; sakalı, bıyığı ve kaşı işaretlemiyor (altı kişide bakıldı). Üç adım, hepsi
iki telefonun kullandığı ortak kodda:

1. **Saçın üstünden ve hemen yanından renk alınmaz** (`clear_of_hair`): her fotoğrafta saç olasılığı
   yüz yüksekliğinin %5'i (yaklaşık 9 mm) kadar genişletilir (o kutudaki en büyük değer); 0,1'in altı
   serbest, 0,5'in üstü kapalı sayılır ve fotoğrafın ağırlığı bununla çarpılır. %7 ve %9 denendi:
   alındaki son tel biraz daha soluyor, ama perçemin altında kalan bir kaşın dış yarısı da gidiyordu.
2. **Saçın örttüğü cilt, en yakın fotoğraflı cildin rengini sürdürür:** saçın sakladığı ağırlık texel
   başına tutulur; yalnızca orada, kaplanan cildin o yöredeki ortalama rengi (dokunun sekizde biri
   boyutunda, geniş bir bulanıklıkla) sınırda tam alınır ve kişinin ortanca ten rengine döner.
3. **Yumuşak kenar yalnızca orada kaplamanın içinde kalır:** saçın kestiği sınırda fotoğraf ile ten
   rengi arasındaki geçiş kaplamanın içinden başlar; yoksa alında fotoğraftan kalan bir "ada" yama
   olarak görünüyordu.

Saçın olmadığı her yerde (çene, yanak, boyun, kulak çevresi) pişirme öncekiyle aynıdır; saç maskesi
verilmezse sonuç eski dokudan ortalama 0,003 / 255 ayrılıyor. Saç maskesi paket biçimine isteğe bağlı
`v{i}_hair_mask` olarak eklendi; iPhone ve Android uygulamaları bölütleyicinin zaten ürettiği saç
sınıfını veriyor (ek model ya da ek çalıştırma yok).

Sonuç, aynı sekiz kişide (önce / sonra yan yana: `out/people8/before_after.jpg`; değerlendirme yine
gözle ve Claude'un):

- **Sakal korunuyor.** Yüzün alt yarısında (burundan çeneye) doku, saçı oraya inmeyen altı kişide (K1–K5, K8)
  düzeltmeden öncekinden ortalama 0,3–1,3 / 255 ayrılıyor; 8'den çok ayrılan texel yok (%0,00).
  Saçı yüzünün yanına inen K6 ve K7'de %5,1 ve %3,2 (saçın değdiği yerler).
- K7'de ve K3'te saç izi kalmadı. K6'da alna ve yanlara inen teller gitti; alnın üstünde yatan tek
  bir ince tel duruyor (bölütleyici onu saç değil cilt sayıyor). Kaşlar yerinde.
- Fotoğraftan alınan cilt payı 0,33–0,40'tan 0,28–0,38'e indi (K1–K8: 0,361, 0,366, 0,345, 0,360,
  0,365, 0,282, 0,316, 0,379; en çok K6 ve K7'de: 0,331 → 0,282 ve 0,357 → 0,316).
- Alındaki doku sınırı saçın kestiği yerde yumuşadı; çene, boyun ve kulak çevresindeki sınır
  önceki gibi (bilerek dokunulmadı).
- Süre: Mac'te doku 1,3–1,8 sn (önce 1,0–1,3 sn; Mac'te maskeler fotoğraf boyutunda). C++ ile
  Python aynı sonucu veriyor (iki sınama çekiminde ortalama fark 0,00 / 255); 18 otomatik sınama geçti.
- Telefonda, ikisi de kayıtlı çekimlerle ve kamera açılmadan: Galaxy A56'da (`--es process`) doku
  4,65 sn (önce 4,1–4,6 sn), avatar 20,2 sn'de oluştu (aynı gün önceki çalıştırmalar 17,4–18,7 sn;
  farkın hangi adımdan geldiği ayrıştırılmadı, doku adımından değil); ekranda sakal yerinde, saç izi
  yok. iPhone 13'te K6 ve K7'nin telefonda duran çekimleri yeniden işlendi (`-process <oturum>`): doku
  pişirme 2,4–2,5 sn (önce 2,3 sn), çekimden avatara 4,6–4,9 sn; fotoğraftan alınan pay 0,282 ve
  0,315 (Mac'te 0,282 ve 0,316). Telefonun ürettiği doku Mac'in aynı çekimden ürettiğinden ortalama
  0,4–0,6 / 255 ayrılıyor (texellerin %0,2–0,5'i 8'den çok). Telefonla birlikte 21 otomatik sınamanın
  21'i geçti. iPhone'un ekranındaki çizime bakılmadı (yalnızca doku dosyası). Telefonlardaki eski
  avatarlar yeniden üretilmedikçe eski dokularıyla kalır.

**Ölçüte göre.** Şekil ve rig sekiz kişinin sekizinde düzeltme gerektirmiyor. İlk üretimde doku
yüzünden iki kişi (K6, K7) elle düzeltme isterdi: 8'de 6 (%75), ölçütün (%80) hemen altında.
Düzeltmeden sonra K7 temiz, K6'da tek bir ince tel kaldı: 8'de 7, K6 sınırda. Bu yargı gözle ve
Claude'un; ölçütün sağlanıp sağlanmadığına kullanıcı karar vermedi. Karşılaştırma sayfası:
`out/people8/avatars/people.jpg`.

**Sınırlar:** Tarama yok; "uzaklık" derinlik sensörüne göre ve zor bir ölçü (üç haritadan yalnızca
ikisi kullanılır). Sekiz kişinin hepsi aynı telefonla (iPhone 13) ve, ışığa bakılırsa, çoğu aynı
yerde çekildi; gözlüklü kimse yok. Android'le çekilmiş çok kişili veri yok. Göz kapağı ve dudak
ölçüleri rig'in kendi şekilleriyle, kafanın üstünde yapıldı; ekranda gözle ayrıca bakılmadı.
Saç izini sayıya dökme denemesi (dokuda çevresinden koyu tellerin oranı) kişileri ayırmadı, araca
konmadı.

### Kaç fotoğraf? Doku için daha çok görüntü ve daha geniş sınır (`tools/eval_views.py`, `tools/eval_reach.py`, 7 Aralık 2026)

Soru: kullanıcıdan üç yerine daha çok fotoğraf istemek sonucu iyileştirir mi, özellikle sakalda?

**Dokunun üç sınırı.** (1) Doku pişirme bir texeli fotoğraflardan yalnızca bir yüz noktasına 24 mm'den
yakınsa alır (yaka, saç ve çene altı gölgesi dokuya girmesin diye). Yüz dokusunun texellerinin %48'i bu
sınırın içinde, %21'i 24–50 mm, %15'i 50–70 mm, %16'sı daha uzakta: çene kemiğinin dışı, çene altı,
yanağın kulağa doğru arkası ve boyun, kaç fotoğraf çekilirse çekilsin, kişinin ortanca cilt tonuyla
doluyor. (2) Sekiz kişinin yan fotoğrafları 21–40° dönük (ortalama 28°); çekim kılavuzu yan fotoğrafı
yaklaşık 27°'de kabul ediyordu. (3) Alttan hiç görüntü yok.

**Aynı üç fotoğrafla yalnızca sınırı genişletmek yetmiyor** (`tools/eval_reach.py`, K1–K8; fotoğraftan
alınan texel payı, ortalama):

| Bölge | 24 mm | 70 mm | sınırsız |
|---|---|---|---|
| Bütün doku | 0,35 | 0,41 | 0,46 |
| Çene altı ve çene dışı | 0 | 0,29 | 0,35 |
| Yanağın arkası | 0 | 0,02 | 0,03 |
| Uzak (boyun, kulak) | 0 | 0 | 0,28 |

Gözle: bir kişide çene altında dolmamış bir şerit ve onun altında ikinci bir sakal şeridi çıkıyor;
sınırsız ayarda bir kişide yaka boyna, kulaklık kulağa basılıyor. Eksik olan sınır değil, görüntü.

**Stüdyo verisinde fotoğraf sayısı × sınır** (`tools/eval_views.py`, FaceScape çok kameralı veri, 20 kişi,
kişi başına ~55 kalibre kamera). Fotoğraf takımları: 3n (ön, ±20°: bizim çekimlerimiz gibi), 3 (ön, ±35°),
4 (+ önden 18° aşağıdan), 5 (+ ±60°), 6 (ikisi de), 8 (+ 45° yandan ve 20° aşağıdan iki görüntü), 13
(+ ±70°, ±18°, 15° yukarıdan). Her takım benzetilmiş derinlikle oturtuldu; doku 1024 pikselde üç sınırla
pişirildi (geniş sınırlarda maske yüz cildi + beden cildi, saç dışarıda); sonuç, hiçbir takımda olmayan altı
kamerada (yandan, aşağıdan, yukarıdan) fotoğrafla karşılaştırıldı.

| Takım | Şekil, mm | Doku payı 24 / 70 / sınırsız | Çene altı payı (70) | Yanak arkası payı (70) | Fotoğrafa fark, bütün 24 / 70 / sınırsız | Fark, çene altı 24 / 70 |
|---|---|---|---|---|---|---|
| 3n | 0,350 | 0,32 / 0,38 / 0,45 | 0,29 | 0,01 | 14,5 / 14,1 / 13,8 | 30,3 / 27,4 |
| 3 | 0,359 | 0,36 / 0,46 / 0,54 | 0,43 | 0,15 | 14,1 / 13,2 / 12,9 | 30,7 / 24,7 |
| 4 | 0,318 | 0,36 / 0,46 / 0,55 | 0,43 | 0,15 | 14,0 / 13,2 / 12,8 | 31,2 / 25,0 |
| 5 | 0,390 | 0,37 / 0,50 / 0,61 | 0,57 | 0,23 | 14,0 / 12,9 / 12,5 | 30,7 / 23,5 |
| 6 | 0,347 | 0,37 / 0,51 / 0,62 | 0,56 | 0,22 | 14,0 / 12,9 / 12,4 | 31,3 / 23,8 |
| 8 | 0,386 | 0,39 / 0,55 / 0,67 | 0,69 | 0,21 | 14,0 / 12,6 / 12,1 | 31,3 / 23,1 |
| 13 | 0,372 | 0,39 / 0,58 / 0,72 | 0,72 | 0,28 | 13,9 / 12,4 / 12,1 | 30,8 / 22,1 |

(Fark: ayrı tutulan kameralarda avatarla fotoğraf arasındaki ortalama renk farkı, 255 üzerinden; küçük olan
iyi.) Okuma:

- **Şekil fotoğraf sayısıyla değişmiyor** (0,32–0,39 mm, sıralama yok): derinlik varken üç fotoğraf şekle
  yetiyor. Önden aşağıdan görüntü biraz iyileştiriyor, 60° yanlar biraz bozuyor; ikisi de 0,04 mm.
- **Sınır 24 mm'de kaldıkça fotoğraf sayısı dokuya bir şey katmıyor** (fark 14,5 → 13,9; çene altı hep 0).
- **Sınır genişleyince fotoğraflar işe yarıyor:** çene altının fotoğraftan gelen payı 3n'de 0,29, 35°
  yanlarla 0,43, 60° yanlarla 0,57, yandan-aşağıdan görüntülerle 0,69; o bölgedeki fark 30'dan 23'e iniyor.
  En büyük tek kazanç fotoğraf sayısı değil, **yanların daha dik olması** (3n → 3, aynı üç fotoğraf).
- Yalnızca önden 18° aşağıdan bir görüntü (4) neredeyse hiçbir şey katmıyor; düzenekte −21°'den alçak
  kamera yok, yani iyice kaldırılmış bir çene burada sınanamadı.
- Sınırsız ayar sayıda biraz daha iyi, gözle daha kötü: boyna yaka ve kolye, kulağa çift görüntü basılıyor.
  70 mm seçildi.
- İnce ayrıntının tekrarı (korelasyon) çene altında 0,04 → 0,12–0,21; yüzün kendisinde değişmiyor (0,56–0,58).

**Uygulamaya konan deneme (yalnızca iPhone, `ios-capture/`).** Çekim altı fotoğrafa çıkarıldı
(`CaptureStep`: ön; bir yana ~27°; aynı yana, ilkinden en az 10° daha çok ve dedektör okumasıyla en az
38; öbür yana aynı ikisi; öne dönük, çene dedektör okumasıyla 12–40 kaldırılmış; dosyalar `01_on`,
`02_sol`, `03_sol2`, `04_sag`, `05_sag2`, `06_alt`). Üçten çok fotoğraflı çekimde doku 70 mm'ye kadar
alınır ve boyun cildi de cilt sayılır (`AvatarPipeline.textureReach`; ortak çekirdekte
`avc_texture_options.reach`, paketlerde `texture_reach`); üç fotoğraflı eski çekimler eskisi gibi işlenir.
Yüzün bulunamadığı bir fotoğraf artık bütün işi durdurmaz, dışarıda bırakılır (en az iki fotoğraf
kalmalı). `-process <oturum> -reach <mm>` sınırı elle verir, `-once` tek çalıştırır.

Doğrulananlar (hepsi kamera açılmadan): C++ doku 70 mm sınırla Python'unkiyle aynı (ortalama fark 0,00,
8'den çok ayrılan texel %0,00). iPhone 13'te kayıtlı üç fotoğraflı bir çekim varsayılan ayarla eskisi gibi
(24 mm, doku 2,4 sn, toplam 4,5 sn); aynı çekim 70 mm ile: doku 5,2 sn, toplam 7,5 sn, pay 0,365 → 0,426.
Aynı fotoğraflar çoğaltılarak yapılmış altı fotoğraflı bir deneme oturumu (biri yüzsüz, dışarıda
bırakıldı): doku 7,2 sn, çekimden avatara 11,4 sn. 21 otomatik sınamanın 21'i geçti (telefonla).

**İlk gerçek çekim: daha kötü (7 Aralık, kullanıcının kendi altı fotoğrafı, iPhone 13).** Kullanıcı sonucu
öncekinden kötü buldu; aynı oturum Mac'te ayrı ayarlarla yeniden üretilince (`out/six_trial/`, depoda değil)
nedenleri görüldü:

- **Boyun:** 70 mm sınır çene altını geçip boynun önüne iniyor. Çenenin hemen altı hiçbir fotoğrafta
  görünmediği için boş kalıyor, altında boyundan alınmış ikinci bir sakal şeridi ve yaka kenarı çıkıyor.
  Şerit çene kaldırma fotoğrafından gelmiyor (o fotoğraf çıkarılınca da duruyor); 55 mm'de başlıyor,
  45 mm'de çene altında soluk bir leke var, 35 mm'de yok.
- **Kulaklar:** 70 mm kulağa da ulaşıyor; kulağın şekli oturtulmadığı için bulanık bir görüntü ve
  kulaklık basılıyor.
- **"Daha çok çevirin" fotoğrafları kafayı 38° ve 44°'den görüyor** (yakın yanlar 28° ve 31°; hedef 45–55°
  idi). İlk yazılan "yalnızca 30°" yanlıştı: o sayı başın kameranın eksenine göre dönüşüydü, yüz kadrajın
  kenarına kayınca (kutu merkezi genişliğin 0,21'inde) kameranın kafayı gördüğü açı ondan 8–14° büyük oluyor.
  Telefonun yüz dedektörü bu dört fotoğrafta 20, 31, −29 ve −49 okudu: bir yanda 7–8° eksik, öbür yanda 5°
  fazla. Yani dönüş hedefin biraz altında kaldı ama asıl sorun o değildi.
- Fotoğraftan alınan doku payı: 3 foto/24 mm 0,37; 6 foto/24 mm 0,40; 6 foto/35 mm 0,42; 6 foto/45 mm
  0,43; 6 foto/70 mm 0,50; 3 foto/70 mm 0,41. 35 mm'de sonuç eskisi gibi temiz ve sakal çene boyunca biraz
  daha geriye uzanıyor; fark küçük.

Yani 70 mm kalıcı olmadı. Stüdyo ölçümü bunu göstermedi: sayılar çene altındaki boş şeridi ya da kulaktaki
bulanıklığı tek tek cezalandırmıyor, ve oradaki "çene altı payı"nın büyük kısmı aslında boynun önüydü (aşağıdaki
kesimle K1–K8'de 50 mm'nin kazancı 0,00–0,02'ye iniyor).

**İkinci deneme (7 Aralık, kullanıcı istedi; yalnızca iPhone).** Üç değişiklik:

- **Doku bölgesi:** sınır 50 mm, ama çenenin (yüz çevresinin en alt noktası, 152. nokta) 5 mm altından aşağısı
  alınmıyor (üstündeki bir santimde sönerek; 9 Aralık'tan beri bu kesim çene çizgisini izliyor, bkz. "İki
  düzeltme"); boyun cildi yine cilt sayılıyor. Kullanıcının çekiminde denenenler
  (beş fotoğraf, çene kaldırma yok): 45 mm ve 55 mm, kesim çenenin 5 mm altında: temiz. 55 mm, kesim 15 mm
  altında: çene altında soluk bir leke. 65 mm: kulakta bulanıklık ve boyunda koyu bir leke. 50 mm / 5 mm seçildi.
  Sonuç eskisiyle (3 foto, 24 mm) yan yana: boyun ve kulaklar aynı temizlikte, sakal ve yanak dokusu çene boyunca
  kulağa doğru daha geriye uzanıyor; önden görünüş aynı. Fotoğraftan alınan pay 0,37 → 0,42 (altıncı fotoğrafla
  0,43). Kazanç gerçek ama orta büyüklükte. Ortak çekirdekte `avc_texture_options.below_chin`, paketlerde
  `texture_below_chin`, Python'da `bake_texture(face_floor=…)`; C++ sonucu Python'unkiyle aynı (ortalama fark
  0,00–0,01, 8'den çok ayrılan texel %0,00). K1–K8'in üç fotoğrafında aynı ayar neredeyse hiçbir şey
  katmıyor (pay 0,35 → 0,35; kazanç daha dik yan görüntülerden geliyor) ve gözle bakılan dördünde (K2, K5, K6, K8)
  hiçbir şeyi bozmuyor: boyunda şerit, kulakta bulanıklık yok.
- **Dönüş yüz noktalarından ölçülüyor** (`FaceGuide.swift`, `TurnMeter`: MediaPipe'ın 478 nokta için çıkardığı
  pozun ileri ekseni; video karesi 480 piksele küçültülüp verilir). Kayıtlı fotoğraflarda kameranın kafayı
  gördüğü açıya göre: kullanıcının dört yan fotoğrafında 24, 36, −33, −41 (gerçek 28, 38, −31, −44); K1–K8'in 16
  yan fotoğrafında en çok 4°, çoğunda 2° içinde. (Stüdyo düzeneğinin uzun odaklı kameralarında aynı ölçü gerçeğin
  0,84 katını okuyor; telefon için geçerli değil.) Telefonda aynı kod kayıtlı fotoğraflarda Mac'tekiyle en çok
  1,6° ayrılıyor (`-guidecheck <oturum>`, kamera açılmadan), kare başına 16 ms. Yüz noktaları bulunamazsa kılavuz
  "yüz yok" der: öyle bir fotoğraf avatara zaten girmez.
- **Beş fotoğraf:** ön; bir yana en az 25; aynı yana en az 45 ve yakın fotoğraftan en az 8 fazla (en çok 62);
  öbür yana aynı ikisi (`01_on`, `02_sol`, `03_sol2`, `04_sag`, `05_sag2`). Çene kaldırma fotoğrafı bırakıldı:
  kattığı yer boyundaydı.

iPhone 13'te, kamera açılmadan: kullanıcının telefonda duran altı fotoğraflı oturumu yeni ayarla yeniden işlendi
(`-process <oturum> -once`): doku 7,3 sn, çekimden avatara 11,0 sn, pay 0,427 (Mac'te 0,427); telefonun kendi
çiziminde boyun ve kulaklar temiz. Beş fotoğrafla süre ölçülmedi (yaklaşık 9–10 sn beklenir). 21 otomatik
sınamanın 21'i geçti (telefonla). Android uygulaması değişmedi (üç fotoğraf, 24 mm); ortak kodla derleniyor.

**İkinci gerçek çekim (7 Aralık, beş fotoğraf, yeni kılavuzla) ve iki bantlı harman.** Kılavuz ve bölge
tasarlandığı gibi çalıştı: kameranın kafayı gördüğü açılar 0, −28, −49, +29, +48; boyunda şerit yok, kulaklar
temiz, sakal profilde kulağa kadar uzanıyor (pay 0,365 → 0,427). Ama kullanıcı sonucu yine kötü buldu ve haklıydı:
sakal soluk ve bulanıktı. Neden, tam boy doku kesitlerinde görüldü: beş fotoğrafın ağırlıklı ortalaması sakal
kıllarını siliyor. Fotoğraflar kafaya kıl kalınlığında oturmuyor (pozlar 1–2 mm, dik yanlarda daha çok kayık);
üç fotoğrafta bir texeli çoğunlukla tek fotoğraf verir, beşte iki üç fotoğraf üst üste biner. Bölgenin genişliği
değil fotoğraf sayısı belirleyici: 5 foto / 24 mm de bulanık, 3 foto / 50 mm keskin.

Çözüm, harmanın iki bantta yapılması (`avc_texture_options.detail_sigma`, paketlerde `texture_detail_sigma`,
Python'da `bake_texture(detail_sigma=…)`): her fotoğraf dokuda 8 texellik bir bulanıklığın bıraktığı kaba kısım
ile onun üstündeki ince ayrıntıya ayrılır. Kaba kısımlar eskisi gibi ağırlıklarla harmanlanır (renk ve ışık bir
fotoğraftan ötekine basamaksız geçer); ince ayrıntı ağırlıkların 8. kuvvetiyle, yani neredeyse tümüyle texeli en
iyi gören fotoğraftan alınır. Denenenler: bulanıklık 8 ve 16 texel aynı görünüyor, kuvvet 3 biraz daha yumuşak;
8 / 8 seçildi. Sonuç: sakal kılları üç fotoğraftaki kadar belirgin, dikiş izi ya da renk basamağı görülmedi, sakal
yine kulağa kadar uzanıyor. C++ sonucu Python'unkiyle aynı (iki ayrı çekimde ortalama fark 0,01, 8'den çok
ayrılan texel %0,00); Mac'te pişirme 1,6 → 2,3 sn. iPhone 13'te, kamera açılmadan (`-process <oturum> -once`),
kullanıcının beş fotoğrafı: doku 9,4 sn, çekimden avatara 13,2 sn, pay 0,427. 21 otomatik sınamanın 21'i geçti
(telefonla). Uygulamada yalnızca üçten çok fotoğrafta açık (`AvatarPipeline.textureDetail`; `-detail <texel>` ile
elle, 0 tek bant); üç fotoğraflı akış ve Android değişmedi.

**Üç fotoğrafa karşı beş, yan yana (8 Aralık) ve karar.** Aynı çekimden iki avatar: eski uygulamanın kullanacağı
üç fotoğraf (ön ve iki yakın yan; 24 mm, tek bant) ve beşi (50 mm, çene −5 mm, iki bant; telefonun ürettiği doku).
İkisi de her fotoğrafın kendi kamerasından çizilip fotoğrafın yanına kondu. Önden aynılar (beşli biraz daha
dolgun); yakın yandan (28°) üçlüde sakal çene köşesinde kesiliyor, beşlide çene boyunca sürüyor; uzak yandan (48°)
ve profilden üçlüde yanağın yarısı ve sakalın arkası düz ten rengi, beşlide kulağa kadar dokulu; sakal kıllarının
keskinliği aynı. **Kullanıcı beş fotoğrafı daha iyi buldu: iPhone'da beş fotoğraf kalıyor.** (9 Aralık'ta, iki
telefonun yeni çekimlerindeki karşılaştırmadan sonra karar değişti: çekim yine üç fotoğraf; "Üç görünüme dönüş".) İkisinde de fotoğrafa
göre eksik kalanlar (fotoğraf sayısından bağımsız): sakal fotoğraftakinden açık ve seyrek (nedeni incelenmedi),
çene altına inen sakal yok, bir yan sıcak öbür yan soğuk ton.

Bu sayfaların ilk halinde avatarların ağzı aralıktı ve dişler görünüyordu: yanlış olan sayfaydı, avatar değil.
Mac'teki karşılaştırma çizimi oturtulmuş noktaları olduğu gibi çiziyordu; telefonun çizicisi ise her poza iç
dudakları kapatacak kadar `mouthClose` ekler ("Dinlenirken dudaklar"). Bu avatarda telefonun ölçtüğü: dudaklar
dinlenirken 1,72 mm aralık, eklenen `mouthClose` 0,0493 (Mac'te `close_neutral_lips` 0,0502); telefonun kendi
çiziminde (`device_render.png`) ağız önden ve yandan kapalı, diş görünmüyor. Karşılaştırma çizimi artık aynı
kapatmayı yapıyor. Kapatma orta hattı ölçer: ondan sonra dudak çizgisi boyunca en çok 0,36 mm aralık kalıyor
(orta hattın 4–8 mm yanında); telefonun çizicisi o açıklıkta ağzın içini kararttığı için orada görünmedi.

**Henüz bilinmeyenler.** Beş fotoğrafla oturtma biraz daha geniş bir yüz veriyor (çene genişliği 122,7 → 125,4 mm,
elmacık 151,4 → 153,3 mm); hangisinin gerçeğe yakın olduğu ölçülmedi (bu kişinin gerçek taraması yok). İki bantlı
harman tek kişide, tek çekimde görüldü; K1–K8'in yalnızca üç fotoğrafı var, beş fotoğraflı başka çekim yok. Süre
3 sn kadar uzadı (bulanıklık bütün dokuda hesaplanıyor; yalnız yüzün kapladığı dikdörtgende yapılırsa kısalır).
FaceScape görüntüleri
yayımlanamaz: sayfalar `out/views_study/` altında kalır; kullanıcının görüntüleri `out/six_trial/` ve
`out/five_trial/` altında.

### Tavan ölçümü (`tools/eval_ceiling.py`, aynı 20 kişi, 3 Aralık 2026)

Soru: sonucu ne sınırlıyor ve daha ne kadar iyileşebilir? Aynı kişiler ve aynı puan;
normal akışın yanında üç "ya şöyle olsaydı" çalıştırılır.

| Durum | Tümü | Burun | Ağız | Göz | Alın | Yanak | Çene |
|---|---|---|---|---|---|---|---|
| Akış: + derinlik | 0,58 | 0,64 | 0,53 | 0,52 | 0,60 | 0,64 | 0,70 |
| Akış: + derinlik + serbest yüzey 8 | 0,35 | 0,42 | 0,33 | 0,32 | 0,33 | 0,35 | 0,46 |
| Kusursuz sensör: + derinlik | 0,58 | 0,64 | 0,53 | 0,52 | 0,60 | 0,64 | 0,69 |
| Kusursuz sensör: + serbest yüzey 8 | 0,34 | 0,42 | 0,32 | 0,31 | 0,33 | 0,33 | 0,45 |
| Kusursuz sensör: + serbest yüzey 2 | 0,29 | 0,38 | 0,28 | 0,26 | 0,24 | 0,26 | 0,33 |
| Doğrudan taramaya: yalnızca kimlik tabanı | 0,60 | 0,69 | 0,61 | 0,57 | 0,56 | 0,58 | 0,59 |
| Doğrudan: taban + serbest yüzey 8 | 0,39 | 0,42 | 0,42 | 0,37 | 0,35 | 0,38 | 0,40 |
| Doğrudan: taban + serbest yüzey 2 | 0,23 | 0,25 | 0,27 | 0,24 | 0,20 | 0,19 | 0,22 |
| Doğrudan: taban + serbest yüzey 0 (yapıştırma) | 0,05 | 0,03 | 0,14 | 0,06 | 0,01 | 0,00 | 0,01 |
| Puanlanan noktaların payı | | %17 | %21 | %23 | %23 | %12 | %3 |

(mm, 20 kişinin ortalaması. "Kusursuz sensör": derinlik haritası tam çözünürlükte ve
gürültüsüz. "Doğrudan": fotoğraf, landmark ve kamera olmadan şablon taramaya oturtulur.)

- **Puanın tabanı 0,05 mm.** Noktalar taramaya yapıştırılınca kalan bu.
- **Sensör kalitesi sınır değil.** Kusursuz derinlik 0,35 → 0,34 mm; hiçbir şey kazandırmıyor.
- **Akış tavana ulaştı.** Aynı yumuşaklıkta doğrudan oturtma 0,39 mm, akış 0,35 mm; her
  bölgede aynı ya da daha iyi. Geometride bu şablon ve bu yumuşaklıkla kazanılacak bir şey
  kalmadı.
- **Kimlik tabanı tek başına 0,60 mm'de tıkanıyor** (bu tavan iyimser: katsayılar 3 sigma
  büyüklüğünde). Serbest yüzey adımı bu yüzden şart.
- **Daha düşük yumuşaklık** kusursuz veriyle çok (0,39 → 0,23), sensör verisiyle az
  (0,34 → 0,29) kazandırıyor; gerçek sensörde pütür riski nedeniyle 8'de bırakıldı.

### Burun sorunu ve gizli cilt (`avatarproto/visibility.py`, 3 Aralık 2026)

Tavan ölçümünün ilk hâlinde akış burunda 1,03 mm'de kalıyor, serbest yüzey adımı burnu
düzeltmiyordu. İki ayrı neden çıktı:

1. **Puanlama.** Şablonun cildi burun deliklerinin içine, dudakların arkasına ve göz
   yuvalarına devam eder. Taramalar bu boşlukları sığ bir çukurla kapatır; oradaki köşe
   noktaları oturtma ne kadar iyi olursa olsun 2–3 mm "taramanın içinde" görünür. Bu
   noktalar puandan çıkarıldı (`scored_region`).
2. **Derinlik terimi.** Aynı gizli noktalar derinlik terimine de giriyordu. Sensör o
   piksel ışınında öndeki kenarı ölçtüğü için 3–4 mm'lik sahte bir fark görüyor, taban
   adımında burnu çekiştiriyor, serbest yüzey adımında yumuşaklık terimi bu kaymayı
   komşulara yayıp burnun altını ~0,5 mm dışarı itiyordu.

Çözüm: her köşe noktasının 20 bakış yönünün kaçından görülebildiği şablon için bir kez
hesaplanır (`openness`, `assets/template_ict/openness.npy`). Yönlerin yarısından azında
görünen cilt derinlik ve normal terimine girmez, çevresinin hareketini izler; kenardaki
cilde (burun deliği kenarı, dudak çizgisi) serbest yüzey adımında kademeli olarak daha az
güvenilir. Aynı puanla, altı kişide önce / sonra:

| | Tüm yüz | Burun | Burun altı |
|---|---|---|---|
| Gizli cilt derinlik teriminde | 0,39 mm | 0,60 mm | 0,86 mm |
| Gizli cilt dışarıda | 0,36 mm | 0,44 mm | 0,48 mm |

Gerçek iPhone çekiminde tüm yüz puanı değişmedi, ama alttan bakınca görülen burun deliği
buruşması giderildi (`out/fsmview_check/nose_stages.png`: eski, ara, son).

### Gerçek fotoğraf ve ses (tek kişi, 10 klip)

iPhone 16 ön kamerayla çekilmiş üç selfie'den avatar üretildi (8,7 sn) ve on TTS
klibiyle konuşturuldu. Gerçek yüz şekli bilinmediği için benzerlik ölçülmedi; gözle
değerlendirme: kişi dokudan tanınıyor, kafa şekli büyük ölçüde şablonun.

Uygulamanın modelinin (`mel2blendshape`) bu on klipteki çıktısı, 2255 kare:

| Gözlem | Değer |
|---|---|
| `jawOpen` ham en yüksek değer | 0,29 (× 10 sonrası 2,9; ağırlık 1'i aşıyor) |
| `jawOpen` ortalaması, sessizlik / konuşma | 0,026 / 0,050 |
| `jawOpen` ile ses yüksekliği korelasyonu | klibe göre 0,10–0,40; en iyi kayma −5 ile +4 kare arasında değişiyor |
| `mouthPucker` ortalaması, sessizlik / konuşma | 0,32 / 0,33 (en yüksek 0,98) |
| Sesten bağımsız sabit değerler | `eyeSquint` 0,27 / 0,22, `browOuterUpLeft` 0,26 (sağ 0,14), `eyeLookUp` 0,24 |
| Hiç 0,02'yi geçmeyen kanal | 16 (`mouthClose`, `jawForward`, `cheekPuff` dahil) |

Aynı değerlerle sürülen referans rig ile üretilen avatar aynı ağız şekillerini
yapıyor; yani aktarım tutarlı, yukarıdaki gözlemler modelin çıktısına ve çarpana ait.

## Bilinen sınırlar

- **Benzerlik gerçek şekli bilinen veride ölçüldü** (sentetik kişiler ve FaceScape taramaları). Kendi çekimlerimizde
  sekiz kişi var, taramaları yok: orada derinliğe uzaklık ölçüldü ve sonuca gözle bakıldı ("Sekiz kişiyle iPhone çekimleri").
- **Yüzün içinde, cildin üstünde yatan tek tek saç telleri dokuya geçiyor** (başın saçı 7 Aralık'ta bölütleyicinin
  saç sınıfıyla ayıklandı, sakal ve kaş korunuyor; sekiz kişinin birinde ince bir tel kaldı); **doku çekim ışığını taşıyor**
  (bir yanı sıcak, öbür yanı soğuk ışık alan yüz öyle kalır); **baş dönükken açık ağzın köşesinde yan dişler parlak çıkıyor.**
- **Göz çevresi koyu çıkıyor:** Fotoğraftaki göz çukuru gölgesi ve kaşlar şablonun göz kapaklarına biniyor;
  avatarın gözleri fotoğraftakinden daha açık duruyor.
- **Doku birleşim izi:** Fotoğraftan gelen yüz ile düz ten rengi arasındaki sınır görülüyor; 7 Aralık'ta yalnızca
  saçın kestiği yerde (alın, şakak) yumuşatıldı. Kulaklar, boyun ve başın arkası düz renk.
- **Uygulamada denenmedi:** Oynatma Mac'te SceneKit ile yapıldı; iOS uygulamasının içinde çalıştırılmadı.
- **`tongueOut` yok (`ict`):** ICT-FaceKit bu şekli içermiyor; mevcut ses modeli de üretmiyor.
- **Yüz dışı düz renk (`ict`):** Şablonun cilt dokusu yok; baş, kulak ve boyun kişinin ortanca ten rengiyle boyanıyor.
- **Çocuk yüzleri denenmedi.**
- **Saç ve kaş:** Şablonun saç ve kaş kartları gizlenir; kaşlar dokuya fotoğraftan
  gelir, saç üretilmez (avatar keldir).
- **Rig denetimi dar:** 52 isim, NaN ve blendshape hareket miktarını denetler. Göz
  kapağı kapanması ve dudak birleşmesi yalnızca poz sayfasında gözle kontrol edildi.
- **Kötü girdi tespiti temel düzeyde:** Yüze benzeyen ama fotoğraf olmayan bir görüntü
  ya da farklı kişilere ait fotoğraflar reddedilmez.
- **GLB çıktısı yok:** Android için gereken GLB dışa aktarımı yazılmadı.
- **SceneKit görüntüsü (`male_base`):** Yüzeyli (faceted) gölgeleme şablonun kendisinde de var;
  SceneKit'in USD içe aktarımı normal vektörlerini almıyor. `ict` yolunda normaller dizilerle
  verildiği için bu sorun yok.
- **Denenip çıkarılan adım:** Ön fotoğrafı yan fotoğraflarla optik akışla eşleyip
  derinliği düzelten bir adım hatayı artırdı (3,0 → 4,3 mm); kamera pozlarını da
  birlikte düzeltmeden işe yaramıyor.

## iPhone'da Mac uygulamasının ekranı (21 Aralık 2026)

iPhone'daki avatar ekranı Mac uygulamasının yapısını taşır. İki uygulama aynı kart dosyalarını derler:

| Dosya (`ios-capture/Sources/Studio/`) | Ne yapar |
|---|---|
| `AvatarDriver.swift` | Her karede yüzü, başı, ışığı ve kamerayı ayarlar (iki uygulamanın çizim görünümü bunu çağırır) |
| `FaceInputs.swift`, `StudioModel.swift` | Kartların ayarladığı değerler |
| `MoodCard`, `HeadMotionCard`, `SceneCards`, `PerformanceCard`, `SpeechCard`, `WeightsCard`, `MeshPanel` | Kartlar ve ağ görünümü |
| `SpeechModel.swift`, `SceneLight.swift`, `Timings.swift` | Konuşma, sahne ışığı, üretim süreleri |

Uygulamalar arasında bilerek farklı olanlar: telefonda konuşma varsayılan olarak ortak C++ ile çalışır (Mac'te Core ML), avatar
çekimden yapılır (Mac'te videodan), saçın USDZ dosyası yoktur, akış seçeneği ve yüz filtreleri yalnız telefondadır.

**Ses çalarken duygu (25 Aralık 2026).** Telefonlarda avatarın üstünde, ses çubuğuyla aynı kutuda beş yüz ve şiddet (`UI/MoodStrip.swift`, Android'de `studio/MoodStrip.kt`). Ses
başlayınca açılır, bitince kapanır; ses yokken sağ alttaki yüz düğmesiyle açılır. Duygu artık kartta değil `StudioModel.feeling`'de durur, kart ile şerit hep aynı şeyi gösterir.
Şeritten seçilen duygu, kartın geçiş süresinin yarısında gelir (`Feeling.quickly`). `moodMarks` sesin hangi saniyesinden sonra hangi duygunun olduğunu tutar; ses çubuğu bunu renkle
gösterir, her yeni seste sıfırlanır. Konuşma videosu bunu henüz kullanmaz. Şiddet satırı yüzlerin üstündedir: duyguyla gelip gider, altta olsa yüzler parmağın altından kayardı.
Ortak kodda her duygu istendiği andaki geçiş hızını taşır (`control.cpp`, `Feeling::pace`); hız her karede yeniden okunurken yüz 0,4'e kadar atlıyordu. Denetim (kamerasız):
iPhone'da `-play <ses> -mute -moodat 2:happy,5:sad`, Android'de `--es speech <ses> --ef volume 0 --es moodat 2:happy,5:sad`; `tests/run.py --only moods`.

**Kartların sırası (25 Aralık 2026).** Telefonlarda ilk kart "Konuşma", ekran onunla açılır; gerisi Mac'in sırasında.

**TestFlight (25 Aralık 2026).** Uygulamanın kimliği `com.emrehan.avatar3d` (`com.emrehan.TrueDepthCapture` başka bir takıma kayıtlıydı). Telefonda eski kimlikli geliştirme
sürümü ayrı bir uygulama olarak durur; avatarları ondadır ve bu belgedeki `devicectl` komutları, `tools/ready_avatars.py` ile `tests/run.py --iphone` hâlâ onu kullanır. Simge `ios-capture/Assets.xcassets` (şablonun kafası, kimsenin yüzü değil), gizlilik bildirimi `PrivacyInfo.xcprivacy`, ayarlar
`project.yml`. Release derlemesinde `bench_fixture.pack` yoktur (gerçek bir kişinin yüz ölçümü); "Hız testi" düğmesi de o yüzden görünmez. Her yüklemede
`CURRENT_PROJECT_VERSION` bir artırılır. `xcodegen generate`ten sonra `LANG=en_US.UTF-8 pod install --no-repo-update` gerekir. Arşiv: Xcode'da Product → Archive.

**Uygulamayla gelen avatarlar (25 Aralık 2026).** Uygulamayı ilk kez açan, bir telefondaki avatarları aynı ad ve sırayla görür. `tools/ready_avatars.py <UDID>` onları
o telefondan `ios-capture/ReadyAvatars/` klasörüne alır (video, fotoğraf ve dosya yolu almaz; avatar başına 47 MB kadar); düzen değişince yeniden çalıştırılıp derlenir.
Uygulama her birini bir kez `Documents`'a kopyalar (`AvatarLibrary.bringReady`): silinen geri gelmez, telefonda zaten olan eklenmez. Android uygulaması da aynı klasörü paketler. **Klasör depoya girmez**
(gerçek kişilerin yüzleri); boşsa uygulama avatarsız açılır. İçindeki kişilerden dağıtım için izin alınmalı.

**Avatarlarım (25 Aralık 2026).** Ana ekrandaki "Düzenle" bir liste açar (`ArrangeAvatarsSheet.swift`, Android'de `ArrangeSheet.kt`): tutamaçla sıralama, ada dokunup
değiştirme. Ad `info.json`'da, sıra uygulamanın ayarlarında (`avatarOrder`; Android'de `order`) klasör adlarıyla durur; sırada olmayan (yeni) avatarlar başta çıkar.
iPhone'da `-arrange` listeyi açık başlatır.

Mac'te yapılan bir avatar telefona, `Documents/mac_<ad>/` altına (`avatar.job`un andığı dosyalar yeter, 40 MB kadar) `avatar/` klasörü ve `info.json` kopyalanarak konur. Kendi
sesleriniz `Documents/Sesler/` altına (`<ad>.wav`, varsa `<ad>.closures.json`) konur ve listenin başında çıkar:

```bash
xcrun devicectl device copy to --device <id> --domain-type appDataContainer --domain-identifier com.emrehan.TrueDepthCapture \
      --source <klasör> --destination Documents/mac_<ad>
# Kamera açılmadan, sessiz denetim: avatarı seç, karta git, klip çal, saniyede bir çizim hızını yaz
xcrun devicectl device process launch --console --terminate-existing --device <id> com.emrehan.TrueDepthCapture -- \
      -selectedAvatar mac_<ad> -open speak -card light -play 01_Chirp3-HD-Leda -mute -drawlog
```

**Telefonda 16 bitlik sayılar.** `matc -p mobile` ile derlenen malzemede işaretsiz sayılar 16 bittir. `eye.mat` ve `tear.mat`
pikselden piksele farkları çarpıyordu; sonuç da `1e-12` de sıfır oluyor, göz 0/0 ile düz renk çıkıyordu. Mac'te sayılar 32 bit
olduğundan görülmedi. Bu hesaplar (ve `mouth.mat`'taki dalgaların açıları) artık `highp`. Bir malzeme değişince telefonda da
çizdirip bakılmalı: `-thumbs <oturum>` resmi `tmp/draw_check.png`'ye yazar.

## Android'de Mac uygulamasının ekranı (21 Aralık 2026)

Android'deki avatar ekranı da aynı kartları gösterir (25 Aralık 2026'dan beri on: "Beden" eklendi). Android'de SwiftUI olmadığı için kartlar Kotlin ile yeniden
yazıldı; yüzü, başı, ışığı ve ağı hesaplayan kod üç uygulamada da aynı C++ dosyalarıdır. **Mac/iPhone kartında yapılan bir
değişiklik Android'de elle tekrarlanır.**

| Android (`android-app/app/src/main/java/com/emrehan/avatarproto/`) | Mac ve iPhone (`ios-capture/Sources/Studio/`) |
|---|---|
| `studio/AvatarDriver.kt` | `AvatarDriver.swift` |
| `studio/FaceInputs.kt`, `StudioModel.kt`, `SceneLight.kt`, `OrbitCamera.kt` | aynı adlar |
| `studio/BodyCard.kt` (kart ve çizimleri), `BodyGuide.kt` (eklemler, duruşlar, sözleri) | `BodyCard.swift` |
| `studio/Scenes.kt` (sahneler, mekân dosyaları, kameranın uzaklığı) | `AvatarScene.swift` |
| `studio/MoodCard.kt` (duygu, konuşurken baş), `SceneCards.kt` (sahne, ışık, baş) | `MoodCard`, `HeadMotionCard`, `SceneCards` |
| `studio/SpeechCards.kt` (performans, konuşma, blendshape), `MeshPanel.kt` | `PerformanceCard`, `SpeechCard`, `WeightsCard`, `MeshPanel` |
| `studio/SpeechModel.kt`, `PerformanceModel.kt`, `Parts.kt` | `SpeechModel`, `PerformanceModel`, `StudioParts` |
| `SpeakingScreen.kt`, `DetailsSheet.kt`, `MakingTimings.kt` | `UI/SpeakingScreen`, `UI/AvatarDetailsSheet`, `Timings` |

Bilerek farklı olanlar: Core ML Android'de çalışmadığı için konuşma yalnız ortak C++ iledir; "Klasörü göster" düğmesi yoktur
(Android uygulama klasörünü dosya uygulamalarına kapatır), video paylaşılınca galeriye de kopyalanır. "Ses dosyası aç…" WAV dışındaki
sesleri (m4a, mp3) WAV'a çevirir. Mac'in dişe ve dudak açıklığına bakan canlı yüz düzeltmeleri iki telefonda da yoktur.

```bash
P=com.emrehan.avatarproto; F=/sdcard/Android/data/$P/files
adb shell "am start -S -n $P/.MainActivity --ei speak 1 --es card light"                       # avatar ekranı, bir karta git
adb shell "am start -S -n $P/.MainActivity --es speech roger --ef volume 0 --ez wide true"     # sessiz konuş, tam ekran
# Mac'te yapılan avatar: klasörü uygulama açmalı (adb'nin açtığını uygulama okuyamaz), sonra dosyalar itilir
adb shell "am start -S -n $P/.MainActivity --es import mac_<ad>"
adb push <avatar>/avatar/. $F/mac_<ad>/avatar/ && adb push <avatar>/info.json <avatar>/timings.json $F/mac_<ad>/
adb push <ad>.wav <ad>.closures.json $F/Sesler/                                                # kendi sesleriniz
```

Gradle'ın dosya izlemesi bu klasördeki değişiklikleri kaçırabiliyor: derleme başarılı görünüp eski kodu ve eksik malzemeyi paketledi
(saç modeli çizilmedi). `./gradlew --no-watch-fs :app:assembleDebug` ile derlenmeli.

## 3B model telefonda: kendi yöntemimiz (21 Aralık 2026)

Mac'in videodan avatar akışı kafanın 3B modelini Apple'ın Object Capture'ına kurduruyor. Bu, iPhone 13'te (iOS 26.2.1,
`PhotogrammetrySession.isSupported` = false, telefonda denendi) ve Android'de yok; destekleyen iPhone'larda da SDK yalnız `reduced`
ayrıntıyı veriyor. Yerine kütüphanesiz ortak C++ yazıldı (`core/include/avatar_core_scan.h`):

| Adım | Dosya | Ne yapar |
|---|---|---|
| Kameralar | `core/src/head_cameras.cpp` | MediaPipe noktalarından ilk tahmin (`avc_fit`), sonra ciltteki küçük yamaları kareler arasında arayıp kameraları, noktaları ve merceği birlikte çözer |
| Yüzey | `core/src/head_scan.cpp` | Her karede piksel başına derinlik (PatchMatch), karelerin birbirini doğrulaması, tek ızgarada birleştirme |

Tek kişide, tek videoda (IMG_1221) denendi:

- 48 karenin 47'si yerleşti, yamalar 0,53 piksel içinde tutuşuyor (Mac'te 0,9 sn, Galaxy A56'da 3,7 sn).
- Yüz, kulak ve boyunda yüzey Object Capture'ınkinden ortanca 1,7 mm, %90'ı 4,7 mm içinde (biri ötekine oturtulduktan sonra).
- Modelden `tools/avatar_from_video.py` ile yapılan saçsız avatar, Mac'in avatarından yüzün önünde ortanca 0,8 mm, yüz parçasının
  tamamında 2,0 mm farklı.
- Yüzeyin süresi: 47 kare tam ayarla Mac'te 36 sn, Galaxy A56'da 174 sn. 22 kare hafif ayarla Mac'te 8 sn, Galaxy A56'da 28 sn; ciltte 38 karelik sonuçtan ortanca 0,8 mm sapıyor.
- Çenenin havaya kaldırıldığı kareler yüzeye alınmıyor: boyun bükülünce kafayla tek katı cisim olmuyor ve boynun önü yırtılıyor.

### Telefonlarda (21 Aralık 2026)

Yöntemin tamamı ortak C++'ta (`core/include/avatar_core_make.h`, `core/src/head_make.cpp`) ve iki uygulama avatarı artık bununla yapıyor
(`HeadMaker.swift`, `HeadMaker.kt`). Ara 3B modelin dokusu yok: gerçek kareler doğrudan kullanılıyor.

| Adım | Ne yapar |
|---|---|
| Video inceleme | saniyede 10 küçük kare: yüz nerede, nereye bakıyor, ne kadar keskin |
| Kare seçme | `avc_film_choose_round`: ön ve ±35° için en iyisi, çevresine başka yönlerin en keskinleri; 48 kare, ağız kapalı |
| Kameralar | `avc_scan_find_cameras`; mercek bilinmiyorsa o da buradan |
| Yüzey | 24 kareden, yarı boyda, hafif ayar (4 komşu, 2 geçiş, pencere 4, ızgara 170) |
| Şekil | gerçek karelere oturtma (yüzey derinlik olarak), sonra `tools/avatar_from_video.py` adımları: kulaklar, yüzün yanları, boyun, çene altı |
| Doku | ön, ±35°, ±60° ve alttan kareler; ulaşılmayan yerin tonu yanındaki deriden; her kulağın rengi onu en iyi gören tek kareden; iris gözün en açık olduğu kareden |

Mac'ten farkları: kafatası saçın yüzeyinden bir şey öğrenmiyor (saçsız avatarda çukur ve tümsek yapıyordu), kaş üstünde saça 6 mm'den yakın deri fotoğraftan alınmıyor (alında saç izi kalıyordu).
Diş ölçümü ve dinlenme hâlindeki göz kapağı ölçümü yok; saç 22 Aralık'ta eklendi (aşağıda). Yöntem bir videoda tutmazsa eski üç kareli yol (`VideoFrames.choose`) devreye girer.

**Mac'in avatarından uzaklık** (aynı beş video, telefonda yapılanlar, ortanca mm; önce boyut sabit tutularak yüzün önü çakıştırılıyor):

| Video | iPhone 13: yüzün önü / yüz parçası | Galaxy A56: yüzün önü / yüz parçası |
|---|---|---|
| IMG_1183 | 0,94 / 1,37 | 0,77 / 1,34 |
| IMG_1217 | 0,53 / 1,49 | 0,54 / 1,47 |
| IMG_1220 | 0,90 / 1,34 | 0,98 / 1,31 |
| IMG_1221 | 0,77 / 1,89 | 0,80 / 2,00 |
| IMG_1222 | 0,67 / 1,44 | 0,67 / 1,55 |

Aynı günün üç kareli avatarı IMG_1221'de 1,35 / 2,79 idi. Yüz ölçülen yüzeyden 0,23–0,30 mm, kulaklar 0,6–1,1 mm uzakta.

**Süre** (uygulamaların kendi süreleri, beş video art arda):

| | iPhone 13 | Galaxy A56 |
|---|---|---|
| Avatarın tamamı | 53 sn; ısındıkça 93 sn'ye çıkıyor | 89–106 sn |
| En uzun adım: yüzey | 16–42 sn | 25–30 sn |

**Yol boyunca bulunanlar**
- Kamera bulma ilk turda çeyrek boyda arıyordu; yüzün oynadığı ve ışığın değiştiği videoda (IMG_1222) kameralar kayıyor, seçilen 40 karenin 15'i atılıyordu (iPhone'da yöntem hiç tutmadı). Yarım boyda geniş aramayla
  başlayınca ve düşen kareler en yakın yerleşmiş karenin düzeltmesiyle geri çağrılınca beş videoda 43–48 kare yerleşiyor. Object Capture'ın kameralarından 0,7–1,3° ve 3–6 mm uzakta.
  Aramayı seyreltmek süreyi yarılıyor ama aynı videoda sapmayı 1,0°'den 1,8°'ye çıkarıyor; yapılmadı.
- Başın arkasının dokusu ikinci karede (u 1–2) duruyor; bu unutulunca boyunda renk çizgisi kalıyordu.
- Göz yuvası, deriyle birlikte oynatılınca göz küresinin önünde koyu lekeler olarak görünüyordu; artık sabit.
- Çenenin alt kenarı ışığa bakmadığı için karelerde karanlık; olduğu gibi deriye işlenince IMG_1183'te sakal boyunca kara bir şerit oluyordu. Artık o kenar, aynı yöndeki 12–28 mm yukarının aydınlığına göre açılıyor
  (`Making::lift_jaw`, en çok 3,2 kat); renk de oradan geliyor, çünkü karanlıktaki renk gürültüsü mor ve yeşil çıkıyordu. En karanlık yönde kenarın üstüne oranı 0,29'dan 0,55'e çıktı; diğer dört kişide 0,58–0,69'dan 0,66–0,73'e.
- Boyun ve omuz dokusu alından alınıyor; kırışık ya da dar alında 9 mm'lik temiz parça 20'den az bulununca hiç serilmiyordu (IMG_1183). Artık vazgeçmeden önce kenara daha yakın ve daha küçük parçalar deneniyor (`grain_source`).
- Galaxy A56'da kare başına yeni bir video çözücüsü açmak (üçü aynı anda) telefonun çözücü servisini kilitledi; hiçbir uygulama video açamadı, telefon yeniden başlatıldı. Artık tek çözücü
  baştan sona gidiyor (`VideoReader.readParts`); servis 8 sn yanıt vermezse uygulama bunu söylüyor.

### Saç (22 Aralık 2026)

Mac'in saç adımları (`tools/hair_from_capture.py`, `tools/join_hair.py`) ortak C++'a yazıldı ve Object Capture'ın modeli yerine kendi yüzeyimize uygulanıyor. İki uygulamada ayrı bir adım (`AVC_MAKE_HAIR`).

| Adım | Dosya | Ne yapar |
|---|---|---|
| Tepe kareleri | `film.cpp`, `avc_film_choose_top` | başın öne eğildiği, çoğu zaman yüzün bulunamadığı en çok 40 kare |
| Eğik karelerin kamerası | `head_track.cpp` | saçtaki ve ciltteki ayrıntıyla kareden kareye zincirleme |
| Ön parça | `head_hair.cpp`, `make_piece` | başın dik olduğu yüzeyden saçı ayırır, rengini gerçek karelerden alır |
| Kafa derisi | `paint_scalp` | kısa saçı derinin üstüne işler |
| Tepe ve arka | `join` | tepeyi eğik karelerden, hiç görünmeyen arkayı yanlardaki saçın renginden ve telinden tamamlar |

Eğik kare yoksa ya da kameraları bulunamazsa (en az 6 gerekiyor) tepe de yanlardan tamamlanır; IMG_1217'de böyle.

**Telefonlarda ilk turda on avatarın ikisinde başın arkası keldi** (iPhone'da IMG_1220, Galaxy'de IMG_1222). `join`, saçın yanlarda nereye indiğini kulağın arkasındaki saçtan ölçüyor, bulamayınca vazgeçiyordu;
ön parça ise çoğu zaman kulak hizasında bitiyor. Ölçü beş videoda 0 ile 0,92 arasında oynuyordu, kulağın yeri ise hep aynı (üstü 0,66–0,68, ortası 0,74–0,78). Artık saç çizgisi kulağın üstü ile ortası arasında tutuluyor.
Çizginin altındaki, kulak arkasındaki parçalar (yaka, duvar ve saç karışımı) atılıyor (`under_nape`). `tests/run.py` "whole video" denetimleri tepeyi eğik kareli ve eğik karesiz iki videoda da arıyor.

| Avatarın tamamı | iPhone 13 | Galaxy A56 |
|---|---|---|
| Saçlı, beş video art arda | 95–126 sn | 144–201 sn (telefon ısınmış, ısı düzeyi 3) |

Yerleşen eğik kare: iPhone 18–29, Galaxy 20–34 (IMG_1217 dışında). Karşılaştırma: `out/telefon_sac/mac_iphone_galaxy.png`, konuşan video `out/telefon_sac/iphone_IMG_1221_sacli.mp4` (yüzler var, repoya girmez).
Kalan kusurlar: teller Mac'inkinden bulanık, IMG_1222'de tepe biraz sivri, IMG_1220'de kulak memesinin altında küçük bir parça. Uzun saç denenmedi; kod uzun saçta tepeyi ve arkayı tamamlamıyor.

```bash
./core/build.sh
.venv/bin/python tools/film_frames.py <video> out/film/<ad>.pack                  # telefonların seçeceği kareler
core/build/make_cli assets/core/template_ict.pack out/film/<ad>.pack assets/core/render_ict <avatar klasörü>
.venv/bin/python tests/run.py --only "whole video"
```

Yalnız Mac'te, adımları ayrı ayrı denemek için:

```bash
./core/build.sh; W=<avatar klasörü>/work; O=<çıktı>
.venv/bin/python tools/scan_frames.py $W $O/fr.pack 48 1
core/build/cameras_cli assets/core/template_ict.pack $O/fr.pack $O/cam.pack
.venv/bin/python tools/scan_model.py $O/fr.pack $O/cam.pack $O/oc $W
.venv/bin/python tools/avatar_from_video.py $O/oc --frames $W/frames --out $O/avatar
```

### Bellek (22 Aralık 2026)

iPhone 13'te avatar yapılırken iOS uygulamayı kapattı: `exceeded mem limit: ActiveHard 2098 MB (fatal)`. Kod hatası değil, uygulama başına bellek sınırı.

| Nerede | Eskiden | Şimdi |
|---|---|---|
| Kareler (`head_common.h`, `Frame`) | 80 kadar kare tam boyda, kare başına 10 MB | tam boyda yalnız başın çevresi; yarım boy resim bütün (`avc_maker_add`) |
| Kamera arama (`head_cameras.cpp`) | karelerin gri kopyaları ondalıklı, 0,46 GB | bakılan pencere karenin baytlarından o anda çıkarılıyor |
| Sıra (`HeadMaker.swift`, `HeadMaker.kt`) | hazır kareler, her biri 58 MB, sınırsız birikebiliyordu | her kol karesini hemen veriyor; `avc_maker_add` birden çok koldan, her sırayla çağrılabiliyor |
| Cilt dokusu (`texture.cpp`) | altı fotoğrafın bütün tabloları sona kadar duruyordu | her fotoğraftan yalnız görülen noktalar tutuluyor, işi biten tablo hemen bırakılıyor |

| En yüksek bellek | Önce | Sonra |
|---|---|---|
| Galaxy A56, bütün iş (RSS) | 2179 MB | 1719 MB |
| iPhone 13, ilk 60 sn (footprint) | 1,72 GB | 0,90 GB |
| iPhone 13, bütün iş, cilt dokusu düzeltilmeden | – | 1,48 GB |
| iPhone 16, bütün iş, ana ekrandan başlayıp galeriden video (ana ekran sahnesi düzeltmesinden önce / sonra) | 1710 MB | 1362 MB |

**Ana ekranın arkada kalan sahnesi** (`AvatarScene.swift`, `AvatarMetalView.rebuild`): ekrandan çıkarılan görünüm bir kez daha `layoutSubviews` alıyor, motorunu yeniden kuruyordu. `CADisplayLink` görünümü tuttuğu için bu motor bir daha bırakılmıyor,
yeni avatar yapılırken 380 MB kadar yer tutuyordu. Artık yalnız pencerede olan görünüm motor kuruyor. Önceki iPhone 13 ölçümlerinde görünmüyordu, çünkü komutla başlatılınca ana ekran avatarı hiç çizmiyor. Android'de yok: yüzey yoksa kurulmuyor.

Galaxy ile iPhone'un ölçüsü aynı şey değil: RSS paylaşılan sayfaları da sayar.
Avatar değişmedi: beş videoda `make_cli` çıktısının geometrisi, dokuları, saçı ve irisi eski kodunkiyle bayt bayt aynı. Başın çevresinde bırakılan pay (`ROOM`, 48 yarım boy piksel) bunun için: 24 ile avatar biraz değişiyordu.
Kapanma yeniden üretilemedi. Olası açıklama: iPhone 13'te eski kodun 1,72 GB'ı ile arkada kalan sahnenin 0,38 GB'ı birlikte sınıra denk geliyor; ikisi birlikte ölçülmedi.

iPhone 16 bu Mac'te yalnız HubX takımının profilinde kayıtlı; proje ayarı değişmeden, takım komutta veriliyor:

```bash
xcodebuild -workspace ios-capture/TrueDepthCapture.xcworkspace -scheme TrueDepthCapture -configuration Release -destination "id=<UDID>" DEVELOPMENT_TEAM=7JXU9MADZD PRODUCT_BUNDLE_IDENTIFIER=com.emrehan.TrueDepthCapture build   # telefondaki geliştirme sürümü
```

### Mac'in bütün adımları (22 Aralık 2026)

Telefonlar Mac'in attığı adımların kısaltılmışını atıyordu. Artık aynılarını atıyorlar; ölçü, IMG_1220'nin Mac'teki avatarı.
Object Capture iPhone 16'da (iOS, A18) da yok: `PhotogrammetrySession.isSupported` = false, telefonda denendi. Yüzey bu yüzden kendi yöntemimizle.

| Adım | Eskiden telefonda | Şimdi |
|---|---|---|
| Yüzey | 24 kare, ızgara 170, hafif ayar | 48 kareye kadar, ızgara 256, tam ayar (`surface_views`, `surface_grid`, `thorough`) |
| Saçın ışığı | karelerdeki gibi | cildin düzeltmesiyle, yer yer (`light_by_place`); üç renge tek kazanç (`even_light`) |
| Saçın tonu | – | pencerenin maviliği saçın kendi tonuna çekiliyor (`learn_tone`, `toned`) |
| Favori ve saç çizgisi | cildin rengi kalıyordu | karenin kendi resmi, daha koyu olduğu yerde (`paint_scalp`) |
| Göz kapağı | – | açıklık videodan (`avc_maker_add`'in `eyes`'ı, `avc_maker_add_look`), avatarınkiyle karşılaştırılıp `rest eyeBlink…` satırı |
| Dişler | – | konuşulan karelerden (`avc_maker_add_teeth`), en az 5 kare; `teeth` satırı |

Mac'te olup telefonda hâlâ olmayan: 48'den çok kare ve kafatasının seyrek saçtan öğrenilmesi.

**Kulak arkası.** Kulağın gölgesi saç kadar koyu; `paint_scalp` onu saç diye boyuyor, sağ kulağın arkasında siyah bir şerit oluyordu. Kulağın arkasında ve memesinin altında artık boyanmıyor; daha geride boya, saç ağının bittiği
kulak ortasında kesiliyor. Kulağın üstünden inen saça dokunulmuyor.

**Saçın üçgenleri** (`thin`). Tam ayarlı yüzeyden saça 107 bin üçgen düşüyordu. Çizici, baş döndükçe saçın bütün noktalarını işlemcide taşıyıp yeniden yolluyor, bu yüzden çizim yavaşlıyordu. Doku çizilmeden önce, şeklin en az
bozulduğu köşeler komşusuna katlanarak 36 bine iniliyor. Kalan köşeler yüzeyin kendi köşeleri olduğu için sonraki adımlar aynı. Üçgen başına düşen piksel de artıyor.

**Yüzeyin süresi** (`Stereo::price`). Döngüler derleyicinin dört örneği birden işleyebileceği biçimde yazıldı; bir düzlem eldekinden kötü olduğu belli olunca hesap kesiliyor. Avatarın köşeleri eskisinden ortanca 0,02 mm, %95'i 0,16 mm içinde.
Mac'te 33 sn'den 15 sn'ye indi. Isınmış Galaxy'de kazanç küçük (201 → 185 sn).

| IMG_1220 | iPhone 16 | Galaxy A56 (ısınmış, 38–39 °C) |
|---|---|---|
| Mac'in avatarından uzaklık: yüzün önü / yüz parçası | 0,70 / 1,19 mm | 0,82 / 1,32 mm |
| Aynısı hafif ayarla (iPhone 13 / Galaxy A56) | 0,90 / 1,34 mm | 0,98 / 1,31 mm |
| Göz bebekleri arası (Mac 63,5 mm) | 62,3 mm | 62,6 mm |
| Avatarın tamamı | 157 sn (hızlandırmadan önce 240) | 446 sn |
| Yüzey / saç adımı | 63 / 63 sn | 185 / 171 sn |
| Çizim, 107 bin → 36 bin saç üçgeni | 53 → 57 kare/sn (25 sn, ekran 60 Hz) | 23–28 → 29–33 kare/sn |

Saç adımının süresinin çoğu, tepe için ölçülen ikinci yüzey. Bellek: Galaxy A56'da tepe 2002 MB (RSS, hızlandırmadan önceki koşu). iPhone 16'da ölçülemedi, Instruments kaydı takıldı; iş kapanmadan bitti.
iPhone'da `-process` işi artık açılıştan sonra yapıyor: açılışın içinde 20 saniyeyi geçince iOS uygulamayı kapatıyordu (0x8BADF00D).

Karşılaştırma `out/telefon_mac/IMG_1220_mac_iphone16.{jpg,mp4}` (yüz var, repoya girmez).

## Videoyla çekim (21 Aralık 2026)

Telefonlar artık fotoğraf değil video alıyor: ya uygulamada yönlendirmeli çekiliyor ya da galeriden seçiliyor. Kullanıcının
isteği: "Artık kullanıcıdan foto almak yerine video alıyoruz." Mac'e hiçbir şey gitmiyor.

**Akış:** ana ekran → "Yeni avatar" → ne çekileceğini ve iyi çekimin ipuçlarını anlatan ekran → "Videoyu çek" ya da "Galeriden
video seç" → avatar.

**Yönlendirme** ortak C++'ta (`core/include/avatar_core_film.h`, `core/src/film.cpp`); iki uygulama aynı kuralı kullanır, yazılar da oradan gelir.

| Bölüm | Ne isteniyor | Ne zaman biter |
|---|---|---|
| Önden | düz bakmak, ağız kapalı | toplam 1,2 sn |
| Bir yan, öbür yan | başı yavaşça çevirmek | 40° görülünce (ya da 36°'den sonra yüz noktaları kaybolunca) ve yoldaki açıların %83'ü saniyede 50°'den yavaş geçilince |
| Alttan | telefonu indirmek, baş dik | kamera öndekinden 18–42° aşağıdayken 1 sn |
| Tepeden | telefon göz hizasındayken başı öne eğmek | baş öndekinden 22°'den çok eğikken (ya da yüz eğilirken kaybolunca) toplam 4,5 sn |
| Dişler | dişler değerken gülümsemek | dudak arası göz bebeği uzaklığının 0,15'i, 1,8 sn |

- Halkanın üst yarısındaki her çizgi başın bir açısıdır; o açı yeterince yavaş geçilince yeşile döner. Alt yarı "alttan", "tepeden" ve "dişler" bölümlerinde dolar.
- Bir bölüm 12 sn'yi aşarsa "Bu bölümü geç" çıkar; iki yan bittikten sonra "Burada bitir" vardır. En uzun çekim 2 dk. Ses kaydedilmez.
- "Tepeden" 22 Aralık'ta saçla birlikte eklendi. Eğilen başta yüz noktaları kaybolur; son görülen yüz öne eğiliyorsa rehber bunu eğilme sayar. Kişi o sırada ekranı göremez, bölümün bittiğini titreşim ve kısa bir ses haber verir.
- Çekim başlayınca pozlama ve beyaz ayarı kilitlenir. Işık azsa ekran uyarır.
- Kayıt 1920×1080: iPhone 13'te 60 kare/sn (HEVC), Galaxy A56'da 30 (ön kamerası daha hızlısını vermiyor, H.264), 24 Mbit/sn.

Sınırlar daha önce elle çekilmiş beş videodan ölçüldü (IMG_1183, 1217, 1220, 1221, 1222): yüz noktaları 50–65°'ye kadar bulunuyor, baş
çoğunlukla saniyede 10°, en çok 25–45° dönüyor. Yönlendirme bu videoların dördünde, kimse yönlendirilmemişken bile önü ve iki yanı 11–13 sn'de topladı (IMG_1183'te 26 sn).
Beşincisinde (IMG_1220) bir yanda takıldı: o çekimde yüz karenin kenarında.

**Videodan avatara.** Kendi 3B yöntemimizle, bütün videodan ("3B model telefonda" bölümü). O tutmazsa videonun üç karesinden, fotoğraf yolunun kalanıyla (`VideoFrames.choose`): ön ve ±35° için en keskin,
gözü açık ve ağzı kapalı anlar (yüzün yarım saniye kesintisiz göründüğü anlardan, yan kareler öne zamanca yakın olsun diye tartılarak). Bu üç kareli yolda saç eklenmez. Video oturumun `video/` klasöründe `film.json` ile durur;
yöntem değişince avatar aynı videodan yeniden yapılabilir.

**Mercek.** Uygulamada çekilen videonun odak uzaklığını kamera söyler. Galeriden gelen videonunkini, kendi 3B yöntemimizin kamera bulma adımı
bulur (üç kareli yolda `avc_scan_find_focal`, 36 küçük kare; tutmazsa karelerin üçte biri çıkarılarak üç kez daha denenir). Aynı videoda tam boy karelerle bulunandan %5–9 sapabiliyor. Bulunamazsa uzun kenarın 0,92'si alınır.

**Ölçülen, üç kareli yolla** (40 sn'lik deneme videosu; uygulamanın kendi süreleri):

| | iPhone 13 | Galaxy A56 |
|---|---|---|
| Videoyu tarama | 5,3 sn | 14 sn |
| Merceği bulma (yalnız galeri videosu) | 3,4 sn | 2,8 sn |
| En iyi kareleri seçme | 1,3 sn | 2,6 sn |
| Avatarın tamamı | 16,9 sn | 47 sn |

Galaxy'de tarama ilk hâliyle 55 sn'ydi; dört kola bölünüp hızlı çekirdeklere verildi. Kalanın yarısı yüzey normalleri (9,5 sn) ve doku (7,8 sn); telefon bu ölçümde ılıktı.

**Yol boyunca bulunanlar**
- iPhone uygulamasında ortak C++'ın hataları yakalanmıyordu: bağlanan kütüphanelerden biri `std::exception` türünün ikinci bir kopyasını getiriyor, `catch (const std::exception&)`
  sistemin hatalarını tanımıyor ve uygulama kapanıyordu. Artık her yerde `catch (...)` ve `core/src/caught.h` var.
- Galaxy A56'nın video çözücüsü işlemcinin okuyabileceği kare vermiyor (`ImageReader` çöküyor, yüzeysiz çözme başarısız). Kareler ekran kartından geçirilip okunuyor (`VideoReader.Canvas`).
- HDR video (iPhone kamerasının varsayılanı) iki telefonda da olağan renklere indiriliyor; sonuç aynı sahnenin HDR olmayanından biraz koyu. Yapma bir HLG videoyla denendi.

**Denenen ve denenmeyen.** Ekranlar ve kayıt, kameranın yerine IMG_1222'den kurulmuş bir video oynatılarak iki telefonda uçtan uca denendi. Galeriden seçme Galaxy'de dokunularak denendi.
Gerçek kamerayla bilerek yapılmış bir çekim denenmedi. (Galaxy'de çekim ekranı bir kez yanlışlıkla gerçek kamerayla açıldı: önizleme ve yönlendirme çalıştı, kayıt yapılmadı.) "Dişler" bölümü yalnız uydurma ölçümlerle
sınandı: eldeki videoların hiçbirinde öne bakan bir gülümseme yok. iPhone'da galeri düğmesi denenmedi; aynı kodun gerisi (`-bring`, `-open video`) denendi.

**Mac'te kullanılan videolar telefonda (21 Aralık).** Kullanıcının isteğiyle IMG_1183, 1217, 1220, 1221 ve 1222 iki telefonun galerisine kondu ve avatarları telefonlarda yapıldı
(Galaxy'de galeriden seçilerek). Yan yana resim: `out/video_cekimi/mac_iphone_galaxy.png` (yüzler var, repoya girmez).

| | iPhone 13 | Galaxy A56 |
|---|---|---|
| 44–78 sn'lik videodan avatar | 20–25 sn (biri 33) | 50–62 sn |
| Telefon ısınınca | 63–66 sn'ye kadar | ölçülmedi |

Beşi de Mac'in saçsız hâline gözle yakın; ölçülmedi. Gözle görülen farklar: ense ve kulak arkası telefonda düz ten, IMG_1220 ve 1221'in alnında saç izi. Bu denemenin bulduğu ve düzelttiği hatalar:
- IMG_1220'de ön kare olarak başın öne eğildiği an seçiliyordu; yüz noktaları orada bir an yanlış bulunmuştu. `avc_film_steady` böyle anları eler.
- Mercek için seçilen kareler bazı videolarda iki karede kalıyordu.
- Galaxy'de MediaPipe model dosyasını her yüklemede yeniden yazıyor; o sırada başka bir kol okuyorsa uygulama kapanıyordu. Modeller artık bellekten veriliyor (`Models.kt`).
- Galaxy saniyede 60 karelik videoyu yavaş çözüyordu; başka karelerin dayanmadığı kareler artık çözülmüyor (tarama 29 → 13 sn, yalnız H.264).

```
# iPhone: kameranın yerine Documents'taki bir video; -filmgo dokunmadan başlatır ve avatara geçer
... com.emrehan.TrueDepthCapture -- -open capture -filmtest film_test.mp4 -filmgo
... -- -open video <dosya>   # Documents'taki videodan avatar;  -open gallery <dosya> ...: videoları telefonun galerisine koyar
... -- -bring <dosya>     # videodan oturum (galeriden seçilmiş gibi);  -film <oturum>: yalnız kare seçimi ve süreleri
# Android (dosya uygulama klasöründe)
adb shell "am start -S -n com.emrehan.avatarproto/.MainActivity --ei capture 1 --es filmtest film_test.mp4 --ez filmgo true"
adb shell "am start -S -n com.emrehan.avatarproto/.MainActivity --es bring film.mp4"
# Mac: yönlendirme önceden çekilmiş bir videoya ne derdi
core/build/film_cli readings.pack
.venv/bin/python tests/run.py --only filming
```

**`-open capture` (iPhone) ve `--ei capture 1` (Android) `filmtest` verilmezse kamerayı açar.** Eski `-guidecheck` ve `--es guidetest` anahtarları kalktı.

## Beden (23 Aralık 2026)

Kafanın altına varsayılan bir beden: eller, tişört, kot ve spor ayakkabı. Beden ve eller MakeHuman'dan (CC0); giysiler ve
hareketler burada, Blender'la yapıldı. İlk beden (Microsoft Rocketbox) artık kullanılmıyor.

```bash
.venv/bin/python tools/body_template.py        # şablonun boynu ve omuzları: out/body_template.npy
B="nice /Applications/Blender.app/Contents/MacOS/Blender -b --factory-startup --disable-autoexec -P"
${=B} tools/body/base.py                       # beden ve eller (assets/makehuman/)
${=B} tools/body/shoes.py                      # ayakkabılar
sh tools/body/clothes.sh                       # tişört ve kotun kumaş hesabı, her duruş için kıvrımları; yaklaşık 4 dk
${=B} tools/body/mesh.py                       # hepsi bir araya
.venv/bin/python tools/body/dress.py           # dokular ve dosyalar: assets/core/body/ (41 MB); --quick sıkıştırmadan
${=B} tools/body/moves.py                      # hareketler: moves.txt, moves.u8 (1 MB) ve out/body_blend/moves.blend; 5 sn
.venv/bin/python -I tools/body/recorded.py --fetch   # yürüyüş kaydı: walk.txt, walk.u8 (3 MB); --fetch yalnız ilk sefer (25 MB indirir); 10 sn
.venv/bin/python -I tools/body/talking.py --fetch    # durma ve konuşma kaydı: stand.txt, stand.u8 (2 MB); --fetch yalnız ilk sefer (92 MB); 7 sn
.venv/bin/python tools/body_video.py out/mac_app/avatars/IMG_1220_20261216_112647 out/body/tur.mp4 --tour loft,kafe,sokak,iskele,galeri
```

- **Kontroller.** `body.txt` 81 adlı kontrol taşır (`elbowBendLeft`, `backTurn`, `moveUp`…). Ağırlık −1 ile 1 arasında, 0 rahat
  duruş. `Renderer::setBodyWeights` yüzdeki `setWeights`'in karşılığıdır; iş dosyasında `pose <kontrol> <ağırlık> …`.
- **Parmaklar.** Her parmağın dört kontrolü var, iki elde 40: `indexClose` (bütün boğumlar), `indexBend` (kök boğum), `indexCurl` (uç
  boğumlar), `indexSide` (yana); başparmakta `Close`, `Across`, `Forward`, `Curl`. Biri oynarken ötekiler yerinden kımıldamaz.
- **Giysiler** (`garments.py`, `cloth.cpp`). Tişört ve kot parçalardan dikilir ve bedenin üzerine hesapla düşürülür. Blender'ın kendi kumaş
  hesabı dikişlerde yırttığı için hesap `cloth.cpp`'de. Her duruşta (kol kalkık, diz bükük…) yeniden hesaplanan kumaş
  32 kıvrım şekli olarak saklanır ve o eklemin ağırlığıyla açılır.
- **Kumaş** (`filament_renderer/cloth.h`, 25 Aralık 2026). Kıvrımlar kumaşın dururken nasıl yattığını söyler; bunun üzerine tişört ve paçalar yaklaşık 2000 düğümle
  her karede hesaplanır: yerine yayla bağlıdır (etekte gevşek, omuzda sıkı), komşusundan fazla uzaklaşamaz, bedene, ellere, kollara ve ayakkabıya giremez.
  Ayakkabının ve bağcıkların doldurduğu hacim yüklenirken 4 mm'lik bir ızgaraya çıkarılır. Bir eklemin kıvrım şekilleri arasında ağırlık düz geçer (`Body::folded`).
- **Kolların yeri** (`filament_renderer/arm_room.h`). Hangi hareket ya da elle verilen değer olursa olsun el ve ön kol kumaşın 7 mm dışında tutulur; gereken açı omuzdan verilir.
- **Kumaşın iç içe geçmesi.** Kot, tişörtün altında kalan yerinde gözden 5 cm'ye kadar geri itilir (`materials/body.mat`).
- **Yerleştirme** (`filament_renderer/body.h`, `fit`). Beden, kişinin boynuna ve omuzlarına göre taşınıp ölçeklenir. Ellerin rengi kafanın cildinden alınır.
- **Görünüm.** İş dosyasında `body <klasör>` ve `shot face|half|whole [kat]`. `body` satırı yoksa çizim eskisiyle aynıdır.
- **Mac uygulaması.** "Beden" kartı (`ios-capture/Sources/Studio/BodyCard.swift`): eklemler, elin çiziminden seçilen parmaklar, sekiz el
  duruşu, altı beden duruşu, hareketler. iPhone'da (24 Aralık 2026) ve Android'de (25 Aralık 2026) de var;
  telefonlarda yürüyüş ve zıplama düğmeleri yok.

### Hareketler

Yürüyüş, durma ve konuşma gerçek insanların kaydından gelir (`tools/body/recorded.py`, `tools/body/talking.py`); zıplama ve adlı jestler `tools/body/moves.py`'de
anahtar karelerle elle yazıldı. `filament_renderer/body_moves.h` dosyaları okur, `body_motion.h` üst üste bindirir:

- **Konuşma kaydı** (25 Aralık 2026). [BEAT](https://pantomatrix.github.io/BEAT), Haiyang Liu ve diğerleri, Apache 2.0 (18 Kasım 2026'ya kadar ticari kullanıma kapalıydı; eski
  listelerde hâlâ öyle geçiyor). Lisans metni `stand_license.txt` olarak kayıtla birlikte uygulamalara da girer.
  - 3 numaralı konuşmacının ayakları hiç oynamadan konuştuğu 236 saniye ile elleri aşağıda dinlediği 17 saniye. Altı konuşmacı karşılaştırıldı; ötekiler ellerini hep göğsünde tutuyordu ya da çok hareketliydi.
  - Eller göğse göre kaydettiği yerde tutulur (kol açıları değil el yeri aktarılır), parmaklar boğum boğum aktarılır. Kişinin kendi duruşu çıkarılır, beden kendi duruşunu korur.
  - Baş hareketinin %60'ı alınır: ses çalarken başı konuşma da oynatır.
- **Durma ve konuşma** (`filament_renderer/standing.h`). Kayıt olduğu gibi akar. Konuşurken 14–30, dururken 5–11 saniyede bir, ellerin dinlendiği bir anda kaydın başka bir yerine, bazen aynadaki hâline geçer;
  aradaki fark yaklaşık çeyrek saniyede yarıya iner (`carry.h`). Ses başlayınca konuşmaya, susunca durmaya geçer. Yürürken konuşursa yalnız kolları ve başı biraz ona uyar. `alive` kapalıysa kımıldamaz.
  Hangi kelimede ne yapacağını sesten çıkarmaz.
- **Yürüyüş kaydı** (25 Aralık 2026). [100STYLE Dataset](https://ianxmason.github.io/100style), Ian Mason, CC BY 4.0: ticari kullanım serbest, adı anılmalı
  ("Beden" kartında "Hareketler"in açıklamasında yazıyor). Elle yazılan yürüyüşte ayak yerden kalkarken uyluk geriye gitmeyi sürdürüyor, sonra bir anda fırlıyordu.
  - Dört kayıttan 453 adım, aynadakilerle 906; 0,5–1,9 m/s, iki yana dönüşler. Doğal yürüyüş `Neutral` (0,85 m/s). Daha hızlısı `CrowdAvoidance`, `Followed` ve `Angry`'den;
    onlardan yalnız adım alınır, duruş ve bakış `Neutral`'ınkidir. `Angry`'nin kolları tutuk olduğu için kolları `Followed`'dan. `Rushed` koşu, `BigSteps` fazla yaylı olduğu için kullanılmadı.
  - Kaydedilen kişi dar bir odada dönüşlere 15°'ye kadar yatıyordu; bir adımdan uzun süren yatma ve ayakların dışa açılması ayıklanır (`upright`), göğüs yürürken birkaç dereceden fazla yana eğilmez.
  - Kayıttaki kol salınımı küçük ve hep gövdenin önündeydi: 1,7 katına çıkarılıp sarkan kolun çevresine ortalandı (`SWUNG`, `ABOUT`).
- **Yürüyüş** (`filament_renderer/walk.h`). Topuk her bastığında istenen hıza ve dönüşe en yakın, duruşu da öncekinin bittiği yere en çok benzeyen adım aranır (`Walk::next`).
  İki adım arasındaki fark yaklaşık 0,1 saniyede yarıya iner. İstenen hız kaydınkinden farklıysa adım hem sıklaşır hem uzar.
  - Basan ayak dünyadaki yerine sabitlenir, havadaki ayak kayıttaki yolundan gider; bacak açıları topuk ve parmak kökü yerinde kalacak şekilde çözülür. Dururken dönmede ayakların yolu kayıttan değil hesaptan gelir.
  - Ayak bileği yana da eğilir (`footRoll`, yeni kontrol): yoksa bacak yana açılınca tabanın kenarı zemine 3 cm giriyordu. Parmak ucundayken topuk bacağın istediği yana döner.
  - Keskin dönüşte yavaşlar (hız × dönüş en çok 1,4 m/sn²), adımları sıklaşır, kalçası basan ayaklarına doğru kayar (`swayed`).
  - Bacak geriye açılma sınırına dayanınca leğen kemiği eksik kalan kadar öne eğilir. Tam uzayan bacağın indirdiği kalça yavaşça geri kalkar (`sag`).
- **Kendiliğinden olanlar** (`alive` açıkken; `BodyMover::lives`). Kollar hızlanınca geride kalır, durunca sallanır;
  başını arada başka yere çevirir; her duruşta ayakları başka yere gelir. Beklerken `aside` türündeki hareketlerden biri gelir (`gevset saat nefes`; elle yazıldı).
  Rastgelelik her açılışta aynı diziyi izler, testler tekrarlanabilir.
- **Klavye.** Mac uygulamasında W A S D resme göre yön, ⇧ hızlı, boşluk zıplama (`mac-app/Sources/GameKeys.swift`); düğmeler de durur.
  Tuşlar harfe değil klavyedeki yere bağlıdır; yazı yazarken ya da pencere önde değilken çalışmaz. Bırakınca baktığı yönde kalır, kamera
  onunla gider. Yürürken zıplayınca arkadaki ayağını toplar ve ileri sıçrar.
- **Engeller** (`filament_renderer/ground.h`). Mekân yüklenirken üçgenlerinden 5 cm'lik kareli bir harita çıkar: zemin nerede, üstünde ne var.
  Klavyeyle gezerken duvarın ve eşyanın kenarından kayar, ortası onlara 28 cm'den fazla yaklaşmaz. Ortadan en çok 2,6 m uzaklaşır. "Yürü"
  ve "Ortaya dön" de götürüldüğü yerden eşyanın çevresini dolaşarak gelir (`Ground::round`).
- **Zıplama.** Çömelme, kolların savrulması, serbest düşüş yasasıyla uçuş, dizlerle karşılama, doğrulma.
- **Jestler.** `salla goster omuz say begen tamam dusun alkis parmaklar`. Yürürken de yapılır.
- **Elle verilen ağırlıklar** üstüne eklenir; elle tutulan kol ya da eli hareketler oynatmaz.
- **Kamera.** Tam boyda yerinde durup ona döner; Yarım ve Yüz görünümünde onunla gider.
- **İş dosyası.** `move <yürü 0|1> <hız> <adım> <zıplama sayısı> <yükseklik> <ortaya dönüş sayısı> <saniye> [<canlı 0|1> <konuşma 0–1> <jest|-> <jest sayısı> [<sağa> <ileri>]]`;
  `frame` satırından önce.
- **Denetim.** `filament_renderer/motion_cli assets/core/body [çıktı.csv] [canlı.csv] [mekan.place ...]` çizim yapmadan 86 saniyelik denemeyi ölçer: hareketsiz
  duruşla, jest ve konuşmayla, tuşlarla boş zeminde ve verilen her mekânda. `motion_cli assets/core/body clothes` ellerin kıyafete girip girmediğini ölçer.
  `tests/run.py --only "body:"` ikisini de sınırlarla karşılaştırır.

### Mekanlar

Beden için beş gerçek 3D mekân: `loft` (alçak güneş, uzun pencere gölgeleri), `kafe` (sıcak lambalar), `sokak` (gece, neon ve sokak lambası),
`iskele` (gün batımında deniz), `galeri` (yumuşak tavan ışığı). `ofis`, `ev`, `dis` ve `studyo` yalnız bulanık bir fotoğraftı;
bunlarda zemin, duvar ve eşya var, avatar içinde yürüyor ve gölgesi zemine düşüyor.

```bash
.venv/bin/python tools/fetch_polyhaven.py      # modeller, dokular ve gökyüzleri (Poly Haven, CC0): assets/polyhaven/, 269 MB
.venv/bin/python tools/make_places.py          # beşi birden, Blender 4.4 ile: assets/core/places/; mekân başına yaklaşık 9 dk
.venv/bin/python tools/make_places.py loft     # yalnız biri
.venv/bin/python tools/make_places.py loft --quality 0.25 --keep out/places/try     # deneme: 1 dakikada, dörtte bir boy resimlerle
.venv/bin/python tools/body_video.py <avatar> out/body/mekanlar.mp4 --tour loft,kafe,sokak,iskele,galeri
```

- **Kurulum** (`tools/places.py`). Mekân Blender'da kurulur. Avatarın yürüdüğü alan boş bırakılır (yanlara 1,4 m, arkaya 2,4 m).
- **Işık dokuya işlenir** (`tools/bake_places.py`). Cycles'ın hesapladığı ışık iki 4096'lık resme yazılır: biri eşyalar ve duvarlar, biri
  zemin. Telefonun da çizebileceği tek bir doku okuması kalır. Resmin alfa kanalı ana ışığın (güneş, lamba) payıdır;
  avatarın gölgesi yalnız bu payı söndürür, yani zaten gölgede olan yere ikinci bir gölge düşmez.
  - Büyük yüzeyler, kameraya yakınlığa göre gereken çözünürlük değiştiğinde parçalara bölünür. Gürültü temizleyici her parçayı ayrı
    yüzey sayar; saymayınca resimde komşu olan ama odada ilgisiz parçaların renkleri birbirine karışıyor, duvarda çizgi oluyordu.
- **Normal ve pürüz haritaları** (23 Aralık 2026). Önce parlama da resme işleniyordu: kameranın ilk duruşundan göründüğü gibi donuyor,
  kamera dönünce pencerenin yansıması yerde boya gibi kalıyordu. Şimdi resimlerde yalnız mat ışık var; parlamayı çizici her karede hesaplıyor.
  - `<mekan>_props_surface.ktx2`, `<mekan>_floor_surface.ktx2` (4096 px): kırmızı ve yeşil yüzeyin baktığı yön (normal), mavi pürüz, alfa ana
    ışığın o noktaya ne kadar ulaştığı. `..._cover.ktx2` (2048 px): noktanın ne kadar açıkta olduğu ve parlamanın ne kadarının çizicide
    hesaplanacağı. Metal ve camınki resimde kalır. `<mekan>_shine.ktx`: odanın, pürüze göre bulanıklaşan yansıması.
  - Yansıyan şey odanın ortasından çizilmiş görüntüsüdür; duvarların durduğu yere göre kaydırılır (`.place` dosyasındaki `shine` satırındaki kutu).
    Ana ışığın parlaması ayrıca hesaplanır; lambaysa asıldığı yerden gelir.
  - Odanın yansıma görüntüsünde görünmeyen lambaların (kafedeki sarkıtlar, sokak lambaları, galerideki spotlar) parlaması tek tek hesaplanır:
    `.place` dosyasındaki `lamp` satırları, en çok 12. Avatar bunların da önünü keser; eşyalar kesmez. Yalnız bu satırlar: `--lamps`.
    Bunlar olmadan kafenin zemini donuktu (Blender'ınkiyle benzerlik 0,59; şimdi 0,96).
  - Avatar yansımanın önünde durursa yerde onun yansıması görünür: gölgedeki aynı çubuklarla, tek renk koyu bir biçim olarak. Yüzü ya da
    kıyafetinin rengi yansımada yok.
  - Gece sokağındaki su birikintileri ayna gibi olduğu için orada yansıyan görüntü 256 yerine 1024 piksellik (33 MB); küçüğünde pencereler
    bulanık bir leke oluyordu. Yalnız onu yeniden yapmak: `make_places.py sokak --mirror --keep <ham dosyalar>` (1,5 dakika).
  - Denetim: eskiden donmuş yansımanın çizildiği noktadan bakınca, zemindeki parlamanın Blender'ınkiyle benzerliği loft 0,88, kafe 0,96, iskele 0,96,
    galeri 0,78, sokak 0,74 (sokakta yansıyan pencereler birkaç santimetre kayık, galeride parlama zaten zayıf).
  - Dosyalar yoksa ya da iş dosyasında `shine 0` varsa parlamasız çizilir.
  - Hız (Mac, 1440 × 1440, resmin geri okunması dahil): kare başına loft 5,5 ms (parlamasız 5,2), sokak 5,8 (5,3), kafe 6,4 (5,3).
  - Testte parlamanın hiçbir yerde ışık almadığı renk eşlemesi kapalıyken ölçülür (`look linear`): `pbrNeutral`, en zayıf renk kanalı artınca
    ötekilerden biraz düşüyor ve koyu, doygun renklerde bu yanlışlıkla kararma gibi görünüyordu.
- **Gölge** (`filament_renderer/materials/place.mat`). Bedenin kemikleri boyunca en çok 20 konik çubuk; her noktada ana ışığın ne kadarını kapattıkları
  hesapla bulunur, ışığın büyüklüğü kadar yumuşar. Filament'in gölge haritası bütün bir odada güvenilir değildi (zeminde kayboluyor
  ya da duvarın tamamını karartıyordu). Avatarın kendi üzerindeki gölgeler hâlâ Filament'in.
- **Avatarın ışığı** mekânın ortasından çizilen panoramadan ve mekânın ana ışığından gelir (`<mekan>_ibl.ktx`, `<mekan>.scene`). Beş mekânda da
  (23 Aralık 2026) durduğu yere göre değişir:
  - `tools/bake_probes.py` 5,8 × 5,8 m'lik alanda, 58 cm arayla ve iki yükseklikte o noktaya her yönden gelen ışığı, 10 cm arayla da ana ışığın
    ne kadarının ulaştığını hesaplar. Mekân başına 30–45 saniye, 57 KB (`<mekan>_probes.bin`).
  - Çizici avatar 1 cm'den çok kıpırdayınca ışığını yeniden kurar (`lightHim`). Loftta güneş yalnız camdan vurduğu yerde gelir. Sokakta lambanın
    yönü ve uzaklığı da hesaba girer. Yansımalar ortanınkidir, yalnız parlaklığı değişir.
  - Sokakta eski ışık, panoramada görünmeyen lambaları hiç içermiyordu; yenisi içeriyor.
  - Etkisi mekâna göre: loft, kafe ve sokakta belirgin (kafede duvar lambalarının ve barın sarkıtlarının yanı parlak, odanın arkası loş), iskelede ve
    galeride az, çünkü oralarda ışık zaten her yerde birbirine yakın.
  - Lambaya çok yakın noktada ışık, yarım metrelik bir bedene yayılmış gibi hesaplanır (uzaklığın karesine 0,25 m² eklenir); yoksa kafede lambanın
    dibinde tişört patlıyordu. Galeride ana lambanın bir parçasını her yerde kendi kasası kapatıyor; pay en çok ışık alan noktaya göre ölçeklenir.
  - Işık bütün bedene tek değer olarak verilir: yarısı güneşte yarısı gölgede durduğunda sınır bedenin üzerinde görünmez.
  - Dosya yoksa ya da iş dosyasında `probes 0` varsa her yerde ortadaki ışık kullanılır. Işık kartında güneşin yönü çevrilirse ana ışık her yerde aynı kalır.

```bash
.venv/bin/python tools/make_places.py loft kafe sokak iskele galeri --probes       # yalnız bu ışık, Blender ile
.venv/bin/python tools/light_compare_video.py <avatar> out/probes/video/isik_once_sonra.mp4 [--places kafe,iskele,galeri]   # önce ve sonra yan yana
.venv/bin/python tools/light_compare_video.py <avatar> out/places/video/yuzey_once_sonra.mp4 --before <eski mekân dosyaları>  # haritalardan önce ve sonra
```

- **İş dosyası.** `place <yol>` mekânı, `bodylens <mm>` beden görünümlerinin merceğini verir. Kamera duvarların içine girmez
  (`room`); yer kalmayınca mercek genişler. `Renderer::setDistance` uzaklığı avatarı yeniden yüklemeden değiştirir.
- **Mac uygulaması.** "Sahne" kartında resimli seçim. Mekân seçilince beden kapalıysa Tam boy açılır. Işık kartında yön ve yükseklik avatarın
  ışığını ve gölgesini çevirir; dokuya işlenmiş güneş yerinde kalır. Şiddet, renk ve oda ışığı mekânı da değiştirir.
  - *Kamera* (`mac-app/Sources/AvatarRenderView.swift`, 24 Aralık 2026). iPhone'dakiyle aynı `OrbitCamera`: fareyle sürükleme ya da trackpad'de iki parmakla
    kaydırma çevirir; tekerlek, ⌘ ile kaydırma ya da iki parmağı açma yaklaştırır; çift tıklama sıfırlar. Klavyeyle gezdirme olduğu gibi kaldı, yönler kameraya göredir.
    "Konuşma videosu üret" bu açıyı kullanmaz (`avatar_video.py` kendi salınımını çizer).
- **iPhone (24 Aralık 2026).** Beden ve beş mekân uygulamada ("Sahne" ve "Beden" kartları). Avatar her açılışta Galeri'de başlar; Mac'te son seçilen sahnede. Yürütme yok: avatar yerinde durur, kamera onun çevresinde döner.
  - *Kamera* (`Studio/OrbitCamera.swift`, `Renderer::setOrbit`). Bir parmak çevirir (yana sınırsız, yukarı 62°), iki parmak yaklaştırır, çift dokunma sıfırlar.
    Hareket yumuşatılır, bırakınca biraz sürüp durur. Tam boyda yaklaştıkça bakış gövdenin ortasından yüze kayar. Duvara gelirken kamera
    sarsılmadan içeri çekilir. Elle çevrilince kendi salınımı durur. Konuşma videosu da o açıdan çizilir.
  - *Paket.* `body`, `ground`, `place`, `placeleaf` malzemeleri `matc -p mobile -a metal` ile derlenir. `place.mat` oda koordinatlarını `highp` tutar.
    Uygulama 639 MB; 410 MB'ı mekân dosyaları. Mekân 0,8–1,3 saniyede yüklenir. Bellek 800–880 MB (mekânsız, bedensiz 500 MB).
  - *Hız.* İlk hâli serin telefonda 60 kare/sn, ısınınca 28–40'tı. Instruments kare süresinin yarısının köşe işlemede geçtiğini gösterdi: 32 kumaş kıvrımı
    ekran kartında her köşe için her karede toplanıyordu. Artık işlemcide, yalnız duruş değişince ve yalnız etkin olanlar (`foldBody`); resim en çok
    1/255 farklı. Köşe yükü (gölge bulanıklaştırmasına oranla) 5,2'den 1,3'e indi. Mekân bloklara bölündü, ekranda olmayan çizilmez; saçın ince
    kenar geçişi uzaktan atlanır (`hairEdges`).
  - `adapt <pay>`: kart yetişemezse resim genişliğinin bu payına kadar az piksel çizilip büyütülür (telefonda 0,6). `shadowmap <kenar>`: gölge haritası (telefonda 2048).
    Isınmış telefonda, kamera dönerken ve avatar konuşurken çoğunlukla 55–60 kare/sn, genişliğin %60–100'ü çizilerek.
  - *Eksik.* Gece sokağının karşı tarafı yapılmamış: kamera arkaya dönünce yalnız gökyüzü görünür.
  - Denetim (kamera açılmadan): `-open speak -scene kafe -bodyView whole -orbit 140,5,1 -snap 6` ekranı `tmp/snap_6.png`'ye yazar; `-orbit round` sürekli
    döndürür; `-job "shine 0;msaa 1"` çiziciye satır ekler; `-drawlog` hızı ve çizilen genişliği yazar.
- **Android (25 Aralık 2026).** Beden, beş mekân ve parmakla kamera iPhone'daki gibi; avatar Galeri'de açılır, konuşma videosu da mekânda ve o açıdan çizilir.
  - *Paket.* Gradle `assets/core/body`, `assets/core/places` ve `ios-capture/ReadyAvatars` klasörlerini yerinden okur (`build.gradle.kts`, `sourceSets`); kopyalamak
    gerekmez. Malzemeler yukarıdaki komutla `-a opengl -a vulkan` derlenir. APK 904 MB. C++ dosyaları yoldan okuduğu için bir mekân ilk açılışında paketten
    çıkarılır (0,2–0,35 sn, `Scenes.ready`); sonra yükleme 2,1–2,7 sn. Bellek kafede 758 MB.
  - *Hız (Galaxy A56, kafe, konuşurken).* Kartlar açıkken 54–60, tam ekranda kamera dönerken 49–53, yüze iyice yaklaşınca 41 kare/sn; genişliğin %60'ı çizilerek
    (`adapt 0.6`). İlk hâli tam ekranda 33–39'du. İki şey yavaşlatıyordu:
    - Çizici başın ve saçın köşelerini her karede iki kez hesaplıyordu (`setWeights` ve `setHeadPose`de ayrı ayrı). Artık çizimden hemen önce bir kez (`handOver`):
      işlemci kare başına 22 ms'den 16 ms'ye indi, resim bayt bayt aynı (Mac'te iki sahnede 12'şer kare). Ortak kod; iPhone ve Mac de kazanır, orada ölçülmedi.
    - Yumuşak gölge (PCSS). `farshadows pcf`: baş resimde 330 pikselden küçükken düz gölge, yakında yine yumuşak. Yalnız Android'in ekranında açık (`AvatarView.onScreen`).
  - *Bilinen.* %60 çizilirken tişörtün örgüsünde hafif harelenme görülür; alt sınır %75 olunca kayboluyor, ama hız yarım boyda 60'tan 51'e düşüyor.
  - *Hazır avatarlar.* `AvatarLibrary.bringReady` onları ilk açılışta bir kez uygulama klasörüne koyar. Yayın derlemesinde `bench_fixture.pack` yoktur.
  - Denetim: `--es scene kafe --es bodyview off|face|half|whole --es orbit 25,4,3.2` (`round`: sürekli döndürür), `--es onscreen "adapt 0.6;shadowmap 2048"` ekran çiziminin
    satırlarını değiştirir; hız ve çizilen genişlik logcat'te `DRAW` satırlarında.
- **Denetim.** `tests/run.py --only "3D place"`: dosyalar tam mı, yürüdüğü alanda eşya var mı, çizim çıkıyor mu.
