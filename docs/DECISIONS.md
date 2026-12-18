# Kararlar (ADR)

Format: **Bağlam → Karar → Sonuç**. Durum: `Kabul` · `Önerildi` · `Değiştirildi (ADR-x)`.

---

### ADR-001 — Hesap oturumu, API key yok · Kabul
**Bağlam:** Kullanıcılar zaten Codex/Claude/Gemini aboneliklerine sahip; ayrı ücretli API key istemek ürünün temel vaadini bozar.
**Karar:** Nexus yalnızca yerel CLI'ların hesap tabanlı girişini (ChatGPT, claude.ai) kullanır. API key girişi yok; API/gateway ortam değişkenleri temizlenir; console/API login reddedilir.
**Sonuç:** Abonelik kotaları geçerlidir. Token/kullanım ölçümü güvenilir değildir (bkz. kapsam dışı: Usage Dashboard).

### ADR-002 — Python stdlib loopback bridge · Kabul
**Bağlam:** CLI process yönetimi, akış ve kuyruk Unreal içinde C++ ile yapılırsa Editor'ü dondurma ve çökme riski yüksek.
**Karar:** Ayrı bir Python (yalnızca standart kütüphane) süreç, `127.0.0.1` üzerinde token korumalı, sürümlü HTTP (`/v1`) sunar. UI shell komutu kurmaz.
**Sonuç:** Python 3.10+ gereksinimi. Bridge'in başlatılması kullanıcı adımıdır (F04 bunu kolaylaştıracak).

### ADR-003 — Varsayılan read-only, tek yazıcı · Kabul
**Bağlam:** Birden çok agent'ın aynı projeye yazması veri kaybına yol açar.
**Karar (2026-10-16 kullanıcı talebiyle güncellendi):** Normal Send için `Allow edits` varsayılan olarak açıktır; kullanıcının tercihi saklanır ve provider/konuşma değişiminde sıfırlanmaz. Team review `read-only` kalır. Codex dosya yazabilir; Claude ve Gemini/Antigravity yalnız onaylı Editor yazma araçlarını kullanır. Her Editor yazması onay kartında bekler. Örtüşen workspace'lerde aynı anda tek yazıcı.
**Sonuç:** Yazma talebi salt okunur moda sessizce düşmez; insan onayı ve transaction sınırı korunur.

### ADR-004 — Tarayıcı relay kullanıcı yardımlıdır · Kabul
**Bağlam:** Site DOM'unu otomatik doldurup gönder butonuna basmak kırılgan, sitelerin kullanım koşullarıyla çelişebilir ve güvenlik riski taşır.
**Karar:** Uzantı yalnızca prompt kopyalama ve kullanıcının **seçtiği** yanıtı geri gönderme yapar. Otomatik gönderme, transcript kazıma, DOM seçicileri yok.
**Sonuç:** Tarayıcı provider'ları yavaş ve manueldir; ana iş akışı native CLI'lardır.

### ADR-005 — Harici agent'lar relay protokolüyle bağlanır · Kabul
**Bağlam:** Özel harici agent'lar için bir CLI/SDK varsayılamaz. Antigravity'nin kurulu `agy` CLI'si ayrıca doğrulanmıştır (2026-10-16).
**Karar:** Antigravity native `agy` adaptörünü kullanır. Diğer harici agent'lar `external.agent` altında `heartbeat / claim / reply` protokolünü konuşan bir connector ile bağlanır (`Bridge/connector.py`).
**Sonuç:** Nexus harici agent'ın izinlerini garanti edemez; read-only yalnızca Nexus'un tool vermemesi anlamına gelir.

### ADR-006 — Özellik listesinin 44'ten 20'ye indirilmesi · Kabul (2026-10-11)
**Bağlam:** İlk liste altyapı detaylarını, CLI agent'ların zaten yaptığı işleri ve aynı işin tekrarlarını ayrı özellik olarak sayıyordu.
**Karar:** Birleştirme ve çıkarma sonrası 20 özellik (F01–F20). Eşleme aşağıdadır.
**Sonuç:** Yeni özellik eklemek için önce bu dosyada gerekçe yazılır.

