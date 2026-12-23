
// Opt-in, one-shot geometry experiment. Only synthetic SCP preview records
// may receive the copied component. Never runs as part of normal transmog.
public class SSWeaponGeometryProbe extends ScriptableService {
  private let m_handler: ref<CallbackSystemHandler>;
  private let m_prototype: ref<entSkinnedMeshComponent>;
  private let m_target: TweakDBID;
  private let m_attempted: Bool;
  private let m_passes: Int32;
  private let m_lines: array<String>;
  private let m_entity: wref<WeaponObject>;

  public func Capture(source: ref<WeaponObject>, componentName: CName) -> Bool {
    this.Clear();
    if !IsDefined(source) || !source.IsAttached() {
      return false;
    }
    let component: ref<IComponent>;
    for component in source.GetComponents() {
      if IsDefined(component) && Equals(component.GetName(), componentName) {
        let mesh = component as entSkinnedMeshComponent;
        if IsDefined(mesh) {
          this.m_prototype = mesh.Clone() as entSkinnedMeshComponent;
          return IsDefined(this.m_prototype);
        }
      }
    }
    return false;
  }

  public func Arm(target: ItemID) -> Bool {
    this.Disarm();
    if !IsDefined(this.m_prototype) || !ItemID.IsValid(target) {
      return false;
    }
    this.m_target = ItemID.GetTDBID(target);
    // Restrict the experiment to specific synthetic default weapon previews.
    // Codeware copies components appended during Entity/Reassemble into the
    // pending component request; Entity/Attach did not retain our clone.
    if this.m_target
      != t"Items.SCP_Preset_Grad_Default__default"
      && this.m_target != t"Items.SCP_Preset_Liberty_Default__default" {
      return false;
    }
    this.m_attempted = false;
    this.m_passes = 0;
    ArrayClear(this.m_lines);
    this.m_entity = null;
    this.m_handler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(n"Entity/Reassemble", this, n"OnAttach")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    return IsDefined(this.m_handler) && this.m_handler.IsRegistered();
  }

  protected cb func OnAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    // Limit this explicitly armed experiment to one entity and eight passes.
    if this.m_passes >= 8 || !IsDefined(this.m_prototype) {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) || ItemID.GetTDBID(weapon.GetItemID()) != this.m_target {
      return;
    }
    if this.m_attempted {
      if !IsDefined(this.m_entity)
        || this.m_entity.GetEntityID() != weapon.GetEntityID() {
        return;
      }
    } else {
      this.m_attempted = true;
      this.m_entity = weapon;
    }
    this.m_passes += 1;
    let components = weapon.GetComponents();
    let line = "Pass "
      + IntToString(this.m_passes)
      + " | before: "
      + IntToString(ArraySize(components));
    let component: ref<IComponent>;
    for component in components {
      if IsDefined(component)
        && Equals(component.GetName(), this.m_prototype.GetName()) {
        ArrayPush(this.m_lines, line + " | clone already present");
        return;
      }
    }
    let mesh = this.m_prototype.Clone() as entSkinnedMeshComponent;
    if !IsDefined(mesh) {
      ArrayPush(this.m_lines, line + " | clone failed");
      return;
    }
    weapon.AddComponent(mesh);
    ArrayPush(
      this.m_lines,
      line
        + " | after: "
        + IntToString(ArraySize(weapon.GetComponents()))
        + " | "
        + NameToString(mesh.GetName())
    );
  }

  public func Lines() -> array<String> {
    return this.m_lines;
  }

  public func Attempted() -> Bool {
    return this.m_attempted;
  }

  public func Entity() -> ref<WeaponObject> {
    return this.m_entity;
  }

  public func Disarm() -> Void {
    if IsDefined(this.m_handler) {
      this.m_handler.Unregister();
      this.m_handler = null;
    }
  }

  public func Clear() -> Void {
    this.Disarm();
    this.m_prototype = null;
    this.m_entity = null;
    this.m_attempted = false;
    this.m_passes = 0;
    ArrayClear(this.m_lines);
  }
}

