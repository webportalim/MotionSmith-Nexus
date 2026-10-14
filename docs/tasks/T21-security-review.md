# T21 — Güvenlik incelemesi (Claude, 2026-10-14)

Kapsam: `Bridge/server.py`, `editor_channel.py`, `mcp_server.py`, `providers.py` (komut kurma, env, Gemini), `Private/Bridge/NexusBridgeProcess.cpp`, `BrowserExtension/`. Yalnızca okuma; kod değiştirilmedi. Düzeltmeler **Codex** (Bridge/ + Private/Bridge/ sahibi). Her düzeltme bridge testiyle gelmeli.

## Sağlam olanlar (koru)
- Loopback + **tam Host eşleşmesi** (`127.0.0.1:<port>`) → DNS rebinding'e kapalı. Web sayfası Origin'leri reddediliyor.
- Token karşılaştırması `secrets.compare_digest`; istek boyutu sınırlı, `Transfer-Encoding` reddediliyor, yalnız `application/json`.
- Sunucu istek loglamıyor (token/prompt sızmıyor).
- CLI'lar yalnızca **`.exe`** ve **liste argümanla** çalıştırılıyor (shell yok) → `.cmd` shim üzerinden argüman enjeksiyonu (BatBadBut sınıfı) yok.
- API/gateway env değişkenleri (`OPENAI_`, `ANTHROPIC_`, `GOOGLE_`, `GEMINI_`, `AWS_`, `AZURE_` …) child süreçten siliniyor (ADR-001).
- Claude yalnız `Read,Glob,Grep` + MCP tool'ları; Codex OS sandbox'ı ile.

---

## S1 · YÜKSEK — İnsan onayı agent tarafından atlanabilir (tek token)
**Sorun:** Editor, panel, MCP sunucusu, tarayıcı eklentisi ve harici connector'lar **aynı token**'ı kullanıyor ve `POST /v1/editor/calls/<id>/approve` bu token'la çalışıyor. Token `Saved/MotionSmithNexus/bridge.json` içinde — yani **agent'ın workspace'inin içinde** (workspace = proje kökü). Agent dosyayı okuyabilir (Claude `Read`, Codex shell, Gemini).
**Senaryo:** Shell erişimi olan bir agent (Codex workspace-write veya Gemini — bkz. S2) `bridge.json`'u okuyup bir write tool çağrısını kendi onaylar → onay kartı anlamsızlaşır. Aynı token'la `/v1/editor/catalog` (register), `/poll`, `/reply` ile Editor'ü taklit edip sahte sonuç da dönebilir; `/v1/shutdown` ile bridge'i kapatabilir.
**Düzeltme:**
1. İki yetki seviyesi:
   - **editor_token** — yalnızca Editor/panel: `approve`, `reject`, editor `catalog` register, `poll`, `reply`, `shutdown`.
   - **client_token** — MCP sunucusu, eklenti, connector'lar: job/call gönderme ve sonuç okuma.
2. editor_token **diske workspace içine yazılmaz**: Editor bridge'i kendisi başlattığı için (`NexusBridgeProcess`) token'ı Editor üretip bridge'e **ortam değişkeniyle** verir (ör. `NEXUS_EDITOR_TOKEN`) ve bellekte tutar. `bridge.json` yalnız client_token içerir.
3. `providers.py` env temizliğine `NEXUS_EDITOR_TOKEN` eklenir (CLI çocuklarına asla geçmez).
4. Bridge'i elle başlatma yolu (`RunBridge.ps1`, `LaunchTest -NoEditor`) için: editor_token'ı `%LOCALAPPDATA%\MotionSmithNexus\<proje-hash>\editor.token` dosyasında tut (workspace dışı).
**Testler:** client_token ile approve/reject/register/poll/reply/shutdown → 403; editor_token ile çalışır; env temizliği testi.

## S2 · YÜKSEK — Gemini her modda izinsiz çalışıyor
**Sorun:** `providers.py` Gemini için **her iki modda** `--dangerously-skip-permissions` veriyor (`plan` ve `accept-edits`). Codex'in OS sandbox'ı, Claude'un tool listesi kısıtı var; Gemini'nin hiçbiri yok. `plan` modunun shell/dosya yazmayı gerçekten engellediği doğrulanmadı. Ayrıca state.py Gemini'yi `can_write` sayıyor (ADR-003: yazma yalnız sandbox'lı/kısıtlı provider'a).
**Düzeltme:**
1. Read-only: `--dangerously-skip-permissions` kaldır; CLI'ın desteklediği tool allowlist/exclude ile yalnız okuma + `mcp__nexus__*` izin ver (Claude'daki eşdeğeri). Destek yoksa: read-only'de bile shell'i engellediği **testle kanıtlanana kadar** Gemini'yi yalnız relay/okuma olarak işaretle.
2. Write: `can_write` Gemini için **false** — OS sandbox eşdeğeri bulunana kadar. Editor değişiklikleri zaten onaylı MCP tool'larıyla yapılabiliyor (dosya yazmaya gerek yok).
3. Kararı ADR olarak yaz (Gemini yazma politikası).
**Kabul:** Gemini'ye "bir dosya oluştur / bir komut çalıştır" denince reddediyor (gerçek CLI ile bir kez — kullanıcı); bridge testi bayrakları doğruluyor.

