
// Explicit, bounded Codeware observation only. No game-object instances,
// resources, or builder wrappers survive their callback.
public class IFExtractedVisualRow extends IScriptable {
  public let name: CName;
  public let className: CName;
  public let cruid: Uint64;
  public let defined: Bool;
  public let enabled: Bool;
  public let meshObserved: Bool;
  public let meshHash: Uint64;
  public let meshResourcePresent: Bool;
  public let appearanceHash: Uint64;
  public let appearanceName: CName;
  public let meshAppearance: CName;
  public let chunkMask: Uint64;
  public let lod: entMeshComponentLODMode;
  public let transform: WorldTransform;
  public let skinPresent: Bool;
  public let skinName: CName;
  public let skinEnabled: Bool;
  public let parentPresent: Bool;
  public let parentName: CName;
  public let parentSlot: CName;
  public let parentEnabled: Bool;
}

public class IFExtractedAppearanceGroup extends IScriptable {
  public let phase: CName;
  public let entityID: EntityID;
  public let record: TweakDBID;
  public let item: ItemID;
  public let hasItem: Bool;
  public let definition: CName;
  public let groupIndex: Int32;
  public let templateHash: Uint64;
  // Snapshot of first targeted callback observations visible at capture.
  public let resourceLoadSeen: array<Uint64>;
  public let resourcePostLoadSeen: array<Uint64>;
  public let wrapperObserved: Bool;
  public let wrapperResourcePresent: Bool;
  public let wrapperBaseEntityType: CName;
  public let wrapperPartType: CName;
  public let wrapperAppearanceCount: Int32;
  public let definitionDependencyCount: Int32;
  public let components: array<ref<IFExtractedVisualRow>>;
}

// Bounded scalar observations at the record gate, before inspecting any group.
public class IFExtractionRecordSample extends IScriptable {
  public let record: TweakDBID;
  public let expected: TweakDBID;
  public let valid: Bool;
  public let equalsEmpty: Bool;
  public let equalsExpected: Bool;
  public let entityID: EntityID;
  public let accepted: Bool;
}

// A separate callback target per exact path, with independent first-event
// slots. Resource callbacks do not enumerate entities or mutate the extraction
// report. Publish scalar-only observations after reading the event.
public class IFResourcePhaseObservation extends IScriptable {
  public let pathHash: Uint64;
  public let resourcePresent: Bool;
  public let appearanceResource: Bool;
  public let meshResource: Bool;
  public let appearanceCount: Int32;
  public let baseEntityType: CName;
  public let partType: CName;
}

public class IFExactResourceWatch extends IScriptable {
  public let pathHash: Uint64;
  public let loadObservation: ref<IFResourcePhaseObservation>;
  public let postLoadObservation: ref<IFResourcePhaseObservation>;
  private let m_load: ref<CallbackSystemHandler>;
  private let m_postLoad: ref<CallbackSystemHandler>;
  private let m_armed: Bool;

  public func Arm(hash: Uint64) -> Bool {
    if hash == Cast<Uint64>(0u) || !IsDefined(GameInstance.GetCallbackSystem()) {
      return false;
    }
    this.pathHash = hash;
    let path = ResRef.FromHash(hash);
    let system = GameInstance.GetCallbackSystem();
    this.m_load = system
      .RegisterCallback(n"Resource/Load", this, n"OnResourceLoad")
      .AddTarget(ResourceTarget.Path(path));
    this.m_postLoad = system
      .RegisterCallback(n"Resource/PostLoad", this, n"OnResourcePostLoad")
      .AddTarget(ResourceTarget.Path(path));
    if !IsDefined(this.m_load)
      || !this.m_load.IsRegistered()
      || !IsDefined(this.m_postLoad)
      || !this.m_postLoad.IsRegistered() {
      this.Disarm();
      return false;
    }
    this.m_armed = true;
    return true;
  }