// SkinShaker-specific assembly authorization and the legacy Dex diagnostic. Only an explicitly armed, exact
// inventory ItemID with the matching runtime preference can get extra clones.
// The source preview never survives in this service; clones are session only.
public class SSWeaponDecalAssembler extends ScriptableService {
  private let m_handler: ref<CallbackSystemHandler>;
  private let m_item: ItemID;
  private let m_variant: TweakDBID;
  private let m_templates: array<ref<entSkinnedMeshComponent>>;
  // Explicit, session-only proof of concept for the known Dex decal.
  // Never enabled by the normal runtime pipeline or written to a save.
  private let m_freshDex: Bool;
  private let m_freshAssignResource: Bool;
  private let m_freshClone: Bool;
  private let m_freshHash: Uint64;
  private let m_freshMask: Uint64;
  private let m_freshHasID: Bool;
  private let m_freshID: CRUID;
  private let m_freshMeshToken: ref<ResourceToken>;
  private let m_freshAppToken: ref<ResourceToken>;
  private let m_freshEarlyHandler: ref<CallbackSystemHandler>;
  private let m_freshEarlyAttachHandler: ref<CallbackSystemHandler>;
  private let m_freshEarlyTemplate: Uint64;
  private let m_freshEarlyAttempted: Bool;
  private let m_freshEarlyEntity: wref<WeaponObject>;
  private let m_freshExtractHandler: ref<CallbackSystemHandler>;
  private let m_freshExtractAttachHandler: ref<CallbackSystemHandler>;
  private let m_freshExtractAttempts: Int32;
  private let m_entity: wref<WeaponObject>;
  private let m_passes: Int32;
  private let m_trace: array<String>;
  private let m_traceItems: array<ItemID>;
  private let m_traceEntities: array<wref<WeaponObject>>;

  public func CapturePrototype(mesh: ref<entSkinnedMeshComponent>) -> ref<entSkinnedMeshComponent> {
    return IronFixerAssembly.CapturePrototype(mesh);
  }

  public func Arm(item: ItemID, variant: TweakDBID) -> Bool {
    this.Clear();
    ArrayClear(this.m_trace);
    ArrayClear(this.m_traceItems);
    ArrayClear(this.m_traceEntities);
    let system = SSRuntimeWeaponSystem.Get();
    if !IsDefined(system)
      || !ItemID.IsValid(item)
      || !TDBID.IsValid(variant)
      || system.Variant(item) != variant {
      return false;
    }
    this.m_item = item;
    this.m_variant = variant;
    this.m_handler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(n"Entity/Reassemble", this, n"OnReassemble")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    return IsDefined(this.m_handler) && this.m_handler.IsRegistered();
  }

  public func AddPrototype(mesh: ref<entSkinnedMeshComponent>) -> Bool {
    if this.m_freshDex
      || !IsDefined(this.m_handler)
      || !IsDefined(mesh)
      || ArraySize(this.m_templates) >= 8 {
      return false;
    }
    let existing: ref<entSkinnedMeshComponent>;
    for existing in this.m_templates {
      if Equals(existing.GetName(), mesh.GetName()) {
        return false;
      }
    }
    ArrayPush(this.m_templates, mesh);
    return true;
  }

  public func ArmFreshDex(
    item: ItemID,
    variant: TweakDBID,
    resourceHash: Uint64,
    chunkMask: Uint64,
    assignResource: Bool,
    cloneFresh: Bool
  ) -> Bool {
    if variant
      != t"Items.SCP_Preset_Liberty_Default__dex"
      || resourceHash == Cast<Uint64>(0u) {
      return false;
    }
    if !this.Arm(item, variant) {
      return false;
    }
    this.m_freshDex = true;
    this.m_freshAssignResource = assignResource;
    this.m_freshClone = cloneFresh;
    this.m_freshHash = resourceHash;
    this.m_freshMask = chunkMask;
    return true;
  }

