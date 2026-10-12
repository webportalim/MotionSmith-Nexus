# Mimari

Bu doküman **mevcut** yapıyı ve fazlar ilerledikçe **eklenecek** parçaların nereye oturacağını tanımlar.
Protokol tabloları ve kurulum için bkz. [plugin README](../Plugins/MotionSmithNexus/README.md).

> **Yol kuralı:** Bu dokümanlardaki `Source/`, `Bridge/`, `BrowserExtension/` yolları plugin klasörüne (`Plugins/MotionSmithNexus/`) göredir. Depo kökü test host projesidir (ADR-008).

## Bileşenler

```mermaid
flowchart LR
    subgraph UE[Unreal Editor - C++ plugin]
        Panel[SNexusPanel<br/>Slate UI]
        Ctx[NexusEditorContext<br/>bağlam toplama]
        Client[NexusBridgeClient<br/>HTTP istemci]
        Tools[Editor Tool Executor<br/>FNexusEditorToolExecutor]
    end
    subgraph BR[Bridge - Python stdlib]
        Server[server.py<br/>loopback HTTP v1]
        State[state.py<br/>job kuyruğu, oturumlar]
        Prov[providers.py<br/>CLI adapter'ları]
        MCP[mcp_server.py<br/>stdio JSON-RPC 2.0 MCP]
    end
    Panel --> Ctx
    Panel --> Client --> Server --> State --> Prov
    Prov --> Codex[Codex CLI]
    Prov --> Claude[Claude Code CLI]
    Prov -.Faz 2.-> Gemini[Gemini CLI]
    State --> Relay[Relay claim/reply]
    Relay --> Ext[BrowserExtension]
    Relay --> Conn[connector.py<br/>Antigravity / harici]
    Codex --> MCP
    Claude --> MCP
    MCP --> Server
    Server <--> Client
    Client --> Tools
```

| Bileşen | Konum | Sorumluluk |
|---|---|---|
| Slate paneli | `Source/MotionSmithNexus/Private/Widgets/SNexusPanel.*` | Sohbet UI, provider seçimi, gönderme/iptal, polling |
| Editor bağlamı | `Source/MotionSmithNexus/Private/Editor/NexusEditorContext.*` | Seçim ve world bilgisini JSON'a çevirme (salt okuma, game thread) |
| Bridge istemcisi | `Source/MotionSmithNexus/Private/Bridge/NexusBridgeClient.*` | `Saved/MotionSmithNexus/bridge.json`'dan eşleşme okuma, kimlik doğrulamalı HTTP |
| Editor Tool Executor | `Source/MotionSmithNexus/Private/Tools/` | Game thread üzerinde read/write tool yürütme, FScopedTransaction ve Undo |
| Bridge sunucusu | `Bridge/server.py` | Yalnızca `127.0.0.1`, Host/Origin doğrulama, token, boyut limitleri |
| Durum / kuyruk | `Bridge/state.py` | Job yaşam döngüsü, oturum anahtarları, yazıcı kilidi, kalıcılık, relay claim/reply |
| Provider adapter'ları | `Bridge/providers.py`, `providers.json` | CLI komutunu kurma, login kontrolü, çıktıyı olaylara normalize etme |
| MCP sunucusu | `Bridge/mcp_server.py` | stdio JSON-RPC 2.0; Codex ve Claude için read tool kataloğu ve yürütme köprüsü |
| Tarayıcı relay | `BrowserExtension/` | Kullanıcı yardımlı prompt kopyala / seçili yanıtı geri gönder |
| Harici connector | `Bridge/connector.py` | Relay protokolünü konuşan yeniden kullanılabilir istemci |

## Veri akışı (bir tur)

1. Panel bağlamı toplar (opsiyonel) → `POST /v1/jobs {providers, conversation_id, workspace, prompt, mode, context}`
2. `state.submit` doğrular: mod, yazıcı kuralı, eşzamanlı tur, boyutlar → job(lar) `queued`
3. Native provider → thread pool'da CLI çalışır, satırlar olay olarak eklenir. Relay provider → connector `claim` edene kadar bekler.
4. Panel `GET /v1/jobs/<id>?after=<cursor>` ile artımlı olayları çeker; terminal durumda durur.
5. `Stop` → `POST /v1/jobs/<id>/cancel` → process sonlandırılır.

