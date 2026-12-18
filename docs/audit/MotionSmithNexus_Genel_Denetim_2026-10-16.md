# MotionSmith Nexus 0.2.0 — Kapsamlı Genel Kod Denetimi

**İnceleme tarihi:** 16 Ekim 2026  
**Girdi:** `MotionSmithNexus.zip` (153 ZIP girdisi, ~495 KB sıkıştırılmış / ~1,48 MB açılmış)  
**Yöntem:** ZIP bütünlük testi, kaynak kod statik incelemesi, Python unittest, Python/JavaScript/JSON sözdizimi kontrolleri, izole negatif ve yetki-sınırı testleri.  
**Sınır:** Bu ortamda UE 5.8 Windows derlemesi, PIE/Sequencer canlı testi, imzalı Chrome/Edge native-host bağlantısı ve oturum açılmış gerçek Codex/Claude/Antigravity CLI E2E testi yapılamadı. Bulguların statik veya izole olarak doğrulananları belirtilmiştir.

## Yönetici özeti

**Karar:** İç geliştirme prototipi olarak anlamlı ilerleme var; doğrudan dağıtıma / uzun süre güvenli günlük kullanıma **hazır değil**. Öncelikli risk, **genel istemci pairing token'ıyla Editor onayı olmadan herhangi bir var olan klasörde Codex workspace-write işi başlatılabilmesi**. İkinci önemli eksik, Editor kapanışında tüm sohbet verilerinin silinmesi gereksiniminin uygulanmamış olması. Blueprint alias'ı ile içerik yolu kısıtını atlatan bir üçüncü yetki açığı izole testte gösterildi. Paketleme filtresi ZIP'de bulunmuyor ve yalnızca dosya değiştiren işler için Undo akışı çelişkili.

### Genel göstergeler

- Python: **97 test çalıştı, 96 geçti, 1 atlandı** (Windows native messaging registration; Linux ortamı nedeniyle).
- Python kaynakları `compileall`: PASS; JS (`node --check`): PASS; manifest/provider JSON parse: PASS; ZIP CRC `testzip`: PASS.
- C++: Kaynak taraması yapıldı; **UE 5.8 BuildPlugin derlemesi yapılmadı**. C++ otomatik testleri ZIP'de bulunmadı.
- Temel mimari: Editor-only C++/Slate → localhost Python Bridge → native CLI/MCP → Editor tool queue. BrowserExtension ayrı, kullanıcı destekli relay.
- İyi uygulamalar: editor/client credential ayrımı, Editor onayı, HMAC pairing, loopback/Host denetimi, kaynak ve ekran görüntüsü boyut sınırları, actor/asset transaction, bazı araçlarda preview, durdurulmuş write'ın otomatik replay edilmemesi, bounded test/iş sayısı.

## Bulgular

### P0 — MSNX-001 | Client token ile kontrolsüz Codex yazma işi

**Dosyalar:** `Bridge/server.py:119-139,191-207`, `Bridge/state.py:513-534,550-609`, `Bridge/providers.py:471-502,657-660`, `BrowserExtension/background.js:14-24,69-76`.

**Neden:** `POST /v1/jobs`, hem `client` hem `editor` token'ına izin veriyor. `NexusState.submit()` istekteki `mode="workspace-write"` değerini ve mevcut herhangi bir `workspace` dizinini kabul ediyor; workspace'in Editor projesiyle ilişkisi, kullanıcının `Allow edits` seçimi veya ayrı yazma onayı sunucuda denetlenmiyor. Native Codex `--sandbox workspace-write` ile başlatılıyor. Editor tool yazma onayı, native CLI'nin dosya değişiklikleri için koruma sağlamıyor. Browser relay tarafı da genel client token'ını kullanıyor.

**İzole kanıt:** Mock runner ile **Editor bağlı değilken**, host Unreal projesinin **dışındaki** bir dizine yönelik native `codex` workspace-write job `queued` olarak kabul edildi. Gerçek CLI çalıştırılıp dosyaya yazdırılmadı.

**Düzeltme:** Native write işleri ayrı güvenilir Editor yetkilendirmesine bağla; kök workspace allowlist'i Editor tarafından kaydedilip Bridge'de zorunlu doğrulansın. Browser/relay için ayrı dar kapsamlı token kullan. Her native write job için açık kullanıcı onayı/ayrı capability token iste. CLI sandbox yeterli bir yetki katmanı değildir.

### P0 — MSNX-002 | Editor kapanınca sohbetlerin silinmemesi

