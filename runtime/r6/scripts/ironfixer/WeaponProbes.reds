
// Generic caller-armed native diagnostics. Legacy service names are kept
// so existing CET diagnostic commands continue using the same services.
// A separate capture service so the existing colour-preview diagnostic is not
// repurposed or disarmed by the runtime resolver.
public class SSWeaponResolverProbe extends ScriptableService {
  private let m_handler: ref<CallbackSystemHandler>;
  private let m_record: TweakDBID;
  private let m_seen: array<wref<WeaponObject>>;

  public func Arm(id: ItemID) -> Bool {
    this.Disarm();
    if !ItemID.IsValid(id) {
      return false;
    }
    this.m_record = ItemID.GetTDBID(id);
    this.m_handler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(n"Entity/AfterAttach", this, n"OnEntityAttached")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    return IsDefined(this.m_handler) && this.m_handler.IsRegistered();
  }

  public func Disarm() -> Void {
    if IsDefined(this.m_handler) {
      this.m_handler.Unregister();
      this.m_handler = null;
    }
    ArrayClear(this.m_seen);
  }

  protected cb func OnEntityAttached(evt: ref<EntityLifecycleEvent>) -> Void {
    let weapon = evt.GetEntity() as WeaponObject;
    if IsDefined(weapon)
      && ItemID.GetTDBID(weapon.GetItemID()) == this.m_record
      && ArraySize(this.m_seen) < 8 {
      ArrayPush(this.m_seen, weapon);
    }
  }

  public func Count() -> Int32 {
    return ArraySize(this.m_seen);
  }

  public func At(i: Int32) -> ref<WeaponObject> {
    if i >= 0 && i < ArraySize(this.m_seen) {
      return this.m_seen[i];
    }
    return null;
  }
}

// Read-only diagnostics for the entity builder, before components initialize.
// Explicitly armed from CET; never changes the player's entity or inventory.
public class SSWeaponAssemblyProbe extends ScriptableService {
  private let m_handler: ref<CallbackSystemHandler>;
  private let m_lines: array<String>;

  public func Arm() -> Bool {
    this.Disarm();
    ArrayClear(this.m_lines);
    this.m_handler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(n"Entity/Extract", this, n"OnExtract")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    return IsDefined(this.m_handler) && this.m_handler.IsRegistered();
  }

  public func Disarm() -> Void {
    if IsDefined(this.m_handler) {
      this.m_handler.Unregister();
      this.m_handler = null;
    }
  }

  private func Describe(label: String, components: array<ref<IComponent>>) -> Void {
    let line: String = label;
    let component: ref<IComponent>;
    for component in components {
      if IsDefined(component)
        && (component.IsA(n"entSkinnedMeshComponent")
          || component.IsA(n"entMeshComponent")) {
        line = line + " | " + NameToString(component.GetName());
        if StrLen(line) > 16000 {
          break;
        }
      }
    }
    ArrayPush(this.m_lines, line);
  }

  protected cb func OnExtract(evt: ref<EntityBuilderEvent>) -> Void {
    if ArraySize(this.m_lines) >= 48 {
      return;
    }
    let builder = evt.GetEntityBuilder();
    if !IsDefined(builder) {
      return;
    }
    ArrayPush(
      this.m_lines,
      "Record: "
        + TDBID.ToStringDEBUG(builder.GetRecordID())
        + " | Appearance: "
        + NameToString(builder.GetAppearanceName())
    );
    let template = builder.GetTemplate();
    if IsDefined(template) {
      this.Describe("Template visual components", template.GetComponents());
    }
    if builder.HasAppearance() {
      let appearance = builder.GetAppearance();
      if IsDefined(appearance) {
        this.Describe("Appearance visual components", appearance.GetComponents());
      }
    }
    if builder.HasCustomAppearances() {
      let custom: ref<EntityBuilderAppearanceWrapper>;
      for custom in builder.GetCustomAppearances() {
        if ArraySize(this.m_lines) >= 48 {
          break;
        }
        if IsDefined(custom) {
          this
            .Describe("Custom appearance visual components", custom.GetComponents());
        }
      }
    }
  }

  public func Lines() -> array<String> {
    return this.m_lines;
  }
}

