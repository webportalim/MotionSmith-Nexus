# Görev Kuyruğu — MotionSmith Nexus (tüm aşamalar)

> **Lider (kontrol): Codex.** 2026-10-12 itibarıyla toparlama/derleme/canlı test/doküman senkronu Codex'tedir (bkz. [LEAD.md](LEAD.md)).
> Görevler **sırayla** yapılır. Her görevde: sahip, dosyalar, iş, kabul. Bir görev bitince lider [LEAD.md](LEAD.md)'deki "Toparlama" adımlarını uygular, sonra sıradakine geçilir.
> **Gemini bir görevi bitirince** Codex'e: "Gemini T<numara> görevini bitirdi (ör. T03). docs/tasks/LEAD.md'deki toparlama adımlarını uygula ve QUEUE.md'de durumunu güncelle." — numarayı Gemini'nin raporundan al.
> Paralel çalışma yalnızca "Paralel" notu olan görevlerde ve yalnızca dosya sahiplikleri kesişmiyorsa.

**Dosya sahipliği (paralel çalışırken):**
- **C (Codex):** `Plugins/MotionSmithNexus/Bridge/`, `Private/Widgets/`, `Private/Bridge/`, `MotionSmithNexusModule.cpp`, `Build.cs`, `.uplugin`, README'ler, `LaunchTest.ps1`
- **G (Gemini):** `Private/Tools/`, `Scripts/`, `docs/research/`
- Yalnızca lider derler. Editor açıkken derlenmez.

**Durum anahtarı:** ⬜ bekliyor · 🔨 sürüyor · ✅ bitti (canlı doğrulandı)

---

## Phase 2 — Unreal Integration (kalan)

### T01 ✅ İzinli yol kontrolü hatası (C) — ÖNCE BU
**Bulgu (2026-10-12, canlı):** `editor_channel.py::_check_paths` adı `_path` ile biten **her** argümana izinli-yol kuralı uyguluyor. Sonuç: `actor_path` (actor adı), `class_path` (`/Script/...`), okunacak `/Engine/...` asset'leri reddediliyor → `spawn_actor`, `set_actor_transform` hiç çalışmıyor.
**İş:** Kontrol yalnızca **yazma hedefi olan içerik yollarına** uygulansın. Önerilen: tool descriptor'ına `write_path_arguments` listesi (C++ tarafında `INexusEditorTool`'a `GetWritePathArguments()` — bu tek arayüz değişikliği C'ye izinlidir; Tools/ içindeki write tool'larında override'ları G yazar, ya da C basit varsayılanla ekler: `sequence_path`, `destination_path`, `blueprint_path`, `packages`). Actor referansları, `class_path` ve okuma kaynakları kontrol dışı.
**Kabul:** `python Scripts/e2e_scenario.py` → `spawn_actor`, `rename_actor`, `attach_actor`, `bind_actor_to_sequence`, `set_keyframes`, `get_sequence_keys` PASS; `/Game/Elsewhere/...` hedefli yazma reddediliyor (yeni bridge testi).
**Doğrulama (2026-10-12, Codex):** Altı zorunlu araç canlı PASS; ayrıca Actor adıyla başarılı/geçersiz `set_actor_transform` ve key readback doğrulandı. 39 bridge testi OK (daraltılmış izin listesinde `/Game/Elsewhere` yazmaları onaya girmeden reddediliyor); UE 5.8 derleme uyarısız. Orijinal senaryo 21/24 (eski test asset çakışmaları + beklenen erken ret için yanlış FAIL); dosyayı değiştirmeden benzersiz yollar ve beklenen ret yorumuyla aynı senaryo + transform pozitif testi 25/25. Actor/class/okuma kaynakları serbest; içerik hedefleri `write_path_arguments` üzerinden denetleniyor.