| Yeni | Eski maddeler |
|---|---|
| F01 Multi-Agent Support | 1, 3, 4, 7 |
| F02 Native CLI Integration | 2 |
| F03 Session Management | 5, 6, 44 |
| F04 Connection Manager | 8 |
| F05 Dockable AI Workspace | 9 |
| F06 MCP Tool Bridge | 10 |
| F07 Context Awareness | 11, 12, 28, 39 |
| F08 Scene & Asset Tools | 13, 14, 19 |
| F09 Graph Tools | 15, 16 |
| F10 Sequencer & Animation Tools | 17, 18 |
| F11 Build & Validation | 24, 25, 27 |
| F12 Log & Error Feed | 26 |
| F13 Parallel Sessions | 29 |
| F14 Task Manager | 30, 34, 35 |
| F15 Agent Handoff | 31 |
| F16 Resource Locking | 33 |
| F17 Permission System | 23, 36, 38 |
| F18 Diff Preview | 22 |
| F19 Rollback & Git | 37, 43 |
| F20 Prompt Presets | 42, 32 |

### ADR-007 — Editor tool erişimi: yerleşik MCP mi, Nexus MCP mi? · Kabul (Seçenek B)
**Bağlam:** F06–F11 agent'ların Editor işlemlerini çağırmasını gerektirir. UE 5.8 motor kurulumunda `ModelContextProtocol`, `ToolsetRegistry` ve `EditorToolset` gibi deneysel (Experimental) eklentiler tespit edildi.
**Seçenekler:**
- A) Unreal'ın yerleşik MCP/toolset altyapısını kullanmak, eksikleri Nexus tool'larıyla genişletmek.
- B) Bridge'de Nexus'a ait bir MCP sunucusu; tool çağrılarını Editor'deki C++ yürütücüye iletmek.
**Karar:** **Seçenek B (Nexus MCP sunucusu + C++ Editor Tool Executor)** kabul edildi. Detaylı teknik bulgular için bkz. `docs/research/adr-007-mcp.md`.
**Gerekçe:**
1. **İzin ve Güvenlik (F17 / ADR-003):** Yerleşik MCP araçları doğrudan çağırır; Slate panelinde onay bekletme (`waiting_approval`) ve risk sınıflandırması (`read`/`write`/`destructive`) kurgulanamaz.
2. **Garantili Undo:** Yazma işlemlerinin game thread üzerinde `FScopedTransaction` ile atomik ve güvenli yürütülmesi Nexus Tool Executor kontrolündedir.
3. **CLI Uyumu & Eşzamanlılık:** Codex ve Claude Code CLI'ları doğrudan Unreal'a değil, token korumalı Nexus Bridge'e bağlanmalıdır. Bridge çoklu oturumları ve tek yazıcı kuralını denetler.
4. **Hibrit Genişleme:** Yerleşik `EditorToolset` fonksiyonları gerektiğinde Nexus Executor altında bir alt uygulama kaynağı olarak çağrılabilir.
**Onay:** 2026-10-11, proje sahibi adına onaylandı. Ek kural: Epic'in toolset'leri (özellikle `EditorToolset`, `AnimationAssistantToolset`, `SequencerAnimMixerToolset`) uygun olduğunda Nexus tool'larının *içinde* backend olarak çağrılır; izin, onay ve transaction her zaman Nexus Executor'de kalır. Experimental plugin'e bağımlılık opsiyonel olmalı (yoksa tool kendi uygulamasına düşer).
**Sonuç:** `Source/MotionSmithNexus/Private/Tools/` altında `FNexusEditorToolExecutor` ve `INexusEditorTool` iskeleti kurulur. CLI'lar Bridge MCP sunucusu üzerinden bu yürütücüye erişir.

---