**Dosyalar:** `Source/MotionSmithNexus/Private/Widgets/SNexusPanel.cpp:587-612,614-646`, `Source/MotionSmithNexus/Private/MotionSmithNexusModule.cpp:29-39`, `Bridge/state.py:85-130,176-193,742-756`.

**Neden:** Panel kapanışında yalnızca `panel.json` ayarları yazılıyor. Bridge ise `conversations.json`, `jobs.json`, `sessions.json` kayıtlarını kalıcı olarak yükleyip yazıyor; kapatmada sohbet veri silme çağrısı yok. Kullanıcının **her Unreal Editor çalışmasında geçici sohbet** beklentisiyle çelişiyor.

**İzole kanıt:** Relay görevi oluşturup state/bridge kapanışı ve yeniden `NexusState` yüklemesi simüle edildi; **1 sohbet / 1 job geri döndü, prompt hâlâ iki JSON dosyasında vardı.**

**Düzeltme:** Editor oturum kimliğiyle sınırlandırılmış, oturum kapanışında atomik sohbet temizleme protokolü oluştur. Durumu `conversations.json`, `jobs.json`, `sessions.json`, panel transcript/ID/cursor, orphans ve sohbet kurtarma kayıtlarında temizle. Provider auth, model tercihleri, izinler, workspace ayarı ve görev dışı veriler korunsun. Crash sonrası bir sonraki Editor açılışında eski `editor_run_id` sahipli sohbetleri purge et; yalnızca mutlu yoldaki Shutdown'a güvenme.

### P1 — MSNX-003 | `clear_all` prompt kalıntıları bırakıyor

**Dosyalar:** `Bridge/state.py:387-395,124-130`.

**Neden:** `clear_all_conversations()` terminal olmayan veya `recovery_pending` iş kayıtlarını saklıyor. Bu işlerin `prompt`, `events`, `context`, `workspace` alanları `jobs.json` içinde kalıyor. Kapanışta yalnızca bu endpoint'i çağırmak istenen mahremiyet özelliğini karşılamaz.

**İzole kanıt:** Kapanış sonrası recovery_pending job bulunan state'de `clear_all` çağrıldı: sohbet sayısı sıfır, job sayısı bir; eski prompt `jobs.json` içindeydi.

**Düzeltme:** Oturum sonlandırırken önce çalışan jobs/calls için güvenli iptal ve snapshot/recovery metadatası ayrımı, sonra sohbet içerikleri için tam veri temizliği; recovery için gerekiyorsa prompt içermeyen ayrı ve minimal güvenlik kaydı kullan.

### P1 — MSNX-004 | Blueprint eski argümanı içerik klasörü iznini atlatıyor

**Dosyalar:** `Source/MotionSmithNexus/Private/Tools/NexusToolCreateBlueprint.h:13`, `.../NexusToolCreateBlueprint.cpp:24-36`, `Bridge/editor_channel.py:333-344`, `Source/MotionSmithNexus/Private/Bridge/NexusEditorToolChannel.cpp:67-74`.

**Neden:** `create_blueprint` aracının `GetWritePathArguments()` override'u yalnızca `asset_path` döndürüyor. Ancak execute işlevi eski `blueprint_path` alias'ını kabul ediyor. Bridge sadece katalogda bildirilen alanları kontrol ediyor.

**İzole kanıt:** Allowed path `/Game/Approved` iken `asset_path=/Game/Forbidden/...` reddedildi; `blueprint_path=/Game/Forbidden/...` ise **onay kuyruğuna kabul edildi ve onaylanabildi**. Bu durum Editor onayını atlamıyor, fakat `AllowedContentPaths` politikasını atlıyor.

**Düzeltme:** Her alias'ı kanonik argümana normalize et; bütün path doğrulamalarını normalize edilmiş veride yap. Ek olarak C++ Execute öncesi authoritative content path doğrulaması uygula. Testi her write tool için canonical/legacy örnekleriyle genişlet.

### P1 — MSNX-005 | Yalnızca kod/dosya değiştiren işlerde Undo çelişkisi

**Dosyalar:** `Bridge/state.py:281-316,318-359`, `Source/MotionSmithNexus/Private/Tools/NexusEditorToolExecutor.cpp:483-501`.

**Neden:** `describe_task`, Editor'de `unknown task` olsa bile dosya snapshot'ında değişiklik varsa `undoable=True` sonucuna izin verebiliyor. Ama `undo_task` her koşulda Editor `undo_task` yoluna gidiyor; C++ `TaskRecords` içinde kayıt yoksa `Unknown task` hatası dönüyor. Sonraki Python `restore_files` yalnızca Editor undo **başarılı** olduğunda çalışıyor.