## S3 · ORTA — Kullanıcının global Gemini yapılandırması değiştiriliyor (veri kaybı riski)
**Sorun:** `ensure_gemini_mcp` her çalıştırmada `~/.gemini/config/mcp_config.json`'a yazıyor. (a) Kalıcı, global değişiklik: Nexus dışındaki tüm Gemini oturumlarına `nexus` sunucusu eklenir. (b) Dosya parse edilemezse (ör. yorum satırı) `data = {}` ile **üzerine yazıyor → kullanıcının diğer MCP sunucuları silinir**. (c) Yazma atomik değil.
**Düzeltme:** Önce çağrı başına yapılandırma (CLI bayrağı veya ayrı config dizinini işaret eden env) dene. Global dosya şartsa: parse edilemeyen dosyaya **asla yazma** (net hata), ilk değişiklikte `.nexus-backup` al, atomik yaz (`write_json` gibi), yalnız `nexus` anahtarını ekle/güncelle, Project Settings'te açık bir onayla (varsayılan kapalı) yap; README'de belirt.
**Testler:** bozuk JSON → dosya değişmiyor + hata; diğer sunucular korunuyor.

## S4 · DÜŞÜK — Eklenti token'ı kalıcı depoda
`BrowserExtension/background.js` eşleşmeyi `chrome.storage.local`'da (diskte) tutuyor. Token bridge her başladığında değişiyorsa risk düşük; yine de `chrome.storage.session` tercih edilmeli (tarayıcı kapanınca silinir). S1 sonrası eklenti yalnız client_token taşır.

## S5 · DÜŞÜK — Herhangi bir eklenti Origin'i kabul ediliyor
Token zorunlu olduğu için kabul edilebilir. İsteğe bağlı sertleştirme: eşleşme sırasında eklenti ID'sini kaydet, sonra yalnız o `chrome-extension://<id>`'yi kabul et.

---

## Öncelik
S1 ve S2 → **v0.2.0 öncesi zorunlu** (QUEUE T20'den önce). S3 → v0.2.0'a dahil. S4–S5 → isteğe bağlı.
İncelenmeyenler: `connector.py` ayrıntısı, `NexusBridgeProcess.cpp` süreç sonlandırma ayrıntısı, Codex `windows.sandbox="elevated"` davranışı (Codex dokümantasyonuyla doğrulanmalı).

---

## Doğrulama — T21a (commit `65d38f2`), lider incelemesi 2026-10-15
- **S1 ✅** İki kimlik: `editor_token` (approve/reject, catalog register, poll, reply, shutdown) ve `client_token`. Varsayılan (Editor bridge'i başlatır) modda editor_token `BCryptGenRandom` ile üretilir, yalnız `CreateProc` anında env ile verilir ve Editor ortamından hemen geri alınır; bridge `os.environ.pop` ile siler, `providers.py` env temizliğinde de var → CLI'lara geçmez. `bridge.json` HMAC imzası taşır; panel editor_token'ı göndermeden önce imzayı sabit sürede doğrular → agent `bridge.json`'u sahte sunucuya yönlendirip token yakalayamaz.
- **S2 ✅** ADR-009: Gemini `can_write=false`; `--dangerously-skip-permissions` kaldırıldı; izinler gerçek CLI'da kanıtlanana kadar native Gemini **hiç başlatılmaz** (read-only dahil). Relay yolu açık.
- **S3 ✅** Global `~/.gemini` hiç yazılmaz; yalnız açık izole dizinde, bozuk dosyaya dokunmadan, ilk yedekle ve atomik yazar.
- Testler: 60/60 OK (imza kurcalama, Gemini engeli, config koruma testleri dahil).

### Kalan riskler (kabul edilebilir, belgelendi)
- **R1 · Düşük — Elle başlatma modu (`local-user`):** `RunBridge.ps1` / `LaunchTest -NoEditor` ile başlatılınca editor_token `%LOCALAPPDATA%\MotionSmithNexus\<hash>\editor.token` dosyasında. Codex sandbox'ı okumayı kısıtlamadığı için shell'li bir agent bu dosyayı okuyabilir → S1 bu modda zayıflar. **Öneri:** README'de elle başlatmayı "yalnız geliştirme" olarak işaretle; yayın varsayılanı Editor başlatmalı mod (zaten öyle).
- **R2 · Kapsam dışı:** Aynı Windows kullanıcısıyla çalışan bir süreç diğer süreçlerin belleğini okuyabilir (Editor/bridge bellekteki token). OS seviyesinde izolasyon gerektirir; Nexus'un tehdit modeli dışında.
- **S4/S5** (eklenti token depolaması, Origin sabitleme) açık; isteğe bağlı.

