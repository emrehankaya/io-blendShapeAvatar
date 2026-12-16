# Bizim durum ve ilk cartoon denemesi (proje içinden, 15 Aralık 2026)

Kaynak: projenin kendi kodu ve README'si; internet kaynağı değildir. Kişi adı ya da görüntüsü rapora girmez.

## Elimizdeki sistem
- Kişinin üç selfie'sinden (iPhone'da derinlikle) ya da Mac'te tek videodan gerçekçi avatar. Hepsi cihazda; sunucu yok.
- Kafa şablonu: ICT-FaceKit Light (MIT), sabit topoloji, 24.947 köşe, 55 şekil (ARKit adlarına eşlenmiş; tongueOut yok).
- Ortak C++ çekirdek + Filament 1.81 çizici; iPhone 13 ve Galaxy A56'da çalışıyor; hedef en az 30 kare/sn.
- Yüz üç yolla sürülüyor: ses modeli (52 blendshape), canlı yüz (ARKit / MediaPipe), elle. Yeni bir karakter aynı adlı 52 şekli
  taşırsa bu sürüş hiç değişmeden çalışır.
- Kişiden zaten ölçülenler: 478 MediaPipe yüz noktası, göz rengi, ten ve saç rengi, sakal/kaş dokusu, saç bölütlemesi.

## Kısıtlar (kullanıcının koyduğu)
- Ticari avatar SDK'sı ya da servisi kullanılmayacak; açık kaynak kütüphane olabilir.
- Avatar üretimi bütünüyle telefonda olacak (kişinin fotoğrafı sunucuya gitmeyecek).
- Çıta en iyi kalite. Kullanıcının tarifi: "oyunda gözüken bir cartoon karakter". İstenen: isteyen gerçekçi, isteyen cartoon.

## İlk deneme (15 Aralık 2026) ve kullanıcının hükmü: "çok kötü"
Yöntem: gerçekçi kafa çalışma anında uzay eşlemesiyle büküldü (göz 1,66 kat, dar çene, ince boyun); fotoğraf dokusu düz tene
boyandı; kaş, sakal, dudak maskeleri fotoğraftan eşiklendi; taranmış saç yumuşatılıp yordamsal tutamlarla boyandı; toon ışık.

Görüntülerde görülen kusurlar:
- Arada kalmış: oranlar ve ışık cartoon, ama yüzün iskeleti, kapaklar, burun, kulak ve dudak gerçek insanınki.
- Saç tek parça, kil ya da beyin kıvrımı gibi; tasarlanmış bir siluet ve saç kesimi yok. Uzun saçta yırtık parçalar.
- Sakal, yanağa sürülmüş bulanık kahverengi bir leke; tasarlanmış bir sakal şekli değil.
- Göz yalnız büyütülmüş; kapak çizgisi, kirpik kütlesi, bakış tasarımı yok. Kaşlar bulanık.
- Çıplak omuz büstü; giysi, siluet, karakter yok.
- Sonuç kişiye göre değişiyor: girdi gürültüsü (ışık, eksik saç, gölge) doğrudan karaktere geçiyor; hiçbir çıktı bir sanatçının elinden geçmedi.

Çalışan ve yeniden kullanılabilecek parçalar:
- Görünüm seçimi (gerçekçi | cartoon) üç uygulamada, avatarla saklanıyor; araçlar, video, testler.
- Blendshape'lerin bir uzay eşlemesinden geçirilmesi; göz kırpmanın büyütülmüş gözde tam kapanması.
- Kişiden ten, saç, göz, dudak rengi ve sakal var/yok ölçümü (sekiz kişide denendi).
- toon malzemeleri.