### T02 ✅ Tool parametre adlarını standartlaştır (G, sonra C test)
**Bulgu:** Aynı kavram için farklı adlar: actor → `actor_path` / `actor` / `actor_reference` / `child_actor`; LLM'ler için kafa karıştırıcı.
**İş:** Ortak sözlük: `actor` (label/name/path kabul eder), `sequence_path`, `asset_path`, `source_path`/`destination_path`, `binding`. Eski adlar bir sürüm boyunca alias olarak kabul edilsin. Tüm tool'ların `description`'ı örnek argüman içersin.
**Kabul:** Katalog şemaları tutarlı; `Scripts/e2e_scenario.py` yeni adlarla PASS.
**Doğrulama (2026-10-12, Codex):** Kullanıcının sıradaki görev talebiyle T02 doğrudan uygulandı. 39 bridge testi OK; UE 5.8 derleme uyarısız. 30 description örneği canlı şemaya uygun; canonical adlarla `python Scripts/e2e_scenario.py` 24/24 PASS; 20 canlı compatibility kontrolü PASS (Actor label/name/path, legacy actor/camera alias'ları, canonical önceliği, Blueprint canonical/legacy geçersiz-hedef hataları). Blueprint başarı akışı T04 varlığı bekliyor; alias'lar bir sürüm korunuyor.

### T03 ✅ Gemini test script'ini düzelt (G) — canlı kabul tamamlandı
**Bulgu:** `Scripts/live_tool_tests.py` gerçek şemaları kullanmıyor (yanlış argüman adları); bazı "PASS"ler yanlış nedenle geçiyor (negatif testler eksik parametreden dolayı reddediliyor).
**İş:** Script argümanlarını katalogdaki `input_schema`'dan doğrulasın (gönderilen her anahtar şemada olmalı, required'lar dolu); negatif testler **geçerli şemayla ama var olmayan hedefle** yapılsın. `Scripts/e2e_scenario.py` senaryo testi olarak kalsın.
**Kabul:** Script, Editor açıkken tüm tool'lar için PASS/SKIP (FAIL=0); SKIP'ler gerekçeli.
**Lider kontrolü (2026-10-12):** Güncellenen script 25 PASS / 1 FAIL / 4 Blueprint SKIP döndürdü. `get_sequence_summary`, test sequence'i oluşturulmadan önce çağrılıyor; oluşturulduktan sonra dar read testi PASS. Sabit asset yollarında tekrar çalıştırma çakışmaları da giderilmeli. T03 henüz kabul edilmedi; Scripts dosyalarına C dokunmadı.
**Tekrar kontrol (2026-10-12, Codex):** Gemini raporu T03 teslimini bildiriyor. 39 bridge testi OK; UE 5.8 UBT kontrolü uyarısız başarılı (hedef güncel, 0 action). Gerçek Editor'de runner: **24 PASS / 2 FAIL / 4 SKIP**, exit 1. `create_level_sequence` ve `rename_asset` sabit hedefleri önceden mevcut olduğundan FAIL; Blueprint SKIP'leri T04 varlığı eksikliğinden. `get_sequence_summary` bu kez eski asset üzerinden PASS, ilk çalıştırma sırası sorunu çözülmüş sayılmaz. `create_level_sequence` negatif çağrısı var olmayan hedef yerine geçersiz yol kullanıyor ve bridge filtresinde reddediliyor. FAIL=0 kabulü sağlanmadı; düzeltme Gemini'de. E2E senaryosu `duplicate_asset` aşamasında bridge bağlantısı kesildiği için tamamlanamadı; PASS olarak kaydedilmedi.

**T02 sonrası lider kontrolü (2026-10-12):** Son runner 22 PASS / 4 FAIL / 4 Blueprint SKIP, exit 1. Pozitif çağrıların tümü PASS; dört negatif FAIL hata alt metni uyuşmazlığı: `set_actor_transform` beklenen `find` / gerçek `could not be found`; `rename_actor` beklenen `not found` / gerçek `could not be found`; `duplicate_asset` ve `rename_asset` beklenen `does not exist` / gerçek `could not be loaded`. Var olmayan hedefler Editor'de reddedilmiş; beklenen metinler düzeltilip tekrar canlı çalıştırılmalı. Güncel script benzersiz hedefler kullanıyor ve sequence özetini oluşturmadan sonra sorguluyor. `live_tool_tests.py` T02 kapsamında değiştirilmedi.

**Son kabul (2026-10-12, Codex):** Kullanıcının sıradaki görev talebiyle kalan dört hata eşleştirmesi C++ kaynaklarındaki gerçek mesajlara düzeltildi. `validate_schema` T02'nin `allOf`/`anyOf` required alias alternatiflerini ve boş hedef değerlerini denetliyor; 7/7 bağımsız kontrol PASS. Negatif çağrı yalnız `status=failed`, `success=false` ve beklenen Editor hata metniyle PASS; bridge retleri, timeout ve belirsiz sonuçlar FAIL. 39 bridge testi OK; UE 5.8 UBT kontrolü uyarısız başarılı (hedef güncel, 0 action). Gerçek Editor: e2e **24/24 PASS**, `live_tool_tests.py` **26 PASS / 0 FAIL / 4 SKIP**, exit 0; on negatif test doğru Editor hatasıyla geçti. Dört SKIP `BP_LiveTest` varlığı bulunmadığı için gerekçeli (T04). T03 tamamlandı.