### ADR-008 — Depo yapısı: host proje + `Plugins/MotionSmithNexus` · Kabul (2026-10-12)
**Bağlam:** Depo kökü plugin'di; test projesi `TestProject/` altında `AdditionalPluginDirectories` + `Saved/PluginRoots` içinde yapay bir descriptor ve `Source` junction'ı ile plugin'i yüklüyordu. `Bridge/` bu kopyada olmadığından panel bridge'i plugin klasöründe bulamıyor, başlatma `LaunchTest.ps1`'e kalıyordu; test edilen yol kullanıcının yolundan farklıydı.
**Karar:** Standart Unreal plugin geliştirme düzeni: depo kökü test host projesi (`MotionSmithNexusTest.uproject`, `Content/`, `Config/`), plugin `Plugins/MotionSmithNexus/` altında. Dağıtılan klasör tam olarak budur.
**Sonuç:** Junction ve descriptor kopyası kaldırıldı. Plugin kendi `Binaries/` klasörüne derlenir (host projede C++ olmadığından `UnrealEditor` hedefiyle). Panelin bridge başlatma talimatı artık her zaman plugin içindeki `Bridge/RunBridge.ps1`. Plugin README'si plugin klasöründe, kök README geliştirici içindir. Taşıma öncesi kaynak yedeği scratchpad'de `backup-before-restructure.tar`.

---

### ADR-009 — Gemini native izin ve yazma politikası · Kabul (2026-10-14)
**Bağlam:** T21 S2 incelemesinde Gemini/agy komutlarının her modda `--dangerously-skip-permissions` kullandığı saptandı. Kurulu agy yardımında tool allowlist/exclude ve çağrıya özel MCP config desteği yok; `--sandbox` yalnız terminal kısıtlarını tarif ediyor. `plan` modunun dosya/shell yazmalarını engellediği kanıtlanmadı. Global MCP config'e otomatik yazmak kullanıcı yapılandırmasını değiştiriyor (S3).
**Karar (2026-10-16 kullanıcı onayıyla güncellendi):** Kurulu agy 1.4.0 üzerinde izole custom-agent MCP çağrısı doğrulandı. Agent yalnız `view_file` yerleşik aracını ve çağrıya ait Nexus MCP sunucusunu alır; dosya/shell yazma araçları, subagent'lar ve global customization mirası dışarıda kalır. Sentetik dosya/shell yazma talebinde bu araçlar sunulmadı ve test dosyaları oluşmadı. Read-only MCP sunucusu yazma araçlarını sunmaz; write çağrıları Editor onay kartında bekler. İki modun CLI oturumları ayrıdır. `--dangerously-skip-permissions` kullanılmaz; global MCP config değiştirilmez.
**Sonuç:** Kullanıcı yalnız bu proje için `~/.gemini/antigravity-cli/settings.json` içinde `mcp(motionsmith-nexus-<proje-kimliği>/*)` iznini onayladı; mevcut dosya varsa ilk yedeği korunur, diğer izinler değiştirilmez. Bu grant başlangıçta/istek sırasında örtük eklenmez. Gemini/Antigravity iki modda sentetik MCP testini geçti; gerçek sahnede yazma/görsel kabul ayrıca doğrulanır. Codex sandbox, Claude tool kısıtları ve Editor kimliğiyle insan onayı korunur.

---

## Kapsam dışı / Ertelenenler

| Özellik | Neden | Yeniden değerlendirme |
|---|---|---|
| Code Assistant (eski 20) | Codex/Claude Code bunu zaten yapıyor; Nexus yalnızca bağlam ve izin sağlar | — |
| Code Review (eski 21) | Ayrı özellik değil; F20 preset'i olarak sunulur | — |
| Token & Usage Dashboard (eski 40) | Hesap tabanlı CLI'lar bu veriyi güvenilir vermiyor | CLI'lar kullanım verisi yayınlarsa |
| Project Instructions (eski 41) | CLI'lar `AGENTS.md`/`CLAUDE.md`'yi kendisi okuyor | Panelden düzenleme ihtiyacı doğarsa |
| Tarayıcıda otomatik gönderme | ADR-004 | — |
| LAN/uzak bridge erişimi | ADR-002 güvenlik sınırı | — |
| Mac/Linux desteği | Hedef Win64 | Faz 4 sonrası |