  public func Disarm() -> Void {
    this.m_armed = false;
    if IsDefined(this.m_load) {
      this.m_load.Unregister();
      this.m_load = null;
    }
    if IsDefined(this.m_postLoad) {
      this.m_postLoad.Unregister();
      this.m_postLoad = null;
    }
  }

  private func Describe(evt: ref<ResourceEvent>) -> ref<IFResourcePhaseObservation> {
    let row = new IFResourcePhaseObservation();
    row.pathHash = ResRef.GetHash(evt.GetPath());
    let resource = evt.GetResource();
    row.resourcePresent = IsDefined(resource);
    let app = resource as appearanceAppearanceResource;
    row.appearanceResource = IsDefined(app);
    row.meshResource = IsDefined(resource as CMesh);
    if IsDefined(app) {
      row.appearanceCount = ArraySize(app.appearances);
      row.baseEntityType = app.baseEntityType;
      row.partType = app.partType;
    }
    return row;
  }

  protected cb func OnResourceLoad(evt: ref<ResourceEvent>) -> Void {
    if !this.m_armed
      || IsDefined(this.loadObservation)
      || ResRef.GetHash(evt.GetPath()) != this.pathHash {
      return;
    }
    this.loadObservation = this.Describe(evt);
  }

  protected cb func OnResourcePostLoad(evt: ref<ResourceEvent>) -> Void {
    if !this.m_armed
      || IsDefined(this.postLoadObservation)
      || ResRef.GetHash(evt.GetPath()) != this.pathHash {
      return;
    }
    this.postLoadObservation = this.Describe(evt);
  }
}

public class IFAppearanceExtractionProbe extends ScriptableService {
  private let m_extract: ref<CallbackSystemHandler>;
  private let m_reassemble: ref<CallbackSystemHandler>;
  private let m_afterAttach: ref<CallbackSystemHandler>;
  private let m_end: ref<CallbackSystemHandler>;
  private let m_armed: Bool;
  private let m_preview: Bool;
  private let m_ignoreRecord: Bool;
  private let m_item: ItemID;
  private let m_entity: EntityID;
  private let m_template: Uint64;
  private let m_definition: CName;
  private let m_marker: CName;
  private let m_rows: array<ref<IFExtractedAppearanceGroup>>;
  private let m_resourceWatches: array<ref<IFExactResourceWatch>>;
  // Cheap counters only; never retain rejected builder or group objects.
  private let m_entries: Int32;
  private let m_missingBuilder: Int32;
  private let m_zeroTemplate: Int32;
  private let m_wrongTemplate: Int32;
  private let m_emptyRecord: Int32;
  private let m_invalidRecord: Int32;
  private let m_recordSamples: array<ref<IFExtractionRecordSample>>;
  private let m_wrongRecord: Int32;
  private let m_noCustom: Int32;
  private let m_atCaptureLimit: Int32;
  private let m_nullGroup: Int32;
  private let m_missingDefinition: Int32;
  private let m_wrongDefinition: Int32;
  private let m_missingMarker: Int32;
  private let m_matchedGroup: Int32;
  private let m_scanned: Int32;
  private let m_skippedIdentity: Int32;
  private let m_skippedBudget: Int32;
  private let m_liveCount: Int32;
  private let m_attachCount: Int32;

  public func ArmPreview(item: ItemID, templateHash: Uint64, definition: CName, marker: CName) -> Bool {
    let empty: EntityID;
    if !ItemID.HasFlag(item, gameEItemIDFlag.Preview) {
      this.Disarm();
      return false;
    }
    return this.Arm(true, false, item, empty, templateHash, definition, marker);
  }

  // Explicit controlled inventory experiment, not an attribution rule.
  public func ArmPreviewRecordAgnostic(item: ItemID, templateHash: Uint64, definition: CName, marker: CName) -> Bool {
    let empty: EntityID;
    if !ItemID.HasFlag(item, gameEItemIDFlag.Preview) {
      this.Disarm();
      return false;
    }
    return this.Arm(true, true, item, empty, templateHash, definition, marker);
  }

