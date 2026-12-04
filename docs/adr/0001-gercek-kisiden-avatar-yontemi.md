# ADR-001: Gerçek kişiden avatar üretim yöntemi

- **Durum:** Öneri, yönetici onayı bekliyor
- **Tarih:** 3 Aralık 2026
- **İş planı hedefi:** 1.0 (Avatar from real appearance: research and method decision)
- **Ayrıntılı kaynaklar:** `reports/Fotoğraftan 3D avatar ve sahne seçenekleri.md` (araştırma),
  `avatar-prototype/README.md` (prototip ve tüm ölçümler)

## Karar

Avatar, **sabit topolojili bir kafa şablonunun (ICT-FaceKit Light) kişinin fotoğraflarına
oturtulmasıyla** üretilir; işlemin tamamı telefonda yapılır.

1. **Ortak taban (iOS ve Android):** üç fotoğraf (ön, ~35° sol ve sağ) → MediaPipe yüz
   noktaları + fotoğraf başına tahmin edilen yüzey normalleri (Microsoft DAViD) → şablonun
   kimlik tabanının oturtulması.
2. **Derinlik sensörü olan cihazlarda ek (iPhone TrueDepth):** aynı çekimlerin derinlik
   haritaları oturtmaya katılır, ardından cilt ölçülen yüzeye doğru yumuşak biçimde düzeltilir.
3. **Blendshape'ler aktarılmaz, şablonla birlikte gelir:** ICT-FaceKit'in ARKit adlı ifade
   şekilleri, göz küreleri, dişler, dil ve ağız içi kimlikle birlikte taşınır.
