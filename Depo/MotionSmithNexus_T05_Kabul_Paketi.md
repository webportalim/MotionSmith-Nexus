# MotionSmith Nexus — T05 Panel Görsel Kabulü

**Durum:** BAŞLADI / KULLANICI KABULÜ BEKLENİYOR  
**Sorumlu:** Kullanıcı (görsel kabul) + Codex (hata düzeltmesi/test/doküman)  
**Kaynak:** `docs/tasks/QUEUE.md` (2026-10-12), `docs/tasks/LEAD.md` ve yüklenen `MotionSmithNexus_Source_write_safety.zip`.

## 0. Giriş kapısı: önce write-safety patch

Önceki teslimdeki `MotionSmithNexus_write_safety.patch` **yalnızca kaynak snapshot'ında** hazırlanmıştır; gerçek çalışma projesinde UE 5.8 derleme/canlı testinin geçtiğine dair kayıt yoktur. T05 başlamadan önce Codex:

1. Editor kapalıyken patch'in aktif proje kodunda olup olmadığını diff ile doğrulasın; yoksa mevcut değişiklikleri koruyarak uygulasın. Aynı düzeltmeleri iki kez uygulamasın.
2. UE 5.8 UnrealEditor Win64 Development derlemesini çalıştırsın; derleme ve link PASS olmalı.
3. `python -m unittest discover -s Plugins/MotionSmithNexus/Bridge -p test_bridge.py` sonucunu kaydetsin.
4. Editor açıkken `python Scripts/e2e_scenario.py` ve `python Scripts/live_tool_tests.py` testlerini çalıştırsın. Yeni test başarısızlığını test script'ini gevşeterek gizlemesin.
5. `MotionSmithNexus_write_safety_QA.md` içindeki `save_assets` ve `set_actor_property` pozitif/negatif kontrollerini gerçekleştirsin. Özellikle toplu dirty save engeli, disallowed path, save failure, malformed property, Preview no-mutation ve Undo doğrulansın.
6. Bu kapı kapanmadıysa T05 ekran görüntüleri alınabilir, fakat **T05 ve iki yazma güvenliği düzeltmesi canlı PASS sayılmaz**.

## 1. T05 canlı panel kontrol listesi

Kullanıcı UE 5.8 test projesini açar: **Window > MotionSmith Nexus**. Testler test Actor/asset'lerinde; prodüksiyon asset'lerinde değil.

| ID | Deneme | Beklenen sonuç | Kanıt |
|---|---|---|---|
| T05-01 | Paneli aç, genişlet/daralt, dock et | Panel okunaklı; kontroller kırpılmıyor; Bridge/provider durumu görünüyor | Tam panel ekran görüntüsü |
| T05-02 | Provider seçim menüsünü aç | Kullanılabilir provider seçiliyor; kullanılamayan provider gri ve mevcutsa nedeni açıkça görünüyor (CLI yok, login gerek, relay eşleşmemiş vb.). Yanlış neden gösterilmiyor | Menü ekran görüntüsü |
| T05-03 | Project Settings > Plugins > MotionSmith Nexus | `AllowedContentPaths`, `PythonPath`, `bAutoStartBridge` ayarları görünür ve düzenlenebilir | Settings ekran görüntüsü |
| T05-04 | Bir read-only tool isteği gönder (`get_selection` veya `get_sequence_summary`) | Sohbette araç çağrısı ve araç sonucu, isimleriyle ayrı açılabilir kayıtlar; sonuç ile agent cevabı ayrışıyor | Tool call/result ekran görüntüsü |
| T05-05 | Test Actor için write isteği gönder, **henüz onay verme** | `TOOL ONAYI GEREKLİ` kartı, doğru tool adı, `Reddet`/`Onayla`; write gerçekleşmemiş | Onay öncesi kart ekran görüntüsü |
| T05-06 | Preview destekleyen write çağrısı (örn. `set_actor_transform`) | Değişiklik satırları varsa `Hedef · Alan / Önce / Sonra` tablosu doğru, okunur; uzun değerler taşmıyor. Preview sadece görüntüleme; hedef değişmiyor | Önizleme ekran görüntüsü + Actor Details |
| T05-07 | `Reddet` tıkla | Kart kalkar; `Reddedildi` / iptal sonucu görünür; hedef değişmez; Undo geçmişine boş işlem eklenmez | Ret sonrası panel + Actor Transform |
| T05-08 | Aynı write isteğini yeniden gönder ve `Onayla` tıkla | Bir kez çalışır, doğru result görünür; Editor değeri doğru; bir Ctrl+Z geri alır | Onay/result + önce/sonra ekran görüntüsü |
| T05-09 | Preview `changes` bulunmayan bir write çağrısı (mümkünse) | Kart anlaşılır argümanları gösterir; **tablo varmış gibi** yanıltıcı bir değişiklik özeti göstermez; başarısız Preview yetki vermez | Kart ekran görüntüsü veya yapılamadı gerekçesi |

> Not: T05-04–09 panelden gerçek tool çağrısı üretmeyi gerektirir. Provider/CLI hesabı hazır değilse T06'dan önce kontrollü bir test harness gerekip gerekmediğini Codex değerlendirsin; **LLM kotası harcayan teste kullanıcı onayı olmadan başlanmasın**. `Scripts/live_tool_tests.py` tek başına panelin onay kartını görsel olarak kabul ettirmez.

