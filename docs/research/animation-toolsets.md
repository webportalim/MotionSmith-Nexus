# Araştırma: UE 5.8 Animasyon ve Sequencer Toolset'leri İncelemesi

**Tarih:** 2026-10-11  
**İncelenen Eklentiler (Engine/Plugins/Experimental/Toolsets/):**
1. `AnimationAssistantToolset`
2. `SequencerAnimMixerToolset`
3. `EditorToolset`

---

## 1. Eklentilerin Mimarisi ve İçeriği

UE 5.8 ile birlikte Epic Games, AI ajanlarının Unreal Editor ile konuşabilmesi için bir **EDA (Editor Developer Assistant) / ToolsetRegistry** ekosistemi kurmuştur.

### 1.1 `AnimationAssistantToolset`
- **Konum:** `Engine/Plugins/Experimental/Toolsets/AnimationAssistantToolset`
- **Uygulama Şekli:** Eklenti C++ modülü olarak boştur (`IModuleInterface` boştur). Asıl araç fonksiyonları **Python** (`Content/Python/animation_toolset/toolsets/`) üzerinde tanımlanmıştır.
- **Sunduğu Araç Modülleri:**
  - `sequencer.py` (`SequencerTools`): Sequence oluşturma, açma/kapama, oynatma, playhead sarma, frame aralıkları, actor bağlama (`add_actors_to_sequence`, `add_camera`, `find_binding_by_name`), track ekleme/çıkarma, section yönetimi.
  - `keyframing.py` (`SequencerKeyframingTools`): Kanal bulma, key ekleme, key silme, keyframe değerleri okuma/yazma, curve interpolation değiştirme.
  - `controlrig.py` / `controlrig_sequencer.py`: Control Rig track'leri oluşturma, kontrol elemanlarını sorgulama, poz okuma/yazma.
  - `outliner.py` (`SequencerOutlinerTools`): Track ağacı hiyerarşisi, klasörleme ve seçim durumları.
  - `conditions.py` / `custom_bindings.py` / `import_export.py`: Koşullu çalıştırma, FBX import/export, dinamik bağlamalar.
- **Altyapı Bağımlılığı:** Python'da `unreal.LevelSequenceEditorBlueprintLibrary`, `unreal.MovieSceneSequenceExtensions`, `unreal.MovieSceneTrackExtensions`, `unreal.MovieSceneSectionExtensions` ve `toolset_registry` kütüphanelerini kullanır.

### 1.2 `SequencerAnimMixerToolset`
- **Konum:** `Engine/Plugins/Experimental/Toolsets/SequencerAnimMixerToolset`
- **Uygulama Şekli:** Yine Python tabanlıdır (`Content/Python/sequencer_animmixer_toolset/toolsets/mixer.py`).
- **Sunduğu Araçlar:**
  - Anim Mixer track'leri üzerinde layer oluşturma (`add_mixer_layer`, `get_mixer_layers`), ağırlık (weight) ve transition'ları düzenleme, animasyon klip katmanlarını miksleme.
  - `MovieSceneAnimMixer` motor eklentisinin API'sini sarmalar.

### 1.3 `EditorToolset`
- **Konum:** `Engine/Plugins/Experimental/Toolsets/EditorToolset`
- **Uygulama Şekli:** Tamamen **C++** tabanlıdır (`UEditorAppToolset : public UToolsetDefinition`).
- **Sunduğu Araçlar:**
  - `GetSelectedActors`, `SelectActors`, `FocusOnActors`, `GetVisibleActors`
  - `GetCameraTransform`, `SetCameraTransform`, `WorldPosToScreenCoords`, `ScreenCoordsToWorld`
  - `CaptureViewport` (3D grid ve bounding box annotation overlay ile görüntü yakalama)
  - `CaptureAssetImage` (asenkron thumbnail oluşturma), `CaptureEditorImage`
  - `GetSelectedAssets`, `SelectAssets`, `GetContentBrowserPath`, `SetContentBrowserPath`, `OpenEditorForAsset`, `GetOpenAssets`
  - `StartPIE`, `StopPIE`, `IsPIERunning`, `SearchCVars`

---

## 2. Nexus Tool'ları İçinde Backend Olarak Nasıl Çağrılabilirler?

