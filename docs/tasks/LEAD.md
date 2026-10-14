# Lider Rehberi (Codex) — kontrol devri, 2026-10-12

> **Güncelleme 2026-10-14:** Lider yeniden **Claude**. Bu rehber artık Codex'in, Claude istediğinde uyguladığı **canlı test ve toparlama prosedürüdür**.

Bu projede "toparlama"yı başlangıçta Claude yapıyordu; 2026-10-12–14 arası lider Codex'ti. Kullanıcı görevleri [QUEUE.md](QUEUE.md) sırasıyla verir; sen kendi görevini yaparsın **ve** başka bir agent (Gemini) bir görevi bitirdiğinde aşağıdaki toparlamayı uygularsın.

## Önce oku
Kök `README.md`, `docs/README.md`, `docs/ARCHITECTURE.md` (değişmez kurallar), `docs/DECISIONS.md`, ilgili `docs/phases/phase-N.md` (**Bulgular** bölümleri dahil), `docs/tasks/QUEUE.md`.

## Toparlama (her görev sonunda, sırayla)
1. **Editor kapalı mı?** Açıksa kullanıcıdan kapatmasını iste (derleme link'te başarısız olur).
2. **Bridge testleri:** `python -m unittest discover -s Plugins/MotionSmithNexus/Bridge -p test_bridge.py` → hepsi OK.
3. **Derleme (uyarısız):**
   `& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" UnrealEditor Win64 Development "-Project=<kök>\MotionSmithNexusTest.uproject" -WaitMutex`
   Sık hatalar: `TRange::IsAll()` yok (unbounded range zaten `Contains` true döner); `UMovieScene::GetBindings()` non-const deprecated → `static_cast<const UMovieScene*>(MovieScene)->GetBindings()`; yanlış include → motor kaynağında `grep` ile doğru başlığı bul; link hatası → eksik modül (`Build.cs`).
4. **Canlı test:** Editor'ü `.uproject` ile aç (bridge otomatik başlar). Katalog hazır olunca:
   - `python Scripts/e2e_scenario.py` (senaryo, doğru argümanlar)
   - `python Scripts/live_tool_tests.py` (tüm tool'lar; T03 sonrası güvenilir)
   - Yeni tool varsa en az bir başarılı + bir geçersiz-hedef çağrısı. **Her yeni tool canlı Editor'de çağrılmadan "tamam" sayılmaz** (bir read tool Editor'ü assert ile çökertmişti).
   - Editor çökerse: `Saved/Logs/*.log` içinde `Assertion failed` / `[Callstack]` ara; tool dosya:satırı orada.
5. **Doküman senkronu:** `docs/phases/phase-N.md` checkbox + notlar ("✅ canlı doğrulandı (tarih)" veya "kod tamam, kabul testi bekliyor"); yeni hata/ders → ilgili fazın **Bulgular**'ına; `docs/FEATURES.md` ve `docs/ROADMAP.md` tablosu; `QUEUE.md`'de görev durumu.
6. **Kullanıcıya kısa rapor:** ne bitti, ne doğrulandı, ne doğrulanamadı (ve neden), sıradaki görev.

## Gözden geçirmede özellikle bak (geçmişte yakalanan hatalar)
- **Undo:** Write tool hata verecekse `Modify()`'dan önce dönmeli. Executor'daki transaction/Undo mantığı (`TopTransactionId` karşılaştırması) değiştirilmemeli — boş transaction'lar kaydedilmez; koşulsuz `UndoTransaction()` kullanıcının işini geri alır.
- **Tekrar çalıştırma:** Editor'e verilmiş bir write asla yeniden teslim edilmemeli (değişmez kural 7).
- **Assert:** UE API'lerinde `check()` olanlar (ör. `FContentBrowserItemPath::GetInternalPathString`) önce güvenli kontrolle korunmalı.
- **Kodlama:** Python stdio Windows'ta UTF-8'e sabit olmalı (`mcp_server.py`).
- **Eski bridge:** Bridge kodu değişince çalışan eski süreç yenilenmeli (plugin ve LaunchTest bunu yapıyor; yine de şüphede `/v1/health` → `start_time` kontrol et).
- **Test script'lerine körü körüne güvenme:** PASS'in doğru nedenle geçtiğini kontrol et (yanlış argüman adı → yanlış "negatif PASS").
- **Sahiplik:** Paralel çalışmada agent'lar birbirinin dosyasına dokunmamalı; ortak arayüz gerekiyorsa lider önce arayüzü ekler ve derler, sonra iki tarafa görev verilir (örnek: `INexusEditorTool::Preview`).

## Kullanıcıya bırakılan işler (sen yapamazsın)
CLI girişleri (`claude auth login`, `codex login`), gerçek AI kotası harcayan testler (onayını al), panelin görsel kontrolü, tarayıcı eklentisi eşleştirme.
