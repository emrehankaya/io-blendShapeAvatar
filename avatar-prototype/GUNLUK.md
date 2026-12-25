# Çalışma günlüğü

Her gün yapılan geliştirmeler, kısaca. Ayrıntılar, ölçümler ve denenip bırakılanlar README'deki tarihli
bölümlerde. Yöneticiye giden çalışma raporu (claude.ai belgesi, 7 Aralık 2026) bu günlükten güncellenir.

## 7 Aralık 2026

- Canlı aynada kaşlar: izleyicinin söylediği kadar ve iki kaş ayrı ayrı kalkıyor; dinlenmedeki yerleri çekimden.
- Avatara kirpikler ve göz kapaklarının gölgesi eklendi; ön dişler aydınlatıldı; dinlenen dudaklar kapatıldı.
- Rehberli çekimde yan pozlar daha kolay yakalanıyor.
- Android, iPhone ile eşitlendi: canlı katman, parça parça gelen sesle sürüş, video çıktısı, filtreler.
- Galaxy A56'da kamerayla denemeler. Bulunan dört sorun düzeltildi: blendshape'ler işlemcide uygulanıyor,
  kareler kuyrukta birikmiyor, kapak kazancı ne olursa olsun kapak kapalıda duruyor.
- Ten dokusuna yalnız baştaki saç girmiyor (sakal kalıyor); yüzün dış çizgisi yumuşatıldı.
- Sekiz kişinin (K1–K8) iPhone çekimleriyle avatarlar denetlendi.
- Altı ve beş fotoğraflı çekim denendi; beşte fotoğraflar iki bantta karıştırılıyor ki sakal keskin kalsın.

## 8 Aralık 2026

- Üç fotoğrafa karşı beş fotoğraf yan yana karşılaştırıldı; karar beş.
- Filament ile Unity karşılaştırıldı, iPhone 13'te ve Galaxy A56'da; aynı avatar, sayılar README'de.
- Uygulamanın telefona maliyeti dışarıdan ölçüldü (iPhone'da Instruments, Android'de adb).
  - A56 aynı iş için iki kat işlemci ve bellek harcıyor ve ısınıyor.
  - 60 kare/sn sınırı ısınmayı azaltıyor ama bitirmiyor; Android uygulaması ekrandan 60 kare/sn istiyor.
- İki uygulamada ana ekrandan, var olan çekimin fotoğraflarıyla avatarı yeniden yapma eklendi.
- Videonun önizlemesi telefon sessizdeyken de sesli oynuyor.

## 9 Aralık 2026

- Platforma özel yazım denendi; ortak C++ kodunda kalındı, denemeden kazanılanlar alındı.
- Her pozda üç fotoğraf çekilip en iyi puanlı olan tutuluyor.
- Android'de de beş görünüm denendi.
  - İki telefonda gerçek seri çekimler yapıldı; beşe karşı üç karşılaştırıldı.
  - A56'da beş fotoğraflı dokunun bir yanının mavileşmesinin ve çene altındaki çizginin nedeni yazıldı.
  - İki telefonda da üç görünüme dönüldü.
  - Yan görünümler hedef bir açıya yönlendiriliyor; açı çekim ekranında gösteriliyor.
- Fotoğrafların yalnız parlaklığı eşitleniyor (rengi değil); doku çeneyle aynı hizada değil, çene çizgisinin
  altında bitiyor.
- Göz ve ağız açıklığı yüzün orta çizgisine göre ölçülüyor; Android aynasında dudak yuvarlaması yüz
  noktalarından ölçülüyor.
- Kişinin kendi saçı, başın üstünde bir kabuk ve sarkan yerde bir perde olarak denendi (yalnız Mac).

## 10 Aralık 2026

- Saç ortak çekirdekte yapılıyor ve iki telefonda ortak çiziciyle çiziliyor; ten dokusu kulaklara kadar
  taşındı.
- Kullanıcı saç kabuğunu çok kötü buldu (gerçekçi değil, fotoğraftakine benzemiyor).
  - Katmanlı teller denendi, geri alındı.
  - Saç için başın etrafında çekilen videodan Object Capture ile 3B model denendi (Mac).
- Tek videodan avatar denendi (Mac): avatarı yine ortak kod yapıyor, kaynağı videodan çıkan 3B model.
- Mac uygulaması "Avatar Stüdyo": telefonların ortak kodunun hızlı önizlemesi.

## 11 Aralık 2026

- Baş boynun üstünde dönüyor (`setHeadPose`); omuzlar yerinde, dönüş baş ve boyun eklemlerine paylaşılıyor.
- Kulak arkasındaki açık renkli halka giderildi.
- Baygın gözler düzeltildi.
- Kaşlar iki yanda eşit kalkıyor.
  - Konuşmada: kaş eşlemeleri simetrik; önce sağ kaş solun yarısı kadardı.
  - Mac canlı kipte: kaş yükseklikleri yüz noktalarından ölçülüyor.
- Boyundaki kırışıklar yumuşatıldı (`smooth_neck`); çene altında dokunun bitişindeki diş soldurularak giderildi.
- Boğazın altı videodan geliyor.
  - Çene altı ve boğaz taramaya oturtuluyor (`fit_under_chin`, ortanca 0,9 mm).
  - Sakal taramanın dokusundan boyanıyor (`neck_colour`).
  - Sakalın parlaklığı yüzdekine eşitleniyor; lamba tonu çıkarılıyor.
- Kullanıcının uygulamada aynı videodan yaptığı avatarda çene altının yanlarında bulanık bir şerit ve boyunda
  açık renkli lekeler görüldü. Düzeltildi:
  - bölge çene ucunun yüksekliğiyle değil, çene çizgisi boyunca sınırlanıyor;
  - doku taramadan yüzey normali boyunca okunuyor;
  - taramadan yalnız sakal alınıyor; çıplak ten avatarın tonunda kalıyor.
- Mac kütüphanesindeki iki avatar (U2 ve IMG_1183) yeni kodla yeniden yapıldı.
- Gün gün çalışma günlüğü (bu dosya) başlatıldı.
- Kullanıcı IMG_1183 videosunda çene altı sakalında silinme gördü (özellikle sol yanda). Tarama ile avatar
  yan yana çizildi; taramanın sakalı temizdi, sorun aktarmadaydı. Düzeltildi:
  - taramanın payı çene çizgisinde tamamlanıyor; çizginin altında ten renginde boş bant kalmıyor;
  - parlaklık eşitlemesi kıllara ve aralarındaki tene aynı oranda uygulanıyor; sakal soluk ve pul pul değil;
  - sakalın boğazdaki alt kenarı diş diş değil, yumuşak bitiyor.
- Cilde ciltaltı saçılması eklendi (Mac, iOS, Android ortak `skin.mat`):
  - ışık gölge sınırının ötesine kırmızı ağırlıklı sarkıyor; burun, dudak ve kulakta daha çok;
  - odanın (HDRI) ışığı da cildin altında yumuşuyor;
  - kulak ve burun kanatları arkadan gelen ışıkta kırmızı parlıyor (kalınlık haritası `thickness.u8`);
  - parlaklık iki loblu (cilt yağı);
  - Mac'te çizim eskisinden yavaş değil.
- Dördüncü sahne "Stüdyo" eklendi (Mac, iOS, Android): oda ışığı kısık, sert ışık sol üst köşeden; gölgeleri görmek için.
  - Bu sahne gölgedeki tırtıklı açık lekeleri gösterdi; giderildi (gölge, saçılan ışığı artık karartmıyor).
  - Gölge haritası avatarın çevresine oturtuldu; gölge kenarlarındaki basamaklar gitti.
- Mac uygulamasına "Işık" kartı eklendi: sahnenin ışığı çalışırken ayarlanıyor.
  - Ana ışığın yönü, yüksekliği, şiddeti, rengi; gölge ve gölge kenarı; oda ışığı.
  - Ayarlar sahne başına saklanıyor; konuşma videosu da bu ışıkla çiziliyor.
  - Ortak çizicide `setLighting`; telefonlar da kullanabilir.
- Değişiklikler dört commit halinde `prototype` dalına gönderildi.

## 14 Aralık 2026

- Gözler artık bakışla dönüyor (Mac, iOS, Android ortak çizici).
  - Ses modeli ve canlı kip `eyeLook` değerlerini zaten veriyordu. Ancak şablonun bu şekilleri yalnız kapağı
    oynatıyordu; göz küresi hep düz bakıyordu.
  - Göz küresi kendi merkezi etrafında dönüyor: ağırlık 1'de yana 30°, yukarı 25°, aşağı 30°.
- Konuşmada modelin sabit bakışı çıkarıldı (`offset` ayarı): sessizlikte yukarı ve sola bakıyordu, artık karşıya
  bakıyor. İki göz birlikte dönüyor; modelin kendi hareketi küçük (±2°).
- Mac uygulamasının "Core ML" konuşma yolu ayar dosyasını okumuyordu (kaş eşitlemesi de oraya hiç gitmemişti).
  - Ağdan sonraki şekillendirme ortak C++ koduna alındı (`avc_speech_shape`); iki yol yalnız ağda ayrılıyor.
  - Mac uygulaması yeniden derlenip açıldı.
- Mac canlı kipinde göz kapatınca avatarın gözü kapanmıyordu.
  - MediaPipe kapalı gözü 0,43–0,70 kırpma ve aşağı bakış olarak okuyor; Mac'te kapak kazancı yoktu.
  - Kapak kazancı eklendi; aşağı bakış indirimi yarıya düştü.
  - Kapak kapandıkça bakış sönüyor (ortak çizici).
  - Kullanıcı canlı kipte denedi: gözler kapanıyor, düzgün çalışıyor.