ADR-007 kararımız doğrultusunda:  
> *"Epic'in toolset'leri uygun olduğunda Nexus tool'larının içinde backend olarak çağrılır; izin, onay ve transaction her zaman Nexus Executor'de kalır. Experimental plugin'e bağımlılık opsiyonel olmalı (yoksa tool kendi uygulamasına düşer)."*

### 2.1 C++ Araçları (`EditorToolset`) İçin Çağrı Yöntemi
`EditorToolset` motor içindeki standart C++ sınıflarını (`GEditor`, `USelection`, `UUnrealEditorSubsystem`, `FContentBrowserModule`, `UEditorAssetLibrary`) sarmalar.
- **Tavsiye Edilen Entegrasyon:** Nexus C++ tool'ları (`FNexusEditorToolExecutor` altındaki sınıflar) doğrudan Unreal C++ API'lerine (`Engine`, `UnrealEd`, `AssetRegistry`, `MovieScene`) bağlanmalıdır. Çünkü `UEditorAppToolset`'e doğrudan statik link vermek, bu eklenti kapalı veya kaldırılmış projelerde derleme hatasına yol açar.
- Alternatif olarak çalışma zamanında `FindObject<UFunction>` veya `UToolsetRegistrySubsystem` üzerinden dinamik çağrı yapılabilir.

### 2.2 Python Araçları (`AnimationAssistantToolset` & `SequencerAnimMixerToolset`) İçin Çağrı Yöntemi
Bu eklentiler saf Python olduğu için Nexus C++ modülü doğrudan C++ link bağımlılığı kuramaz.
1. **IPythonScriptPlugin ile Çağrı:** Eğer `PythonScriptPlugin` aktifse ve `AnimationAssistantToolset` yüklüyse, Nexus C++ tool'u `IPythonScriptPlugin::Get()->ExecPythonCommand(...)` ile bu fonksiyonları çağırabilir.
2. **Kritik API'leri Doğrudan C++ ile Uygulama:** Sequencer okuma ve temel manipülasyonlar için (`LevelSequence`, `MovieScene`, `MovieSceneTrack`, `MovieSceneSection`) motorun yerel C++ sınıfları mevcuttur.

---

## 3. Experimental Plugin Yoksa Ne Olacak? (Fallback Stratejisi)

1. **Sıfır Zorunlu Eklenti Bağımlılığı:**
   - Nexus'un çekirdek read/write tool'ları (Actor listesi, Property'ler, AssetRegistry aramaları, Sequence binding ve key özeti) doğrudan **temel motor C++ API'leri** (`Engine`, `UnrealEd`, `AssetRegistry`, `LevelSequence`, `MovieScene`) kullanılarak yazılır.
   - Böylece kullanıcı projesinde `ModelContextProtocol`, `ToolsetRegistry` veya `AnimationAssistantToolset` etkinleştirilmemiş olsa bile Nexus %100 çalışır.
2. **Opsiyonel Gelişmiş Özellikler (Soft Fallback):**
   - Viewport 3D grid annotation (`CaptureViewport`) veya Anim Mixer layer'ları gibi sadece bu eklentilere özgü ileri düzey işlemler istendiğinde, Nexus ilgili modülün yüklü olup olmadığını `FModuleManager::Get().IsModuleLoaded(...)` veya `FPackageName::DoesPackageExist(...)` ile kontrol eder.
   - Eklenti yoksa güvenli bir hata veya standart fallback çıktısı döner:  
     `"AnimationAssistantToolset is not enabled in this project. Falling back to native MovieScene summary."`

---

## 4. Sonuç ve Mimari Yol Haritası

- **Phase 2.4 Editor Araçları:** Nexus'un kendi C++ sınıfları (`list_level_actors`, `get_actor_properties`, `search_assets`, `get_asset_references`, `get_sequence_summary`) doğrudan motorun standart API'leri üzerinde sıfır experimental bağımlılıkla inşa edilmektedir.
- **Garantili Güvenlik:** Tüm tool çağrıları `INexusEditorTool` üzerinden yürütüldüğü için F17 izin kontrolü, onay sistemi ve `FScopedTransaction` geri alma mekanizması eksiksiz çalışacaktır.