  public func ArmWorld(
    item: ItemID,
    entity: EntityID,
    templateHash: Uint64,
    definition: CName,
    marker: CName
  ) -> Bool {
    let empty: EntityID;
    if entity == empty || ItemID.HasFlag(item, gameEItemIDFlag.Preview) {
      this.Disarm();
      return false;
    }
    return this.Arm(false, false, item, entity, templateHash, definition, marker);
  }

  private func Arm(
    preview: Bool,
    ignoreRecord: Bool,
    item: ItemID,
    entity: EntityID,
    templateHash: Uint64,
    definition: CName,
    marker: CName
  ) -> Bool {
    this.Disarm();
    ArrayClear(this.m_rows);
    ArrayClear(this.m_resourceWatches);
    this.m_entries = 0;
    this.m_missingBuilder = 0;
    this.m_zeroTemplate = 0;
    this.m_wrongTemplate = 0;
    this.m_emptyRecord = 0;
    this.m_invalidRecord = 0;
    ArrayClear(this.m_recordSamples);
    this.m_wrongRecord = 0;
    this.m_noCustom = 0;
    this.m_atCaptureLimit = 0;
    this.m_nullGroup = 0;
    this.m_missingDefinition = 0;
    this.m_wrongDefinition = 0;
    this.m_missingMarker = 0;
    this.m_matchedGroup = 0;
    this.m_scanned = 0;
    this.m_skippedIdentity = 0;
    this.m_skippedBudget = 0;
    this.m_liveCount = 0;
    this.m_attachCount = 0;
    this.m_ignoreRecord = preview && ignoreRecord;
    if !ItemID.IsValid(item)
      || templateHash == Cast<Uint64>(0u)
      || Equals(definition, n"None")
      || Equals(definition, n"")
      || Equals(marker, n"None")
      || Equals(marker, n"") {
      return false;
    }
    if !IsDefined(GameInstance.GetCallbackSystem()) {
      return false;
    }
    this.m_preview = preview;
    this.m_item = item;
    this.m_entity = entity;
    this.m_template = templateHash;
    this.m_definition = definition;
    this.m_marker = marker;
    let system = GameInstance.GetCallbackSystem();
    // An Extract type or record filter would omit the observed zero-ID groups.
    // Instead check identity/template before inspecting any group or component.
    this.m_extract = system.RegisterCallback(n"Entity/Extract", this, n"OnExtract");
    this.m_reassemble = system
      .RegisterCallback(n"Entity/Reassemble", this, n"OnReassemble")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    this.m_end = system.RegisterCallback(n"Session/BeforeEnd", this, n"OnSessionEnd");
    if !IsDefined(this.m_extract)
      || !this.m_extract.IsRegistered()
      || !IsDefined(this.m_reassemble)
      || !this.m_reassemble.IsRegistered()
      || !IsDefined(this.m_end)
      || !this.m_end.IsRegistered() {
      this.Disarm();
      return false;
    }
    if this.m_ignoreRecord {
      this.m_afterAttach = system
        .RegisterCallback(n"Entity/AfterAttach", this, n"OnAfterAttach")
        .AddTarget(EntityTarget.Type(n"WeaponObject"));
      if !IsDefined(this.m_afterAttach) || !this.m_afterAttach.IsRegistered() {
        this.Disarm();
        return false;
      }
    }
    this.m_armed = true;
    return true;
  }

  public func Disarm() -> Void {
    this.m_armed = false;
    let watch: ref<IFExactResourceWatch>;
    for watch in this.m_resourceWatches {
      watch.Disarm();
    }
    if IsDefined(this.m_extract) {
      this.m_extract.Unregister();
      this.m_extract = null;
    }
    if IsDefined(this.m_reassemble) {
      this.m_reassemble.Unregister();
      this.m_reassemble = null;
    }
    if IsDefined(this.m_afterAttach) {
      this.m_afterAttach.Unregister();
      this.m_afterAttach = null;
    }
    if IsDefined(this.m_end) {
      this.m_end.Unregister();
      this.m_end = null;
    }
  }

