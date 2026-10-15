# T16 — Görev bazlı geri alma: tasarım ve sözleşme (Claude, 2026-10-14)

**Amaç:** Bir agent görevinin (bir bridge job'ı) yaptığı **tüm** değişiklikleri — Editor işlemleri + dosyalar — panelden tek tıkla geri almak ("Bu görevi geri al").
**Görev kimliği:** `task_id` = bridge job id (`state.py` job `id`). Team review'daki her provider job'ı ayrı görevdir.

## Sınırlar (bilinçli)
- UE Undo **doğrusal**dır. Bir görevin Editor işlemleri ancak Undo yığınının **en üstündeyse** (sonrasında kullanıcı/başka görev işlem yapmadıysa) güvenle geri alınır. Değilse geri alma **reddedilir** ve neden söylenir — kısmi/yanlış geri alma yapılmaz.
- Asset **kaydedildiyse** (save_assets) Undo diskteki dosyayı geri getirmez → aşağıdaki "paket yedeği" ile çözülür.
- Dosya geri alma yalnızca görev başında anlık görüntüsü alınan dosyalar için.

---

## A. Editor tarafı — sahibi **Gemini** (`Private/Tools/`)

### A1. Executor sözleşmesi (`NexusEditorToolExecutor.h`)
```cpp
// Mevcut ExecuteToolAsync korunur (TaskId boş = görevsiz çağrı). Yeni overload:
void ExecuteToolAsync(const FString& ToolName, const TSharedPtr<FJsonObject>& Arguments,
                      const FString& TaskId, const FOnNexusToolExecutionComplete& OnComplete);

// Görevin kaydedilmiş transaction'larını sorgula / geri al. Game thread.
TSharedRef<FJsonObject> DescribeTask(const FString& TaskId) const;   // {task_id, transactions:[{id,title,tool}], undoable:bool, reason, saved_packages:[...]}
FNexusToolResult UndoTask(const FString& TaskId);
```
- `ExecuteToolDirect` write/destructive başarılı olduğunda, **kaydedildiyse** (mevcut `TopTransactionId` mantığıyla aynı kontrol) yeni transaction `FGuid`'ini `TaskId` altına ekler: `TMap<FString, TArray<FTaskTransaction>>` (`{FGuid Id; FString Tool; FString Title;}`).
- **Mevcut başarısızlık/Undo mantığı değişmez.**

### A2. UndoTask algoritması
1. Görevin transaction listesi boşsa → `Ok("Nothing to undo")`.
2. `undoable` kontrolü: Undo yığınının en üstündeki `N` transaction'ın (N = görevin transaction sayısı) kimlikleri, görevin listesiyle **sırası ve kimliğiyle birebir** eşleşmeli ve `GetUndoCount()==0` olmalı. Değilse `Fail("Later edits exist after this task; undo them first or use Ctrl+Z manually.")` — **hiçbir şey geri alınmaz**.
3. Eşleşiyorsa `N` kez `GEditor->UndoTransaction(false)`; her adımdan sonra beklenen kimliğin gerçekten geri alındığını doğrula; sapma olursa dur ve raporla.
4. Paket yedeği varsa (A3) yedekten geri yükle.
5. Sonuçta görev kaydını `undone` olarak işaretle (ikinci kez geri alma → no-op).

### A3. Kaydedilen paketlerin yedeği
- `save_assets` bir `TaskId` altında çalışırken, kaydetmeden **önce** her paketin `.uasset/.umap` dosyasını `Saved/MotionSmithNexus/task-backups/<task_id>/` altına kopyalar (yalnızca ilk kez; dosya zaten yoksa "created" olarak kaydedilir).
- `UndoTask` → yedekleri geri kopyalar, paketi yeniden yükler (`ReloadPackages`); görev oluşturduysa dosyayı siler (yalnız `/Game/...` içinde ve izinli yollarda).

### A4. Yeni tool'lar
- `describe_task` (Read; `task_id`) → `DescribeTask`.
- **Agent'a `undo_task` tool'u verilmez** — geri alma kullanıcı eylemidir (panel). Editor kanalı (Codex) bunu ayrı çağrı türüyle tetikler (B2).

### A5. Test (`Scripts/live_tool_tests.py`)
- Aynı `task_id` ile 2 write → `describe_task` 2 transaction, `undoable:true` → undo → sahne eski hâli.
- Görevden sonra görevsiz 1 write → `undoable:false`, undo reddedilir, sahne değişmez.
- save_assets'li görev → undo sonrası dosya baytları yedekle aynı.

---

## B. Bridge + panel tarafı — sahibi **Codex**

### B1. task_id taşıma
- `providers.py`: MCP sunucusu argümanlarına `--task-id <job id>` eklenir (her job için).
- `mcp_server.py`: `--task-id` alır; `POST /v1/editor/calls` gövdesine `"task_id"` ekler.
- `editor_channel.py`: çağrıda `task_id` saklar; Editor'e poll yanıtında `task_id` iletir. Panelden gelen görevsiz çağrılarda boş.
- `NexusEditorToolChannel.cpp`: `task_id`'yi yeni `ExecuteToolAsync(..., TaskId, ...)` overload'una geçirir.

### B2. Görevi geri alma kanalı
- Bridge: `POST /v1/tasks/<task_id>/undo` — **yalnız editor_token** (T21a S1; agent tetikleyemez). Editor'e `kind: "undo_task"` çağrısı kuyruğa koyar; Editor kanalı `UndoTask` çalıştırır.
- `GET /v1/tasks/<task_id>` → Editor'den `DescribeTask` (kind: `describe_task`) + bridge tarafı dosya durumu (B3).

### B3. Dosya anlık görüntüsü (Codex/Claude dosya yazması)
- **Yalnız `workspace-write` job'larında**, job başlamadan önce: workspace bir git deposuysa `git stash create` ile ağaç nesnesi + `HEAD` kaydı (çalışma ağacını değiştirmeden); değilse `Source/`, `Config/`, `Plugins/*/Source`, `*.ini`, `*.py` altındaki metin dosyalarının içerik kopyası `Saved/MotionSmithNexus/task-backups/<job>/files/` (boyut sınırı, ör. 50 MB; aşılırsa geri alma "dosyalar için kullanılamaz" olarak işaretlenir).
- Job bitince değişen dosyalar listesi (görüntü ↔ şimdiki hâl) job kaydına eklenir.
- Geri alma: yalnızca **görevin değiştirdiği** dosyalar; bir dosya görevden **sonra** tekrar değiştiyse (hash farklı) o dosya atlanır ve raporlanır (kullanıcı işi ezilmez).

### B4. Panel
- Tamamlanan her görev mesajının altında: "Değişiklikler: 3 Editor işlemi, 2 dosya, 1 kaydedilmiş asset · [Bu görevi geri al]".
- Geri alınamıyorsa buton pasif + neden (tooltip değil, satırda).
- Onay diyaloğu: "Bu görevin yaptığı tüm değişiklikler geri alınacak: …"

### B5. Testler (`test_bridge.py`)
- task_id MCP → call → poll zincirinde taşınıyor.
- `/v1/tasks/<id>/undo` client_token ile 403.
- Dosya görüntüsü: değişen dosya geri yükleniyor; görevden sonra değişen dosya atlanıyor; git'li ve git'siz workspace.

---

## Sıra ve bağımlılık
1. **Gemini A1–A5** ve **Codex B1, B3, B5** paralel yapılabilir (dosyalar ayrık).
2. Codex B1'deki `ExecuteToolAsync(..., TaskId, ...)` çağrısı, Gemini A1 gelene kadar derlenmez → Codex önce B3/B5 (yalnız Python) yapar, C++ kısmını (B1 son madde, B2, B4) Gemini A1 commit'inden **sonra** yapar.
3. Lider kabulü: canlı Editor'de A5 + panelden bir Codex görevinin dosya + Editor değişikliklerinin tek tıkla geri alınması.

---

## Lider incelemesi — B3/B5/B1-Python (commit `a8d8d97`, 2026-10-15)
Kabul: yol güvenliği (`..`, mutlak, `:`/ADS, link/junction reddi), görevden sonra değişen dosyayı atlama, yedek hash doğrulaması, atomik geri yazma, git ağacına dokunmama — sağlam. Testler OK.

**B3-fix (Codex):** Git modunda `_candidates` **tüm takip edilen dosyaları** (binary `.uasset/.umap` dahil, `_text` kontrolü atlanarak) yedekliyor. Gerçek UE projesinde `Content/` git'te → 50 MB bütçesi hemen dolar ve her write job'ında dosya geri alma "kullanılamaz" olur; her job'da da gereksiz kopyalama yapılır. **Düzeltme:** git modunda da aday kümesi git'siz modla aynı kuralla sınırlansın (`Source/`, `Config/`, `Plugins/*/Source`, `*.ini`, `*.py` + metin dosyaları); `Content/` ve binary dosyalar hariç (Editor asset'leri A3 paket yedeğiyle korunur). Test: git'li workspace'te büyük takip edilen `.uasset` snapshot'ı devre dışı bırakmıyor.

## B C++ teslim kontrolü (Codex, 2026-10-15)

B1 son madde, B2 ve B4 uygulandı: TaskId overload'u; ayrı describe/undo çağrıları; yalnız Editor kimliğiyle başlatılan, tekrar teslim edilmeyen undo; Editor başarısından sonra hash korumalı dosya geri yükleme; görev mesajı altında sayılar, görünür ret nedeni, buton ve onay diyaloğu. Undo sürerken yeni yazmalar engellenir; Editor oturumu değişmiş görevlerin transaction geçmişi kullanılmaz. Bridge: **80/80 PASS**.

`POST /v1/tasks/<id>/undo` asenkron `{id, status}` döndürür; sonuç `/v1/editor/calls/<id>` üzerinden izlenir. Sonuçta `data.editor` ve `data.files` (geri yüklenen/atlanan dosyalar) ayrı raporlanır. Agent kataloğunda `undo_task` bulunmaz; genel tool çağrı yolu da bunu reddeder.

Kendi C++ birimleri derlendi; tam UE 5.8 derlemesi, paralel Gemini çalışmasındaki `Private/Tools/NexusToolCaptureSequenceFrame.cpp` içinde `FMovieSceneSequencePlaybackParams` / `EUpdatePositionMethod` tanımları eksik olduğu için durdu (`MovieSceneSequencePlayer.h`). Bu dosyaya dokunulmadı. **Kod tamam, tam derleme ve canlı/panel kabul testi bekliyor.** Log: `Saved/T16-B-build.log`.