  // Pass the real CRUID value obtained from a working component, not a Lua
  // number or Uint64 conversion. This remains an explicit session-only probe.
  public func SetFreshDexID(id: CRUID) -> Bool {
    if !this.m_freshDex || !this.IsArmed() {
      return false;
    }
    this.m_freshID = id;
    this.m_freshHasID = true;
    return true;
  }

  // Optional control: explicitly supply the loaded CMesh handle rather than
  // only the lazy mesh resource reference. Keep the token alive while armed.
  public func SetFreshDexMeshToken(token: ref<ResourceToken>) -> Bool {
    if !this.m_freshDex
      || !this.IsArmed()
      || !this.m_freshAssignResource
      || !IsDefined(token)
      || !token.IsLoaded() {
      return false;
    }
    if token.GetHash() != this.m_freshHash {
      return false;
    }
    let mesh = token.GetResource() as CMesh;
    if !IsDefined(mesh) {
      return false;
    }
    this.m_freshMeshToken = token;
    return true;
  }

  public func SetFreshDexAppearanceToken(token: ref<ResourceToken>) -> Bool {
    if !this.m_freshDex || !this.IsArmed() || !IsDefined(token) || !token.IsLoaded() {
      return false;
    }
    if token.GetHash() != 9110952330735885843ul {
      return false;
    }
    this.m_freshAppToken = token;
    return true;
  }

  // Experimental one-shot early registration. The item ID is not yet known
  // at Assemble, so scope to the explicitly supplied template and leave the
  // component disabled until AfterAttach confirms the exact selected item.
  public func SetFreshDexEarlyProbe(templateHash: Uint64) -> Bool {
    if !this.m_freshDex
      || !this.IsArmed()
      || !this.m_freshHasID
      || IsDefined(this.m_freshEarlyHandler)
      || IsDefined(this.m_freshExtractHandler)
      || templateHash == Cast<Uint64>(0u) {
      return false;
    }
    this.m_freshEarlyTemplate = templateHash;
    this.m_freshEarlyAttempted = false;
    this.m_freshEarlyHandler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(n"Entity/Assemble", this, n"OnFreshEarlyAssemble")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    this.m_freshEarlyAttachHandler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(n"Entity/AfterAttach", this, n"OnFreshEarlyAttach")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    if IsDefined(this.m_freshEarlyHandler)
      && this.m_freshEarlyHandler.IsRegistered()
      && IsDefined(this.m_freshEarlyAttachHandler)
      && this.m_freshEarlyAttachHandler.IsRegistered() {
      return true;
    }
    this.Clear();
    return false;
  }