// Read-only lifecycle tracer: do not filter on item record, since it may be
// assigned only after the early callbacks. Correlate with a weak entity handle.
public class SSWeaponLifecycleProbe extends ScriptableService {
  private let m_handlers: array<ref<CallbackSystemHandler>>;
  private let m_entities: array<wref<WeaponObject>>;
  private let m_phases: array<CName>;
  private let m_records: array<TweakDBID>;
  private let m_counts: array<Int32>;

  private func Register(eventName: CName, callbackName: CName) -> Bool {
    let handler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(eventName, this, callbackName);
    if !IsDefined(handler) || !handler.IsRegistered() {
      return false;
    }
    ArrayPush(this.m_handlers, handler);
    return true;
  }

  public func Arm() -> Bool {
    this.Disarm();
    ArrayClear(this.m_entities);
    ArrayClear(this.m_phases);
    ArrayClear(this.m_records);
    ArrayClear(this.m_counts);
    if !this.Register(n"Entity/Assemble", n"OnAssemble")
      || !this.Register(n"Entity/Initialize", n"OnInitializeEntity")
      || !this.Register(n"Entity/Attach", n"OnAttachEntity")
      || !this.Register(n"Entity/AfterAttach", n"OnAfterAttachEntity")
      || !this.Register(n"Entity/Reassemble", n"OnReassemble") {
      this.Disarm();
      return false;
    }
    return true;
  }

  public func Disarm() -> Void {
    let handler: ref<CallbackSystemHandler>;
    for handler in this.m_handlers {
      if IsDefined(handler) {
        handler.Unregister();
      }
    }
    ArrayClear(this.m_handlers);
  }

  private func Capture(evt: ref<EntityLifecycleEvent>, phase: CName) -> Void {
    if ArraySize(this.m_phases) >= 64 {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) {
      return;
    }
    ArrayPush(this.m_entities, weapon);
    ArrayPush(this.m_phases, phase);
    ArrayPush(this.m_records, ItemID.GetTDBID(weapon.GetItemID()));
    ArrayPush(this.m_counts, ArraySize(weapon.GetComponents()));
  }

  protected cb func OnAssemble(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Assemble");
  }

  protected cb func OnInitializeEntity(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Initialize");
  }

  protected cb func OnAttachEntity(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Attach");
  }

  protected cb func OnAfterAttachEntity(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"AfterAttach");
  }

  protected cb func OnReassemble(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, n"Reassemble");
  }

  public func Lines() -> array<String> {
    let result: array<String>;
    let i: Int32 = 0;
    while i < ArraySize(this.m_phases) {
      let line = NameToString(this.m_phases[i])
        + " | record then: "
        + TDBID.ToStringDEBUG(this.m_records[i])
        + " | components: "
        + IntToString(this.m_counts[i]);
      if IsDefined(this.m_entities[i]) {
        line = line
          + " | record now: "
          + TDBID.ToStringDEBUG(ItemID.GetTDBID(this.m_entities[i].GetItemID()));
      }
      ArrayPush(result, line);
      i += 1;
    }
    return result;
  }
}

// Scoped read-only entity extraction tracer. Identify the desired custom
// appearance group by a caller-supplied component, not a weapon family.
public class SSWeaponExtractionIdentityProbe extends ScriptableService {
  private let m_handler: ref<CallbackSystemHandler>;
  private let m_marker: CName;
  private let m_roots: array<wref<Entity>>;
  private let m_lines: array<String>;
  private let m_ids: array<EntityID>;
  private let m_paths: array<Uint64>;
  private let m_detailMode: Int32;

  public func Arm(marker: CName) -> Bool {
    this.Disarm();
    this.m_detailMode = 0;
    ArrayClear(this.m_roots);
    ArrayClear(this.m_lines);
    ArrayClear(this.m_ids);
    ArrayClear(this.m_paths);
    if Equals(marker, n"") || Equals(marker, n"None") {
      return false;
    }
    this.m_marker = marker;
    this.m_handler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(n"Entity/Extract", this, n"OnExtract");
    return IsDefined(this.m_handler) && this.m_handler.IsRegistered();
  }

  // Opt-in detail stages. Inspect only inside the live native callback;
  // never retain appearance wrappers or expose them to CET.
  public func ArmDetails(marker: CName, includeResource: Bool) -> Bool {
    if !this.Arm(marker) {
      return false;
    }
    this.m_detailMode = 1;
    if includeResource {
      this.m_detailMode = 2;
    }
    return true;
  }