### Önerilen kısa test promptları (uygun provider aktifken, kullanıcı onayıyla)

**Read:** `Aktif levelde seçili Actor'leri Nexus Editor tool ile oku ve adlarını söyle. Hiçbir şeyi değiştirme.`

**Write 1 (Ret):** `Nexus_TestCube Actor'ünün Z konumunu mevcut değerinden 200 Unreal unit artır. Nexus tool üzerinden yap; kullanıcı onayı bekle.`

**Write 2 (Onay):** Aynı talebi yeniden gönder, karttaki `Önce`/`Sonra` değerlerini doğrula, sonra onayla. Sonrasında tek Ctrl+Z ile eski konuma döndüğünü doğrula.

Küp yoksa prodüksiyon sahnesinde rasgele bir Actor üzerinde deneme yapma; test levelinde oluştur veya Codex'ten test varlığını hazırlamasını iste.

## 2. Görsel incelemede özellikle ara

- Birden çok pending approval kartında hangi isteğin hangisine ait olduğu ayırt edilebiliyor mu?
- Çok uzun hedef, property, JSON ve error metni satırları paneli yatay taşırıyor mu?
- `Onayla` veya `Reddet` arka arkaya hızlı tıklanınca aynı işlem birden fazla gönderiliyor mu? (**Denemeyi yalnızca disposable test Actor üzerinde yap.**)
- Provider devre dışı olduğunda etiket/tool-tip'in nedeni gerçekle eşleşiyor mu? Giriş yapmış hesabı bilerek kapatma.
- Preview olmayan tool'da JSON fallback doğru mu, gerçek Before/After gibi sunuluyor mu?
- Light/dark Editor temaları ve dar dock genişliği, yazıları görünmez yapıyor mu? En azından kullanılan temada kontrol et.

## 3. Codex çalışma emri

**Görev:** T05 — yalnızca canlı görsel kabul bulgularını düzelt. Kaynak baseline'ı kullanıcının aktif Unreal projesidir; ZIP eski snapshot olabilir. Önce `docs/tasks/QUEUE.md`, `LEAD.md`, `ARCHITECTURE.md` ve ilgili phase dosyasını oku. Ekran görüntülerini bug olarak ele al; doğrulanmamış bir UI sorunu için yeniden tasarım yapma.

**Sınır:** Öncelikli C sahipliği `Private/Widgets/`, `Private/Bridge/`, `MotionSmithNexusModule.cpp`. `Private/Tools/` Gemini alanı ve önceki `save_assets` / `set_actor_property` safety düzeltmelerini değiştirme. Widget düzeltmesinin asgari gerekli kodunu yap; Bridge protokolü/sözleşmesi, executor transaction/Undo yolu ve T10 tool davranışı korunacak.

**Kabul/doğrulama:** Derleme sırasında Editor kapalı. Bridge testleri; uyarısız UE build; E2E; tüm araç runner; gerekiyorsa hedefli UI test. Son durum `QUEUE.md`, `LEAD.md` kuralları, Phase/FEATURES/ROADMAP ile tutarlı. Yalnız kullanıcı ekran görüntüsü + onayını aldıktan sonra T05 ✅ yap. T06'yı kendiliğinden başlamış gösterme.

**Kısa rapor:** Düzeltilen bug + değişen dosyalar + test PASS/FAIL/SKIP + T05 kullanıcı kabul durumu + T06 için engeller.

## 4. Kullanıcı sonuç formu

```text
T05-01 Panel: PASS / FAIL / TEST EDİLEMEDİ
T05-02 Provider neden etiketleri: PASS / FAIL / TEST EDİLEMEDİ
T05-03 Project Settings: PASS / FAIL / TEST EDİLEMEDİ
T05-04 Tool call/result: PASS / FAIL / TEST EDİLEMEDİ
T05-05 Approval kartı: PASS / FAIL / TEST EDİLEMEDİ
T05-06 Önce/Sonra tablosu: PASS / FAIL / TEST EDİLEMEDİ
T05-07 Reject/no mutation: PASS / FAIL / TEST EDİLEMEDİ
T05-08 Approve/readback/Undo: PASS / FAIL / TEST EDİLEMEDİ
T05-09 Preview fallback: PASS / FAIL / TEST EDİLEMEDİ
UE build: PASS / FAIL / ÇALIŞTIRILMADI
Bridge/E2E/live tools: PASS / FAIL / ÇALIŞTIRILMADI
Write-safety hedefli QA: PASS / FAIL / ÇALIŞTIRILMADI
Kullanıcı T05 kabulü: ONAYLI / BEKLİYOR
Ekran görüntüleri: <dosyalar>
Notlar: <bulgular>
```

## 5. Çıkış koşulu

T05 ✅ için: kabul kontrolleri PASS veya açık gerekçeli kapsam dışı, ilgili UI hataları düzeltilmiş, Codex raporu tamam ve **kullanıcı açıkça kabul etmiş** olmalı. Sonraki iş: **T06 gerçek Codex + Claude Code → MCP → Editor**. T06 ayrı test ve kullanıcıdan gerçek hesap/kota onayı gerektirir.