  protected cb func OnFreshEarlyAssemble(evt: ref<EntityLifecycleEvent>) -> Void {
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) || this.m_freshEarlyAttempted {
      return;
    }
    if ResRef.GetHash(weapon.GetTemplatePath()) != this.m_freshEarlyTemplate {
      this
        .Trace(weapon, "early Assemble: template hash mismatch or not assigned");
      return;
    }
    let system = SSRuntimeWeaponSystem.Get();
    if !IsDefined(system) || system.Variant(this.m_item) != this.m_variant {
      return;
    }
    this.m_freshEarlyAttempted = true;
    this.m_freshEarlyEntity = weapon;
    let c: ref<IComponent>;
    for c in weapon.GetComponents() {
      if IsDefined(c)
        && Equals(
          c.GetName(),
          n"w_handgun__constitutional_liberty__base1_01_decal_d01_dex5136"
        ) {
        this.Trace(weapon, "early Assemble: decal already present");
        return;
      }
    }
    let fresh = this.BuildFreshDex();
    fresh.isEnabled = false;
    weapon.AddComponent(fresh);
    this.Trace(weapon, "early Assemble: added disabled fresh decal");
  }

  protected cb func OnFreshEarlyAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon)
      || !IsDefined(this.m_freshEarlyEntity)
      || weapon.GetEntityID() != this.m_freshEarlyEntity.GetEntityID() {
      return;
    }
    let system = SSRuntimeWeaponSystem.Get();
    if !IsDefined(system)
      || system.Variant(this.m_item) != this.m_variant
      || ItemID.GetTDBID(weapon.GetItemID()) != ItemID.GetTDBID(this.m_item)
      || ItemID.GetCombinedHash(weapon.GetItemID())
        != ItemID.GetCombinedHash(this.m_item) {
      this.Trace(weapon, "early AfterAttach: item mismatch, leave disabled");
      return;
    }
    let c: ref<IComponent>;
    for c in weapon.GetComponents() {
      if IsDefined(c)
        && Equals(
          c.GetName(),
          n"w_handgun__constitutional_liberty__base1_01_decal_d01_dex5136"
        ) {
        c.Toggle(true);
        this.Trace(weapon, "early AfterAttach: exact item, decal enabled");
        return;
      }
    }
    this.Trace(weapon, "early AfterAttach: exact item, component missing");
  }

  // The weapon root template is shared by other models. At Extract, the
  // per-request appearance wrapper exposes the actual model components.
  // Only a group containing the known source Liberty decal is eligible.
  public func SetFreshDexExtractProbe() -> Bool {
    if !this.m_freshDex
      || !this.IsArmed()
      || !this.m_freshHasID
      || IsDefined(this.m_freshEarlyHandler)
      || IsDefined(this.m_freshExtractHandler) {
      return false;
    }
    this.m_freshExtractAttempts = 0;
    this.m_freshExtractHandler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(n"Entity/Extract", this, n"OnFreshExtract");
    this.m_freshExtractAttachHandler = GameInstance
      .GetCallbackSystem()
      .RegisterCallback(n"Entity/AfterAttach", this, n"OnFreshExtractAttach")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    if IsDefined(this.m_freshExtractHandler)
      && this.m_freshExtractHandler.IsRegistered()
      && IsDefined(this.m_freshExtractAttachHandler)
      && this.m_freshExtractAttachHandler.IsRegistered() {
      return true;
    }
    this.Clear();
    return false;
  }

  private func TryFreshExtractGroup(group: ref<EntityBuilderAppearanceWrapper>, weapon: ref<WeaponObject>) -> Bool {
    if !IsDefined(group) || this.m_freshExtractAttempts >= 6 {
      return false;
    }
    let sourceFound = false;
    let components = group.GetComponents();
    let c: ref<IComponent>;
    for c in components {
      if IsDefined(c) {
        if Equals(
          c.GetName(),
          n"w_handgun__constitutional_liberty__base1_01_decal_d01_dex5136"
        ) {
          return false;
        }
        if Equals(c.GetName(), n"w_handgun__constitutional_liberty__base1_01_decal_n018507") {
          sourceFound = true;
        }
      }
    }
    if !sourceFound {
      return false;
    }
    this.m_freshExtractAttempts += 1;
    let fresh = this.BuildFreshDex();
    fresh.isEnabled = false;
    group.AddComponent(fresh);
    this
      .Trace(
        weapon,
        "Extract: Liberty group matched | before "
          + IntToString(ArraySize(components))
          + " | after "
          + IntToString(ArraySize(group.GetComponents()))
      );
    return true;
  }

  protected cb func OnFreshExtract(evt: ref<EntityBuilderEvent>) -> Void {
    if this.m_freshExtractAttempts >= 6 {
      return;
    }
    let system = SSRuntimeWeaponSystem.Get();
    if !IsDefined(system) || system.Variant(this.m_item) != this.m_variant {
      return;
    }
    let builder = evt.GetEntityBuilder();
    if !IsDefined(builder) {
      return;
    }
    let weapon: ref<WeaponObject>;
    if builder.HasEntity() {
      let template = builder.GetTemplate();
      if IsDefined(template) {
        weapon = template.GetEntity() as WeaponObject;
      }
    }
    if builder.HasCustomAppearances() {
      let group: ref<EntityBuilderAppearanceWrapper>;
      for group in builder.GetCustomAppearances() {
        if this.TryFreshExtractGroup(group, weapon) {
          return;
        }
      }
    }
    if builder.HasAppearance() {
      this.TryFreshExtractGroup(builder.GetAppearance(), weapon);
    }
  }

  protected cb func OnFreshExtractAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon)
      || ItemID.GetTDBID(weapon.GetItemID()) != ItemID.GetTDBID(this.m_item)
      || ItemID.GetCombinedHash(weapon.GetItemID())
        != ItemID.GetCombinedHash(this.m_item) {
      return;
    }
    let system = SSRuntimeWeaponSystem.Get();
    if !IsDefined(system) || system.Variant(this.m_item) != this.m_variant {
      return;
    }
    let c: ref<IComponent>;
    for c in weapon.GetComponents() {
      if IsDefined(c)
        && Equals(
          c.GetName(),
          n"w_handgun__constitutional_liberty__base1_01_decal_d01_dex5136"
        ) {
        c.Toggle(true);
        this.Trace(weapon, "Extract AfterAttach: exact item, decal enabled");
        return;
      }
    }
    this.Trace(weapon, "Extract AfterAttach: exact item, component missing");
  }

  // Keep the save-to-assembly handoff native. CET never needs to recreate
  // the CRUID from its 64-bit numerical representation.
  public func UseSavedFreshDexID() -> Bool {
    if !this.m_freshDex || !this.IsArmed() {
      return false;
    }
    let system = SSRuntimeWeaponSystem.Get();
    if !IsDefined(system) {
      return false;
    }
    return system.ApplyDexProbeID(this.m_item, this);
  }

  // Build independent bindings for each component request; do not clone
  // an already assembled engine object or keep it alive across weapon draws.
  private func BuildFreshDex() -> ref<entSkinnedMeshComponent> {
    let mesh = new entSkinnedMeshComponent();
    let skinning = new entSkinningBinding();
    let parent = new entHardTransformBinding();
    mesh.name = n"w_handgun__constitutional_liberty__base1_01_decal_d01_dex5136";
    if this.m_freshHasID {
      mesh.id = this.m_freshID;
    }
    if this.m_freshAssignResource {
      mesh.mesh *= ResRef.FromHash(this.m_freshHash);
    }
    if IsDefined(this.m_freshMeshToken) {
      mesh.meshResource = this.m_freshMeshToken.GetResource() as CMesh;
    }
    if IsDefined(this.m_freshAppToken) {
      mesh.appearancePath = this.m_freshAppToken.GetPath();
      mesh.appearanceName = n"dex";
    }
    mesh.meshAppearance = n"default";
    mesh.chunkMask = this.m_freshMask;
    mesh.LODMode = entMeshComponentLODMode.Appearance;
    mesh.isEnabled = true;
    skinning.bindName = n"Barrel";
    skinning.enabled = true;
    mesh.skinning = skinning;
    parent.bindName = n"Barrel";
    parent.enabled = true;
    mesh.parentTransform = parent;
    return mesh;
  }

  private func Trace(weapon: ref<WeaponObject>, line: String) -> Void {
    if ArraySize(this.m_trace) >= 96 {
      return;
    }
    ArrayPush(this.m_trace, line);
    let item: ItemID;
    if IsDefined(weapon) {
      item = weapon.GetItemID();
    }
    ArrayPush(this.m_traceItems, item);
    ArrayPush(this.m_traceEntities, weapon);
  }

  protected cb func OnReassemble(evt: ref<EntityLifecycleEvent>) -> Void {
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) {
      return;
    }
    if ItemID.GetTDBID(weapon.GetItemID()) != ItemID.GetTDBID(this.m_item) {
      return;
    }
    // The engine's transient assembly ItemID can fail direct equality even
    // when its inventory record and combined instance hash are identical.
    if ItemID.GetCombinedHash(weapon.GetItemID())
      != ItemID.GetCombinedHash(this.m_item) {
      this.Trace(weapon, "matching record, different combined instance hash");
      return;
    }
    let system = SSRuntimeWeaponSystem.Get();
    if !IsDefined(system) || system.Variant(this.m_item) != this.m_variant {
      this
        .Trace(weapon, "matching ItemID, preference unavailable or different");
      return;
    }
    if this.m_freshDex
      && (IsDefined(this.m_freshEarlyHandler)
        || IsDefined(this.m_freshExtractHandler)) {
      this.Trace(weapon, "Reassemble skipped: early control active");
      return;
    }
    if !IsDefined(this.m_entity) || this.m_entity.GetEntityID() != weapon.GetEntityID() {
      this.m_entity = weapon;
      this.m_passes = 0;
    }
    if this.m_passes >= 8 {
      this.Trace(weapon, "pass limit");
      return;
    }
    this.m_passes += 1;
    let components = weapon.GetComponents();
    let line = "pass "
      + IntToString(this.m_passes)
      + " | before "
      + IntToString(ArraySize(components))
      + " | prototypes "
      + IntToString(ArraySize(this.m_templates));
    let component: ref<IComponent>;
    if this.m_freshDex {
      for component in components {
        if IsDefined(component)
          && Equals(
            component.GetName(),
            n"w_handgun__constitutional_liberty__base1_01_decal_d01_dex5136"
          ) {
          this.Trace(weapon, line + " | fresh Dex already present");
          return;
        }
      }
      let fresh = this.BuildFreshDex();
      if this.m_freshHasID {
        line += " | typed CRUID copied";
      }
      if IsDefined(this.m_freshMeshToken) {
        line += " | loaded mesh handle assigned";
      }
      if IsDefined(this.m_freshAppToken) {
        line += " | source appearance assigned";
      }
      if this.m_freshClone {
        fresh = fresh.Clone() as entSkinnedMeshComponent;
        if !IsDefined(fresh) {
          this.Trace(weapon, line + " | fresh Dex control clone failed");
          return;
        }
        line += " | cloned fresh component";
      }
      weapon.AddComponent(fresh);
      this
        .Trace(
          weapon,
          line
            + " | fresh Dex constructed | after AddComponent: "
            + IntToString(ArraySize(weapon.GetComponents()))
            + (this.m_freshAssignResource ? " | resource assigned" : " | empty resource")
        );
      return;
    }
    line = IronFixerAssembly.AddPrototypes(weapon, components, this.m_templates, line);
    this
      .Trace(weapon, line + " | after " + IntToString(ArraySize(weapon.GetComponents())));
  }

  public func Lines() -> array<String> {
    return this.m_trace;
  }

  public func ItemAt(i: Int32) -> ItemID {
    return this.m_traceItems[i];
  }

  public func EntityAt(i: Int32) -> ref<WeaponObject> {
    return this.m_traceEntities[i];
  }

  public func IsArmed() -> Bool {
    return IsDefined(this.m_handler) && this.m_handler.IsRegistered();
  }

  public func TemplateCount() -> Int32 {
    return ArraySize(this.m_templates);
  }

  public func Clear() -> Void {
    if IsDefined(this.m_freshExtractHandler) {
      this.m_freshExtractHandler.Unregister();
    }
    if IsDefined(this.m_freshExtractAttachHandler) {
      this.m_freshExtractAttachHandler.Unregister();
    }
    this.m_freshExtractHandler = null;
    this.m_freshExtractAttachHandler = null;
    this.m_freshExtractAttempts = 0;
    if IsDefined(this.m_freshEarlyHandler) {
      this.m_freshEarlyHandler.Unregister();
    }
    if IsDefined(this.m_freshEarlyAttachHandler) {
      this.m_freshEarlyAttachHandler.Unregister();
    }
    this.m_freshEarlyHandler = null;
    this.m_freshEarlyAttachHandler = null;
    this.m_freshEarlyAttempted = false;
    this.m_freshEarlyEntity = null;
    if IsDefined(this.m_handler) {
      this.m_handler.Unregister();
    }
    this.m_handler = null;
    this.m_entity = null;
    this.m_passes = 0;
    this.m_freshDex = false;
    this.m_freshAssignResource = false;
    this.m_freshClone = false;
    this.m_freshHasID = false;
    this.m_freshMeshToken = null;
    this.m_freshAppToken = null;
    this.m_freshHash = 0u;
    this.m_freshMask = 0u;
    ArrayClear(this.m_templates);
  }
}