  public func Disarm() -> Void {
    if IsDefined(this.m_handler) {
      this.m_handler.Unregister();
      this.m_handler = null;
    }
  }

  private func Contains(components: array<ref<IComponent>>) -> Bool {
    let component: ref<IComponent>;
    for component in components {
      if IsDefined(component) && Equals(component.GetName(), this.m_marker) {
        return true;
      }
    }
    return false;
  }

  protected cb func OnExtract(evt: ref<EntityBuilderEvent>) -> Void {
    if ArraySize(this.m_lines) >= 16 {
      return;
    }
    let builder = evt.GetEntityBuilder();
    if !IsDefined(builder) || !builder.HasCustomAppearances() {
      return;
    }
    let groups = builder.GetCustomAppearances();
    let i: Int32 = 0;
    while i < ArraySize(groups) {
      if IsDefined(groups[i]) && this.Contains(groups[i].GetComponents()) {
        let root: ref<Entity>;
        if builder.HasEntity() {
          let template = builder.GetTemplate();
          if IsDefined(template) {
            root = template.GetEntity();
          }
        }
        let weapon = root as WeaponObject;
        let line = "Type: "
          + NameToString(builder.GetEntityType())
          + " | request record: "
          + TDBID.ToStringDEBUG(builder.GetRecordID())
          + " | appearance: "
          + NameToString(builder.GetAppearanceName())
          + " | custom group: "
          + IntToString(i)
          + "/"
          + IntToString(ArraySize(groups))
          + " | group components: "
          + IntToString(ArraySize(groups[i].GetComponents()));
        if IsDefined(root) {
          line = line + " | root class: " + NameToString(root.GetClassName());
        }
        if IsDefined(weapon) {
          line = line
            + " | item then: "
            + TDBID.ToStringDEBUG(ItemID.GetTDBID(weapon.GetItemID()));
        }
        if this.m_detailMode >= 1 {
          let definition = groups[i].GetDefinition();
          if IsDefined(definition) {
            line = line
              + " | definition: "
              + NameToString(definition.name)
              + " | dependencies: "
              + IntToString(ArraySize(definition.resolvedDependencies));
          } else {
            line = line + " | definition: null";
          }
        }
        if this.m_detailMode >= 2 {
          let resource = groups[i].GetResource();
          if IsDefined(resource) {
            line = line
              + " | resource type: "
              + NameToString(resource.baseEntityType)
              + " / "
              + NameToString(resource.partType)
              + " | appearances: "
              + IntToString(ArraySize(resource.appearances));
            let appearance: ref<appearanceAppearanceDefinition>;
            for appearance in resource.appearances {
              if IsDefined(appearance) {
                line = line + " | " + NameToString(appearance.name);
              }
            }
          } else {
            line = line + " | resource: null";
          }
        }
        ArrayPush(this.m_lines, line);
        ArrayPush(this.m_roots, root);
        ArrayPush(this.m_ids, builder.GetEntityID());
        ArrayPush(this.m_paths, ResRef.GetHash(builder.GetTemplatePath()));
        if ArraySize(this.m_lines) >= 16 {
          return;
        }
      }
      i += 1;
    }
  }

  public func Count() -> Int32 {
    return ArraySize(this.m_lines);
  }

  public func LineAt(i: Int32) -> String {
    if i < 0 || i >= ArraySize(this.m_lines) {
      return "";
    }
    let line = this.m_lines[i];
    let weapon = this.m_roots[i] as WeaponObject;
    if IsDefined(weapon) {
      line = line
        + " | item now: "
        + TDBID.ToStringDEBUG(ItemID.GetTDBID(weapon.GetItemID()));
    }
    return line;
  }

  public func BuilderIDAt(i: Int32) -> EntityID {
    if i >= 0 && i < ArraySize(this.m_ids) {
      return this.m_ids[i];
    }
    let empty: EntityID;
    return empty;
  }

  public func TemplateHashAt(i: Int32) -> Uint64 {
    if i >= 0 && i < ArraySize(this.m_paths) {
      return this.m_paths[i];
    }
    return 0u;
  }
}