**Etkisi:** Codex'in yalnızca C++/Python dosyası düzenlediği, Editor tool kullanmadığı görevi panelde geri alınabilir göstermek mümkün, fakat işlem fiilen dosyaları restore etmeyebilir.

**Düzeltme:** File-only undo için ayrı ve doğrulanmış bir yol ekle. Hash karşılaştırmaları korunmalı; kullanıcı onayı gerekir; daha sonraki değişiklikler asla sessizce ezilmemeli. Hem file-only hem Editor+file senaryolarını test et.

### P1 — MSNX-006 | Bridge Shutdown/Reuse yarış durumu

**Dosyalar:** `Source/MotionSmithNexus/Private/Bridge/NexusBridgeProcess.cpp:78-101`, `Source/MotionSmithNexus/Private/Bridge/NexusBridgeClient.cpp:169-177`, `.../NexusBridgeProcess.h:8`.

**Neden:** `Stop()` asenkron `/v1/shutdown` gönderip hemen `Bridge->Shutdown()` çağırıyor; bu işlev bekleyen HTTP isteklerini iptal ediyor. Ardından child process zorla kapatılıyor ve `bridge.json` siliniyor. Ayrıca `Stop()` sahip olunmayan/reuse edilmiş Bridge'e de shutdown isteği göndermeyi deniyor; bu "only child it launched" tasarım iddiasıyla çelişiyor.

**Etkisi:** Kapanış endpoint'i ulaşamayabilir; reuse edilmiş Bridge kalırken pairing dosyası silinebilir; graceful `state.close()` tutarlı çalışmayabilir. Bu, yeniden açılışta orphan process / state lock sorununa yol açma riski taşır (UE üzerinde henüz E2E doğrulanmadı).

**Düzeltme:** Child sahipliği açıkça tutulmalı; graceful shutdown ACK ve sınırlandırılmış bekleme ardından yalnız kendi child'ı kapatılmalı. Reused Bridge'in yaşam döngüsü için ayrı sahiplik kuralı olmalı. Crashed/shutdown/reused senaryoları ayrı test edilmeli.

### P1 — MSNX-007 | Paketleme filtresi ZIP'de yok

**Dosyalar:** `README.md:20-23`, `MotionSmithNexus.uplugin`, ZIP dosya listesi.

**Neden:** README, `Config/FilterPlugin.ini` aracılığıyla `Bridge` ve `BrowserExtension` dağıtıma eklenecek diyor. Ancak ZIP içinde **Config klasörü ve FilterPlugin.ini yok**. C++ çalışma zamanında `PluginBaseDir/Bridge/server.py` arıyor (`NexusBridgeProcess.cpp:189-195`).

**Etkisi:** BuildPlugin çıktısında Bridge script'lerinin düşmesi ve Editor tarafının kullanılamaması riski. **BuildPlugin çalıştırılmadığı için paketten kesin dışlandığını söylemiyoruz.**

**Düzeltme:** `Config/FilterPlugin.ini` ekleyip nihai UAT BuildPlugin paketini dosya düzeyinde denetle; temiz Windows UE 5.8 projesine kurup gerçek startup smoke test yap.

### P1 — MSNX-008 | Dosya snapshot başarısızken write devam ediyor

**Dosyalar:** `Bridge/task_files.py:13,112-144`, `Bridge/state.py:638-646`.

**Neden:** 50 MiB snapshot sınırı, dosya/dizin hatası veya Git sorunu olursa `capture_files()` `available=False` dönebiliyor. `_run()` bu durumu kontrol edip yazmayı durdurmuyor; CLI yine çalışıyor.

**Etkisi:** Kullanıcı değişiklik için Undo güvencesi beklerken görev restore kapasitesi olmadan tamamlanabilir. 50 MiB sınırına özellikle büyük Unreal Source/Config ağaçlarında ulaşılabilir; oran bu ZIP için ölçülmedi.

**Düzeltme:** Snapshot başarısızlığında yazma modunu açıkça engelle veya kullanıcıya önceden onaylatılan "rollback yok" modu kullan. Daha iyi: tüm workspace yerine değiştirilmesi beklenen dosyaların preimage checkpoint'i; kaynak kontrolü çatışmalarına toleranslı doğrulama.

### P2 — MSNX-009 | Read tool'ların geçici Editor yan etkisi var

