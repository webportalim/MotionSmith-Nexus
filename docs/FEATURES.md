# Özellik Spesifikasyonları

Her özellik: **Amaç → Mevcut durum → Kapsam → Kabul kriterleri**.
Durum simgeleri için bkz. [README.md](README.md). Fazlar için bkz. [ROADMAP.md](ROADMAP.md).

---

## 1. Core System

### F01 — Multi-Agent Support · Faz 1 (+2) · 🟡
**Amaç:** Codex, Claude Code, Gemini ve tarayıcı tabanlı LLM'leri tek sohbet arayüzünden kullanmak. Provider adapter sistemi ve streaming bu özelliğin iç parçasıdır.

**Mevcut:** `Bridge/providers.json` içinde 8 provider kayıtlı (Codex, Claude Code, ChatGPT/Claude/Gemini/Custom Browser, Antigravity, External Agent). Adapter'lar `Bridge/providers.py` içinde. Yanıtlar polling ile olay (event) olarak alınıyor.

**Kapsam:**
- [ ] Gemini CLI native adapter'ı (Faz 2)
- [ ] Olay tiplerinin normalize edilmesi: `text`, `tool_call`, `tool_result`, `status`, `error` — panelde farklı görünüm
- [ ] Yeni provider ekleme rehberi (`docs/ARCHITECTURE.md` → Genişleme noktaları)

**Kabul:** Panelden her native provider'a istek gönderilip yanıt aynı arayüzde, olay tipine göre ayrışmış şekilde görülebiliyor. Yeni bir provider yalnızca `providers.json` + bir adapter fonksiyonu ile eklenebiliyor.

### F02 — Native CLI Integration · Faz 1 · 🟡
**Amaç:** Agent'ları yerel CLI üzerinden, kullanıcının hesap oturumu ile çalıştırmak; API key gerektirmemek.

**Mevcut:** Codex (`codex exec --json`, ChatGPT login zorunlu) ve Claude Code (`claude.ai` login zorunlu, yalnızca `Read,Glob,Grep`) çalıştırılıyor. API/gateway ortam değişkenleri child process'ten temizleniyor.

**Kapsam:**
- [ ] Gerçek hesapla uçtan uca kabul testi
- [x] CLI bulunamadı / login yok / kota doldu hatalarının kullanıcıya anlaşılır mesajla dönmesi
- [x] Model ve düşünme düzeyi seçimi (`providers.json` → `models[].efforts`)

**Kabul:** Temiz bir makinede README adımlarıyla kurulumdan sonra Codex ve Claude Code ile gerçek yanıt alınıyor; login yoksa panel "nasıl giriş yapılır" bilgisini gösteriyor.

### F03 — Session Management · Faz 1 · 🟡
**Amaç:** Yeni oturum, mevcut oturuma devam, geçmiş, durdurma, çökme sonrası kurtarma. Process yaşam döngüsü bunun iç parçasıdır.

**Mevcut:** `+` ile yeni konuşma; `Stop` ile iptal; konuşma ID'si ve bekleyen job cursor'ları `Saved/MotionSmithNexus/panel.json` içinde Editor yeniden başlatmasında korunuyor; bridge yeniden başlatıldığında yarım kalan job'lar `failed` oluyor; timeout var.

**Kapsam:**
- [x] Konuşma listesi (başlık, tarih, provider) ve seçip devam etme
- [x] Konuşma silme / yeniden adlandırma
- [ ] Provider'ın kendi session ID'si ile resume (Codex/Claude `--resume`) doğrulaması — *kod var, gerçek hesapla denenmedi*
- [ ] Editor çökmesi sonrası açılışta "son oturuma dön" bilgisi

**Kabul:** Editor kapatılıp açıldığında eski konuşma listeden seçilip kaldığı yerden devam ediliyor; agent önceki bağlamı hatırlıyor.

### F04 — Connection Manager · Faz 1 · 🟡
**Amaç:** CLI kurulumu, login durumu, sürüm, bridge ve relay bağlantılarını otomatik kontrol etmek.

**Mevcut:** "BRIDGE ONLINE" göstergesi, `Refresh connections`, provider listesinde `available` durumu, relay heartbeat.