### T04 ✅ Blueprint testleri için test varlığı (G)
**İş:** `create_blueprint` (Write; parent class, yol) tool'u; script `/Game/NexusTests/BP_LiveTest` oluşturup `add_blueprint_variable`, `add_blueprint_function_call`, `compile_blueprint`, `get_blueprint_summary` zincirini test etsin.
**Kabul:** 4 Blueprint tool'u canlı PASS; compile hatası durumunda hata listesi dönüyor.
**Doğrulama (2026-10-12, Codex):** `create_blueprint` onaylı Write + Preview olarak eklendi; `asset_path` yazma hedefi, `parent_class` varsayılan Actor. Mevcut asset reddedilir. `/Game/NexusTests/BP_LiveTest` oluşturuldu ve kaydedildi; tekrar turu yeni sibling kullandı, orijinal dosya hash'i değişmedi. Değişken, PrintString node'u, compile ve summary/readback dört aracı canlı PASS. Ayrı kaydedilmeyen Actor Blueprint'inde BeginPlay → Controller.Possess bağlantısı gerçek compile hatası üretti; `errors` listesi ve `error_count=1` döndü. Hata/uyarı metinleri bounded, toplam sayılar ayrıca dönüyor. Yeni aracın başarılı + geçersiz parent + önizleme/ret yolları canlı doğrulandı. 39 bridge testi OK; son UE 5.8 derleme uyarısız; e2e 24/24; son tüm-araç turu **31 PASS / 0 FAIL / 0 SKIP**, exit 0. Node GUID formatları normalleştirilerek gerçek node readback kontrol edildi.

### T05 ✅ Panel onay kartı ve tool olayları — görsel kabul (Kullanıcı + C)
**Kullanıcı kabulü:** Son panel düzeltmeleri ve testler başarılı bildirildi; kullanıcı commit ve yedek alınmasını onayladı. Çağrı/sonuçlar Activity'de, Copy chat mevcut; güncel panel kabul edildi.
**Son dar düzeltme:** Çağrı/sonuç ayrıntıları yalnız Activity'ye taşındı. GPT-6.1 Sol'un görünmemesi, Codex dışından açılan Editor'de uygulamanın PATH'inin bulunmamasıyla yeniden üretildi ve CLI discovery düzeltildi; PATH çıkarılarak yapılan gerçek katalog kontrolünde model mevcut. 44/44 bridge testi, uyarısız compile/link PASS. Yeni görsel kabul ve inference testi bekliyor; önceki 24/24 E2E ve 33/33 araç kabulü bu dar turda tekrarlanmadı.
**2026-10-12 panel güncellemesi:** Kullanıcı önceki işlev testlerini başarılı bildirdi; ekran görüntülerindeki UX sorunları için sohbet/composer düzeni, ayrı detay bölmesi, tam sohbet/yanıt kopyalama, Send sonrası taslak temizliği ve Bridge güç kontrolü uygulandı. CLI/katalog sürüm uyuşmazlığı giderildi; GPT-6.1 Sol güncel CLI kataloğunda mevcut. Uyarısız compile/link; 43/43 bridge, 24/24 E2E, 33/33 tool PASS. Yeni UI görsel/clipboard/Bridge toggle kabulü açık; T06'nın iki-provider kapsamı kapanmadı.
**İş (kullanıcı):** Editor'de panelden onay kartını, önizleme tablosunu, tool çağrısı satırlarını, provider "neden" etiketlerini, Project Settings › MotionSmith Nexus sayfasını gözle kontrol et; ekran görüntüsüyle C'ye ilet. C düzeltir.
**Kabul:** Kullanıcı onayı.