**Dosyalar:** `Source/MotionSmithNexus/Private/Tools/NexusToolCaptureViewport.cpp:64-114,172`, `.../NexusToolCaptureSequenceFrame.cpp:102-161,263-269`.

**Neden:** Görsel capture okuma sınıfında olsa da viewport kamera konumunu ve Sequencer zamanını değiştirip geri alıyor. `CaptureSequenceFrame` var olan paket dirty flag'ini duruma göre manuel sıfırlıyor.

**Etkisi:** İşlem sırasında Editor durumu/viewport hareketi görülebilir; restore'un eksiksizliği canlı Sequencer testinde doğrulanmalı. "Read-only" yan etkisizliği daha sıkı tanımlanmalı.

**Düzeltme:** Kapsamlı pre/post Editor state karşılaştırması, exception/early return restore garantisi, dirty package/selection/camera/playback snapshot testleri.

### P2 — MSNX-010 | Dokümantasyon-kod tutarsızlıkları

**Dosyalar:** `README.md:22,34-36`, `CHANGELOG.md:10-15,26`; `SNexusPanel.cpp:2256+`; `Bridge/providers.py:439+`; `NexusBridgeProcess.cpp:165-174`.

**Örnekler:** `Config/presets.json` mevcut değil ve preset'ler C++ içinde sabit; `LaunchTest.ps1` ZIP'de yok; README startup limitini "3 attempts" diyor ama kod 5 deneme yapıyor; changelog Gemini native'i disabled diyor fakat güncel kodda `agy` yolu etkin, izin kontrolüyle çalıştırılıyor. Native CLI E2E olmadan yetenek iddiaları kesinleştirilemez.

**Düzeltme:** Tek feature/status matrisi, sürüm etiketli dokümantasyon ve build çıktısı doğrulanmış kullanım talimatı.

### P2 — MSNX-011 | Paket temizliği eksik

**Dosyalar:** ZIP `Bridge/__pycache__/*.pyc`, `Saved/BridgeTests/`.

**Etkisi:** 3.10/3.11 derlenmiş Python cache'leri ve Saved geliştirme klasörü kaynak ZIP'de gereksiz. Kaynak dağıtımında gürültü ve Fab/UAT paket hijyeni riski.

**Düzeltme:** `__pycache__`, `*.pyc`, `Saved`, geçici kullanıcı dosyaları, local provider overrides ve tokenları ZIP'den filtrele. Bu ZIP'de açık API key/token saptandığına dair bulgu yok.

### P2 — MSNX-012 | CLI uyumluluğu mock testlerin ötesinde doğrulanmadı

**Dosyalar:** `Bridge/providers.py:305-391,439-541,641-773`, `Bridge/providers.json`.

**Neden:** Codex/Claude/`agy` bayrakları, session resume, MCP tool izinleri ve model listeleri için Python testleri var, ancak gerçek güncel Windows CLI ile login → ilk yanıt → resume → Editor read → approved write → cancel/timeout matrisi ZIP'de belgelenmemiş. Model fallback'lerinde sabit seçenekler bulunuyor; bunların hesap/CLI tarafından desteklendiği otomatik kanıtlanmıyor.

**Düzeltme:** Gerçek kurulu sürümlerle bağımsız smoke test raporu; desteklenmeyen model/effort seçimini canlı probe sonucuna göre devre dışı bırak.

### P2 — MSNX-013 | C++ ve Browser E2E test kapsamı eksik

**Dosyalar:** ZIP `Source/...`, `BrowserExtension/...`, `Bridge/test_bridge.py`.

**Neden:** 97 Python testi mevcut fakat UE C++ Automation Spec/functional tests, BuildPlugin log'u, Windows Chrome/Edge Native Host E2E ve çoklu Editor / shutdown race regresyon testi ZIP'de yok.

**Düzeltme:** Yüksek değerli minimal UE 5.8 smoke seti: plugin launch, editor catalog, MCP read, write approval/rejection, path alias negatif test, sequence/Blueprint save/undo, Editor restart/ephemeral, host extension tab relay, shutdown/reuse.

### P2 — MSNX-014 | Lokal eşleşme token'ı geniş yetkiye sahip

**Dosyalar:** `Bridge/server.py:119-139`, `Bridge/connector.py:64-99`, `Bridge/mcp_server.py:96-120`.

**Neden:** `bridge.json` client token'ı kullanıcı destekli browser relay, MCP ve native iş kuyruğu için ortak. Client token `/v1/conversations`, `/v1/jobs`, `/v1/editor/calls`, history ve logs gibi endpoint'leri okuyabiliyor / başlatabiliyor. Editor approval token'ı ayrılmış olması iyi, ancak client token scope'unun genişliği P0 #001'i ağırlaştırıyor.