**Kapsam:**
- [x] Provider başına durum satırı: kurulu mu, sürüm, login hesabı tipi, son hata
- [x] Bridge kapalıysa panelde başlatma talimatı (otomatik başlatma butonu yok)
- [x] Erişilemeyen provider'ın açılır listede pasif + açıklamalı görünmesi
- [ ] Editor'de kabul testi

**Kabul:** Kullanıcı panelden ayrılmadan hangi agent'ın neden kullanılamadığını görebiliyor.

### F05 — Dockable AI Workspace · Faz 1 · 🟡
**Son kullanıcı kabulü:** Güncel panel ve testler başarılı bildirildi; T05 kapandı. F05'in uzun konuşma performansı gibi kalan kapsamı ve Phase 1'in tüm kabul maddeleri bu bildirimle otomatik kapanmaz.
**2026-10-12 — Kullanıcı geri bildirimi sonrası:** Tool çağrı/sonuç kartları sohbetten kaldırıldı; ayrıntılar yalnız Activity'de gösterilir. Codex uygulamasının PATH eklemesi olmadan eski npm CLI'ına düşme yeniden üretildi; kurulu masaüstü CLI'ı PATH'ten bağımsız bulunur ve Refresh connections katalog önbelleğini yeniler. Bu ortamda GPT-6.1 Sol katalogda doğrulandı; 44/44 bridge testi ve uyarısız build/link PASS. Güncel UI ve gerçek model inference kabulü ayrı.
**2026-10-12 — Panel güncellemesi:** Sohbet alanı ve composer sabit ana düzende; History/Connections/Activity/Context tek kaydırılabilir detay bölmesinde. Send kabulünde taslak temizlenir (ret/hata durumunda korunur), Copy reply tüm yanıtı ve Copy chat tüm mevcut konuşmayı kopyalar. Bridge üst çubuktan açılır/kapatılır; aktif iş/onay sırasında kapatma engellenir. Model kataloğu çalıştırılan Codex CLI'dan alınır; güncel yerel CLI kataloğunda GPT-6.1 Sol mevcut. 43 bridge testi, 24/24 E2E, 33/33 canlı tool ve uyarısız UE 5.8 compile/link geçti; yeni panelin kullanıcı görsel kabulü bekliyor. Model kataloğu gerçek inference erişimi garantisi değildir.
**Amaç:** Editor'e yerleşen, taşınabilir sekme olarak AI paneli.

**Mevcut:** Nomad tab olarak kayıtlı (**Window > MotionSmith Nexus**). Sohbet, provider seçimi, Editor context / Allow file edits seçenekleri, Team review, Send.

**Kapsam:**
- [x] Mesajlarda kod bloğu görünümü ve kopyalama
- [ ] Uzun yanıtlarda performans (sanal liste)
- [ ] Ayarlar bölümü (bridge yolu, Python yolu, varsayılan provider)

**Kabul:** Panel herhangi bir dock alanına taşınabiliyor, düzen kaydediliyor; 100+ mesajlık konuşmada akıcı kalıyor.

---

## 2. Unreal Editor Integration

### F06 — MCP Tool Bridge · Faz 2 · 🟡
**Mevcut:** ADR-007 → Seçenek B. `Private/Tools/` altında `INexusEditorTool` + `FNexusEditorToolExecutor` (game thread, transaction, başarısızlıkta Undo) derlendi. Bridge ↔ Editor kanalı ve `Bridge/mcp_server.py` (stdio MCP) çalışıyor; 9 okuma tool'u canlı Editor'de MCP üzerinden doğrulandı. Gerçek CLI'dan çağrı henüz denenmedi.
**T02 (2026-10-12):** 30 tool kataloğunda standart input sözlüğü ve şemaya uygun örnek argümanlar var. `actor`, `sequence_path`, `asset_path`, `source_path`/`destination_path`, `binding` tercih edilir; eski adlar bir sürüm deprecated alias olarak kabul edilir. Canonical e2e 24/24, canlı uyumluluk kontrolleri 20/20 PASS; gerçek AI/CLI kabulü T06 bekliyor.
**Amaç:** Agent'ların Editor işlemlerine standart bir tool arayüzü (MCP) üzerinden erişmesi. F08–F11'in temelidir.