4. **Çizim:** Filament (ayrıntısı araştırma raporunda; bu ADR'nin konusu değil).

## Bağlam ve kısıtlar

- Avatar üretimi **yalnızca cihazda** çalışacak; sunucuda işleme yok.
- **Ticari avatar SDK'sı ya da servisi kullanılmayacak.** Açık kaynak kütüphaneler serbest.
- Çıktı **rig'e hazır** olmalı: 52 ARKit blendshape'i, çene, göz, diş, dil, ağız içi.
- iOS ve **derinlik sensörü olmayan Android** telefonlarda çalışmalı.
- Avatarı sürecek ses önceden üretilmiş TTS'tir.

## Karşılaştırma matrisi

| Ölçüt | A. Şablon oturtma, yalnızca fotoğraf | B. Şablon oturtma + telefon derinliği (TrueDepth) | C. Fotogrametri / serbest topolojili tarama | D. Sinirsel ve Gaussian kafa avatarları | E. Öğrenilmiş şekil regresörleri (DECA, MICA, Pixel3DMM…) | F. Ticari avatar SDK'ları |
|---|---|---|---|---|---|---|
| Benzerlik (geometri) | Orta: tarama ile fark 0,97 mm (ölçüldü) | İyi: 0,35 mm (ölçüldü) | İyi olabilir; kalibrasyonsuz 16 görüntüde yayınlanan hata 1,5–2,6 mm | Görünüm için eniyilenmiş; ölçülmüş geometri vermez | Yayınlarda en iyi tek görüntü doğruluğu | Değerlendirilmedi |
| Çekimin telefondan istediği | 3 fotoğraf; her telefonda | 3 fotoğraf + derinlik; yalnızca TrueDepth'li iPhone | Onlarca fotoğraf ya da LiDAR; Android ön kamerada karşılığı yok | Çok açılı video | 1–birkaç fotoğraf | — |
| İşlem süresi ve yeri | Cihazda; Mac'te 16 sn (Python, CPU) | Cihazda; Mac'te 18 sn | Apple Object Capture cihazda yalnızca LiDAR'lı modellerde | Kişiye özel eğitim masaüstü GPU'da 80 sn – 1 gün; telefonda oluşturan yok | Ağ başına ms–sn | Çoğu sunucuda |
| Rig'e hazır çıktı | Evet: sabit topoloji, ARKit şekilleri hazır | Evet (aynı şablon) | Hayır: her kişide farklı topoloji; kayıt + şekil aktarımı gerekir | Hayır: ARKit-52 şekilli sabit mesh vermez | Çıktı FLAME/BFM katsayısı; ARKit eşlemesi yok | — |
| Mobilde çizilebilirlik | Evet (26.719 köşe noktalı mesh) | Evet | Ağır mesh, sadeleştirme gerekir | Yalnızca çizim için kanıt var (LAM: iPhone 16'da 35 FPS) | Mesh; evet | — |
| Lisans | Temiz: ICT-FaceKit MIT, MediaPipe Apache-2.0, DAViD MIT | Aynı | Object Capture platforma bağlı | Ağırlıkların neredeyse tamamı ticari kullanıma kapalı | Ticari kullanıma kapalı (kod, ağırlık ya da kafa modeli katmanında) | Proje kısıtı gereği kapsam dışı |
| Sonuç | **Seçildi (ortak taban)** | **Seçildi (iOS eki)** | Elendi: rig'e hazır değil, Android'de yok | Elendi: lisans, cihazda oluşturulamıyor, rig yok | Elendi: lisans | Kapsam dışı |

F ailesi proje kısıtı nedeniyle hiç denenmedi; matriste yalnızca bu yüzden yer alıyor.
C, D ve E için değerler yayınlardan ve lisans metinlerinden gelir (kaynaklar araştırma
raporunda), prototipte ölçülmedi.

## İlk iki yöntemin prototip sonuçları

İkisi de aynı prototipte (`avatar-prototype/`), aynı şablonla ve aynı çekimler üzerinde
çalıştırıldı. Puan: oturtulan yüz ile kişinin gerçek 3B taraması arasındaki ortalama
uzaklık (mm, düşük iyi) ve oturtulmamış ortalama şablona göre kazanç.

### Gerçek 3B taraması olan kişiler (FaceScape veri kümesi)

| Yöntem | 20 kişi, gerçek stüdyo fotoğrafı | 46 kişi, taramadan çizilmiş görüntü |
|---|---|---|
| Ortalama şablon (oturtma yok) | 1,83 mm | 2,18 mm |
| Yalnızca yüz noktaları | 1,60 mm (%13) | 1,88 mm (%14) |
| **A. Yüz noktaları + normal** | **0,97 mm (%47)** | **1,42 mm (%35)** |
| B'nin ilk adımı: + derinlik | 0,58 mm (%68) | 0,72 mm (%67) |
| **B. + derinlik + yüzey düzeltmesi** | **0,35 mm (%81)** | **0,43 mm (%80)** |

- B, 66 kişinin tamamında ortalama şablondan iyi; A, 66 kişinin 65'inde.
- Yalnızca yüz noktaları yetersiz: 66 kişinin 8'inde ortalama şablondan kötü. Normal
  terimi bu yüzden ortak tabanın parçası.
- Kamera pozu (ön–yan dönüş, kalibrasyona göre): ortalama hata A'da 2,7°, B'de 2,4°.
- **Tavan:** şablon doğrudan taramaya oturtulduğunda aynı ayarla 0,39 mm elde ediliyor.
  B bu tavana ulaşmış durumda; kusursuz bir derinlik sensörü de sonucu değiştirmiyor
  (0,35 → 0,34 mm). iOS tarafında geometri için kalan iyileştirme payı küçük.

### Kendi çekimlerimiz

| Çekim | Yöntem | Sonuç | Süre (Mac, Python, CPU) |
|---|---|---|---|
| Kişi 1: iPhone 16 ön kamera, 3 fotoğraf | A | Avatar üretildi, 10 TTS klibiyle konuşturuldu | 14 sn |
| Kişi 2: iPhone 13 TrueDepth, 3 çekim | A (derinlik kullanılmadan) | Ölçülen derinliğe uzaklık 1,96 mm | 16 sn |
| Kişi 2: aynı çekim | B | Ayrı tutulan çekimde 1,45 mm | 18 sn |

Sürenin dağılımı (B, Mac, Python): yüz noktaları 0,6 sn, normaller 2,3 sn, oturtma ve
blendshape'ler 5,9 sn, doku 6,3 sn, dışa aktarma 4,0 sn.

### Telefonda (iPhone 13, 3 Aralık 2026)

Hattın tamamı telefona taşındı (oturtma ve doku pişirme bağımlılıksız C++, çizim Filament,
normal modeli Core ML) ve Kişi 2'nin çekiminde telefonda çalıştırıldı:

| Adım | Süre |
|---|---|
| Çekimleri okuma, yüz noktaları, cilt maskesi | 0,8 sn |
| Yüzey normalleri (model yükleme dahil) | 1,1 sn |
| Oturtma + yüzey düzeltmesi | 0,24 sn |
| Doku pişirme (2048 px) | 2,2 sn |
| Avatarı yazma ve ilk çizim | 0,1 sn |
| **Çekimden çizilmiş avatara toplam** | **yaklaşık 4,8 sn** |

- Telefonun ürettiği yüz, Mac'teki referansla ortalama 0,10 mm içinde aynı; çizdiği görüntü
  Mac'inkiyle ortalama 0,6/255 farklı.
- Konuşan avatar ekranda 3 dakika boyunca ortalama 59,6 fps (60 Hz ekran, tam ekran
  1170×2532); en düşük saniye 52 fps, 30 fps'in altına düşen saniye yok. Isı durumu
  değişmedi ("fair"), bellek 268–293 MB. İş planının iPhone için eşiği (3 dakika ≥ 30 fps)
  karşılanıyor.
- Ses → mel → model → blendshape zinciri de telefonda: 8 saniyelik klip için 0,35 sn;
  ağırlıklar Mac'tekilerle 0,003 içinde aynı.
- Yalnızca fotoğrafla (A) oturtma telefonda 0,16 sn; diğer adımlar aynı. Görüntüler: `avatar-prototype/out/kisi1_ict/`,
`out/kisi2_foto/` ve `out/kisi2_derinlik/` altındaki `scenes.png` ve `comparison.png`
(üç sahne ön ayarında; depoya girmez).

## Gerekçe

- **Rig şartını karşılayan tek aile bu.** Sabit topolojide kişiselleştirilmiş yüz, şablonun
  ARKit adlı şekillerini kendiliğinden taşır. C, D ve E'de ya topoloji kişiden kişiye
  değişir ya da çıktı ARKit şekli taşımaz.
- **Lisansı temiz ve cihaza sığan tek zincir bu.** Doğruluğu yüksek hazır tahmincilerin
  ve sinirsel avatar modellerinin ağırlıkları ticari kullanıma kapalı.
- **Her iki platformda çalışan ortak bir taban var,** sensör olan cihazda ölçülebilir
  biçimde iyileşiyor. Kalite farkını kabul etmek, iOS'u da sensörsüz hatla sınırlamaktan iyi.
- **Sayılar üç bağımsız testte aynı sırayı verdi** (sentetik kişiler, çizilmiş taramalar,
  gerçek fotoğraflar).

## Sonuçları

- **iOS ile Android arasında geometri farkı kalır:** 0,35 mm'ye karşı 0,97 mm. Android'i
  yaklaştırmanın yolu, ekibin kendi yoğun yüz noktası modelini eğitmesidir (hazır,
  ticari lisanslı bir model yok). Bu ayrı ve en büyük yatırımdır; bu ADR onu
  bağlamaz.
- **Blendshape sözleşmesi:** ICT-FaceKit'te 51 ARKit şekli hazır; `tongueOut` yok ve bir
  kez elle üretilmeli. `browInnerUp` ve `cheekPuff` sağ/sol ayrıdır, ada göre eşlenir.
  Dudak kapanması (M/B/P) ve çene kazancı için prototipte ayrı bir katman var.
- **Uygulama boyutu:** DAViD normal modeli Core ML'e çevrilince 226 MB (özgün hâli
  428 MB); prototip uygulama toplam 376 MB. Daha küçük bir model ya da isteğe bağlı
  indirme gerekecek. 4 Aralık'ta ölçüldü: derinlik varken (TrueDepth'li iPhone) DAViD bir şey
  katmıyor (taraması bilinen 20 kişide 0,35'e karşı 0,36 mm; 14 gerçek çekimde fark 0,01 mm ve
  DAViD'in aleyhine), çıkarılırsa paket 216 MB küçülür ve üretim yaklaşık 1,7 sn kısalır.
  Derinlik sensörü olmayan telefonda normaller hâlâ gerekli (1,60 → 0,97 mm). Aynı gün
  iPhone uygulamasından çıkarıldı: paket 412 MB'tan 196 MB'a indi, çekimden çizilmiş avatara
  süre 6,1–6,4 sn'den 4,1 sn'ye.
- **Çıktı biçimi:** prototip SceneKit ve Filament için kendi dosyalarını yazıyor. İş
  planının istediği glTF/GLB dışa aktarımı henüz yazılmadı.

## Açık riskler ve eksikler

- **Telefonda yalnızca iPhone 13'te ve tek çekimde çalıştırıldı.** Süreler ve 3 dakikalık
  performans yukarıda. Uygulamanın ilk açılışında normal modelinin yüklenmesi 7,8 sn
  sürüyor.
- **Android'de ortak taban (yüz noktaları + normaller) uçtan uca çalışıyor; yavaş, sesle
  sürüş yalnızca emülatörde denendi.** Orta sınıf bir telefonda (Samsung Galaxy A56) kayıtlı bir çekimin üç
  fotoğrafından çizilebilir avatara **15,2 sn** sürüyor (iPhone 13'te ~4,8 sn). Sürenin
  8,4 sn'si normal modeli: ONNX Runtime ile işlemcide çalışıyor (fotoğraf başına 2,8 sn);
  XNNPACK ve NNAPI hızlandırmadı. Geri kalanı yüz noktaları ve cilt maskesi 1,0 sn, oturtma
  0,2 sn, doku pişirme 3,7 sn. Sonuç Mac başvurusuyla örtüşüyor: normaller ortalama 1,0–1,4°,
  yüz köşeleri ortalama 0,06 mm, doku ortalama 1,4/255 farklı; ortak C++ kodu aynı girdiyle
  iki tarafta bit bit aynı sonucu veriyor. Konuşan avatar ekranda 3 dakika boyunca tam
  görünümle ortalama 43 fps, hafif kalite kademesiyle 60 fps veriyor; ikisinde de 30 fps'in
  altına düşen saniye yok, yani iş planının eşiği Android'de de karşılanıyor. Ön kamerayla
  üç adımlı çekim ekranı yazıldı ve Galaxy A56'nın kendi kamerasıyla bir kişide denendi
  (5 fotoğraf, 22 sn; telefonun sonucu Mac'inkiyle 0,04 mm ve 1,1/255 içinde aynı; kullanıcı
  canlı görünümü "düzgün" buldu). Yukarıdaki süre ölçümlerinin fotoğrafları ise iPhone'da
  çekildi. Bu deneme doku pişirmede bir hatayı ortaya çıkardı: renk eşitleme
  adımı başvuru olarak bir yan çekimi seçiyor ve yüzün o yanını aydınlatan ışığın rengini
  bütün dokuya taşıyordu (bu çekimde turuncu, iPhone çekiminde hafif soğuk); başvuru ön
  çekim yapılarak düzeltildi. Açık kalanlar: Android'de mercek değerlerinin doğruluğu (Galaxy A56 kalibrasyon bildirmiyor; değerler odak
  uzaklığı ve sensör boyutundan hesaplanıyor), normal modelinin hızı ve 449 MB'lık dosyasının
  dağıtımı ve model çalışırken bellek kullanımı (ölçülmedi). Ses → mel → model → blendshape
  zinciri 4 Aralık'ta ortak C++ koduna yazıldı (ses modelinin ağırlıkları Core ML dosyasından
  çıkarılıyor, başka çalıştırıcı gerekmiyor); aynı klipte iPhone 13'ün ürettiği ağırlıklarla
  ortalama 0,00006, en çok 0,003 içinde aynı. Android uygulamasına bağlandı ve emülatörde
  çalıştı; gerçek telefonda süre, ses ve dudak–ses eşzamanlılığı henüz denenmedi. Aynı gün
  iPhone uygulaması da bu ortak koda geçirildi (iPhone 13'te 8 saniyelik klip 0,1 sn, sonuç
  Mac'tekiyle birebir aynı) ve yüzü süren katmanlı kontrol (konuşma + göz kırpma, modelin
  çıktılarını avatara ayar dosyasıyla eşleme) iki uygulamada ortak koda taşındı; iş planının
  Akışla (parça parça gelen) ses de aynı gün ortak koda ve iPhone'a eklendi: akışın kareleri toplu
  işlemeyle birebir aynı, iPhone 13'te ilk ses ilk parçadan 0,26 sn sonra çıkıyor; kaynak şimdilik
  parçalara bölünmüş bir klip; telefonda sesli denenip onaylandı. Telefonda video çıktısı aynı gün iPhone'a eklendi (iPhone 13'te
  8,3 saniyelik klip 1080×1920, sesli, 5,3–5,6 saniyede; dosya kare, zaman damgası ve ses
  yönünden sayısal olarak doğrulandı ve telefonda denenip onaylandı); Android'de yok.