### T06 ⬜ Gerçek AI → MCP → Editor (Kullanıcı + C)
**Kullanıcı tekrar testi:** Codex read-only → Allow edits / resume düzeltmesi sonrası testler başarılı bildirildi. Codex için bu regresyonun canlı kabulü tamam; Claude Code ve T06'nın tüm senaryo kapsamı ayrıca doğrulanmadığından faz kapanışı yapılmadı.
**2026-10-12 — Read-only → write resume ayrışması:** Gerçek CLI rollout'unda ikinci istek write talimatı içerirken turn_context sandbox_policy read-only kaldı; bu tur Nexus yerine codex_apps kullanıldı. Codex resume çağrısında izin/MCP config override'ları doğrudan alt komuta taşındı; güncel sandbox_mode açıkça verilir, nexus enabled/required olur ve bu adapter sürecinde features.apps kapalıdır. 45/45 bridge testi ve kurulu CLI --help argüman parse kontrolü PASS; gerçek AI read→write tekrar kabulü çalıştırılmadı. T06 açık.
**Ön koşul:** `claude auth login`. Codex kredisi.
**İş:** Panelden Claude Code ve Codex'e sırayla: (1) "LS_NexusTest sequence'inin özetini çıkar", (2) "Nexus_TestCube'u 200 birim yukarı taşı" (onay kartı çıkmalı), (3) "Yeni bir sequence oluştur, küreye 0-60-120 frame zıplama animasyonu ver, kamera ekle". Hataları C düzeltir.
**Kabul:** İki provider da tool'ları kendisi seçip çağırıyor; yazmalar onaydan geçiyor; Ctrl+Z tek adımda geri alıyor. → **Phase 2 çıkış kriteri.**

### T07 ⬜ Phase 1 kabul testi (Kullanıcı)
`docs/phases/phase-1-mvp.md` → 1.1 listesi (sohbet, Stop, yeniden açıp devam, Team review, tarayıcı relay). Bulgular → C.
**Kabul:** 1.1 tamamen işaretli → Phase 1 ✅.

### T08 ⬜ Gemini CLI native adapter (C) — Paralel: T09 ile
**İş:** `providers.py`'ye Gemini CLI: hesap tabanlı giriş kontrolü (ADR-001; API key yolu reddedilir), JSON çıktı → olay normalize, MCP yapılandırması (nexus sunucusu), sandbox/izin karşılığı. Testler (sahte subprocess).
**Kabul:** Panelden Gemini CLI ile read-only sohbet + MCP tool çağrısı.

### T09 ⬜ Bağlam: sürükle-bırak + bağlam bütçesi (C) — Paralel: T08 ile
**İş:** Content Browser/Outliner'dan panele sürükle-bırak → bağlama ekle (chip olarak görünür, kaldırılabilir). Bağlam boyutu bütçesi (ör. 32 KB), aşılırsa özetle/kes ve kullanıcıya göster.
**Kabul:** Sürüklenen asset agent'a ulaşıyor; büyük bağlam hatasız kırpılıyor.