**Kapsam:**
- [ ] Araştırma: UE 5.8'in yerleşik MCP/toolset altyapısı mı, Nexus'un kendi MCP sunucusu mu? (ADR-007)
- [ ] Editor tarafında game-thread güvenli tool yürütücüsü
- [ ] CLI'lara MCP yapılandırmasının Nexus tarafından verilmesi (Claude için şu an boş MCP config kullanılıyor)
- [ ] Her tool için: şema, read/write sınıfı, F17 izin kontrolü

**Kabul:** Codex ve Claude Code, Nexus üzerinden en az bir okuma tool'u (ör. `list_selected_actors`) ve bir yazma tool'u çağırabiliyor; yazma tool'u izin sistemine takılıyor.

### F07 — Context Awareness · Faz 2 (temel: 1) · 🟡
**Amaç:** Açık level, seçili Actor/asset, Blueprint, aktif Sequencer bağlamını agent'a aktarmak. Drag & drop, viewport screenshot ve bağlam filtreleme bunun parçasıdır.

**Mevcut:** `NexusEditorContext` → motor sürümü, proje, world, seçili Actor'ler (en fazla 100; label, path, class, transform).

**Kapsam:**
- [x] Content Browser'da seçili asset'ler (`get_content_browser_selection` tool'u)
- [x] Açık asset editörleri ve aktif sequence + playhead (`get_open_asset_editors` tool'u)
- [ ] Content Browser'dan panele drag & drop ile bağlam ekleme
- [x] Bağlam önizleme: gönderilmeden önce ne gönderileceğinin görülmesi
- [ ] Büyük verinin filtrelenmesi (bağlam bütçesi, özetleme)
- [x] Viewport screenshot ekleme (Faz 4, T18): panel capture düğmesi/küçük resim, Codex/Claude görsel girdisi ve capture MCP image blokları; 89 bridge testi + 20 canlı kontrol PASS. Panel görsel ve gerçek AI kabulü bekliyor.

**Kabul:** Kullanıcı "bu ne?" diye sorduğunda agent seçili Actor/asset/sequence'i doğru tanıyor; gönderilen bağlam panelde görülebiliyor.

### F08 — Scene & Asset Tools · Faz 2 · 🟡
**Mevcut:** Okuma tool'ları derlendi: `get_selection`, `list_level_actors`, `get_actor_properties`, `search_assets`, `get_asset_references`.
**Amaç:** Outliner (Actor oluştur/sil/taşı/yeniden adlandır/özellik düzenle), Content Browser (ara/oluştur/taşı/kopyala/referans incele) ve Level organizasyonu.

**Kapsam:** Okuma tool'ları önce, yazma tool'ları sonra. Her yazma işlemi tek bir Undo transaction'ı içinde.

**Kabul:** Agent "seçili küpü 3 kez kopyala ve dizerek yerleştir" isteğini onaylı şekilde yapıyor; Ctrl+Z tek adımda geri alıyor.

### F09 — Graph Tools · Faz 2 · 🟡
**Mevcut:** T04 canlı doğrulandı (2026-10-12): create_blueprint → değişken + PrintString node'u → compile → summary/readback. Başarılı compile ve gerçek derleyici hata listesi yolları çalışıyor; runner 31 PASS / 0 FAIL / 0 SKIP. Mevcut BP korunuyor, tekrar testte benzersiz sibling kullanılıyor. Material/Niagara ve gerçek AI/CLI kabulü bekliyor.
**Amaç:** Blueprint, Material ve Niagara graph'larını okuma, node oluşturma, bağlantı düzenleme, compile.

**Kapsam:** Önce okuma (graph → metin özeti), sonra Blueprint düzenleme, sonra Material, en son Niagara.
**T10 teslim kontrolü (2026-10-12):** Material/Niagara okuma kodu teslim edildi; Niagara bağımlılığı eklendi. Material kaynak dosyasındaki UE 5.8 tür hatası derlemeyi durduruyor; canlı kabul bekliyor.
**T10 son kontrol (2026-10-12):** Tür hatası giderildi, uyarısız compile/link. Material ve Niagara System okuması başarılı/geçersiz hedef çağrılarıyla canlı doğrulandı. Runner 32 PASS / 0 FAIL / 1 SKIP; Niagara SKIP nedeni search_assets sınıf paketi hatası, Gemini düzeltmesi açık. Material Instance özel kabulü ayrıca bekliyor.
**T10 son kabul (2026-10-12):** Sınıf araması düzeltildi; Material/Instance ve Niagara System/Emitter okuması canlı doğrulandı. Instance parent/override bilgisi PASS. Runner 33 PASS / 0 FAIL / 0 SKIP, E2E 24/24, bridge 39/39, uyarısız compile/link. T10 tamam; gerçek AI/görsel kabul ayrı.

**Kabul:** Agent bir Blueprint'in ne yaptığını doğru özetliyor; basit bir değişikliği (ör. değişken + Print String) yapıp compile hatasız bitiriyor.

### F10 — Sequencer & Animation Tools · Faz 2 · 🟡
**Mevcut:** `get_sequence_summary` (okuma) ve `add_transform_keyframe` (yazma, onaylı) canlı doğrulandı — agent, bir actor'e onay sonrası Sequencer'da transform key'leri ekleyebiliyor. Araştırma: `docs/research/animation-toolsets.md`.
**Amaç:** Sequence, track, section, keyframe, kamera; Skeleton, Animation Sequence, Control Rig, retarget işlemleri. **Ürünün ana farklılaştırıcısı.**

**Kapsam:**
- [ ] Sequence okuma: binding'ler, track'ler, key'ler (metin özeti)
- [ ] Track/section/keyframe ekleme-düzenleme
- [ ] Kamera oluşturma ve kamera kesmeleri
- [ ] Animation Sequence / Control Rig okuma; desteklenen düzenlemeler

**Kabul:** Agent "seçili Actor'e 0–120 frame arası yukarı-aşağı zıplama animasyonu ekle" isteğini Sequencer'da doğru key'lerle yapıyor.

### F11 — Build & Validation · Faz 2 (PIE: 4) · 🟡
**Amaç:** UBT, Live Coding, Blueprint compile; işlem sonrası compile/save/readback ile doğrulama; PIE testleri.
**Mevcut:** T04 sonrası runner 31 PASS / 0 FAIL / 0 SKIP (2026-10-12). Save, dirty package, Sequencer key ve Blueprint variable/node readback canlı PASS. Blueprint compile UpToDate ve Error yolları gerçek hata/uyarı listeleriyle doğrulandı; has_errors/is_up_to_date ayrı denetlenir. Live Coding ve gerçek agent kabulü bekliyor.

**Kabul:** Agent bir C++ değişikliğinden sonra Live Coding'i tetikliyor, sonucu okuyor ve hata varsa düzeltme turuna giriyor.

### F12 — Log & Error Feed · Faz 1 · 🟡
**Amaç:** Output Log, build hata/uyarıları ve bridge loglarını agent'a bağlam olarak vermek. Analizi agent kendisi yapar; Nexus yalnızca veriyi toplar ve dosya:satır bağlantısı sunar.

**Kapsam:**
- [x] Panelde bridge/job log görünümü (temel log sistemi)
- [x] Output Log'dan son N hata/uyarıyı bağlama ekleme seçeneği
- [ ] Yanıttaki `dosya:satır` referanslarına tıklayınca IDE/Editor'de açma

**Kabul:** Kullanıcı "son derleme hatasını düzelt" dediğinde hata metni otomatik bağlama giriyor.

---

## 3. Multi-Agent Orchestration

### F13 — Parallel Sessions · Faz 3 (temel: 0) · 🟡
**Amaç:** Farklı agent'ların bağımsız görevlerde aynı anda çalışması.

**Mevcut:** `Team review` aynı soruyu birden çok provider'a read-only olarak gönderiyor; bridge thread pool (`max_workers: 4`); aynı konuşmada aynı provider'a eşzamanlı ikinci tur reddediliyor.

**Kapsam:** Panelde birden çok aktif oturumu yan yana/sekme olarak gösterme; yanıtları karşılaştırma görünümü.

**Kabul:** İki agent farklı görevlerde aynı anda çalışırken her birinin akışı ayrı izlenebiliyor.

### F14 — Task Manager · Faz 3 · ⬜
**Amaç:** Görev durumları (Pending, Running, Waiting Approval, Completed, Failed), bağımlı görev kuyruğu ve agent aktivite izleme tek panelde.

**Kabul:** "A bitince B'yi başlat" tanımlanabiliyor; her görevin durumu, agent'ı ve son eylemi görülebiliyor.

### F15 — Agent Handoff · Faz 3 · ⬜
**Amaç:** Bir agent'ın görev özetini, ilgili dosyaları ve bulgularını başka bir agent'a aktarması.

**Kabul:** Claude'un review bulguları tek tıkla Codex'e "bunları düzelt" görevi olarak aktarılıyor.

### F16 — Resource Locking · Faz 3 (temel: 0) · 🟡
**Amaç:** Aynı dosya/asset üzerinde çakışan değişiklikleri önlemek.

**Mevcut:** Workspace seviyesinde kilit: örtüşen workspace'lerde aynı anda yalnızca bir yazıcı job çalışabiliyor.

**Kapsam:** Dosya/asset seviyesinde kilit; kilit sahibini panelde gösterme; zaman aşımı ile kilit bırakma.

**Kabul:** Farklı dosyalarda iki yazıcı agent aynı anda çalışabiliyor; aynı dosyaya ikinci yazma girişimi bekletiliyor veya reddediliyor.

---

## 4. Safety & Productivity

### F17 — Permission System · Faz 1 → 2 · 🟡
**Amaç:** Read-Only/Edit modları, klasör/asset/tool kısıtları ve riskli işlemlerde kullanıcı onayı.

**Mevcut:** Varsayılan `read-only`; `Allow edits` ile `workspace-write` ve tek yazıcı kuralı. Codex workspace dosyalarını yazabilir; Claude yalnız onaylı Nexus Editor araçlarını yazabilir, Edit/Write/Bash kapalıdır (gerçek CLI kabulü T06). Project Settings izin listesi yalnız katalogda bildirilen içerik yazma hedeflerine uygulanır; Actor/class referansları ve okuma kaynakları bu filtre dışındadır. T01 canlı senaryosu ve 39 bridge testiyle doğrulandı (2026-10-12).

**Kapsam:**
- [x] Faz 1: Edit modunda görünür uyarı; yazamayan provider seçiliyken seçeneğin pasif olması
- [x] Faz 2: Editor tool'ları için read/write sınıflandırması ve onay (Waiting Approval) — bridge+Editor canlı doğrulandı; destructive hâlâ kapalı
- [x] Faz 2: İzin verilen klasör/asset yolu listesi (proje ayarı) — T01 hedef ayrımı canlı doğrulandı; izin dışı `/Game/Elsewhere` hedeflerinin onaydan önce reddi bridge testinde doğrulandı; ayar sayfası görsel kabulü T05.
- [ ] Faz 2: Claude Code için yazma modu (izin sistemi oturduktan sonra)

**Kabul:** Read-only modda hiçbir dosya/asset değişmiyor (testle doğrulanmış); riskli her Editor işlemi onay bekliyor.

### F18 — Diff Preview · Faz 2 · ⬜
**Amaç:** Agent'ın dosya değişikliklerini uygulamadan önce eski/yeni karşılaştırmasıyla göstermek. Onay akışının (F17) görsel parçasıdır.

**Kabul:** Write modunda agent'ın önerdiği değişiklik panelde diff olarak görünüyor; Onayla/Reddet ile uygulanıyor veya atılıyor.

### F19 — Rollback & Git · Faz 4 · ⬜
**Amaç:** Git veya snapshot tabanlı geri alma; editor asset işlemlerinde Undo/yedek; değişen dosyalar, commit hazırlama.

**Kabul:** Bir agent görevinin yaptığı tüm değişiklikler (dosya + asset) tek adımda geri alınabiliyor.

### F20 — Prompt Presets · Faz 3 · ✅
**Amaç:** "Code Review", "Fix Compile Errors", "Analyze Blueprint", "Optimize Level", "Animate Selection" gibi hazır görevler. Agent rolleri (Reviewer, Technical Artist…) de preset olarak tanımlanır.

**Kabul:** Kullanıcı kendi preset'ini ekleyebiliyor; preset doğru provider, mod ve bağlamla gönderiliyor.
- [x] 10 hazır preset (`FNexusPreset` ve `presets.json` yapılandırması).
- [x] Panelde ComboBox seçicisi üzerinden prompt doldurma, yazma ve bağlam izinlerini otomatik ayarlama.
- [x] Canlı Editor ortamında başarıyla test edildi ve doğrulandı (2026-10-13).