  protected cb func OnSessionEnd(evt: ref<GameSessionEvent>) -> Void {
    this.Disarm();
    ArrayClear(this.m_rows);
    ArrayClear(this.m_recordSamples);
    ArrayClear(this.m_resourceWatches);
  }

  public func WatchResource(hash: Uint64) -> Bool {
    if !this.m_armed
      || !this.m_preview
      || hash == Cast<Uint64>(0u)
      || ArraySize(this.m_resourceWatches) >= 4 {
      return false;
    }
    let existing: ref<IFExactResourceWatch>;
    for existing in this.m_resourceWatches {
      if existing.pathHash == hash {
        return false;
      }
    }
    let watch = new IFExactResourceWatch();
    if !watch.Arm(hash) {
      return false;
    }
    ArrayPush(this.m_resourceWatches, watch);
    return true;
  }

  public func ResourceWatchCount() -> Int32 {
    return ArraySize(this.m_resourceWatches);
  }

  public func ResourceWatchAt(i: Int32) -> ref<IFExactResourceWatch> {
    if i < 0 || i >= ArraySize(this.m_resourceWatches) {
      return null;
    }
    return this.m_resourceWatches[i];
  }

  public func RecordAgnostic() -> Bool {
    return this.m_ignoreRecord;
  }

  public func Count() -> Int32 {
    return ArraySize(this.m_rows);
  }

  public func Entries() -> Int32 {
    return this.m_entries;
  }

  public func MissingBuilder() -> Int32 {
    return this.m_missingBuilder;
  }

  public func ZeroTemplate() -> Int32 {
    return this.m_zeroTemplate;
  }

  public func WrongTemplate() -> Int32 {
    return this.m_wrongTemplate;
  }

  public func InvalidRecord() -> Int32 {
    return this.m_invalidRecord;
  }

  public func RecordSampleCount() -> Int32 {
    return ArraySize(this.m_recordSamples);
  }

  public func RecordSampleAt(i: Int32) -> ref<IFExtractionRecordSample> {
    if i < 0 || i >= ArraySize(this.m_recordSamples) {
      return null;
    }
    return this.m_recordSamples[i];
  }

  public func EmptyRecord() -> Int32 {
    return this.m_emptyRecord;
  }

  public func WrongRecord() -> Int32 {
    return this.m_wrongRecord;
  }

  public func NoCustom() -> Int32 {
    return this.m_noCustom;
  }

  public func AtCaptureLimit() -> Int32 {
    return this.m_atCaptureLimit;
  }

  public func NullGroup() -> Int32 {
    return this.m_nullGroup;
  }

  public func MissingDefinition() -> Int32 {
    return this.m_missingDefinition;
  }

  public func WrongDefinition() -> Int32 {
    return this.m_wrongDefinition;
  }

  public func MissingMarker() -> Int32 {
    return this.m_missingMarker;
  }

  public func MatchedGroup() -> Int32 {
    return this.m_matchedGroup;
  }

  public func EntryCapReached() -> Bool {
    return this.m_entries >= 4096;
  }

  public func Scanned() -> Int32 {
    return this.m_scanned;
  }

  public func SkippedIdentity() -> Int32 {
    return this.m_skippedIdentity;
  }

  public func SkippedBudget() -> Int32 {
    return this.m_skippedBudget;
  }

  public func At(i: Int32) -> ref<IFExtractedAppearanceGroup> {
    if i < 0 || i >= ArraySize(this.m_rows) {
      return null;
    }
    return this.m_rows[i];
  }