**Düzeltme:** Token kapsamlarını role+capability ayrımıyla küçük tut; native read, browser relay, external agent ve native write birbirinden ayrı yetkiler kullansın. Log ve pairing'e tokenı yazma yasağını koru.

## Güçlü yönler (korunmalı)

1. Editor token ile client token ayrımı; write approval ve Editor poll/reply için Editor kimliği zorunlu.
2. Loopback ve Host zorlaması, HMAC ile pairing metadatası doğrulaması.
3. `EditorToolQueue` yazmalarda approval ve preview; uzun/çok sayıda çağrı sınırları.
4. `NexusState` aynı conversation/provider üzerinde eşzamanlı çalışmayı engelliyor; overlapping workspace writer kontrolü var (ama workspace seçme yetkisi eksik).
5. `captures.py` path traversal/link/dosya boyutu/PNG yapısı kontrolleri.
6. `task_files.py` rollback hash karşılaştırmalarıyla daha yeni kullanıcının değişikliğini üzerine yazmamaya çalışıyor.
7. Browser relay kullanıcıdan manuel seçilen cevabı iletiyor; parola otomasyonu veya tüm sayfa transkriptini otomatik çekme yok.
8. Üçüncü parti login'i doğrudan native CLI'lara bırakma, API key'i zorunlu kılmama.

## Önerilen düzeltme sırası

**Aşama A — Yetki güvenliği (release blocker)**: MSNX-001, MSNX-004, MSNX-014. Client token doğrudan Codex write işi başlatamasın; Editor kök projesi dışında native write hedefleri reddedilsin; bütün kanonik/legacy path alanları normalizasyon sonrası doğrulansın. Bunların negatif testleri her değişiklikte koşsun.

**Aşama B — Ephemeral yaşam döngüsü**: MSNX-002, MSNX-003, MSNX-006. Editor çalışmasına bağlı `run_id`; kapanış/crash/restart temizlikleri; izin/oturum saklama verilerinin korunması; reused Bridge'in sahipliği ve sorunsuz kapanış.

**Aşama C — Veri kurtarma**: MSNX-005, MSNX-008. File-only Undo çalışmalı; checkpoint başarısızsa kullanıcıya sessizce geri alınamaz yazı yaptırılmamalı.

**Aşama D — Dağıtım ve doğrulama**: MSNX-007, MSNX-009...013. FilterPlugin + temiz ZIP + BuildPlugin + UE 5.8 temiz proje smoke + gerçek CLI ve browser integration matrisi.

### Kabul kriterleri

- Browser/client pairing token ile `mode=workspace-write` doğrudan gönderildiğinde **403 / yetki reddi**; editor yetkisiyle bile proje dışı dizinler reddedilir.
- `Allow edits` OFF olduğunda native dosya yazma işi başlatılamaz; ON olduğunda açıkça tanımlı yerel yetki akışı gerekir.
- Editor normal kapanışı, köprü hatalı sonlanması ve yeniden açılışın üçünde de eski sohbet, job prompt'u ve provider conversation state UI/yerel Nexus history altında görünmez; CLI oturum login bilgileri ve ayarlar korunur.
- `/Game/Allowed` dışı `create_blueprint(asset_path)` ve `create_blueprint(blueprint_path)` eşdeğer biçimde engellenir.
- File-only iş değişikliği gerçekten dosya hash'iyle doğrulanan Undo işlemiyle geri gelir; kullanıcı sonradan dosyayı değiştirmişse restore durdurulur.
- Son dağıtım ZIP'inde `Bridge/server.py`, `Bridge/mcp_server.py`, `Bridge/providers.json`, `BrowserExtension/*` varsa gerekli tüm dosyalar vardır; `__pycache__` ve Saved yoktur.
- BuildPlugin Win64 UE 5.8 PASS ve temiz host proje E2E smoke sonuçları raporlanmıştır.

---

**Not:** P0/P1/P2 düzeyleri proje üzerindeki olası etki ve kullanıcının kabul ettiği gereksinime göredir. Kodun kabul ettiği istekler ve negatif yol testleri **doğrulanmıştır**; Unreal C++ çalışma zamanı ve gerçek CLI'nin izinsiz dosya değiştireceği gibi ileri etkiler **henüz canlı ortamda test edilmemiştir**. Bu ayrım kapatılmadan uygulama güvenliği için kesin garanti verilemez.