## Değişmez kurallar (invariants)

Bu kurallar her fazda korunur; değiştirmek için yeni ADR gerekir.

1. **API key yok.** Nexus API key/token girişi sunmaz, kimlik dosyalarını düzenlemez; API/gateway ortam değişkenleri child process'ten temizlenir. (ADR-001)
2. **UI shell komutu kurmaz.** Komutlar yalnızca bridge adapter'larında oluşturulur. (ADR-002)
3. **Varsayılan read-only.** Yazma açıkça seçilmelidir; örtüşen workspace'te tek yazıcı. (ADR-003)
4. **Yalnızca loopback.** Bridge LAN/uzak erişim sunmaz. (ADR-002)
5. **Model çıktısı veridir.** Yanıtlar ve bağlam otomatik olarak çalıştırılmaz; Editor değişiklikleri yalnızca tanımlı tool'lar ve izin sistemi üzerinden olur.
6. **Editor işlemleri game thread'de** ve her yazma işlemi bir Undo transaction'ında yapılır (Faz 2+).
7. **Belirsiz sonuç = başarısız.** Bridge yeniden başlarken yarım kalan job asla `completed` sayılmaz.

## Genişleme noktaları

### Yeni CLI provider eklemek
1. `Bridge/providers.json`'a giriş ekle (`id`, `label`, `transport`, `executable`, `enabled`).
2. `Bridge/providers.py`'de: executable bulma, login durum kontrolü (yalnızca hesap tabanlı giriş kabul), komut kurma, çıktı → olay normalize etme.
3. Ortam değişkeni temizleme listesini provider'a göre güncelle.
4. `Bridge/test_bridge.py`'ye sahte subprocess ile test ekle.
5. `docs/FEATURES.md` → F01'i güncelle.

### Yeni relay/harici agent eklemek
`transport: "relay"` ile kayıt + `connector.py` protokolünü konuşan bir istemci. Bridge tarafında kod değişikliği gerekmez.

### Yeni Editor tool'u eklemek (Faz 2 — taslak)
1. Tool tanımı: ad, açıklama, JSON şema, sınıf (`read` / `write` / `destructive`). `GetWritePathArguments()` yalnız değiştirilen içerik hedeflerinin üst seviye argümanlarını bildirir; Editor kanalı bunları katalogda `write_path_arguments` olarak iletir. Actor/class referansları ve okuma kaynakları izinli içerik yolu denetimine girmez. Yeni hedef adları için tool override gerekir.
2. Input sözlüğü: `actor` (label/name/path), `sequence_path`, `asset_path`, `source_path`/`destination_path`, `binding`. Attach için ebeveyn rolü `parent_actor`; oluşturulan Actor/kamera adları `label`/`camera_name` olarak kalır. Eski adlar bir sürüm deprecated schema alias'ı; Preview ve Execute aynı canonical-öncelikli çözümü kullanır. Her tool description'ı schema ile uyumlu örnek argüman içerir.
2. C++ uygulaması game thread'de; yazma ise `FScopedTransaction`.
3. İzin kontrolü (F17) ve gerekiyorsa onay (Waiting Approval).
4. Sonuç: yapılandırılmış JSON + insan okunur özet.
5. Test host projesinde (depo kökü) canlı doğrulama + mümkünse otomasyon testi.

## Dosya ve veri konumları

| Veri | Konum | Kaynak kontrolüne girer mi |
|---|---|---|
| Eşleşme (url, token) | `<HostProject>/Saved/MotionSmithNexus/bridge.json` | Hayır |
| Panel durumu | `<HostProject>/Saved/MotionSmithNexus/panel.json` | Hayır |
| Job geçmişi, provider oturumları | `<HostProject>/Saved/MotionSmithNexus/` | Hayır |
| Yerel executable yolları | `Bridge/providers.local.json` | Hayır (`.gitignore`) |
