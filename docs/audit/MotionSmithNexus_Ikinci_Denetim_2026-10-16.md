# MotionSmith Nexus — İkinci denetim / regresyon karşılaştırması

**Tarih:** 16 Ekim 2026  
**Önceki:** `MotionSmithNexus.zip` (153 ZIP girdisi)  
**Yeni:** `MotionSmithNexus(1).zip` (154 ZIP girdisi)  
**Esas alınan:** `MotionSmithNexus_Genel_Denetim_2026-10-16.md` (MSNX-001…014)  
**Kapsam:** ZIP dosya/bütünlük karşılaştırması, değişen Python/C++/JS kodu, Python unittest ve negatif testlerin doğrulanması. **UE 5.8 Win64 BuildPlugin veya canlı UE/Windows/Chrome/native CLI E2E çalıştırılmadı.**

## Test ve değişiklik özeti

- ZIP CRC: **PASS**. 25 değiştirilen mevcut dosya (bunların 7'si `*.pyc`), 2 yeni dosya (`Config/FilterPlugin.ini`, `Config/presets.json`).
- Yeni Python suite: **104 test: 103 PASS, 1 SKIP**, 0 FAIL. Eski suite: **97 test: 96 PASS, 1 SKIP**.
- Python `compileall`: PASS; BrowserExtension JS `node --check`: PASS.
- Yeni ZIP'de `Saved/` girdileri kaldırılmış. Ancak **18 adet `*.pyc`** ve `__pycache__` girdileri hâlâ ZIP'de (FilterPlugin.ini final paketten dışlıyor olabilir; UAT doğrulanmadı).

## Önceki 14 bulgunun durumu

| ID | Önceki bulgu | Son durum | Kanıt / sınır |
|---|---|---|---|
| MSNX-001 P0 | Genel client token ile workspace-write | **Esas açık giderildi; tasarımsal çekince kaldı** | `Bridge/server.py:121-142,203-216` client/relay token'ı write için reddediyor; Editor kimliği + `allow_edits:true` + bağlı Editor gerekli. `Bridge/state.py:570-577` kanonik workspace'i host proje altında tutuyor. Ancak `allow_edits` yalnızca istek gövdesinden okunuyor; Bridge'de Editor'un UI toggle durumuna ilişkin ayrı güvenilir durum tutulmuyor. Ayrıcalıklı Editor token'ı kullanan istemci `allow_edits:true` gönderebilir. |
| MSNX-002 P0 | Editor kapanınca sohbet kalıyor | **Python testinde giderildi; gerçek kapanış doğrulanmadı** | `Bridge/state.py:83-140` başlangıç/end temizliği; `SNexusPanel.cpp:614-632` transcript/jobs artık `panel.json`'a yazılmıyor; `NexusBridgeProcess.cpp:91-106` end-session çağrısı. Otomatik başlangıç, normal kapanış ve crash sonrası yeniden başlangıç Python testleri geçiyor. C++ gerçek kapanış hâlâ doğrulanmadı. |
| MSNX-003 P1 | `clear_all` eski prompt bırakıyor | **Giderildi** | `Bridge/state.py:425-438`: etkin işler varken engelliyor, diğer hallerde jobs/sessions/conversations/Editor call journal temizliyor. Negatif test PASS. |
| MSNX-004 P1 | Blueprint `blueprint_path` alias allowlist bypass | **Giderildi** | `NexusToolCreateBlueprint.h:13`, `Bridge/editor_channel.py:333-347`, `NexusEditorToolExecutor.cpp:214-236` her iki yolu doğruluyor. Yeni alias negatif test PASS. C++ runtime ayrıca BuildPlugin/UE testine muhtaç. |
| MSNX-005 P1 | File-only Undo çelişkisi | **İzole testte giderildi** | `Bridge/state.py:352-397`, `NexusEditorToolChannel.cpp:132-145`, `Bridge/editor_channel.py:265-273` file-only bilgisi C++'a taşınıyor, Editor transaction yoksa dosya restore edilebiliyor. Sonradan değiştirilen dosya restore edilmiyor. UE undo akışı canlı test bekliyor. |
| MSNX-006 P1 | Shutdown ve reused Bridge yarışı | **Kısmen giderildi** | `NexusBridgeProcess.cpp:91-128`, `NexusBridgeClient.cpp:170-193` owned/reused ayrımı ve senkron end-session eklenmiş. **Yeni çekince:** `ProcessRequestUntilComplete()` Editor/game thread'de çağrılıyor; sunucu `end_editor_session()` içinde `pool.shutdown(wait=True)` yapıyor (`Bridge/state.py:118-139`). Çalışan runner yavaş iptal olursa Editor kapanışı gecikebilir, end-session HTTP timeout/başarısızlığı sonrasında reused Bridge'de temizliği garanti eden ikinci mekanizma yok. |
| MSNX-007 P1 | `FilterPlugin.ini` eksik | **Kaynak dosya eklendi, dağıtım doğrulanmadı** | `Config/FilterPlugin.ini` artık `Bridge`/`BrowserExtension` içeriyor ve test/cache/Saved dışlama kuralları var. Ancak BuildPlugin çıktı ZIP'i ve temiz UE 5.8 açılışı test edilmedi. |
| MSNX-008 P1 | Snapshot alınamasa da CLI write çalışıyor | **Giderildi** | `Bridge/state.py:685-694`: checkpoint `available=False` ise runner başlamadan hata. İzole negatif test PASS. Bunun maliyeti, Git/50 MiB checkpoint sınırı nedeniyle bazı meşru write görevlerinin bloklanabilmesidir. |
| MSNX-009 P2 | Viewport/Sequence capture yan etkileri | **İyileştirildi, canlı test gerekli** | `NexusToolCaptureViewport.cpp` ve `NexusToolCaptureSequenceFrame.cpp` `ON_SCOPE_EXIT` kullanıyor; Sequencer play/speed/camera-lock restore eklendi. Gerçek Sequencer dirty/selection/focus/state karşılaştırması yapılmadı. |
| MSNX-010 P2 | Dokümantasyon-kod uyumsuzluğu | **Devam ediyor** | `Config/presets.json` mevcut ama `SNexusPanel.cpp:2264+` presetleri hâlâ `AddPreset(...)` ile sabit tanımlıyor; JSON yüklenmiyor. `README.md:34` 3 startup denemesi diyor, `NexusBridgeProcess.cpp:171,251` 5 sınırı uyguluyor. |
| MSNX-011 P2 | ZIP hijyeni | **Kısmen giderildi** | Saved kaldırılmış; 18 `.pyc` hâlâ kaynak ZIP'de. `FilterPlugin.ini` nihai BuildPlugin'de dışlayabilir ama UAT denetlenmeli. |
| MSNX-012 P2 | Gerçek Codex/Claude/Antigravity CLI entegrasyonu | **Doğrulanmadı** | Gerçek Windows oturum/login/CLI + MCP read/write + cancel/timeout + resume matrisi çalıştırılmadı. |
| MSNX-013 P2 | Unreal C++ / Browser E2E kapsamı | **Doğrulanmadı** | C++ derleme, native messaging host, Editor panel, UAT/UE automation ve multi-Editor reboot testi yok. |
| MSNX-014 P2 | Aşırı geniş pairing token'ı | **Kısmen giderildi** | Browser relay için ayrı `relay_token` oluşturulmuş (`Bridge/server.py:91,121-142`; `Bridge/connector.py:69-82`). Genel client token hâlâ MCP/editor-call submit, read-only job ve bazı job/call detayları için geniş kapsamlı, ancak artık native workspace-write başlatamıyor. |

## Kalan sorunlar / yeni regresyon riskleri

1. **P1 — Editor shutdown sınırlandırılmamış olabiliyor.** `FNexusBridgeClient::EndSession()` Unreal game thread'inde senkron HTTP çağrısı yapıyor (`NexusBridgeClient.cpp:170-193`). `NexusState.end_editor_session()` çalışan görevlerin tamamını `pool.shutdown(wait=True)` ile bekliyor (`Bridge/state.py:118-139`). İstek zaman aşımı ve reuse edilmiş süreçten uzaklaşılıyorsa geçmiş temizliği aynı anda tamamlanmayabilir. **Öneri:** hızla yanıtlanan session end / cancel ACK, bounded worker cancellation + completion, UI ana iş parçacığını bekletmeyen kapanış; reused Bridge için sonraki bağlantıda run-ID purge ve hata telemetrisi.
2. **P1/P2 — `Allow edits` state değil, request parametresi.** `/v1/jobs` yalnızca Editor token ve body'deki `allow_edits` boolean'ını kontrol ediyor (`Bridge/server.py:203-216`). `Allow edits OFF` durumunun ayrı sunucu tarafı kanıtı bulunmuyor. Güncel mimaride Editor credential korumalı olduğu için önceki client-token bypass artık yok; yine de UI yetki toggle'ını ayrı server session capability olarak tutmak daha doğru.
3. **P2 — JSON preset dosyası işlevsiz.** `Config/presets.json` eklenmiş fakat panel onu okumuyor; `SNexusPanel.cpp:2264+` hâlâ sabit presetler kullanıyor. Ya panel dosyayı yüklesin ya da dosya/README bu özelliği iddia etmesin.
4. **P2 — Worker sayısı session sonunda sıfırlanıyor.** `Bridge/state.py:73,138`: başlangıçta `max_workers` konfigürasyonundan, end-session sonrası sabit `4` ile executor kuruluyor. Farklı yapılandırmalar korunmalı.
5. **P2 — Build/test kanıtı eksik.** UAT BuildPlugin sonuç ZIP'i, UE 5.8 Editor native yazma onayı, file-only Undo, sequence state restore, Editor close/crash/reuse, browser extension native-host testi gerekli.

## Karar

**Önceki incelemeye göre belirgin ilerleme var.** Özellikle P0 token write açığı, ephemeral chat storage ve path/undo/snapshot düzeltmeleri gerçek kod değişiklikleri ve Python testleriyle destekleniyor. **Tamamen çözülmüş / yayın hazır denemez:** UE 5.8 Win64 canlı derleme ve uçtan uca çalışma kanıtı yok; ayrıca senkron shutdown, sunucuda `Allow edits`'in ayrı güvenilir state'e bağlanmaması, preset JSON'unun kullanılmaması ve pakette cache dosyaları takip edilmeli.

### Minimum onay testleri

1. Windows UE 5.8 BuildPlugin PASS; filtrelenmiş çıktı denetimi (`Bridge/server.py` mevcut, cache/Saved yok).
2. `Allow edits=OFF` altında UI + MCP write; ON altında yetkili proje içi write; dış workspace + client/relay write HTTP 403.
3. Editor'de sohbet oluştur → normal kapat → yeniden aç: sıfır konuşma ve job; login ve settings korunur. Aynısını crash/Bridge reuse için uygula.
4. Unreal'da dosya-only native write → Undo → dosya hash'i eski değere döner; kullanıcı sonraki değişiklik yaptıysa otomatik overwrite yapılmaz.
5. Sequencer playback açıkken frame capture → play/time/speed/camera-lock/dirty/focus değişmeden geri yüklenir.
6. Gerçek Codex/Claude/Antigravity + browser native messaging smoke testleri.