### T10 ✅ Material ve Niagara okuma (G) — canlı kabul tamamlandı
`get_material_summary` (parametreler, node sayısı, bağlantılar), `get_niagara_summary` (emitter/modül listesi). Yazma yok.
**Son kabul (2026-10-12, Codex):** 39 bridge testi OK; UE 5.8 compile/link uyarısız. E2E 24/24 PASS; tüm-araç runner **33 PASS / 0 FAIL / 0 SKIP**, exit 0. Niagara sınıf araması aynı `/Niagara/VectorFields` klasöründe gerçek `/Script/Niagara.NiagaraSystem` assetini buldu. Material/Niagara pozitif ve geçersiz hedef testleri PASS. Ayrıca mevcut MI_CineMat_Rig Material Instance parent/override bilgisi ve bağımsız VectorFieldParticleEmitter okuması PASS. Discovery hataları FAIL olarak ayrılıyor. Yeni asset oluşturulmadan mevcut motor assetleri kullanıldı; T10 kapandı. Phase 2 kullanıcı/AI kabulü T05–T09 ayrı kalıyor.
**Son kontrol (2026-10-12, Codex):** FExpressionInput düzeltmesi sonrası 39 bridge testi OK; UE 5.8 compile/link uyarısız başarılı. E2E 24/24; tüm-araç runner 32 PASS / 0 FAIL / 1 Niagara SKIP, exit 0. Material pozitif ve negatif çağrıları PASS; Niagara negatif PASS, ayrı pozitif çağrı `/Niagara/VectorFields/VectorFieldVisualizationSystem` üzerinde PASS (3 emitter, 9 kullanıcı parametresi, modül referansları). SKIP yanlış varlık-yokluğu: aynı klasörde `search_assets(class_name=NiagaraSystem)` canlı olarak 0 döndü; C++ filtre sınıf paketini `/Script/Engine` sabitliyor. Sonraki Gemini işi yalnız bu sınıf filtre hatası ve runner discovery hatalarının SKIP olarak gizlenmesini düzeltmek; mevcut test varlıklarını değiştirmemek. Material Instance özel yolu bu tur ayrıca sınanmadı.
**Lider kontrolü (2026-10-12):** 39 bridge testi OK. Gemini raporundaki Niagara bağımlılığı Codex tarafından Build.cs ve .uplugin'e eklendi; Niagara kaynak dosyası derlendi. Kalan hata: NexusToolGetMaterialSummary.cpp:293, `FMaterialInput` şablonu tür argümanı olmadan kullanılıyor (C2955 ve devam eden C2664). UE 5.8 motor kaynağında ortak taban `FExpressionInput`; root-input lambda'sı buna göre düzeltilmeli. Runner Material pozitif çağrısındaki herhangi bir başarısızlığı SKIP'e çevirebiliyor; mevcut hedefte tool/bağlantı/şema hataları FAIL kalmalı. Güncel binary üretilemediğinden canlı test başlatılmadı; T02/T03/T04 önceki kabul kayıtları korunuyor, bu tur yeniden doğrulanmadı. Log: Saved/T10-build-check.log. Sonraki Gemini işi T10 dar düzeltmesi.

**Phase 2 kapanışı (lider):** `docs/phases/phase-2-unreal.md` tüm zorunlu maddeler ✅; ROADMAP/FEATURES senkron.

---

## Phase 3 — Multi-Agent (`docs/phases/phase-3-multi-agent.md`)

> Karar noktası: Phase 2 sonunda kullanıcı tek agent'la mı çalışıyor? Evetse Phase 3'ü kısaltıp Phase 4'e geç (lider kullanıcıya sorar).

### T11 ⬜ Dosya/asset kilidi (C)
Bridge'de kilit tablosu; write tool çağrısı ve CLI dosya yazması hedefini kilitler; çakışan ikinci yazma bekletilir/reddedilir; panelde kilit sahibi; zaman aşımıyla bırakma. Testler.

### T12 ⬜ Task Manager (C)
Görev modeli (durum, agent, bağımlılık, son eylem); bağımlı kuyruk; panelde ayrı sekme. Bridge uçları + testler.

### T13 ⬜ Paralel oturum görünümü + Team review karşılaştırma (C)

### T14 ⬜ Agent handoff (C)
Bir yanıttan "şu agent'a devret": özet + dosya listesi + bulgular yeni göreve bağlam olarak.