  private func Describe(c: ref<IComponent>) -> ref<IFExtractedVisualRow> {
    let row = new IFExtractedVisualRow();
    if !IsDefined(c) {
      return row;
    }
    row.defined = true;
    row.name = c.GetName();
    row.className = c.GetClassName();
    row.cruid = CRUIDToHash(c.id);
    row.enabled = c.IsEnabled();
    let skinned = c as entSkinnedMeshComponent;
    if IsDefined(skinned) {
      row.meshObserved = true;
      row.meshResourcePresent = IsDefined(skinned.meshResource);
      row.meshHash = ResourceAsyncRef.GetHash(skinned.mesh);
      row.appearanceHash = ResRef.GetHash(skinned.appearancePath);
      row.appearanceName = skinned.appearanceName;
      row.meshAppearance = skinned.meshAppearance;
      row.chunkMask = skinned.chunkMask;
      row.lod = skinned.LODMode;
      row.transform = skinned.localTransform;
      let skin = skinned.skinning as entSkinningBinding;
      if IsDefined(skin) {
        row.skinPresent = true;
        row.skinName = skin.bindName;
        row.skinEnabled = skin.enabled;
      }
      let parent = skinned.parentTransform as entHardTransformBinding;
      if IsDefined(parent) {
        row.parentPresent = true;
        row.parentName = parent.bindName;
        row.parentSlot = parent.slotName;
        row.parentEnabled = parent.enabled;
      }
    }
    // CET's entMeshComponent RTTI name is not an exposed REDscript type in
    // the tested installation. Keep non-skinned occurrences as identity-only
    // observations until a supported script type/accessor is verified.
    return row;
  }

  private func Capture(group: ref<IFExtractedAppearanceGroup>, components: array<ref<IComponent>>) -> Void {
    let watch: ref<IFExactResourceWatch>;
    for watch in this.m_resourceWatches {
      if IsDefined(watch.loadObservation) {
        ArrayPush(group.resourceLoadSeen, watch.pathHash);
      }
      if IsDefined(watch.postLoadObservation) {
        ArrayPush(group.resourcePostLoadSeen, watch.pathHash);
      }
    }
    let c: ref<IComponent>;
    for c in components {
      ArrayPush(group.components, this.Describe(c));
    }
    ArrayPush(this.m_rows, group);
  }

