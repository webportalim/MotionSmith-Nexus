# ADR-007 Araştırması: Unreal Engine 5.8 Yerleşik MCP ve AI Toolset Altyapısı

**Tarih:** 2026-10-11  
**Kapsam:** UE 5.8 Engine Plugins kaynak ve modül incelemesi  
**İlgili Özellikler:** F06 (MCP Tool Bridge), F08 (Scene & Asset Tools), F17 (Permission System)

---

## 1. Giriş ve Amaç

ADR-007 kapsamında temel soru:  
> *Unreal Engine 5.8'de yerleşik bir MCP veya AI toolset altyapısı var mı, kapsamı nedir?  
> Seçenek A (Unreal yerleşik altyapısını kullanmak) mı yoksa Seçenek B (Nexus'a ait Bridge MCP sunucusu + Editor Tool Executor) mi tercih edilmelidir?*

Bu doğrultuda yerel `C:\Program Files\Epic Games\UE_5.8\Engine\Plugins` kurulumu salt-okuma (read-only) yöntemiyle taranmış ve mimarisi detaylandırılmıştır.

---

## 2. UE 5.8 Yerleşik AI / MCP Altyapısı Bulguları

UE 5.8 motor kurulumunda **tam teşekküllü, resmi bir Model Context Protocol (Anthropic MCP) ve AI Toolset ekosistemi** bulunmaktadır:

### 2.1 İlgili Eklentiler (Engine Plugins)
1. **`ModelContextProtocol` (`Engine/Plugins/Experimental/ModelContextProtocol`)**:
   - `ModelContextProtocol` (Runtime): HTTP tabanlı MCP sunucusu (`FModelContextProtocolServer`), Streamable HTTP ve SSE (Server-Sent Events) protokolü, JSON-RPC 2.0 mesaj yönlendirme (`tools/list`, `tools/call`, `resources/list`, `resources/read`).
   - `ModelContextProtocolEngine` (Runtime): Ayarlar (`UModelContextProtocolSettings`), Blueprint/UFunction tool async sarmalayıcıları (`UModelContextProtocolToolLibrary`).
   - `ModelContextProtocolEditor` (Editor): ToolsetRegistry entegrasyonu (`ModelContextProtocolToolsetRegistryAdapter`), araç arama modu (`bEnableToolSearch`).
   - Varsayılan olarak port 8000 ve `/mcp` yolunu dinler (`bAutoStartServer` varsayılan `false`).

2. **`ToolsetRegistry` (`Engine/Plugins/Experimental/ToolsetRegistry`)**:
   - Motor genelinde AI tarafından çağrılabilir (`meta = (AICallable)`) UFunction'ları ve araç tanımlarını kaydeden merkezi alt sistem (`UToolsetRegistrySubsystem`).

3. **`Toolsets` Koleksiyonu (`Engine/Plugins/Experimental/Toolsets/*`)**:
   Epic Games tarafından 27 farklı hazır araç seti plugin'i eklenmiştir:
   - `EditorToolset`: `GetSelectedActors`, `SelectActors`, `GetCameraTransform`, `SetCameraTransform`, `FocusOnActors`, `GetVisibleActors`, `GetSelectedAssets`, `SelectAssets`, `GetContentBrowserPath`, `SetContentBrowserPath`, `OpenEditorForAsset`, `GetOpenAssets`, `StartPIE`, `StopPIE`, `CaptureViewport`, `CaptureAssetImage`.
   - `LiveCodingToolset`: Live Coding derlemesi tetikleme ve sonuçlarını sorgulama.
   - `PluginToolset`, `ConfigSettingsToolset`, `AutomationTestToolset`, `SlateInspectorToolset`, `NiagaraToolsets`, `PCGToolset`, `GASToolsets` vb.

---

## 3. Mimari Değerlendirme Ölçütleri

| Kriter | Seçenek A (UE 5.8 Yerleşik MCP) | Seçenek B (Nexus Bridge MCP + Dahili Executor) |
|---|---|---|
| **MCP Sunucu Mimarisi** | Unreal Editor process'i içinde HTTP sunucu açar (`FHttpServerModule`). Port çakışması veya Editor kapalıyken erişim sorunu yaşayabilir. | Nexus Bridge (`server.py`) loopback üzerinde bağımsız çalışır. Editor kapalıyken bile oturum ve kuyruk durumu yönetilebilir. |
| **Kimlik Doğrulama & Güvenlik (ADR-001/002)** | UE yerleşik MCP sunucusunda dahili token/auth mekanizması sınırlıdır (HTTP Origin kontrolü var, ancak Nexus loopback Bearer token modeli yok). | Nexus Bridge token korumalıdır (`Authorization: Bearer <token>`). CLI'lar doğrudan güvenli köprüye bağlanır. |
| **İzin Sistemi (F17 / ADR-003)** | Yerleşik MCP'de araçlar doğrudan çağrılır; kullanıcıdan "Onay Bekleniyor (Waiting Approval)" UI akışı ve tool risk sınıflandırması (`read`/`write`/`destructive`) yoktur. | Nexus Tool Executor ve Bridge, tool çağrısını durdurup Slate panelinde kullanıcı onayına sunabilir. |
| **Geri Alınabilirlik (Undo / FScopedTransaction)** | Yalnızca `UModelContextProtocolToolLibrary` üzerinden çağrılan fonksiyonlarda `FScopedTransaction` açılır; bazı yerleşik araçlar doğrudan işlem yapar. | `FNexusEditorToolExecutor` her `write`/`destructive` tool çalıştırıldığında garantili `FScopedTransaction` başlatır. |
| **Çoklu Agent Desteği (Codex & Claude)** | İki agent'ın aynı anda UE dahili MCP portuna bağlanması durumunda eşzamanlı transaction ve state çakışması riski yüksektir. | Nexus Bridge kuyruğu (`NexusState`) tek yazıcı kuralını (`workspace-write`) ve per-provider oturumları denetler. |
| **Sürüm Bağımlılığı** | Bu plugin'ler UE 5.8'de **Experimental** durumundadır; gelecekteki UE sürümlerinde API'leri değişebilir veya önceki sürümlerde bulunmaz. | Nexus Tool Executor doğrudan temel `UnrealEd`, `Engine` ve `CoreUObject` API'lerini kullandığı için stabildir. |

---

## 4. Karar ve Öneri: Seçenek B (Hibrit Genişleme Stratejisi ile)

### Öneri: **Seçenek B (Nexus MCP Sunucusu + C++ Editor Tool Executor)**

**Temel Gerekçeler:**
1. **Güvenlik ve İzin Uyumu (F17):** Nexus'un en kritik mimari kuralı, LLM çıktısının doğrudan kontrolsüz yürütülmemesidir. Yerleşik MCP'de doğrudan Editor içine gelen istekleri Slate panelindeki onay arayüzüne (`waiting_approval`) takmak dışarıdan imkansızdır.
2. **Undo/İşlem İzolasyonu (ADR-003):** Nexus Editor Tool Executor, game thread üzerinde her yazma işlemi için kontrollü `FScopedTransaction` açar ve başarısızlık durumunda güvenle iptal eder.
3. **CLI Uyumluluğu:** Codex ve Claude Code CLI'larına Bridge'in sunduğu MCP konfigürasyonu (`claude mcp add` / `.codex/config.toml`) verilir. CLI'lar Unreal'a değil, Nexus Bridge'e bağlanır. Bridge tool isteklerini güvenli loopback kanalıyla Editor Tool Executor'e yönlendirir.

### Uzlaşma / Köprü Stratejisi:
- Editor Tool Executor mimarisi Nexus'a ait bağımsız bir C++ arayüzü (`INexusEditorTool` ve `FNexusEditorToolExecutor`) olarak inşa edilir.
- İleride istenirse UE 5.8'in `IModelContextProtocolModule` veya `EditorToolset` fonksiyonları bu executor altına birer kaynak (backend) olarak bağlanabilir; ancak orkestrasyon, izin kontrolü ve transaction yönetimi tamamen Nexus'ta kalır.