### T15 ⬜ Prompt preset'leri ve roller (C + G)
**Prompt parça düzeltmeleri kabulü (2026-10-12, Codex):** Son parçalar kaynakla uyumlu: class_name/actor/property_filter/limit, mevcut Blueprint status, hard/soft iddiası yok, Nexus waiting_approval ile dosya izinleri ayrımı, detaylı key readback. İki ifade final metinde netleştirilecek: Blueprint status bellekteki mevcut durumdur, diske kaydedilmiş durum garantisi değildir; interpolation auto girdisi readback cubic ile karşılaştırılır. Hazırlık parça düzeltmeleri kabul edildi; uygulama/kabul açık. Sonraki Gemini işi bu düzeltmeleri altı tam prompt metnine birleştirip yalnız sohbet çıktısı vermek; yeni içerik/uygulama yok.
**Altı prompt taslağı kontrolü (2026-10-12, Codex):** Kullanıcının eklediği taslak kaynakla karşılaştırıldı; henüz kabul edilmedi. Optimize Level tanımsız class_filter/actor_name/property_names kullanıyor; gerçek girişler class_name ve actor/property_filter/limit. Analyze Blueprint summary çıktısında is_up_to_date yok; referans çıktısı hard/soft ayrımı veya maliyet ölçümü sağlamaz. Write promptları sohbet onayını Nexus waiting_approval kartıyla karıştırmamalı; dosya yazması aynı Editor onay kartıyla korunuyor diye sunulmamalı. Animasyon readback yalnız toplam key sayısı değil istenen frame/değer/interpolasyonları doğrulamalı. Sonraki Gemini işi yalnız bu prompt metin düzeltmeleri; dosya/kod/UI değişikliği yok.
**Hazırlık alan düzeltmeleri kabulü (2026-10-12, Codex):** Son dört tool için Gemini'nin dar düzeltmesi gerçek Set*Field ve GetInputSchema satırlarıyla doğrulandı: Material nodes/connections, dirty_packages nesne dizisi, referans giriş/çıktısı, log entries/count. Önceki yanlış alanların yerine bu düzeltmeler esas alınır. Yalnız kaynak incelemesi; kod değişmedi, build/live tekrarlanmadı. T15 uygulama/kabulü açık. Sonraki Gemini hazırlığı yalnız altı preset için prompt metin taslakları; format/UI ve Phase 3 uygulaması değil.
**Hazırlık tekrar kontrolü (2026-10-12, Codex):** Son rapordaki 21 JSON örneğinin parse kontrolü ve kaynak karşılaştırması yapıldı. Exclusive end=121, compile başarı ayrımı ve transaction sınırı düzeltildi. Kalan readback hataları: Material nodes.description ve connections.source_node/source_output/target_node/target_input; dirty_packages nesne dizisi; referans çıktısı package_name/dependencies_count/dependencies/referencers_count/referencers; log çıktısı entries/count. get_asset_references için package_name alias'ı şemada yok. Hazırlık raporu bu alanlar düzeltilmeden kabul edilmez; uygulama/derleme yok.
Preset formatı (JSON, `Saved/` veya `Config/`); hazırlar: Code Review, Fix Compile Errors, Analyze Blueprint, Optimize Level, **Animate Selection**, **Set Up Camera Shot**. G: preset'lerin kullandığı tool akışlarını doğrular.
**Hazırlık raporu kontrolü (2026-10-12, Codex):** Gemini'nin sohbet raporu kaynakla karşılaştırıldı; kabul edilmedi. get_sequence_keys şemasında track_type yok; save_assets argümanı only_if_dirty, only_dirty değil. compile_blueprint/save_assets Preview true; write yürütme executor transaction'ında. get_selection sonucu actors, bind_actor_to_sequence sonucu binding_guid; kamera özeti root_tracks altında, rapordaki has_camera_cut_track/camera_cut_shots alanları yok. Blueprint özeti pins/connections ve default_value içeriyor; set_keyframes interpolation destekliyor. Sonraki Gemini işi yalnız raporu güncel şema/çıktı alanlarına göre düzeltmek; kod veya preset uygulaması yok. Bu hazırlık Phase 2 kapanışı/T15 kabulü sayılmaz.

---

## Phase 4 — Advanced (`docs/phases/phase-4-advanced.md`)

### T16 ⬜ Görev bazlı geri alma + Git (C + G)
Görev başında checkpoint (git varsa commit/stash; yoksa değişen dosyaların kopyası); Editor tarafında görevin transaction'larını gruplayıp tek "görevi geri al". Değişen dosyalar listesi, commit mesajı önerisi.

### T17 ⬜ PIE otomasyonu (G)
`start_pie`, `stop_pie`, `run_automation_tests` (filtre) tool'ları; sonuç raporu.

### T18 ⬜ Görsel bağlam (G + C)
`capture_viewport` (PNG, Saved altına), Sequencer belirli frame görüntüsü; görsel destekleyen provider'a ek olarak gönderme (C).

### T19 ⬜ Çökme sonrası kurtarma (C)
Editor açılışında yarım görev/onay raporu ve devam seçeneği.

---

## Yayın hazırlığı

### T20 ⬜ Paketleme ve dağıtım (C)
`RunUAT BuildPlugin` ile paket; `FilterPlugin.ini` doğrulama (test dosyaları dışarıda); temiz bir projeye kopyalayıp sıfırdan kurulum testi (yalnızca klasör kopyala + Editor aç + CLI login). Sürüm 0.2.0, CHANGELOG.
**Kabul:** Temiz projede kurulum dokümandaki adımlarla çalışıyor.

### T21 ⬜ Güvenlik gözden geçirmesi (C)
Token işleme, loopback/Origin, MCP argüman doğrulama, izinli yollar, destructive tool politikası (açılacaksa ADR). `docs/DECISIONS.md`'ye sonuç.
