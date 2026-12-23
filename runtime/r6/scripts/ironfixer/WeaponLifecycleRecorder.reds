
// Explicitly armed, bounded, value-only Codeware observer. No retained game
// entities, builders, components, resources, or mutation of game objects.
public class IFWeaponLifecycleRow extends IScriptable {
  public let phase: CName;
  public let entityID: EntityID;
  public let item: ItemID;
  public let hasItem: Bool;
  public let record: TweakDBID;
  public let definition: CName;
  public let entityType: CName;
  public let templateHash: Uint64;
  public let lines: array<String>;
  public let componentCount: Int32;
  public let truncated: Bool;
}

public class IFWeaponLifecycleRecorder extends ScriptableService {
  private let m_handlers: array<ref<CallbackSystemHandler>>;
  private let m_coverage: array<String>;
  private let m_rows: array<ref<IFWeaponLifecycleRow>>;
  private let m_dropped: Int32;
  private let m_ignored: Int32;
  private let m_armed: Bool;

  private func Register(eventName: CName, callbackName: CName) -> Void {
    let handler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(eventName, this, callbackName);
    if IsDefined(handler) && handler.IsRegistered() {
      ArrayPush(this.m_handlers, handler);
      ArrayPush(this.m_coverage, NameToString(eventName) + ": registered");
    } else {
      ArrayPush(this.m_coverage, NameToString(eventName) + ": not registered");
    }
  }

  public func Arm() -> Bool {
    this.Disarm();
    ArrayClear(this.m_rows);
    ArrayClear(this.m_coverage);
    this.m_dropped = 0;
    this.m_ignored = 0;
    if !IsDefined(GameInstance.GetCallbackSystem()) {
      return false;
    }
    this.Register(n"Entity/Extract", n"OnExtract");
    this.Register(n"Entity/Assemble", n"OnAssemble");
    this.Register(n"Entity/Initialize", n"OnInitializeEntity");
    this.Register(n"Entity/Attach", n"OnAttachEntity");
    this.Register(n"Entity/AfterAttach", n"OnAfterAttachEntity");
    this.Register(n"Entity/Reassemble", n"OnReassemble");
    this.Register(n"Entity/Detach", n"OnDetachEntity");
    this.Register(n"Entity/Uninitialize", n"OnUninitializeEntity");
    this.Register(n"Session/BeforeEnd", n"OnTraceSessionEnd");
    this.m_armed = ArraySize(this.m_handlers) > 0;
    return this.m_armed;
  }

  public func Disarm() -> Void {
    this.m_armed = false;
    let handler: ref<CallbackSystemHandler>;
    for handler in this.m_handlers {
      if IsDefined(handler) {
        handler.Unregister();
      }
    }
    ArrayClear(this.m_handlers);
  }

  public func IsArmed() -> Bool {
    return this.m_armed;
  }

  public func Coverage() -> array<String> {
    return this.m_coverage;
  }

  public func Count() -> Int32 {
    return ArraySize(this.m_rows);
  }

  public func Dropped() -> Int32 {
    return this.m_dropped;
  }

  public func Ignored() -> Int32 {
    return this.m_ignored;
  }

  public func At(i: Int32) -> ref<IFWeaponLifecycleRow> {
    if i < 0 || i >= ArraySize(this.m_rows) {
      return null;
    }
    return this.m_rows[i];
  }

  private func Begin(phase: CName) -> ref<IFWeaponLifecycleRow> {
    if !this.m_armed {
      return null;
    }
    if ArraySize(this.m_rows) >= 256 {
      this.m_dropped += 1;
      return null;
    }
    let row = new IFWeaponLifecycleRow();
    row.phase = phase;
    row.componentCount = -1;
    ArrayPush(this.m_rows, row);
    return row;
  }

  private func Add(row: ref<IFWeaponLifecycleRow>, line: String) -> Void {
    if ArraySize(row.lines) >= 192 || StrLen(line) > 2048 {
      row.truncated = true;
      return;
    }
    ArrayPush(row.lines, line);
  }