- **Derinlik çoğunlukla benzetim.** 66 kişilik testlerde derinlik haritası taramadan
  üretildi (1/3 çözünürlük, 0,7 mm gürültü). Gerçek TrueDepth ile ölçüm tek kişi, tek
  oturum; orada B'nin kazancı var ama daha küçük (1,96 → 1,45 mm) ve ölçüm sensör
  gürültüsünü içeriyor.
- **İş planının "aynı ≥ 3 test çekimi" ölçütü kısmen karşılanıyor.** İki yöntem aynı
  20 kişinin fotoğraflarında karşılaştırıldı, ama kendi çekimimiz iki kişi ve yalnızca
  biri iki yöntemle de çalıştırılabildi. En az iki kişinin daha TrueDepth çekimi bu
  ölçütü tam kapatır.
- **Test verisi sınırlı çeşitlilikte.** FaceScape kişileri Doğu Asyalı, bone takıyor;
  saç, sakal, gözlük ve farklı ten renkleri sınanmadı. Stüdyo fotoğrafları uzun odaklı
  kamerayla çekilmiş, selfie perspektifini temsil etmiyor.
- **Milimetreler yaklaşık.** Gerçek fotoğraflı testte ölçek, göz bebekleri arası 63 mm
  varsayımından geliyor; kişi başına birkaç yüzde sapabilir. Yüzdeler etkilenmez.
- **Saç kapsam dışı bırakıldı;** avatarlar şu an saçsız. Benzerlik algısını geometri
  hatasından daha çok etkilemesi beklenir.
- **Lisans:** FaceScape yalnızca değerlendirmede kullanıldı, ürüne ve model eğitimine
  girmiyor; kullanımı şirket içinde onaylandı (3 Aralık 2026). Kişilerin görüntüleri bu
  belgeye konmadı.

## Onay

| Rol | Ad | Tarih | Karar |
|---|---|---|---|
| Yönetici | | | |