- Dişler gösterilince avatar alt dişleri göstermiyordu (Mac canlı kip).
  - MediaPipe alt dudağın inişini üst dudağın kalkması olarak okuyor (ARKit'li iPhone kayıtlarıyla karşılaştırıldı).
  - Dudak aralığı yüz noktalarından ölçülüyor; çene kapalıyken eksik kalan aralık alt dudağa veriliyor (ortak kontrol kodu).
- Gülümserken üst dişlerin arasında kırmızı diş eti uçları görünüyordu.
  - MediaPipe üst dudağı ARKit'in yaklaşık iki katı kaldırıyor; Mac canlı kipte üst dudak kazancı 0,6.
  - Diş eti ve ağzın içi artık dişler kadar parlak çizilmiyor (ortak çizici).
- Gülümserken avatarın gözü (çoğu kez sağ göz) kapanıyordu: MediaPipe gülümsemeyi kırpma okuyor; Mac'te kapaktan
  gülümsemenin bir kısmı da düşülüyor.
- Dişler kenetliyken avatarın dişleri ayrılıyordu: MediaPipe diş gösterirken çeneyi biraz açık okuyor.
  - Mac: üst dudak çok kalkmışken küçük çene değeri düşülüyor.
  - Ortak kod: dişler kapalıyken açıklık dudaklarla (önce alt, sonra en çok 0,8'e kadar üst), çene açıkken çeneyle tamamlanıyor.
- Dişler: şablonun diş eti dişleri fazla örtüyordu. Önce dişler uzatıldı, kullanıcı fazla uzun buldu; geri alındı.
  - Artık dişler olduğu gibi, diş eti geri çekiliyor; ne kadar çekileceği kişiden ölçülüyor (`tools/teeth_from_video.py`).
  - Kullanıcının ekran kaydından: üst 10,0 mm, alt 9,7 mm açıkta; Mac kitaplığındaki iki avatara yazıldı.
  - Mac'te videodan avatar yaparken: sondaki diş gösterme saniyeleri ölçülüyor ve 3B modele girmiyor.
  - Dudak dolgusunda alt dudak 1,4'e kadar iniyor; kenetli dişlerde iki sıra da görünüyor, diş eti görünmüyor.
  - Açık: ağız açıkken hiç diş görünmüyor (aşağıda düzeldi); ağız köşesinde gri iç deri (önceden de vardı; 15 Aralık'ta düzeldi).
- Dişler aşırı beyazdı: renk diş hekimliği skalasında B1 ile A1 arası bir fildişi oldu. Çizici sabit renkli
  parçaların rengini şablondan alıyor; eski avatarlar da yeni rengi alıyor.
  - Kullanıcı sonucu iyi buldu.
- Mac uygulaması: yan paneldeki taşma giderildi (ortak kaydırıcı satırı, panel 360 pt). Yeni "Performans" kartı
  uygulamanın, MediaPipe yardımcısının ve arka plan araçlarının bellek ve işlemcisini sistemden okuyor; kare hızı,
  kare süresi ve konuşma klibinin süreleri de görünüyor.
- Mac uygulaması da 60 kare/sn ile sınırlandı (telefonlar gibi). Kaydırıcı sürüklenirken genişleyen panel
  düzeltildi; "Uzaklık" sürüklenirken avatar her adımda yeniden yüklenmiyor.
- Kullanıcı Mac uygulamasının 520–620 MB belleğini fazla buldu. Ortak çizici dokuları, saç ve kirpik dosyalarını,
  oda ışığını ve şekil verisini GPU'ya verdikten sonra da işlemcide tutuyordu; artık yüklemeden sonra bırakıyor.
  - Görüntü bayt bayt aynı; telefonların kullandığı `anchors()` çıktısı da aynı.
  - Mac'te 533 → yaklaşık 490 MB. Kalan büyük pay GPU'da (Retina pencere, 4 kat kenar yumuşatma).
  - Telefonlarda derlendi, ölçülmedi.
- Kullanıcı dişleri canlı kipte hâlâ uzun buldu. Sebep diş eti değil, üst dudak: aralığı tamamlarken 0,8'e kadar
  kalkıyor ve 10 mm'lik dişin tamamını açıyordu. Sınır 0,5'e indi (ortak kontrol kodu).
  - Diş eti çizgisini indirmek dişlerin arasında kırmızı diş eti gösterdi; o yol seçilmedi.
  - Kullanıcı denedi: oldu.
- Burun yana kıvrılınca burun kanadının üstünde koyu bir leke çıkıyordu (Mac canlı kip). Şablonun `mouthLeft`/
  `mouthRight` şekilleri burun deliğinin içini kanattan daha çok oynatıyor; iç yüzey kanadı delip geçiyordu.
  Ortak çizici artık burun deliğinin içini her şekilde dışarıdaki deriyle birlikte oynatıyor. İki avatarda da
  vardı, ikisinde de düzeldi. Önce/sonra videosu çizildi.
  - Kullanıcı denedi: oldu.
- Boyun, omuzlar ve başın arkası, fotoğrafların ulaşmadığı yerler, tek renkti. Artık kişinin alnındaki deriden
  alınan ince doku (gözenekler) ve hafif renk dalgalanması gerçek boyutunda seriliyor (`tools/skin_detail.py`).
  Mac'te avatar yapım akışına eklendi; kitaplıktaki iki avatara uygulandı.
  - İlk denemeler yanaklardan sakal gölgesi, alından kırışık çizgileri taşıdı; doku bu yüzden alının
    istatistiğinden üretiliyor, parçalar kopyalanmıyor.
  - Telefonlarda (ortak C++ pişirme) boyun o sırada hâlâ tek tondu (aşağıda taşındı).
  - Kullanıcı ilk sürümü öncekinden iyi ama lekeli buldu. Doku alnın kaş ve saç çizgisine yakın kenarlarından kıl
    da taşıyordu. Artık alnın ortasından, en temiz parçalardan alınıyor; renk dalgalanması yarıya indi.
- Aynı deri dokusu telefonlara taşındı (ortak C++, `core/src/skin_grain.cpp`): iPhone ve Android avatarı pişirdikten
  sonra boyna, omuzlara ve başın arkasına kişinin alnındaki dokuyu seriyor. Başın arkası artık tek renk değil.
  - Python'la aynı avatarda istatistik olarak karşılaştırıldı: güç, ince doku, renk dalgalanması, spektrum ve renk
    payı birbirine çok yakın (güç oranı 1,00). Yeni test eklendi.
  - Mac'te yaklaşık 1 saniye sürüyor. Uygulamalar derlendi; telefonlarda henüz denenmedi.
- Mac uygulaması: "Blendshape'ler" kartına "Elle dene" açılır bölümü eklendi. İstenen blendshape yüz bölgesine
  göre alt menülerden (Kaşlar, Gözler, Yanaklar, Burun, Çene, Ağız) seçilip 0–1 arası değer veriliyor; avatar onu
  konuşmanın, canlı yüzün ve göz kırpmanın yerine bu değerle çiziyor. Her şeklin altında ne yaptığı yazıyor.
  - "Yalnız bunlar çizilsin": öteki bütün ağırlıklar 0, şekil tek başına görünüyor. "Hepsini 0/1 yap", "Temizle".
  - Elle değer verilmişken tuvalde turuncu "Elle N blendshape" etiketi çıkıyor; listede o şekiller turuncu.
  - Ekranda denendi (`browInnerUp`, `jawOpen`, `mouthSmileLeft`). `jawOpen` 1'de ağzın içinde dişler hemen hiç
    görünmüyor (bilinen açık).
- Ağız açıkken ön dişler görünmüyordu (kullanıcı "Elle dene" ile `jawOpen`'ı denedi). Şablonun `jawOpen`'ı üst
  dudağı üst dişlerin önüne indiriyor; alt dişler alt dudağın hemen arkasında ve altında kalıyor. Şablonun kendi
  yüzü de böyle.
  - Ortak çizici artık yalnız `jawOpen`'da ağzın içini dudaklarla oynatıyor: 1'de üst kesiciler 2,5 mm, alt
    kesiciler 3 mm görünüyor (miktar her avatarda ölçülüyor). Çene kapalıyken ve gülümsemede değişiklik yok.
  - C++ Python denemesiyle piksel piksel aynı. Testler 21/21; üç uygulama derlendi; telefonlarda denenmedi.
    Önce/sonra videosu çizildi.

## 15 Aralık 2026

- Ağız açıkken yandan bakınca köşede gri bir iç deri parçası görünüyordu. İki nedeni vardı: ağız kapalıyken çekilen
  fotoğraflardaki gölge ve sakal iç yüze boyanmıştı; çizici de ağız açılınca dönen kıvrımı eski yönüyle aydınlatıyordu.
  - Ortak çizici artık dudakların iç yüzünü kişinin kendi dudak rengiyle boyuyor ve yalnız orada yüzeyin yönünü
    her ifadede yeniden hesaplıyor. Avatarı yeniden yapmak gerekmiyor.
  - İki avatarda, sekiz ağız şeklinde denendi; yüzün geri kalanı değişmedi. Testler 21/21; üç uygulama derlendi;
    telefonlarda denenmedi. Önce/sonra videosu çizildi.
- Mac canlı kipte ağız yarı açıkken avatar dişlerini kenetliyordu (kullanıcının ekran kaydı). MediaPipe yarı açık ağzı da
  kenetli dişleri de kapalı çene okuyor; 14 Aralık'taki düzeltme ikisini ayıramıyordu.
  - Ortak kod artık dişlerin ayrık olup olmadığını kamera resminin renginden ölçüyor ve çeneyi ona göre açıyor. Kenetli
    dişler kenetli kalıyor. Kullanıcının iki kaydıyla denendi.
- Canlı kipte üst dişler uzun görünüyordu (kullanıcının ekran görüntüsü). Dişin eni ve yeri doğru, sebep üst dudak: avatar
  onu yaklaşık 3 mm fazla kaldırıyordu.
  - Görünen üst dişin boyu artık kameradan ölçülüyor, avatar o kadar diş gösteriyor. Fazlalık iki kayıtta ortalama 4,0 →
    1,2 mm ve 2,8 → 0,3 mm. Dişler kısaltılmadı.
- Avatar dişlerini göstermekte çekiniyordu (kullanıcının ikinci kaydı, Mac canlı kip). Kamera açılırken gülümsenirse o yüz
  "dinlenme" sayılıyor ve sonraki her gülümsemeden düşülüyordu.
  - Artık yalnız sakin yüz sıfır sayılıyor; gülümseyerek başlanırsa ölçüm yüz gevşeyince kendiliğinden yenileniyor.
- Kişinin kendi dişleri ve dili (kullanıcının önerisi, yakın çekim video).
  - Object Capture denendi: görüntü iyi, biçim kullanılamadı (kamera açısı 8–16°; üst diş, alt diş ve dudak tek parça).
  - Yerine şablonun dişleri kişininkine göre biçimlendi, üstüne videodaki görüntüleri kaplandı (`tools/own_teeth.py`).
    Dilin dış çizgisi şimdilik elle işaretleniyor.
  - Mac kitaplığında yeni avatar: "IMG_1183 (kendi dişleri)"; eskisi duruyor. Dokusu olmayan avatarlar bayt bayt aynı.
  - Testler 21/21; üç uygulama derlendi; telefonlarda denenmedi. Önce/sonra ve konuşma videoları çizildi.
- Kirpikler göz çevresine oturmuyordu (kullanıcının ekran görüntüsü). Kişiye oturtulan kapak derisi göz küresinin yer yer
  2 mm içinde kalıyor, iris alt kapağın önüne taşıyordu; kirpikler de karta çizilmiş resimdi.
  - Ortak çizicide kapak artık her bakışta ve göz kırpmada gözün üstünden kayıyor.
  - Kirpikler tek tek tel (kapak başına 120), kapak kenarından çıkıyor. Kullanıcının kendi kirpiklerine göre yapılan düz ve
    sık hali denendi; kullanıcı eski görünümü daha güzel buldu. Oturuş korundu, görünüm eski kirpiklerinki.
  - Yedi avatarda bakıldı; yeniden yapmak gerekmiyor. Testler 21/21; üç uygulama derlendi; telefonlarda denenmedi.
    Önce/sonra videosu çizildi.
- Cartoon görünüm eklendi (kullanıcının isteği): aynı avatar istenirse gerçekçi, istenirse oyun karakteri gibi çiziliyor.
  - Ortak çizici karakteri kişinin kendi avatarından türetiyor: büyük gözler, boyanmış ten, kişinin kaşı, sakalı, göz ve
    saç rengi, tutam tutam saç. Blendshape'lerin hepsi çalışıyor; yeniden çekim gerekmiyor.
  - Üç uygulamada "Gerçekçi | Cartoon" seçimi; seçim avatarla saklanıyor, video ve küçük resim de ona uyuyor.
  - Gerçekçi görünüm bayt bayt aynı kaldı. Testler 22/22 (biri yeni); üç uygulama derlendi. Mac'te ve iPhone simülatöründe
    denendi; telefonlarda denenmedi. Yan yana konuşma videosu çizildi.
  - Açık: fotoğraftan yapılan uzun saç cartoon'da da parçalı.
- iPhone'da sahne düğmeleri dar ekranda iki satıra kırılıyordu ("Stüdyo" eklendiğinden beri); düzeldi.
- Kullanıcı cartoon görünümü çok kötü buldu. Gerçekçi kafayı bükme yolu bırakılıyor; yerine ne yapılabileceği araştırıldı.
  - Rapor: `reports/Oyun tarzı cartoon avatar yöntemleri.md`. Öneri: sanatçının yaptığı bir cartoon kafa ve parça kitaplığı;
    telefon kişiyi ölçüp parçaları seçiyor. Önce küçük bir deneme. Karar kullanıcıda.
- Kullanıcının kararı: cartoon, oyun kahramanı tarzında (Memoji gibi değil), her şey bizden ve cihazda; önce tek karakter,
  onaylanmadan projeye girmeyecek. Ayrı bir atölyede (`cartoon_lab/`) ilk karakter tasarlandı: temiz şablondan yontulan
  kafa, boyanmış deri ve sakal, tutam tutam saç, modellenmiş kaş, ceket. İfadeler ve ses çalışıyor; konuşma videosu çizildi.
  Saç, sakal ve renkler şimdilik elle ayarlı. Başka kişide ve telefonda denenmedi; onay bekleniyor.
- Kahraman Mac uygulamasında denenebiliyor (kullanıcının isteği): "Görünüm" kartında üçüncü seçenek. İlk seçişte karakter
  yaklaşık 20 saniyede hazırlanıyor; iki konuşma motoruyla da konuşuyor, sahneler ve ışık onunla da çalışıyor. Canlı yüz ve
  "Elle dene" bu görünümle denenmedi. Yalnız Mac'te; telefonlar ve ortak çizici değişmedi. Saç, sakal ve renkler hâlâ tek kişiye göre ayarlı.
- Gerçekçi avatarın gözleri artık ıslak (kullanıcının isteği: beyazı parlatan, gözyaşının yansımasıdır). Göz akı mat
  plastik gibiydi; parlak cila yalnız irisin üstündeydi.
  - Bütün gözü aynı gözyaşı tabakası örtüyor; irisin çevresindeki sığ oluk ve alt kapaktaki nem çizgisi de ışığı yansıtıyor.
  - Göz akı açıldı, morumsu tonu azaldı; köşelere doğru hafif pembe.
  - Yandan bakınca göz küresiyle kapak arasında görünen siyah boşluk kapatıldı (önceden de vardı).
  - Avatarı yeniden yapmak gerekmiyor. Testler 22/22; üç uygulama derlendi. Mac uygulamasında iki konuşma motoruyla
    bakıldı (59 kare/sn); telefonlarda denenmedi. Önce/sonra görseli ve konuşma videosu çizildi.
- Yeni bir videodan ikinci kişinin avatarı üretildi (kullanıcının isteği; ana avatarla aynı yol). Yüz, kaş, sakal ve kulaklar
  videodakine yakın; Mac kitaplığında "IMG_1217".
  - Saç ilk denemede yassı ve parçalı çıktı: kişi tepesini göstermek için başını eğince dik duran perçem dökülüyor, Object
    Capture iki hali tek biçime eritiyor. Kafa modeli iki kez kuruldu (bütün video ve yalnız başın dik olduğu 36 saniye) ve
    saçlar birleştirildi (`tools/join_hair.py`): ön ve yanlar birinden, tepe ötekinden.
  - Başın arkası hiçbir karede yok; orası artık delik değil, yandaki saçın tonuyla ve çizilmiş tellerle dolduruluyor (tahmin).
  - Dişler şablonun: videoda diş görünmüyor. Ağız yandan açıkken arka azı dişleri fazla aydınlık (bütün avatarlarda).
  - Birleştirme uygulamanın "Videodan yeni avatar" düğmesinde (kullanıcının onayı): araç başın eğildiği bölümü kendisi buluyor;
    yoksa, saç uzunsa ya da bir adım olmazsa eskisi gibi tek model. Üretim yaklaşık 9 dakika. İki videoyla baştan sona
    denendi; ana avatarın videosunda da arkadaki delik kapandı. Telefonda denenmedi. Konuşma videosu çizildi.

## 16 Aralık 2026

- Kullanıcı Mac uygulamasının belleğinin arttığını gördü; nedeni ölçüldü. Açık uygulama 823 MB idi (14 Aralık'ta
  yaklaşık 490). `footprint`/`vmmap` ile dışarıdan, ayrıca aynı çiziciyi aynı boyutta pencerede çalıştıran geçici bir programla bakıldı.
  - En büyük neden avatar, sahne ya da görünüm değiştirmek: çizici her seferinde yeniden kuruluyor ve eskisinden kalıntı kalıyor.
    Açık uygulamada yaklaşık 250 MB: 8 ekran boyu GPU bloğu (102 MB) ve fazladan 12 pencere yüzeyi (147 MB).
    - Çizici kapanırken görünümü, çizim nesnesini ve pencere bağlantısını kendisi silmiyor, motora bırakıyor. Geçici bir kopyada
      açıkça silinince GPU blokları hiç birikmedi, yüzeyler en çok 6'da kaldı. 14 ve 15 Aralık sürümlerinde de var; yeni değil.
  - Yeni özelliklerin payı (aynı pencere, üç ölçümün ortancası): IMG_1217'nin tepe saçı +66 MB, kişinin kendi dişleri +36 MB
    (iki 2048² doku), Kahraman görünümü gerçekçiye göre +200 MB (yalnız seçiliyken). Islak göz: ölçülebilir fark yok.
  - Sabit pay: tek avatar, temiz açılışta çizici 425–490 MB. 4 kat kenar yumuşatma kapatılınca bellek düşmedi; 14 Aralık'taki
    "kalan büyük pay kenar yumuşatma" notu yanlıştı. Gölge haritası yaklaşık 63 MB, pencere boyuna bağlı pay yaklaşık 68 MB.
  - Telefonlarda ölçülmedi; kapanış kodu ortak.
- Kalıntı düzeldi (kullanıcının onayı): gerçekçi çizici de Kahraman'ınki de kapanırken görünümü, sahneyi, çizim nesnesini ve
  pencere bağlantısını artık kendisi siliyor.
  - Aynı 9 değişim (avatar ve görünüm): eski kodla 802 MB ve 19 pencere yüzeyi, yenisiyle 548 MB ve 6 yüzey. Mac uygulamasında 8 değişimden sonra
    554 MB, fazladan blok ya da yüzey yok.
  - Görüntü dört avatarda, iki sahnede bayt bayt aynı. Testler 21/21; üç uygulama derlendi; telefonlarda denenmedi.
- Cartoon görünümü kaldırıldı (kullanıcının isteği; 15 Aralık'ta çok kötü bulmuştu): ortak çizici, üç uygulama, araçlar ve testi.
  Mac'te Gerçekçi ve Kahraman kaldı, telefonlarda yalnız gerçekçi. Son hali `out/cartoon_kaldirildi/` içinde yedekli (depoda değil).
- Oyun kahramanı ayrı bir dala taşındı (kullanıcının isteği): `prototype-hero`. Ana çalışma dalında (`prototype`) ve Mac
  uygulamasında artık yalnız gerçekçi avatar var; "Görünüm" kartı kalktı. Testler 21/21, Mac uygulaması derlendi ve açıldı.
- IMG_1217 dişlerini göstererek gülünce dudağın altında koyu kırmızı bir leke çıkıyordu (kullanıcının ekran görüntüsü). Alt diş eti
  idi: alt dudak inince dudak altı çukurunun derisi geriye gidiyor, çukuru derin olan bu kişide diş etine değip geçiyordu.
  - Ortak çizici artık her ifadede diş etini ve diş köklerini dış derinin arkasında tutuyor; ağzın açıklığından görünenler aynı.
  - Dört avatar, 46 ağız ifadesi, önden ve yandan tarandı: deriden çıkan diş eti kalmadı. Öteki üç avatarda zaten yoktu.
  - Yeni test: çukuru yapay olarak derinleştirilmiş avatarda eski çizici kalıyor (697 piksel), yenisi geçiyor (0). Testler
    22/22; üç uygulama derlendi; telefonlarda denenmedi. Önce/sonra videosu çizildi (`out/dis_eti/`).
- Mac uygulaması: "Kamerayı aç" avatarın sağ üst köşesine taşındı (kullanıcının isteği: panelde her seferinde kaydırmak gerekiyordu).
  Kamera açıkken görüntü, "Dinlenme yüzü" ve "Kapat" da orada; panelden kamera kartı kalktı. Kamera açılarak denenmedi.
- Mac uygulaması avatar yaparken artık her aracın süresini gösteriyor (kullanıcının isteği): beş adımın altında çalışan bütün
  araçlar ve süreleri canlı akıyor, bitince toplamdaki payları da yazıyor. Süreler avatarla saklanıyor; listede avatara sağ tıklayınca
  (ya da üstteki ⓘ) açılan "Ayrıntılar" penceresinde duruyor ve metin olarak kopyalanabiliyor. Bu değişiklikten önce yapılan avatarlarda süre yok.
  - Birkaç saniyelik taklit araçlarla beş durumda denendi (iki model, tek model, uzun saç, hata, durdurma).
  - Kullanıcı uygulamanın düğmesiyle yeni bir videodan avatar yaptı (IMG_1220): 14 dk 15 sn. Kareler 1 dk 37 sn, iki Object Capture
    modeli 7 dk 24 sn, yüz ve kafa 59 sn, saç 4 dk 05 sn, son dokunuşlar 10 sn.
  - Pay, üretim sürerken çubuk ve yüzdeyle gösteriliyordu ve ilerleme sanıldı; artık yalnız bitince, adıyla yazılıyor.
- Mac uygulamasında avatarların adı değiştirilebiliyor (kullanıcının isteği): üstteki kalem düğmesi ya da listede sağ tık, "Adını
  Değiştir…". Yalnız görünen ad değişiyor, klasör aynı kalıyor. Uygulamada denendi. Listedeki saat 3 saat ileri görünüyordu, düzeldi.
- Videodan avatar üretimi yaklaşık iki kat hızlandı (kullanıcının isteği): IMG_1220 14 dk 15 sn → 6 dk 17 sn, IMG_1217 9 dk 19 sn → 4 dk 28 sn.
  - İki Object Capture modeli, yüz ve iki saç işlemi artık aynı anda çalışıyor. Saç 95 → 32 sn, kare seçme 37 → 14 sn: hesap
    çekirdeklere bölündü, çıktı bayt bayt aynı. İkinci model (yalnız tepe saçı için) 296 yerine 212 kareyle kuruluyor.
  - Kalite iki videoda altı açıdan yan yana bakıldı: fark yok. Object Capture aynı karelerle bile her çalışmada biraz farklı model
    kuruyor; bir denemede kulak arkasında saç parçası ve boyunda gri leke çıktı. Sırayla çalıştırınca da aynısı çıkıyor.
  - Testler 22/22. Yeni akış yedi durumda taklit araçlarla denendi; uygulamanın düğmesinden henüz üretim yapılmadı.
- Mac uygulamasında avatarın vertex haritasına bakılabiliyor (kullanıcının isteği): avatarın üstünde "Avatar", "Avatar + ağ", "Ağ",
  "Noktalar" seçicisi; yanında parça parça vertex ve üçgen sayıları, blendshape sayısı. Ağ avatarın kendi çizim verisinden, yüzle
  birlikte hareket ediyor.
  - IMG_1220'de 81.485 vertex, 144.191 üçgen; bunun yarısından fazlası saç (48.234 vertex). Yüz 9.547 vertex.
  - Ağ kapalıyken görüntü beş avatarda bayt bayt aynı; açıkken de 60 kare/sn, bellek birikmiyor. Testler 22/22, üç uygulama derlendi.
  - Ağ bir kusuru gösterdi: IMG_1220'nin kulağının yanında havada duran küçük bir saç parçası var. Düzeltilmedi.
- Saç için texture baking denendi (kullanıcının fikri; IMG_1220, geçici bir çizici kopyasında, projeye girmedi).
  - Object Capture'ın hazır normal haritası tek başına neredeyse görünmüyor: kabartması az (ortanca 1,7°), saçın %60'ı videodaki
    kendi ışığıyla çiziliyor, koyu saç da ışığı az dağıtıyor.
  - Fotoğraftan tellerin yönü çıkarılıp parıltı o yöne göre çizilince saç ışığa tepki veriyor. Fazlası ıslak duruyor; ölçülü hâli
    telleri biraz belirginleştiriyor ama yanlarda kırağı gibi noktalar kalıyor. Önce/sonra videosu: `out/sac_baking/`.
  - Saçtaki asıl sorun ışık değil, dokunun kendisi: tepede bulanık ve gri bölge, alında saçtan kalan izler.
- Saçın üçgen sayısı azaltıldı, deneme (kullanıcının isteği): `tools/thin_hair.py`. Görünmeyen üçgenleri atıyor, kalanını seyreltiyor;
  vertex'ler yerinden oynamıyor, doku değişmiyor. Seyreltme Filament paketindeki meshoptimizer ile (MIT).
  - IMG_1220'nin kopyasında saç 91.035 → 15.000 üçgen, avatar 144.191 → 68.156; yüzey en çok 0,44 mm oynuyor. Dört açıdan yan yana
    bakıldı, gözle ayırt edilmiyor. Çizicinin belleği 530 → 433 MB (üç ölçümün ortancası).
  - Mac kitaplığına ayrı bir avatar olarak kondu ("az poly"); asıl avatar değişmedi. Üretim düğmesine eklenmedi, telefonlarda denenmedi.
- Dişler artık ıslak (kullanıcının isteği: dişler ıslak olur, daha doğal görünsün). Önceden mat, tebeşir gibiydi.
  - Dişlerin, diş etinin ve dilin üstüne ince bir tükürük tabakası eklendi: ön dişlerde keskin, pencere gibi yansımalar ve
    kenarlarda ince parıltılar; diş eti ve dil daha az, yumuşak bir nem. Ağzın derinliği ve boğaz karanlık kalıyor.
  - Avatarı yeniden yapmak gerekmiyor. Testler 22/22; üç uygulama derlendi, Mac uygulaması yeniden açıldı. Telefonlarda
    denenmedi. Önce/sonra görseli ve yakın konuşma videosu çizildi.
- Avatarlara duygu ve boşta canlılık eklendi (kullanıcının isteği). Mac uygulamasının yan panelinde yeni "Duygu" kartı: Neutral, Happy,
  Sad, Angry, Surprised. Birine basınca yüz yaklaşık bir saniyede o ifadeye geçiyor; şiddet kaydırıcıyla ayarlanıyor.
  - İfadeler duygu bilimindeki yüz hareketi tariflerinden (FACS). Mutlu: gülümseme, yanaklar kalkar, gözler kısılır. Üzgün: kaşların
    içi kalkar, ağız köşeleri düşer, kapaklar ağırlaşır. Kızgın: kaşlar çatılır, gözler kısılıp dikleşir, dudaklar bastırılır.
    Şaşkın: kaşlar kalkar, gözler açılır, çene biraz düşer.
  - Yüz dururken de canlı: nefesle burun kanatları hafifçe açılır, kaşlar ve dudak köşeleri yavaşça kıpırdar, ara sıra bakış kayar.
    Bunlar da duyguya göre değişiyor: üzgünken bakış aşağıda ve nefes yavaş, kızgınken bakış sabit, şaşkınken bakışlar sık.
  - Konuşurken duygu sürüyor; çene ve dudakları konuşma yönetiyor, gülümseme gibi köşe hareketleri kalıyor.
  - Ortak C++ denetleyicide; telefonlar aynı kodu kullanıyor ama henüz düğmeleri yok. Duygu seçilmeyince eski davranış birebir aynı.
  - Testler 22/22; üç uygulama derlendi, Mac uygulamasında beş duygu denendi. Konuşma ve duygu birlikte yalnız videoda denendi, uygulamada değil.
    Beş duygunun yan yana görseli ve iki video (konuşmasız, konuşurken) çizildi. Bu avatarda mutlu ifade hâlâ biraz hafif.
- Konuşurken baş hareketi tarzlara ayrıldı (kullanıcının isteği). Mac uygulamasının yan panelinde yeni "Konuşurken baş" kartı:
  Calm, Happy, Excited, Super Excited. Yalnız ses dosyasıyla konuşurken oynuyor; susunca baş duruyor (önceden susarken de oynuyordu).
  - Hareket artık konuşmanın kendisinden geliyor: vurgulu hecelerde baş hafifçe eğiliyor, ses sürdükçe dönüşler genişliyor.
    Önceden konuşmadan bağımsız sabit dalgalardı.
  - Calm: neredeyse sabit, en çok 6° dönüş. Happy: başı yana daha çok eğiyor, 12°. Excited: 19°, hecelerle hafif zıplıyor.
    Super Excited: 28°'ye kadar hızlı dönüşler, güçlü vurgularda kısa baş sallamaları. "Hareket" kaydırıcısı miktarı ayarlıyor.
  - Ortak C++ denetleyicide; dışa aktarılan konuşma videosu da seçili tarzı kullanıyor. Telefonlarda düğmesi yok.
  - Testler 22/22; üç uygulama derlendi, kart Mac uygulamasında açıldı. Hareketin kendisine uygulamada ses çalarak bakılmadı,
    aynı ses dosyasıyla dört tarzın yan yana videosu çizildi.
- Örnek seslere yeni bir klip eklendi (kullanıcının isteği): `11_af_heart_3` (29 sn, İngilizce, 24 kHz). M/B/P dudak kapanmaları
  diğer kliplerdeki gibi bulundu (19 kapanma). Mac, iPhone ve Android uygulamalarına girdi; Mac uygulamasının listesinde görünüyor.
  Ses dosyaları depoda değil (`ios-capture/Resources/`, `android-app/app/src/main/assets/`), yalnız bu Mac'te.

## 17 Aralık 2026

- Avatar artık beklerken gerçek bir insan gibi davranıyor (kullanıcının isteği: iki dakikalık doğal bir bekleme, sağa sola
  bakan gözler, oynayan baş). Bir duygu seçiliyken iki dakikalık turlar halinde oynuyor; her tur farklı.
  - Çoğu zaman karşısındakine bakıyor; ara sıra yana, uzağa, aşağı (düşünür gibi) ya da yukarı bakıyor. Önce gözler gidiyor,
    baş arkasından geliyor; baş dönerken gözler hedefte kalıyor.
  - Göz kırpma artık sabit aralıklı değil: düzensiz, bazen bakışla birlikte, bazen iki kez üst üste ya da yarım.
  - Arada gülümsüyor, kaşlarını kaldırıyor, dudaklarını bastırıyor ya da ıslatıyor, yutkunuyor, iç çekiyor.
  - Baş hiç tam durmuyor: hafif salınım, nefesle küçük hareket, yarım dakikada bir duruş değişikliği.
  - Duyguya göre değişiyor: üzgün aşağı bakıyor ve yavaş, kızgın uzun uzun dik bakıyor ve az kırpıyor, şaşkın etrafa hızlı bakıyor.
  - Konuşmaya başlayınca bakış karşıdakine dönüyor, baş konuşmanın hareketine geçiyor.
  - Mac uygulamasının Duygu kartında yeni "Bekleme" bölümü: turun süresi, avatarın o an ne yaptığı ve turun planı bir şeritte.
  - Ortak C++ denetleyicide; telefonlar aynı kodu kullanıyor ama düğmeleri yok. Testler 22/22; üç uygulama derlendi, Mac
    uygulamasında bölüm çalışıyor. Beş duygunun iki dakikalık videoları çizildi. Konuşmaya geçiş uygulamada sesle denenmedi.
- Duygu geçişleri doğallaştı (kullanıcının isteği: geçişler çok ani, robot gibi). Önceden yüzün her yeri aynı anda ve en
  hızlı başta değişiyordu; nefes de geçişte bir an titriyordu.
  - Şimdi her bölge yumuşak başlayıp yumuşak bitiyor ve duygunun kendi sırasıyla geliyor: gülümsemede önce dudak köşeleri,
    sonra yanaklar ve gözler; şaşkınlıkta önce kaşlar ve gözler, sonra çene; üzüntü yavaş.
  - Her geçiş biraz farklı (küçük rastgele gecikme ve hız), yüzün bir yanı biraz geride, yolda hafif dalgalanma var.
  - Geçişle birlikte çoğu zaman bir göz kırpma ve kısa bir baş hareketi: şaşkınlıkta baş geri çekiliyor, üzüntüde iniyor.
  - Gözler yeni duygunun bakışına tek sıçramayla geçiyor; baş duruşu da yavaşça değişiyor.
  - Testler 22/22; üç uygulama derlendi; Mac uygulamasında denendi. Yedi duygu arası geçiş videosu çizildi.
- Geçişler yavaşlatıldı ve gürültüsü artırıldı (kullanıcının isteği: geçişler hâlâ hızlı, gürültü olabildiğince artsın).
  - Süreler yaklaşık 2,5 katı: şaşkınlık 0,7 sn, mutluluk 1,5–2 sn, üzüntü 2,5–3 sn; giden ifade 2–2,6 sn'de çekiliyor.
  - Gürültü: her bölge ve her şekil ayrı gecikme ve hızla geliyor, yolun ortasında duraksıyor, dalgalanıyor; bir yan
    0,2 sn'ye kadar geride; vardıktan sonra ifade daha çok kıpırdıyor.
  - Mac uygulamasının Duygu kartına "Geçiş süresi" (0,25×–3×) ve "Gürültü" (%0–200) kaydırıcıları eklendi.
  - Testler 22/22; üç uygulama derlendi. Gürültü %100 ve %200 yan yana video çizildi.
- Duygular sıfırdan kuruldu (kullanıcının isteği: geçişler hâlâ robot gibi; blendshape'lerle yüzü istediğimiz gibi kuralım).
  - Sabit duygu pozları kaldırıldı. Yüz 18 kas grubundan (FACS) kuruluyor; her duygu zamana yayılan bir performans: kaslar
    sırayla tepeye çıkıyor, sonra daha hafif bir düzeyde kalıp dalga dalga kabarıp yumuşuyor.
  - Duygunun kendi anları var: mutlulukta gülümseme yeniden kabarıyor ve arada sessiz gülme; üzüntüde keder dalgası ve
    titreyen çene; kızgınlıkta burun ve dudakta kabarma; şaşkınlıkta ilk irkilmeden sonra meraklı bir yüz ve yeniden bakış.
  - Geçişte eski duygu önce gevşiyor, yüz kısa bir an duruyor, sonra yenisi geliyor; iki duygu artık karışmıyor.
  - Testler 22/22; üç uygulama derlendi. 68 saniyelik video çizildi. Sınır: rigde ifade kırışıkları yok.
- Baş hareketleri yumuşatıldı (kullanıcının isteği: baş çok ani hareket ediyor). Baş saniyede 100 dereceye varan hızla dönüyordu;
  artık en çok 15–27. Baş gözlerden biraz sonra ve daha yavaş geliyor, bakışlarda daha çok gözler dönüyor. Bütün baş hareketi
  ağır bir baş gibi yumuşak bir yay süzgecinden geçiyor. Testler 22/22; üç uygulama derlendi; video çizildi.
- Göz hareketleri yumuşatıldı (kullanıcının isteği: gözler çok ani dönüyor). Gözler saniyede 600 dereceye varan hızla sıçrıyordu;
  videoda bu bir iki karelik ışınlanma gibi görünüyordu. Artık sıçramalar daha yavaş (20 derecelik bakış 0,2 sn), daha seyrek
  ve daha küçük; göz kenara sert değil yumuşakça varıyor. Testler 22/22; üç uygulama derlendi; video çizildi.
- Konuşurken baş tarzları da yumuşatıldı (kullanıcının isteği). Super Excited saniyede 146 dereceye varan, sarsıntılı başı
  sallamalar yapıyordu; artık en çok 63. Calm, Happy ve Excited de buna göre sakinleşti. Vurgular daha geniş bir pencereden
  ölçülüyor, zıplama ve sallama daha yavaş, poz da her tarzın canlılığına göre ayarlanmış bir yay süzgecinden geçiyor.
  Tarzlar arasındaki fark korundu. Testler 22/22; üç uygulama derlendi; dört tarzın yan yana videosu çizildi.
- İki ses modeli karşılaştırıldı (kullanıcının isteği: uygulamadaki `mel2blendshape` ile yeni gelen çok avatarlı model;
  hangisi blendshape'leri daha doğru veriyor). Aynı mel, aynı Core ML çalıştırma (`tools/compare_speech_models.py`).
  - Yeni modelin görmediği 30 test klibinde (6095 kare, videodan MediaPipe etiketi) ağız kanallarında yeni model açık ara
    önde: JawOpen r 0,11 → 0,42, Pucker 0,22 → 0,55, UpperUp 0,08 → 0,50, Smile 0,18 → 0,59. Eskisi kendi en iyi kaymasında
    bile (0,30 / 0,34 / 0,27 / 0,34) geride. Bu ölçüt yeni modelin kendi etiket türü; ona ev sahibi avantajı veriyor.
  - Bağımsız ölçüt, uygulamanın 11 klibindeki 71 M/B/P: yeni modelde çene kapanma anında 0,46'ya iniyor (sıradan ana göre),
    eskide hiç inmiyor (1,04). Eskisi ~5 kare (~170 ms) erken; o kaymayla 0,71.
  - Yeni modelin zayıfı: sessizlikte ağız biraz açık kalıyor (konuşmanın %14'ü, eskide %6); MouthRoll/Press iki modelde de zayıf.
- Yeni ses modeli uygulamalara bağlandı (kullanıcının isteği). iPhone, Android ve Mac uygulaması artık onu kullanıyor;
  eski model `assets/models/speech_v1` ve `config/speech_model_v1.txt` olarak duruyor.
  - Kod değişmedi; yalnız model paketi ve ayar dosyası. Ağız kanalları MediaPipe ölçeğine geri çevrildi, dinlenme değeri
    çıkarıldı; çene eskisi kadar açılıyor; ağın sesle ilgisiz göz ve kaş çıktıları bırakıldı (denetleyici yapıyor).
  - Ortak C++ ile Core ML arasında en çok 0,0024 fark. Testler 22/22; üç uygulama derlendi. Mac uygulamasında iki konuşma
    yolu da yeni modelle denendi; telefonlarda denenmedi.
  - IMG_1183 avatarıyla eski ve yeni model yan yana video çizildi. Açık kalan: yuvarlak ünlüler (O, U) yeni modelde daha zayıf.
- İki ağ Mac uygulamasında Roger sesiyle (ElevenLabs, 23 s) ve IMG_1220 avatarıyla (K1) karşılaştırıldı (kullanıcının isteği).
  - Mac uygulamasının konuşma kartına "Yeni ağ / Eski ağ (v1)" seçimi eklendi; eski ağ yalnız ortak C++ ile çalışıyor.
    `out/mac_app/sounds/` içindeki sesler kapanma dosyalarıyla listede kendiliğinden çıkıyor.
  - Uygulamanın penceresi iki ağla kaydedildi; sesle hizalanıp 4K yan yana video yapıldı (`out/speech_models/roger/`).
  - Bu seste yeni ağ M/B/P'de biraz daha iyi kapanıyor (%56 / %38) ve daha çok kanal kullanıyor; eski ağ ağzı büzerek oynatıyor
    (`mouthPucker` 0,80). M/B/P'de ikisi de kendi başına zayıf, uygulamada kapanma dosyası kapatıyor.

## 18 Aralık 2026

- Bir avatarı blendshape'leriyle tek bir GLB dosyasına yazan araç yazıldı: `tools/export_avatar_glb.py` (kullanıcının
  isteği: IMG_1220 avatarı, K1). 55 blendshape (ARKit adları), dokular, gözler, ağız ve saç tek ağda.
  - Ağ, uygulamaların çizdiği hâliyle alınıyor. Renderer'a `export` iş satırı eklendi; telefonlarda kullanılmıyor.
  - Dudak mühürü dinlenme şekline, renderer'ın göz dönüşleri `eyeLook` şekillerine işlendi. Saç deriyle birlikte
    hareket ediyor.
  - Blender'da açılıp on iki pozda çizildi; hepsi doğru. Kirpikler ve göz kapağının kayması dosyada yok.

## 21 Aralık 2026

- Mac uygulamasındaki yapı iPhone'a taşındı ve iPhone 13'te çalıştırıldı (kullanıcının isteği: Mac'te ne varsa aynısını
  iPhone'da görelim).
  - Avatar ekranında Mac'teki dokuz kart aynı sırayla: Duygu (bekleme ile), Konuşurken baş, Sahne, Performans, Işık,
    Baş ve boyun, Konuşma, Blendshape'ler, Dışa aktar. Ağ görünümü, kamera düğmesi ve oynatma çubuğu avatarın üstünde.
  - Kartlar ve avatarı oynatan kod artık iki uygulamada aynı dosyalar (`ios-capture/Sources/Studio/`); biri değişince öteki de değişir.
  - Ana ekranda avatara ad verme ve ayrıntılar (boyut, üretim süreleri) eklendi. Konuşma videosu seçili baş tarzı ve ışıkla çiziliyor.
  - Mac'te videodan yapılan avatarlar telefona kopyalanıp açılabiliyor; IMG_1220 avatarı (K1) telefonda.
- Telefonda gözler düz renk çiziliyordu: 15 Aralık'taki göz ıslaklığı telefonda hiç denenmemişti. Malzemedeki çok küçük
  sayılar telefonun 16 bitlik hesabında sıfırlanıyordu; düzeltildi. Mac'in çizimi değişmedi (fark 0).
  Android'in malzemeleri de yeniden derlendi; Galaxy A56'da gözler doğru çiziliyor.
- iPhone 13'te ölçülen: konuşurken 60 kare/sn, kare başına işlemci ~4,5 ms; yeni ses ağı 8 sn'lik klibi 0,1 sn'de işliyor;
  üç fotoğraftan avatar 11,3 sn. Konuşma videosu telefonda üretildi (23 sn, 1080×1920).
- Denenmeyen: iPhone'da canlı kamera (başın üç açısı telefonda yeni, kamera açılmadan sınanamadı).
- Aynı yapı Android'e de taşındı ve Galaxy A56'da çalıştırıldı: dokuz kart aynı sırayla, ağ görünümü, oynatma çubuğu, tam ekran,
  avatara ad verme ve ayrıntılar. Kartların düğmeleri telefonda dokunularak denendi.
  - Android'de ilk kez: duygu ve bekleme, konuşurken baş hareketi, ışık ayarı, elle blendshape, eski ses ağı, Mac'te videodan yapılan
    avatarlar (saçıyla). Avatarın başı kameradaki başı üç yönde izliyor.
  - Başın açıları kayıtlı 10 görüntüde Mac'in ölçümüyle karşılaştırıldı: ortalama fark 0,2–0,3°.
  - Galaxy A56'da ölçülen (IMG_1220 avatarı): konuşurken 60 kare/sn, kare başına işlemci 9–11 ms, bellek 463 MB. 23 sn'lik video 49 sn'de
    üretildi, görüntüsü iPhone'unkiyle aynı. Üç fotoğraftan avatar 27 sn (yarısı yüzey normalleri ve doku).
  - Telefon yaklaşık yarım saatlik deneme sonunda, şarj olurken ısındı: pil 25 → 37 °C, ısı durumu "orta". Hız düşmedi.
  - Denenmeyen: Android'de canlı kamera (kayıtlı görüntülerle denendi, kamera açılmadı).
- Hedef (kullanıcı): iPhone ve Android, fotoğraf yerine videodan ve Mac'e bağlı olmadan avatar yapsın; saç şimdilik dışarıda.
  - Object Capture iPhone 13'te yok (telefonda denendi, iOS 26.2.1: desteklenmiyor), Android'de hiç yok. Yerine kendi yöntemimiz ortak
    C++'ta yazıldı: kamera konumları (`head_cameras.cpp`) ve yüzey (`head_scan.cpp`). Şimdilik Mac'te komut satırından çalışıyor.
  - IMG_1221 videosunda, Object Capture'dan hiçbir şey almadan: 48 karenin 47'si yerleşti; yüz, kulak ve boyunda yüzey Object
    Capture'ınkinden ortanca 1,7 mm uzakta.
  - Bu modelden Mac'in sonraki adımlarıyla yapılan saçsız avatar, Mac'in avatarından yüzün önünde ortanca 0,8 mm farklı.
    Kusurları: yanakta kare birleşme izi, alında saç kalıntısı, dar çene ve boyun.
  - Kalan: dokunun ve sonraki adımların (kulak, çene altı, boyun, ten) Python'dan C++'a taşınması.
- Telefonlar artık fotoğraf yerine video alıyor (kullanıcının isteği). Uygulamada yönlendirmeli çekim ve galeriden seçme, iPhone'da ve Android'de.
  - Çekim beş bölüm: önden, bir yan, öbür yan, alttan, dişler. Baş döndükçe halkanın çizgileri yeşile dönüyor; hızlı dönülen açılar yeniden isteniyor. Tepe çekilmiyor (yalnız saç için gerekli).
  - Kural iki uygulamada aynı (ortak C++) ve kullanıcının beş eski videosuyla sınandı.
  - Avatar şimdilik videonun en iyi üç karesinden yapılıyor, saçsız. Kendi 3B yöntemimiz telefona henüz taşınmadı.
  - 40 sn'lik videodan avatar: iPhone 13'te 17 sn, Galaxy A56'da 47 sn.
  - iPhone'da ortak kodun hataları yakalanmıyordu ve uygulama kapanıyordu; düzeltildi.
  - Ekranlar kameranın yerine video oynatılarak denendi. Gerçek kamerayla çekim ve "dişler" bölümü gerçek yüzle denenmedi.
  - Mac'te kullanılan beş video iki telefonun galerisine kondu, avatarları telefonlarda yapıldı: iPhone 13'te 20–33 sn, Galaxy A56'da 50–62 sn. iPhone ısınınca 66 sn'ye çıktı.
    Beşi de gözle Mac'in saçsız avatarına yakın. Yol üstünde kare seçimi, mercek bulma ve Galaxy'deki bir çökme düzeltildi.
- Kendi 3B yöntemimiz iki telefona da taşındı: avatar artık üç kareden değil, bütün videodan yapılıyor. Mac'e ve Object Capture'a gerek yok, saç hâlâ dışarıda.
  - Yöntemin tamamı ortak C++'ta. 48 kare seçiliyor, kameralar bulunuyor, başın yüzeyi ölçülüyor, avatar buna oturtuluyor; kulaklar, çene altı ve boyun da kişinin kendisinden.
  - Beş video iki telefonda denendi, onu da bu yolla yapıldı. Yüzün önü Mac'in avatarından ortanca 0,5–1,0 mm farklı.
  - Süre: iPhone 13'te 53 sn (ısınınca 93), Galaxy A56'da 89–106 sn. Üç kareli yoldan uzun: o 20–66 ve 50–62 sn'ydi.
  - Düzeltilen kusurlar: boyunda renk çizgisi, alında saç izi, kulak arkasında siyah saç, göz küresinde koyu lekeler, yanlış iris rengi.
  - Denemede Galaxy'nin video çözücü servisi kilitlendi (uygulama aynı anda çok çözücü açıyordu); telefon yeniden başlatıldı, uygulama tek çözücüye geçirildi.
  - Testler 24/24. Denenmeyen: gerçek kamerayla çekim, dişler. IMG_1220'de alında perçemden hafif iz kalıyor.

## 22 Aralık 2026

- Mac uygulamasında avatar yapılan bütün videolar telefonlarda sıfırdan denendi (kullanıcının isteği). Kitaplıktaki avatarlar beş ayrı videodan geliyor; U2, IMG_1183'ün eski bir avatarı.
  - Galaxy A56'da videolar galeriden dokunularak seçildi, iPhone 13'te aynı yoldan komutla verildi. On avatarın onu da yeni 3B yöntemle oldu, yedek yola düşen yok.
  - Süre: iPhone 13 56–74 sn, Galaxy A56 87–96 sn. Yüzün önü Mac'in avatarından ortanca 0,5–1,0 mm farklı; sonuç dünkünün aynısı.
  - Mac'ten görünür farklar: saç yok; IMG_1183'te çene altında sakal gölgesi daha koyu; IMG_1183'te boyun ve omuz derisi daha düz.
- Bu denemede görülen iki kusur düzeltildi (kullanıcının isteği), ortak C++'ta, iki telefonda birden.
  - IMG_1183'te çene kenarındaki kara bant: yandan çekilen karelerdeki gölge deriye işleniyordu. Kenar artık hemen üstündeki sakalın aydınlığına göre açılıyor, teller korunuyor.
  - IMG_1183'te boyun ve omuzların plastik gibi düz kalması: alından doku alınamayınca işlem vazgeçiyordu. Artık daha küçük parçalarla da deniyor.
  - Çene altındaki kırışık çizgiler de yumuşatıldı. Diğer dört kişide sakal değişmedi; Mac'e göre şekil ölçüleri aynı.
- Saça geçildi (kullanıcının isteği: Mac'teki sonucun aynısı telefonlarda da olsun). Önce Mac'te, Object Capture'dan hiçbir şey almadan beş videoda denendi.
  - Mac'in saç adımları (kesme, deriye işleme, tepeyi ve arkayı tamamlama) bizim ölçtüğümüz yüzeyle de çalışıyor. Beş kişinin de saçı önden ve yandan Mac'inkine yakın.
  - Başın öne eğildiği, yüzün görünmediği karelerin kameraları artık bulunabiliyor: kareler saçtaki ve ciltteki ayrıntıyla birbirine zincirleniyor. Üç videodaki 203 eğik karede Object Capture'dan ortanca 0,7°, 0,9° ve 3,1° uzakta.
  - Saç yüzeyi Object Capture'ınkinden yanlarda yaklaşık 1 mm, tepede 1,2–3,2 mm uzakta.
  - Kusurlar: tel dokusu daha bulanık; IMG_1221'de kulak önünde açık leke; IMG_1220'de ense saçı fazla açık; bazı alınlarda pütür.
- Saç iki telefona da taşındı (kullanıcının isteği). Yöntem ortak C++'ta; videodan yapılan avatar artık telefonda saçlı çıkıyor, Mac'e gerek yok.
  - Çekime yeni bir bölüm eklendi: "Tepeden". Kişi başını öne eğiyor, saçının tepesi görünüyor; o sırada ekranı göremediği için bittiğini ses ve titreşim haber veriyor.
  - Beş video iki telefonda yeniden yapıldı. İlk turda on avatarın ikisinde başın arkası kel kaldı: kod, saçın nereye indiğini kulağın arkasında arıyordu, telefon ise orayı çoğu zaman görmüyor. Artık kulağın yeri kullanılıyor.
  - Aynı düzeltme, kulak arkasındaki yırtık saç parçalarını ve ense ile kulak arasındaki kel kamayı da giderdi.
  - Saç, süreyi uzattı: avatar iPhone 13'te 95–126 sn, Galaxy A56'da (ısınmışken) 144–201 sn.
  - Yeni bölüm kayıtlı bir videoyla iki telefonda denendi; gerçek kamerayla denenmedi.
  - Kalan kusurlar: teller Mac'inkinden bulanık; başın arkası hiç görülmediği için yanlardaki saça bakılarak çiziliyor; IMG_1222'de tepe biraz sivri.
  - Testler 26/26.
- iPhone 13'te yeni çekilen bir videodan avatar yapılırken uygulama kapandı (kullanıcı bildirdi). Sebep kod hatası değil, bellek: iOS uygulamayı 2098 MB sınırını aşınca kapattı.
  - Seçilen 80 kadar kare tam boyda bellekte duruyordu. Artık her kareden yalnız başın çevresi tam boyda tutuluyor, kareler sırada birikmiyor; cilt dokusu adımı da işi biten tabloları hemen bırakıyor.
  - Avatar değişmedi: beş videoda geometri, doku ve saç bayt bayt aynı. Testler 26/26.
  - Galaxy A56'da en yüksek bellek 2179 MB'tan 1719 MB'a indi.
  - iPhone 13'te ilk 60 saniyenin tepesi 1,72 GB'tan 0,90 GB'a indi. Bütün işin tepesi, cilt dokusu düzeltilmeden önce, 1,48 GB'tı (cilt dokusu adımında).
  - Son hâl iPhone 16'da baştan sona ölçüldü ve ikinci bir sebep bulundu: ana ekrandaki canlı avatar, ekrandan çıktıktan sonra görünmeden yeniden kuruluyor ve bir daha kapanmıyordu.
    Yeni avatar yapılırken 380 MB kadar fazladan yer tutuyordu. Düzeltilince tepe 1710 MB'tan 1362 MB'a indi. Android'de bu kusur yok.
  - Kapanma yeniden üretilemedi. Olası açıklama: tam boy kareler (1,72 GB) ile arkada kalan sahnenin (0,38 GB) toplamı iPhone 13'ün 2,1 GB sınırına denk geliyor.
- iPhone denemeleri bundan sonra iPhone 16'da (kullanıcının kararı). Kullanıcının videosundan avatar 52–67 sn'de çıktı. Uygulama bu telefona HubX imzasıyla kuruluyor.
- Mac'in avatar yaparken attığı adımlar telefonlara da taşındı (kullanıcının isteği: aynı kalite, bellek ikinci planda). Karşılaştırmanın ölçüsü IMG_1220'nin Mac'teki avatarı.
  - Yüzey artık tam ayarla ölçülüyor: 24 yerine 48 kareye kadar, daha ince ızgara.
  - Saçın rengi cildinkiyle aynı ışığa getiriliyor. Pencereden gelen mavilik kayboldu; IMG_1260'ta saçın %28'i mavi çıkıyordu, şimdi %0.
  - Favoriler ve saç çizgisi kareden geliyor. Göz kapağının dinlenme açıklığı ve dişlerin görünme miktarı da videodan ölçülüyor.
  - Kulağın arkasına boyanan siyah şerit giderildi: kod, kulağın gölgesini saç sanıyordu.
  - Saçın üçgenleri 107 binden 36 bine indi; görünüş aynı. iPhone 16 53 yerine 57 kare/sn, ısınmış Galaxy A56 23–28 yerine 29–33 kare/sn çiziyor.
  - Mac'in avatarından yüzün önünde uzaklık: iPhone 16'da 0,70 mm, Galaxy A56'da 0,82 mm. iPhone 13'te hafif ayarla 0,90 mm, Galaxy'de 0,98 mm'ydi.
  - Süre uzadı: iPhone 16'da 157 sn, ısınmış Galaxy A56'da 446 sn. Yüzey ölçümü hızlandırılmasaydı iPhone'da 240 sn'ydi.
  - Object Capture iPhone 16'da da çalışmıyor (denendi); yüzey bu yüzden kendi yöntemimizle.
  - Kalan farklar: tepedeki parlak teller ve çene altındaki sakal Mac'te daha belirgin; Galaxy'de kulak memesinin altında küçük bir koyu nokta var. iPhone'un bellek tepesi bu ayarla ölçülemedi (kayıt aracı takıldı); iş kapanmadan bitti.
  - Testler 26/26.
- Avatarın altına varsayılan bir beden geldi (kullanıcının isteği). Kafa, kendi boynuyla bu bedenin üzerine oturuyor.
  - Beden Microsoft Rocketbox'tan (MIT lisansı): fotoğraftan dokulu tişört, kot ve ayakkabı. Ellerin rengi kişinin kendi cildinden.
  - Hareketleri hazır duruş değil: her eklemin, yüzdeki blendshape'ler gibi kendi ağırlığı var (kol, dirsek, el, parmaklar, sırt, bacak, diz, ayak; 48 değer). Ayaklar yerde kalıyor, kafa göğüsle birlikte gidiyor.
  - Mac uygulamasına "Beden" kartı eklendi: şekilden bölge seçiliyor, eklemleri sürgüyle oynuyor; Yüz, Yarım ve Tam boy görünümleri ve altı örnek duruş var.
  - Kafa omuzların üstünde fazla yüksek duruyordu (kullanıcı fark etti); beden 2,5 cm yukarı, 1,8 cm öne alındı. Boynun yanındaki üçgen lekeler de giderildi.
  - Omuzlar kafaya göre büyüktü (kullanıcı fark etti); beden %5 küçültüldü, omuzlar ayrıca daraltıldı: toplam yaklaşık 52 cm'den 46 cm'ye. Yaka da boyna yaklaştırıldı.
  - Bedensiz görünüm değişmedi: iki sahnede önceki sürümle piksel piksel aynı. Testler 26/26.
  - Çalışma yalnız IMG_1220 üzerinde sürüyor (kullanıcının kararı). Beden telefonlarda henüz yok.
- Beden sahnede yürüyor ve zıplıyor (kullanıcının isteği: olduğu yerde değil, sahnede dolaşsın).
  - Hazır animasyon değil: her an aynı eklem değerleri hesaplanıyor, elle verilen değerler üstüne ekleniyor. Yürürken konuşabiliyor, el sallayabiliyor.
  - Basan ayak yerine sabitleniyor, beden onun üzerinden geçiyor. Ölçülen kayma yürürken yok denecek kadar az; durup yerleşirken en çok 4,4 mm.
  - Kamera onu izliyor, zıplarken biraz geri çekiliyor. "Beden" kartına Sahnede yürü, Zıpla, Ortaya dön düğmeleri ile hız, adım boyu ve zıplama ayarı eklendi.
  - Testlere yürüyüş denetimi eklendi. Ofis sahnesinin arka planı bulanık bir duvar olduğundan ve zemini görünmediğinden dolaştığı yer az belli oluyor.
  - Kalan kusur: kol tam öne kalkınca koltuk altında, yakından görünen hafif bir iz.
- Avatar gerçek 3D mekânlara yerleştirildi (kullanıcının isteği: sahneler çok durağandı). Beş mekân var: loft, kafe, gece sokağı, iskele, galeri. Mac uygulamasında "Sahne" kartından resimleriyle seçiliyor.
  - Önce önizlemeler gösterildi, kullanıcı onayladı. Modeller, dokular ve gökyüzleri Poly Haven'dan (CC0); mekânlar Blender'da kuruldu.
  - Her mekânın ışığı ayrı: alçak güneş, sıcak lambalar, neon, gün batımı, yumuşak tavan ışığı. Avatar da o mekânın ışığını alıyor, gölgesi zemine ve eşyalara düşüyor.
  - Zaten gölgede olan yere ikinci bir gölge düşmüyor.
  - Uzaklık sürgüsü artık avatarı yeniden yüklemiyor, kamera anında gidiyor. Kamera duvarların içine girmiyor.
  - Işık kartı mekânı da değiştiriyor (şiddet, renk, oda ışığı); dokuya işlenmiş güneş lekelerinin yeri sabit.
  - Eski dört sahne değişmedi: önceki sürümle piksel piksel aynı. Testlere mekân denetimi eklendi; kafede yürüme alanına taşan bar taburelerini o buldu.
  - Mekânlar ve beden telefonlarda henüz yok. Islak sokakta avatarın kendi yansıması yok.

## 23 Aralık 2026

- Beş mekân tamamlandı ve hepsi Mac uygulamasında açılıp denendi.
  - Avatarın gölgesi iskelede neredeyse görünmüyordu: zeminde güneşin yalnız mat yansıması hesaba katılıyordu, parlak yansıması da eklendi. Beş zemin yeniden işlendi.
  - Uygulama bir mekân seçiliyken kapanıp açılınca kafa odada bedensiz duruyordu; artık bedeniyle açılıyor. Mekân resimleri kartta boşluk kalmadan diziliyor.
  - Beş mekânın videosu çizildi (42 sn, 1080p, IMG_1220): yürüyor, el sallıyor, konuşuyor; kamera iki yana dönüyor.
  - Eski iki sahne (ofis, dış mekân) yine piksel piksel aynı. iPhone uygulaması derleniyor, telefonda denenmedi. Testler 28/28.
- Beden, giysiler ve hareketler baştan yapıldı (kullanıcı bedeni sevmedi, hareketleri çok kötü buldu; Blender'da yapılmasını istedi).
  - Beden ve eller MakeHuman'dan (CC0). Tişört, kot ve ayakkabı burada modellendi. Kumaş, bedenin üzerine hesapla düşürülüyor; kol kalkınca ya da diz bükülünce kıvrımları değişiyor.
  - Blender'ın kendi kumaş hesabı dikişlerde yırttı; bu adım için ayrı bir hesap yazıldı.
  - Parmaklar tek tek oynuyor: her parmağın dört ayrı değeri var, iki elde 40. Biri oynarken öteki parmaklar hiç kımıldamıyor (ölçüldü).
  - Bütün hareketler elle, anahtar karelerle yapıldı; kaydedilmiş insan hareketi kullanılmadı (kullanıcının kararı). Canlı duruş, üç hızda yürüyüş, zıplama, dokuz jest ve konuşurken eller.
  - Hızlı ve keskin dönüşte ayak, olması gereken yerden 8,3 mm sapıyordu: bacak geriye açılma sınırına dayanıyordu. Artık leğen kemiği öne eğiliyor; sapma 2,4 mm.
  - "Beden" kartına elin çizimi (parmak seçmek için), sekiz el duruşu, dokuz hareket düğmesi, "Canlı dursun" ve "Konuşurken ellerini kullansın" eklendi. Uygulamada denendi.
  - Çalışma yine yalnız IMG_1220 üzerinde. Beden telefonlarda henüz yok.
  - Kalan sınır: konuşurken eller söze göre değil, hazır bir döngüyle oynuyor.
  - Beş mekânda yeni video çizildi (41 sn, 1080p). iPhone uygulaması derleniyor, telefonda denenmedi. Testler 28/28.
- Yürüyüş baştan canlandırıldı, avatar klavyeyle gezdirilebiliyor (kullanıcı yürüyüşü beğenmedi, örnek bir video gönderdi; oyundaki gibi W A S D ve boşluk istedi).
  - Örnek video, satılan bir hareket kaydı paketinin tanıtımı. Hareketi oradan alınmadı; yalnız bakılarak yürüyüş yine elle yapıldı. Paket satın alınırsa dosyası bağlanabilir.
  - Farkı şuydu: bizimkinde arkadaki bacak düz kalıyor, adım makas gibi açılıyordu. Şimdi diz bükülüyor, topuk kalkıyor, kollar gevşek sallanıyor. Eklem açıları normal insan yürüyüşünün değerleriyle karşılaştırıldı.
  - Tuşlar: W A S D yön, Shift hızlı, boşluk zıplama. Düğmeler de duruyor. Basılan tuşlar sahnenin köşesinde yanıyor.
  - Duvara ve eşyaya girmiyor, kenarından kayıyor; engeller mekânın kendi modelinden okunuyor. Yürürken zıplayınca ileri sıçrıyor.
  - Hızlı yürürken kalça iki karede 3 cm düşüyordu; ölçümle bulundu ve düzeltildi. Planlanan yerden ayak sapması 2,4 mm'den 0,03 mm'ye indi.
  - Kalan sınır: en keskin dönüşlerde taban kenarı bir iki kare boyunca 2,4 cm'ye kadar yere giriyor.
  - "Yürü" ve "Ortaya dön" de, klavyeyle bir eşyanın arkasına götürülmüşse çevresinden dolaşarak geliyor.
  - Yeni video çizildi (43 sn, beş mekân; basılan tuşlar görünüyor). Uygulamada tuşlar kısa dokunuşla denendi. iPhone uygulaması derleniyor, telefonda denenmedi. Testler 28/28.
- Yeni konuşma modeli (tcb3) Mac, iPhone ve Android uygulamalarına bağlandı.
  - Ortak C++ kodu bu ağ türünü (nedensel TCN) çalıştırıyor; paketin kendi beklenen çıktılarıyla farkı milyonda bir düzeyinde.
  - Dudaklar M/B/P'de ek katman olmadan kapanıyor (71 kapanmanın hepsinde); 17 Aralık ağı tek başına %82'sinde kapatıyordu. İleriyi duyma payı 210 ms'den 50 ms'ye indi.
  - Ağız konuşurken eskisinden daha açık, dişler daha çok görünüyor; kareden kareye değişim daha sert, çünkü yapanın notuna göre yumuşatma eklenmedi.
  - Eski ve yeni ağın 4K videosu çizildi (29 sn, IMG_1220, galeri, bedensiz, `11_af_heart_3`). Eski ağlar karşılaştırma için kartta duruyor.
  - İki motor da Mac uygulamasında denendi; ana uygulamaya dokunulmadı.
  - iPhone 16'ya ve Galaxy A56'ya kuruldu, orada denendi: aynı klipte ağırlıklar Mac'inkiyle aynı (en çok 0,0000005 fark). 8 saniyelik klip iPhone'da 91 ms, A56'da 376 ms sürüyor; akan ses iki telefonda da yetişiyor.
- Konuşurken "tavşan dişi" düzeltildi (kullanıcı yeni modelden sonra Mac'te ve telefonda dişleri çok uzun ve önde buldu).
  - Dişin kendisi uzamamıştı; yeni modelin değerleri bizim yüzde üst dudağı fazla kaldırıyordu. Görünen üst diş ortalama 6,6 mm'den 4,2 mm'ye, en çok 12,8'den 5,6 mm'ye indi.
  - Ş, ç ve c'de alt dişler üst dişlerin 5 mm önüne geçiyordu; artık en çok uç uca geliyor.
  - Arka dişler yanağın gölgesinde kalıyor; önce ağız köşesinde ön dişler kadar aydınlıktı.
  - Düzeltme ortak C++ kodunda. iPhone 16'da ve Galaxy A56'da denendi; iPhone'da ağırlıklar Mac'inkiyle birebir aynı.
  - Önce–sonra videosu çizildi (29 sn, 1080p, IMG_1220, galeri). Testlere dişlerin denetimi eklendi.
  - Mac uygulamasında iki konuşma motoruyla da bakıldı: dişler kısa ve doğal.
  - Sınır: "o" ve "u"da dudaklar biraz daha az öne çıkıyor. Sınırın ölçüsü IMG_1220'den; başka avatarda ölçülmedi.
  - Ağız geniş açılınca alt arka dişlerden biri, köşede gri-yeşil bir leke gibi görünüyordu; düzeltildi. Arka dişler artık ağzın kızıl gölgesinde kalıyor, ön dişler değişmedi. Önce–sonra videosu çizildi (29 sn, 1080p). iPhone 16'ya ve Galaxy A56'ya kuruldu, A56'da bakıldı.
  - Bu sırada telefonların malzeme dosyasının eski kaldığı görüldü (uygulama derlemesi yenilemiyor); düzeltildi ve bunu yakalayan bir test eklendi.
- Avatarın ışığı beş mekânda da artık durduğu yerden geliyor (önce loft ve gece sokağında denendi, kullanıcı onaylayınca kafe, iskele ve galeriye de kondu).
  - Pencereye yaklaşınca güneş alıyor, gölgeye geçince kararıyor; sokakta lambanın yanında sıcak, otelin önünde mavi. Önce her yerde ortadaki ışık vardı.
  - Kafede lambaların yanı parlak, arka taraf loş; iskelede ve galeride fark az, ışık orada zaten dengeli.
  - Önce ve sonra yan yana iki video çizildi (loft ve sokak 35 sn; kafe, iskele ve galeri 52 sn; 1080p).
  - Sınır: ışık bütün bedene tek değer; yarı güneş yarı gölge bedenin üzerinde görünmüyor.
- Beş mekâna ve avatarın cildine normal ve roughness (pürüz) haritası eklendi (kullanıcının isteği; ikisine de uygulanmasını seçti).
  - Mekânlarda parlama önce resme işleniyordu, kamera dönünce yansıma yerde boya gibi kalıyordu. Artık her karede hesaplanıyor: güneş, pencere, neon ve lambalar zeminde kamerayla kayıyor, avatarın koyu yansıması da görünüyor.
  - Beş mekânın resimleri yeniden işlendi (mekân başına yaklaşık 10–15 dakika). Islak sokak için ayrıca keskin bir yansıma resmi var (33 MB).
  - Kafede sarkan lambaların parlaması eksikti, tek tek eklendi. Lambalar önce 1,7 m yukarıda sayılıyordu; bulundu ve düzeltildi.
  - Blender'ın kendi parlamasına benzerlik: loft 0,88, kafe 0,96, iskele 0,96, galeri 0,78, sokak 0,74. Galeride fark az, zemin mat beton.
  - Ciltte gözenek ve ince çizgiler ışıkta görünüyor; haritalar avatar açılırken kendi resminden 0,2 saniyede yapılıyor. Mac, iPhone ve Android'de çalışıyor. A56'da hız saniyede 43–44 kareden 41–42'ye indi.
  - iPhone 16'da cilt önce gri çizildi (hesapta kullanılan sayı türü yetmiyordu); düzeltildi, testlere yüzün rengi eklendi.
  - Önce–sonra videoları: cilt (stüdyo ve dış mekân) ve beş mekân (iki parça, 1080p). Mekânlar telefonlarda henüz yok.
  - Sınır: yansımada avatar tek renk koyu bir biçim; lambaların parlamasını eşyalar kesmiyor.
- Testlere yeni modelin referans denetimi, ışık noktalarının, yüzey haritalarının, cildin ve dişlerin denetimi eklendi. iPhone 16'da çalışan üçüyle birlikte 34 testin hepsi geçti; mekân testi ilk çalıştırmada kaldı, iki denetimi yanlış şeyi ölçüyordu, düzeltilip yeniden çalıştırıldı.
- Uzun saçlı kişilerin avatarları incelendi, aynı videoların Mac ve iPhone 16 sonuçları yan yana kondu (kullanıcının isteği). Kod değişmedi, yalnız nedenler bulundu.
  - Uzun saçta iki modelin saçı birleştirilmiyor: bu adım kısa saça göre yazılmış, uzun saçlı beş videonun beşinde de durdu ve saç tek modelden alındı.
  - IMG_1273'te Mac avatarının yüzü kaymış. `head_bends.py` başı eğik saymak için sabit 18° kullanıyor; bu kişi düz bakarken de 14–19° ölçülüyor. 66 saniyenin 23'ü atılmış, bir yana dönüş de içinde. Yüz bütün videonun modelinden kurulunca düzeldi (denendi).
  - iPhone'da uzun saçlı dört avatarın başının arkası kel: arkadan çekilen kareler kullanılmıyor, arkayı tamamlayan parça da uzun saçta yapılmıyor.
  - IMG_1270 iPhone'da üç kareli yedek yolla, saçsız yapılmış. Mercek biraz değişince ortak kod "önden kare yok" deyip vazgeçiyor (Mac'te yeniden üretildi); telefondaki hata metni kaydedilmediği için oradaki neden kesin değil.
  - IMG_1269 iPhone'da gözleri kapalı: dinlenme kapağı ölçüsü üst sınıra (0,60) dayanmış. Mac'te tokanın yerinde delik var, çünkü toka saç sayılmıyor.
- Uzun saç Mac'te düzeltildi (kullanıcının isteği: önce Mac, sonra telefon). IMG_1267, 1269, 1271 ve 1273 baştan yapıldı, kitaplığa "(yeni)" adıyla eklendi; eskileri duruyor.
  - IMG_1273'ün kaymış yüzü düzeldi: baş eğikliği artık kişinin kendi duruşuna göre bulunuyor, yüz videoya en çok benzeyen modelden alınıyor. İki model de kötüyse üçüncüsü kuruluyor.
  - Benzerlik ölçüsü IMG_1273'te 0,06'dan 0,84'e çıktı; IMG_1271'de yeni yapımda 0,66 yerine 0,82.
  - Saç uçlarındaki delikler kapandı, kurdele yerinde, saç ayrımı görünüyor, boyundaki benekler gitti.
  - Uzun saçta atlanan birleştirme adımı artık hata gibi gösterilmiyor.
  - Kısa saçlı üç kişide saç adımının sonucu eskisiyle aynı (en çok %0,05 piksel fark).
- Aynı sorunlar telefonların ortak C++ kodunda da düzeltildi. Altı videoyla Mac'te denendi, telefonda henüz denenmedi (telefon bağlı değildi).
  - Başın arkası artık arkadan çekilen karelerden, gerçek saçla geliyor; önce uzun saçlılarda keldi.
  - IMG_1270 saçlı çıkıyor. IMG_1269'un kapalı gözleri açıldı.
  - Saç hesabının dışında 200'e kadar ek kare okunuyor; telefonda süreyi ne kadar uzattığı ölçülmedi.
  - Kalan kusurlar: IMG_1269'da kurdele yerine çizilmiş saç var, uçlar yer yer kırpıntılı, IMG_1267'nin alnında küçük bir parça kalıyor.
  - iPhone ve Android uygulamaları derleniyor. Testler 33/33.

## 24 Aralık 2026

- Dünkü telefon düzeltmeleri iPhone 16'da denendi: IMG_1267, 1268, 1269, 1270, 1271 ve 1273'ün avatarları telefonda yeniden yapıldı. Eskileri duruyor, yenilerinin adında "(yeni)" var.
  - Altısı da saçlı çıktı, başın arkası dolu. IMG_1270 artık üç kareli yola düşmüyor, IMG_1269'un gözleri açık.
  - Süre 196–325 saniye. Uzun saçlılarda ve IMG_1268'de önceki sürümden 24–130 saniye uzun; ölçüm koşulları farklı olduğu için fark yaklaşık.
  - Uygulama hiç kapanmadı; bellek ayrıca ölçülmedi. Android telefonda denenmedi.
- Telefonun saçında kalan kusurlar düzeltildi (ortak C++), altı video iPhone 16'da yeniden yapıldı.
  - IMG_1269'un kurdelesi artık yerinde ve siyah; ayırıcı onu "kıyafet" sayıp maskeden düşürüyordu.
  - Uzun saç gerçek boyunda, sırta kadar iniyor. Önce omuzda kesiliyordu, çünkü önünde duran kıyafet boşluk sayılıyordu.
  - IMG_1269'da arkadan dolaşan kamera yolu 25–40° eksik ölçülüyordu (parlak koyu saçta kayan parıltı); turun sonu videonun başına bağlandı.
  - Alındaki ve uçlardaki düz renkli yamalar atılıyor, uçlar tel tel inceliyor.
  - Süre yine uzadı: 242–396 saniye. Yeni bir test eklendi (uzun saç ve kurdele); testler 34/34.
  - Kalan: IMG_1267'nin alnında saça bitişik küçük bir çıkıntı, omuzlarda yer yer dağınık parçalar.
- Telefonda avatar yapımı 2,3–3,5 kat hızlandı (ortak C++): iPhone 16'da altı video 241–396 saniyeden 88–160 saniyeye indi.
  - En çok kazandıran derinlik eşleştirme: tutmayan denemeler hemen bırakılıyor, iki yüzey ölçümü ortak karelerin derinliğini paylaşıyor.
  - Avatarlar öncekilerle yan yana bakıldı, aynı düzeyde. İstisna IMG_1269: telefonda arkadan karelerin bir kısmı yerleşmedi, kurdelenin ortasında çizilmiş saç var. Eski kod da aynı yerde kırılgan.
- Konuşurken ön dişler daha az görünüyor: üst dudak ağız açıldıkça dişin üstüne iniyor, her avatarın kendi ölçüsüyle. IMG_1220'de ortalama 3,8 mm'den 2,1 mm'ye indi. Gülümseme ve canlı kamera değişmedi.
- Testler 35/35 (yeni test: konuşurken görünen diş). Üç uygulama derleniyor; Android telefonda denenmedi.
- Beş 3D mekân ve beden iPhone uygulamasında. Mekân yaklaşık 1 saniyede yükleniyor, konuşma videosu da mekânda çiziliyor.
  - Avatarı yürüten çubuk denendi, kullanıcının isteğiyle bırakıldı. Yerine parmakla kamera: çevresinde döner, yaklaşır, yumuşak durur; çift dokunma sıfırlar.
  - Isınan telefonda hız 28–40 kareye düşüyordu. Neden: giysi kıvrımları ekran kartında boşuna her karede hesaplanıyordu. İşlemciye alındı; şimdi çoğunlukla 55–60 kare/sn, resim aynı.
  - Kalan: gece sokağının karşı tarafı boş; uygulama 639 MB.
- iPhone'daki kamera Mac uygulamasında da var: fareyle ya da trackpad'de iki parmakla çevrilir, tekerlekle ya da iki parmağı açarak yaklaşır, çift tıklama sıfırlar. W A S D ile gezdirme olduğu gibi kaldı.
- Telefondaki iki kısa saçlı avatarın (`kisi2-v2-tam`, `kafa-videosu-v5-tam`) saçı düzeltildi: ensede sarkan parça, kulak arkasında kesik saç, delikler vardı.
  - Baş her yandan çekilmişse kısa saç da artık tek yüzeyden alınıyor. Önce ön ve arka ayrı ölçülüp birleştiriliyordu.
  - Birinde kamera zinciri 45,8. saniyede kopuyor, arkadaki kareler 18°'ye kadar kayıyordu; kopukluk bulunup tura yayılıyor.
  - Aynı düzeltme IMG_1268 ve 1270'in arkasını da toparladı (Mac'te denendi, telefonda yeniden yapılmadı). IMG_1220, 1221, 1267, 1271 değişmedi.
  - Kalan: IMG_1270'in tepesinin arkasında bir çıkıntı.
- Yeni test: kısa saçın alt ucu kulaktan kulağa aynı hizada mı.
- İki tanıtım videosu taslağı hazırlandı (kullanıcının isteği; örnek alınan: ElevenLabs'in iki tanıtımı). İkisi de `out/tanitim/` altında, git'te değil.
  - Birincisi 63,5 sn: gerçek çekimden avatara kesintisiz geçiş, avatarın nokta nokta kurulması, üç dilde konuşma, beş mekân. Seslendirme ve müzik MarketingX'ten; kişilerin görüntüleri dışarı gönderilmedi.
  - İkincisi 40 sn: avatar kendini tek planda kendisi anlatıyor. Ses, müzik ve efektler tamamen bu Mac'te üretildi.
  - Avatarlar ortak renderer'la çizildi, renderer'ın kodu değişmedi. Konuşmada dudak ile ses farkı bitmiş videolarda en çok 67 ms ölçüldü.
- `kisi2-v2-tam` avatarının Mac'te videodaki kişiye tam benzememesinin nedeni bulundu ve düzeltildi (kullanıcı fark etti; yüz doğruydu, sorun saçtaydı).
  - İki saçı birleştiren adım, parlak tutamları "arkadaki duvarın ışığı" sanıp karartıyordu. Ense de çekilmiş videolarda ölçü şaşıyordu.
  - Tel ayrıntısı 3,3'ten 7,7'ye çıktı (videoda 8,0). Tepedeki düz leke de gerçek tellerle doldu.
  - Sekiz kişide denendi: dördü düzeldi, dördü neredeyse aynı kaldı. Kitaplığa "(yeni)" adıyla eklendi, eskisi duruyor.
  - Yeni test: parlak saç kararmıyor, gerçek duvar ışığı yine temizleniyor. Bu Mac'te çalışan 37 testin hepsi geçti.
- Aynı düzeltme telefonların ortak C++ koduna da taşındı. `kisi2-v2-tam` ve `kafa-videosu-v5-tam` iPhone 16'da "(yeni)" adıyla baştan yapıldı (99 ve 120 sn), eskileri duruyor.
  - Telefonda yapılan avatarda tel ayrıntısı 4,0'dan 5,6'ya ve 3,5'ten 4,6'ya çıktı (videolarda 8,0 ve 6,6). Saçın parlaklığı videonunkine yaklaştı.
  - IMG_1268 de düzeldi; IMG_1217, 1221 ve uzun saçlı 1269 gözle aynı kaldı (Mac'te denendi).
  - Üç uygulama derleniyor, testler 37/37. Android telefonda denenmedi (bağlı değildi).
- iPhone'da avatar seçilince sahne her zaman Galeri olarak açılıyor (kullanıcının isteği; önce son seçilen sahne geliyordu). Açıkken başka sahne seçilebiliyor.

## 25 Aralık 2026

- Telefonlarda "Avatarlarım" düzenlenebiliyor (kullanıcının isteği): başlığın yanındaki "Düzenle" bir liste açıyor; tutamaç sürüklenerek sıra, ada dokunularak ad değişiyor.
  - Sıra ve adlar uygulama kapanınca da kalıyor. Yeni yapılan avatar başa geliyor.
  - iPhone sürümü simülatörde, Android sürümü emülatörde denendi; ikisinde de sürükleme, ad ve yeniden açılış doğru.
- Mac'te yapılmış iki avatar (`U2`, `IMG_1221`) iPhone 16'ya kondu; Galeri'de 0,7 saniyede açılıyorlar.
- iPhone uygulaması TestFlight'a hazırlandı (kullanıcı yükleyecek): simge, gizlilik bildirimi ve şifreleme beyanı eklendi; gerçek bir kişinin yüz ölçümü olan hız testi örneği yayın sürümünden çıkarıldı.
  - Arşiv alındı ve iPhone 16'da açıldı. Apple'a yüklenmedi; uygulamanın adı ve hangi hesaptan çıkacağı kullanıcının kararı.
- Uygulamanın adı "3dAvatar" oldu. iPhone 16'daki 10 avatar, adları ve sırasıyla uygulamanın içine kondu (kullanıcının isteği): TestFlight'tan indiren aynı listeyi görecek.
  - Sıfırdan kurulan bir simülatörde denendi: adlar ve sıra telefondakiyle aynı, 10 avatarın hepsi açılıyor. Uygulama yaklaşık 480 MB büyüdü.
  - Avatarlar git'te değil; dağıtmadan önce kişilerden izin alınması gerekiyor.
- iPhone'daki geliştirmeler Android'e taşındı (kullanıcının isteği): beden, beş 3D mekân, parmakla dönen ve yaklaşan kamera, "Beden" kartı, resimli sahne seçimi.
  - Avatar burada da Galeri'de açılıyor; konuşma videosu mekânda, bedenle ve elle çevrilen açıdan çiziliyor. Ad "3dAvatar", simge iPhone'dakiyle aynı.
  - iPhone'la gelen 10 avatar Android uygulamasının da içinde; ilk açılışta listeye ekleniyor. Telefonda duran avatarlar yerinde kaldı.
  - Galaxy A56'da denendi (kamera açılmadan): beş mekân, duruşlar, dokunmalar, video. Hız çoğunlukla 50–60 kare/sn, yüze iyice yaklaşınca 41.
  - Hız için ortak çizicideki bir fazlalık giderildi: başın köşeleri her karede iki kez hesaplanıyordu. İşlemci süresi 22 ms'den 16 ms'ye indi, resim aynı.
  - Uygulama 904 MB; büyük payı mekânlar ve hazır avatarlar.
- iPhone'un üç malzemesi (kirpik, gözyaşı, göz kapağının içi) 23 Aralık'taki değişiklikten sonra yeniden derlenmemişti; yenilendi (kullanıcının isteği).
  - Önce–sonra çizildi (Mac'te, aynı kaynaktan). Düz bakışta tek piksel fark yok; beden dönünce resmin %0,01–0,04'ü değişiyor, hepsi göz çevresinde: alt kapağın ıslak çizgisi kesik kesikti, kesintisiz oldu.
  - Uygulama simülatörde açılıp çiziyor; iPhone 16'ya kurulmadı.
- Ses çalarken duygu avatarın üstünden seçiliyor (kullanıcı ikisini birlikte kontrol etmeyi zor buldu): beş yüz, şiddet ve ses çubuğu tek kutuda, iPhone'da ve Android'de, tam ekranda da.
  - Şeritten seçilen duygu kartın süresinin yarısında geliyor. Ses çubuğu, hangi bölümün hangi duyguyla dinlendiğini renkle gösteriyor. Ses yokken kutu tek bir yüz düğmesine küçülüyor.
  - Geçiş hızı değişince yüz tek karede atlıyordu (en çok 0,4); ortak kodda giderildi, yeni bir testle denetleniyor. Hız sabitken yüz eskisiyle birebir aynı.
  - Galaxy A56'da dokunarak denendi. iPhone 16'ya kuruldu, duygular komutla seçtirildi: kartlar açıkken 60, kafede tam ekran ve kamera dönerken 57–58 kare/sn. Konuşma videosu duyguyu henüz kullanmıyor.
- Telefonlarda ilk kart artık "Konuşma", ardından "Duygu" (kullanıcının isteği). Mac'in sırası değişmedi.
- Uygulamalarda yalnız yeni konuşma ağı (tcb3) kaldı (kullanıcının kararı): "17 Aralık ağı" ve "İlk ağ" seçenekleri ile dosyaları üç uygulamadan çıkarıldı.
  - Dosyaların asılları projede duruyor; bir test ve eski–yeni karşılaştırma videosu onları kullanıyor.
- Hareketler ve kıyafetler gerçekçileştirildi (kullanıcı yürüyüşü ve hareketleri bayat, ellerin kıyafete girmesini çok kötü buldu). Ortak C++ kodunda; Mac uygulaması yenilendi.
  - Ölçüldü: eller, avatar kıpırdamadan dururken bile kotun yaklaşık 4 cm içindeydi, dururken ve yavaş yürürken karelerin hepsinde. Şimdi dururken %0,5, konuşurken ve normal yürürken %0; en kötü durumda (jestler) karelerin %3'ünde en çok 7 mm.
  - Tişört ve paçalar artık hesaplanan kumaş: geriden geliyor, durunca sallanıyor; elden, koldan ve ayakkabıdan kaçıyor. Bağcık kotun, pazı tişört kolunun içinden çıkmıyor.
  - Tişörtün eteği bacak 14–21° arasındayken bir anda sıçrıyordu ("lastik" görüntüsü); kıvrımların karışımı düzeltildi.
  - Yürüyüş: topuk daha düz bacakla basıyor, kollar ve gövde daha çok çalışıyor, her adım ötekinden biraz farklı. Kollar kalkışta geride kalıyor, durunca sallanıyor.
  - Durma: ağırlık belirgin biçimde bacaktan bacağa geçiyor; arada bakınıyor, ayağını değiştiriyor, omuz gevşetiyor, ellerini kavuşturuyor, saatine bakıyor, derin nefes alıyor. Konuşurken el hareketlerinin sırası ve eli her seferinde değişiyor.
  - Elini beline koyma da denendi, yapay durduğu için çıkarıldı. (Yürüyüş aynı gün gerçek kayda geçti, aşağıda.)
  - Beden testleri geçiyor, yenisi eklendi (kıyafete giren el). Hesap Mac'te kare başına 1,6 ms. Telefonlarda derleniyor ama denenmedi; hızı ölçülmedi.
- Uygulamalardaki örnek sesler değişti (kullanıcının isteği): dört yeni ses eklendi, sekiz eski ses çıkarıldı. Kalan yedi ses, sırasıyla: `11_af_heart_3`, `supertonic_F2_30sn`, `supertonic_M1_30sn`, `supertonic_F2`, `supertonic_M2`, `10_Wavenet-F`, `03_Chirp3-HD-Sulafat`.
  - Çıkarılan seslerin dosyaları `ios-capture/Resources` içinde duruyor; testler ve video araçları kullanıyor. Android uygulaması güncellenince eskileri telefondan da siliyor.
  - İki `supertonic_F2` vardı; karışmasınlar diye 30 saniyeliklerin adına `_30sn` eklendi. M/B/P zamanları öteki seslerdeki gibi çıkarıldı.
  - iPhone sürümü simülatörde, Android sürümü emülatörde açıldı: sıra doğru, yeni ses çalıyor. Mac uygulaması aynı listeyi kullanıyor.
  - iPhone 16'ya ve Galaxy A56'ya kuruldu, orada da denendi (kamera açılmadan). Aynı sürümle yeni kumaş ve beden hareketi de telefonlara geçti; A56'da konuşurken saniyede 56–60 kare.
- iPhone'da ses çalarken avatarın takılması giderildi (kullanıcı ekran kaydıyla bildirdi). iPhone 16'da ölçüldü: kaçan resim saniyede 2–4'ten 0'a, en uzun çizim adımı 45–62 ms'den 6–7 ms'ye indi.
  - Nedeni: her karede ses oynatıcısına sesin yeri soruluyordu ve cevap saniyede bir 43–50 ms gecikiyordu. Artık ayrı bir sırada, saniyede iki kez soruluyor; arası saatle sayılıyor. Dudak ile ses arasındaki fark en çok 4 ms.
  - Ses çalarken bütün kartlar saniyede 10 kez baştan kuruluyordu; artık yalnız ses çubuğu yenileniyor. Görünmeyen kartlar da kendi kendine yenilenmiyor. Mac uygulaması aynı kodu kullanıyor.
  - Kullanıcı takılmanın sürdüğünü söyledi; onun ayarlarıyla (Galeri, tam vücut) yeniden ölçüldü ve ikinci neden bulundu: avatarın üstündeki buzlu cam düğmeler. Bulanıklık her karede hareketli resimden yeniden hesaplanıyor, grafik işlemcisinde avatara yer kalmıyordu.
  - Hafif çizim ayarıyla sınandı: düğmeler açıkken saniyede 14'e kadar resim atlanıyor, kapalıyken hiç. Düğmelerin zemini düz koyu yarı saydam renk oldu (`Theme.overPicture`), görünüm neredeyse aynı.
  - Sonra: atlanan resim 0 (kartlar açık, büyük ekran, kamera dönerken, duygu değişirken, ses biterken). Ekran kaydı sırasında ve ısınmış telefonda denenmedi.
  - Takılma yine de görülüyordu. Asıl neden ortak kodda çıktı: konuşma modeli saniyede 30 ağız duruşu veriyor, yüz bir sonrakine kadar olduğu yerde tutuluyordu. 60 kare çizilen ekranda ağız her iki karede bir donuyordu; kare sayan ölçümler bunu göremez.
  - Artık iki duruşun arasında yumuşakça geçiyor (`core/src/control.cpp`). iPhone 16'da 15 saniyelik konuşmada ağzın donuk kaldığı kare 895'te 448'den 0'a indi; çenenin tek karedeki en büyük adımı yarıya indi (0,25'ten 0,12'ye).
  - Duruşların kendi anlarındaki değerler aynı, bu yüzden 30 kare/sn üretilen videolar değişmiyor. Konuşma, yüz denetleyicisi ve duygu testleri geçiyor. Android ve Mac aynı kodu kullanıyor; ikisi de yenilendi.
  - Kullanıcının gördüğü takılma ise bugünkü yeni beden hareketinden geliyordu ("daha önce hiç yoktu"): konuşurken bir jestten ötekine geçişte yalnız kollar yumuşatılıyor, göğüs, kalça ve kafa tek karede atlıyordu. Kendi ekran kaydında 16 saniyede beş sıçrama var, en büyüğü 49 piksel; o anlarda kare kaybı yok.
  - Artık ayaklar dışında hepsi yumuşak geçiyor (`filament_renderer/body_motion.h`). Kafanın iki kare arasındaki en büyük değişimi Mac'teki denemede 5,0'dan 1,0 dereceye, iPhone'da 30 pikselden 4'e indi. Beden testine kafanın sıçraması eklendi; önceki test yalnız eklemlere bakıyordu.
- Yürüyüş gerçek insan kaydına geçti. Kullanıcı elle düzeltilen yürüyüşü hâlâ kötü buldu, GTA 6'daki gibi gerçekçisini istedi; "kayıt kullanılmasın" kararını da kendisi değiştirdi. Adlı jestler elle yapılmış olarak kalıyor.
  - Kayıt: 100STYLE Dataset, Ian Mason (CC BY 4.0; ticari kullanım serbest, uygulamada adı yazıyor). Dört kayıttan 453 gerçek adım; avatar her basışta hızına ve dönüşüne en uygununu seçiyor.
  - Eski yürüyüşün kusuru ölçüldü: ayak yerden kalkarken uyluk geriye gitmeyi sürdürüyor, sonra bir anda fırlıyordu.
  - Dönüşler, kalkış ve duruş da yenilendi: keskin dönüşte yavaşlıyor, adımını sıklaştırıyor, ağırlığını basan ayağına veriyor. Ayak bileğine yana eğilme eklendi; taban zemine girmiyor.
  - Ölçüldü: basan ayak yürürken en çok 2 mm kayıyor (tuşlarla sert yönlendirmede 7,5 mm); normal ve hızlı yürürken elin kıyafete girdiği kare yok.
  - Beden testinin iki sınırı gevşetildi, gerekçesi testte yazılı: gerçek uyluk ve bilek, elle yazılandan hızlı (0,2'den 0,3'e); duran kolun yeri bir iki derece oynayabiliyor (0,02'den 0,04'e).
  - Mac uygulaması yenilendi. Önce ve sonra: `out/body/yuruyus_once_sonra.mp4`, serbest yürüyüş: `out/body/yuruyus_serbest.mp4`.
- Durma ve konuşma da gerçek insan kaydına geçti, parmaklarıyla birlikte (kullanıcının kararı).
  - Kayıt: BEAT, Haiyang Liu ve diğerleri (Apache 2.0; 18 Kasım 2026'ya kadar ticari kullanıma kapalıydı). Altı konuşmacı karşılaştırıldı, en sakin ve doğal olanı seçildi: 236 saniye konuşma, 17 saniye dinleme.
  - Eller kaydedilen kişinin tuttuğu yerde duruyor, parmaklar boğum boğum onunki gibi. Susunca elleri kendiliğinden iniyor. Aynı hareketler sık tekrarlanmıyor.
  - Elle yapılmış durma ve konuşma klipleri ile "ellerini kavuşturma" çıkarıldı. El sallama, işaret etme, alkış gibi adlı jestler ve zıplama elle.
  - Eksik: sakin durma kaydı yalnız 17 saniye. El hareketleri sesin ritmine ya da kelimelere göre seçilmiyor.
  - Ölçüldü: konuşurken elin kıyafete girdiği kare yok, dururken karelerin %2'sinde en çok 6 mm. Hesap Mac'te kare başına 1,7 ms.
  - Mac uygulaması yenilendi. Önce ve sonra, sesli: `out/body/konusma_once_sonra.mp4`. Telefonlara kurulmadı.
- Dönüşlerde yana yatma giderildi (kullanıcı "çok yatıyor, olmamalı" dedi). Yatma kayıttan geliyordu, eski kodun eklediği de üstüne binmişti.
  - Göğsün yana eğimi dönerken en çok 15°'ydi; şimdi sağ-sol tuşlarla zamanın %95'inde 3°'nin, sürekli daire çizerken 5°'nin altında. Beden testine eklendi. Video: `out/body/donus.mp4`.