  private func Describe(
    row: ref<IFWeaponLifecycleRow>,
    label: String,
    components: array<ref<IComponent>>
  ) -> Void {
    this.Add(row, label + " | count=" + IntToString(ArraySize(components)));
    let c: ref<IComponent>;
    for c in components {
      if ArraySize(row.lines) >= 192 {
        row.truncated = true;
        break;
      }
      if IsDefined(c) {
        let line = NameToString(c.GetName()) + " | " + NameToString(c.GetClassName());
        let mesh = c as entSkinnedMeshComponent;
        if IsDefined(mesh) {
          line = line
            + " | appearance="
            + NameToString(mesh.appearanceName)
            + " | meshAppearance="
            + NameToString(mesh.meshAppearance);
        }
        this.Add(row, line);
      } else {
        this.Add(row, "null component");
      }
    }
  }

  // Extraction is deliberately NOT filtered by weapon type/record. Those
  // fields can be empty in this callback. Unrelated extractions are retained.
  protected cb func OnExtract(evt: ref<EntityBuilderEvent>) -> Void {
    let row = this.Begin(n"Extract");
    if !IsDefined(row) {
      return;
    }
    let builder = evt.GetEntityBuilder();
    if !IsDefined(builder) {
      this.Add(row, "builder unavailable");
      return;
    }
    row.entityID = builder.GetEntityID();
    row.record = builder.GetRecordID();
    row.definition = builder.GetAppearanceName();
    row.entityType = builder.GetEntityType();
    row.templateHash = ResRef.GetHash(builder.GetTemplatePath());
    let template = builder.GetTemplate();
    if IsDefined(template) {
      this.Describe(row, "template", template.GetComponents());
    }
    if builder.HasAppearance() {
      let appearance = builder.GetAppearance();
      if IsDefined(appearance) {
        this.Describe(row, "appearance", appearance.GetComponents());
      }
    }
    if builder.HasCustomAppearances() {
      let group: ref<EntityBuilderAppearanceWrapper>;
      let i: Int32 = 0;
      for group in builder.GetCustomAppearances() {
        if ArraySize(row.lines) >= 192 {
          row.truncated = true;
          break;
        }
        if IsDefined(group) {
          let label = "custom group " + IntToString(i);
          let definition = group.GetDefinition();
          if IsDefined(definition) {
            label = label + " | definition=" + NameToString(definition.name);
          }
          let resource = group.GetResource();
          if IsDefined(resource) {
            label = label + " | partType=" + NameToString(resource.partType);
          }
          this.Describe(row, label, group.GetComponents());
        } else {
          this.Add(row, "null custom group");
        }
        i += 1;
      }
    }
  }

  private func Capture(evt: ref<EntityLifecycleEvent>, phase: CName, includeComponents: Bool) -> Void {
    if !this.m_armed {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) {
      this.m_ignored += 1;
      return;
    }
    let row = this.Begin(phase);
    if !IsDefined(row) {
      return;
    }
    row.entityID = weapon.GetEntityID();
    row.item = weapon.GetItemID();
    row.hasItem = ItemID.IsValid(row.item);
    row.record = ItemID.GetTDBID(row.item);
    row.entityType = weapon.GetClassName();
    if includeComponents {
      let components = weapon.GetComponents();
      row.componentCount = ArraySize(components);
      this.Describe(row, "entity components", components);
    }
  }

  protected cb func OnAssemble(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Assemble", true);
  }

  protected cb func OnInitializeEntity(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Initialize", true);
  }

  protected cb func OnAttachEntity(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Attach", true);
  }

  protected cb func OnAfterAttachEntity(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"AfterAttach", true);
  }

  protected cb func OnReassemble(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Reassemble", true);
  }

  protected cb func OnDetachEntity(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Detach", false);
  }

  protected cb func OnUninitializeEntity(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Uninitialize", false);
  }

  protected cb func OnTraceSessionEnd(evt: ref<GameSessionEvent>) -> Void {
    this.Begin(n"SessionBeforeEnd");
    this.Disarm();
  }
}