  protected cb func OnExtract(evt: ref<EntityBuilderEvent>) -> Void {
    if !this.m_armed || this.m_entries >= 4096 {
      return;
    }
    this.m_entries += 1;
    if this.m_scanned >= 32 || ArraySize(this.m_rows) >= 8 {
      this.m_atCaptureLimit += 1;
      return;
    }
    let builder = evt.GetEntityBuilder();
    if !IsDefined(builder) {
      this.m_missingBuilder += 1;
      return;
    }
    let template = ResRef.GetHash(builder.GetTemplatePath());
    if template == Cast<Uint64>(0u) {
      this.m_zeroTemplate += 1;
      return;
    }
    if template != this.m_template {
      this.m_wrongTemplate += 1;
      return;
    }
    let record = builder.GetRecordID();
    let emptyRecord: TweakDBID;
    let validRecord = TDBID.IsValid(record);
    let expectedRecord = ItemID.GetTDBID(this.m_item);
    let equalsEmpty = record == emptyRecord;
    let equalsExpected = record == expectedRecord;
    let entity = builder.GetEntityID();
    // In a controlled preview an invalid ID is an unattributed candidate,
    // never an exact match. Only explicit record-agnostic preview also admits
    // valid mismatches. Keep the existing strict-world record gate.
    let acceptRecord = equalsEmpty
      || equalsExpected
      || this.m_preview && (!validRecord || this.m_ignoreRecord);
    if equalsEmpty {
      this.m_emptyRecord += 1;
    }
    if !validRecord {
      this.m_invalidRecord += 1;
    }
    if ArraySize(this.m_recordSamples) < 16 {
      let sample = new IFExtractionRecordSample();
      sample.record = record;
      sample.expected = expectedRecord;
      sample.valid = validRecord;
      sample.equalsEmpty = equalsEmpty;
      sample.equalsExpected = equalsExpected;
      sample.entityID = entity;
      sample.accepted = acceptRecord;
      ArrayPush(this.m_recordSamples, sample);
    }
    if !acceptRecord {
      this.m_wrongRecord += 1;
      return;
    }
    // Controlled mode permits unattributed candidates; world mode fails closed.
    if !this.m_preview && entity != this.m_entity {
      this.m_skippedIdentity += 1;
      return;
    }
    if !builder.HasCustomAppearances() {
      this.m_noCustom += 1;
      return;
    }
    this.m_scanned += 1;
    let groups = builder.GetCustomAppearances();
    if ArraySize(groups) > 32 {
      this.m_skippedBudget += 1;
      return;
    }
    let i: Int32 = 0;
    while i < ArraySize(groups) {
      if ArraySize(this.m_rows) >= 8 {
        this.m_skippedBudget += 1;
        return;
      }
      let wrapper = groups[i];
      if IsDefined(wrapper) {
        let def = wrapper.GetDefinition();
        if IsDefined(def) && Equals(def.name, this.m_definition) {
          let components = wrapper.GetComponents();
          if ArraySize(components) > 128 {
            this.m_skippedBudget += 1;
          } else {
            let found = false;
            let c: ref<IComponent>;
            for c in components {
              if IsDefined(c) && Equals(c.GetName(), this.m_marker) {
                found = true;
              }
            }
            if found {
              this.m_matchedGroup += 1;
              let row = new IFExtractedAppearanceGroup();
              row.phase = n"ExtractCandidate";
              row.entityID = entity;
              row.record = record;
              row.definition = def.name;
              row.groupIndex = i;
              row.templateHash = this.m_template;
              row.wrapperObserved = true;
              row.definitionDependencyCount = ArraySize(def.resolvedDependencies);
              let resource = wrapper.GetResource();
              row.wrapperResourcePresent = IsDefined(resource);
              if IsDefined(resource) {
                row.wrapperBaseEntityType = resource.baseEntityType;
                row.wrapperPartType = resource.partType;
                row.wrapperAppearanceCount = ArraySize(resource.appearances);
              }
              this.Capture(row, components);
            } else {
              this.m_missingMarker += 1;
            }
          }
        } else {
          if IsDefined(def) {
            this.m_wrongDefinition += 1;
          } else {
            this.m_missingDefinition += 1;
          }
        }
      } else {
        this.m_nullGroup += 1;
      }
      i += 1;
    }
  }

  protected cb func OnReassemble(evt: ref<EntityLifecycleEvent>) -> Void {
    if !this.m_armed || this.m_liveCount >= 4 {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon)
      || weapon.GetItemID() != this.m_item
      || ResRef.GetHash(weapon.GetTemplatePath()) != this.m_template {
      return;
    }
    if !this.m_preview && weapon.GetEntityID() != this.m_entity {
      return;
    }
    let components = weapon.GetComponents();
    if ArraySize(components) > 128 {
      this.m_skippedBudget += 1;
      return;
    }
    this.m_liveCount += 1;
    this.CaptureLive(weapon, components, n"ReassembleExactItem");
  }

  protected cb func OnAfterAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    if !this.m_armed
      || !this.m_preview
      || !this.m_ignoreRecord
      || this.m_attachCount >= 2 {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon)
      || weapon.GetItemID() != this.m_item
      || ResRef.GetHash(weapon.GetTemplatePath()) != this.m_template {
      return;
    }
    let components = weapon.GetComponents();
    if ArraySize(components) > 128 {
      this.m_skippedBudget += 1;
      return;
    }
    this.m_attachCount += 1;
    this.CaptureLive(weapon, components, n"AfterAttachExactItem");
  }

  private func CaptureLive(weapon: ref<WeaponObject>, components: array<ref<IComponent>>, phase: CName) -> Void {
    let row = new IFExtractedAppearanceGroup();
    row.phase = phase;
    row.entityID = weapon.GetEntityID();
    row.item = weapon.GetItemID();
    row.hasItem = true;
    row.record = ItemID.GetTDBID(row.item);
    row.templateHash = this.m_template;
    row.groupIndex = -1;
    this.Capture(row, components);
  }
}

