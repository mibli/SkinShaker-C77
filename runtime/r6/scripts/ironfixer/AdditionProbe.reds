
// Explicit, session-only component registration experiment.
// No automatic enable, refresh, inventory, preference or save-state writes.
public class IFAdditionProbeRow extends IScriptable {
  public let phase: CName;
  public let context: CName;
  public let worldSlotPresent: Bool;
  public let worldSlotEntity: EntityID;
  public let inventorySlotPresent: Bool;
  public let inventorySlotEntity: EntityID;
  public let previewFlag: Bool;
  public let exactItem: Bool;
  public let entityID: EntityID;
  public let item: ItemID;
  public let count: Int32;
  public let nameMatches: Int32;
  public let idMatches: Int32;
  public let componentName: CName;
  public let componentID: Uint64;
  public let meshResourcePresent: Bool;
  public let appearanceHash: Uint64;
  public let appearanceName: CName;
  public let meshAppearance: CName;
  public let enabled: Bool;
  public let ownerPresent: Bool;
  public let ownerID: EntityID;
  public let skinBinding: CName;
  public let parentBinding: CName;
}

public class IFWeaponAdditionProbe extends ScriptableService {
  private let m_reassemble: ref<CallbackSystemHandler>;
  private let m_afterAttach: ref<CallbackSystemHandler>;
  private let m_sessionEnd: ref<CallbackSystemHandler>;
  private let m_rows: array<ref<IFAdditionProbeRow>>;
  private let m_status: String;
  private let m_scope: CName;
  private let m_name: CName;
  private let m_id: Uint64;
  private let m_meshHash: Uint64;
  private let m_appHash: Uint64;
  private let m_app: CName;
  private let m_look: CName;
  private let m_mask: Uint64;
  private let m_visible: Bool;
  private let m_skin: CName;
  private let m_parent: CName;
  private let m_sourceTemplate: Uint64;
  private let m_mesh: ref<ResourceToken>;
  private let m_appearance: ref<ResourceToken>;
  private let m_item: ItemID;
  private let m_entityID: EntityID;
  private let m_prepared: Bool;
  private let m_armed: Bool;
  private let m_attempted: Bool;
  private let m_added: Bool;

  public func Prepare(
    source: ref<WeaponObject>,
    componentName: CName,
    meshHash: Uint64,
    appHash: Uint64
  ) -> String {
    this.Clear();
    if !IsDefined(source) || !source.IsAttached() {
      this.m_status = "source unavailable";
      return this.m_status;
    }
    let selected: ref<entSkinnedMeshComponent>;
    let c: ref<IComponent>;
    let count: Int32 = 0;
    for c in source.GetComponents() {
      if IsDefined(c) && Equals(c.GetName(), componentName) {
        count += 1;
        selected = c as entSkinnedMeshComponent;
      }
    }
    if count != 1 || !IsDefined(selected) {
      this.m_status = "source occurrence missing or ambiguous";
      return this.m_status;
    }
    if ResRef.GetHash(selected.appearancePath) != appHash {
      this.m_status = "source appearance resource mismatch";
      return this.m_status;
    }
    this.m_status = IronFixerAssembly.RecipeRejection(selected, meshHash, appHash);
    if StrLen(this.m_status) > 0 {
      return this.m_status;
    }
    let skin = selected.skinning as entSkinningBinding;
    let parent = selected.parentTransform as entHardTransformBinding;
    this.m_name = selected.GetName();
    this.m_id = CRUIDToHash(selected.id);
    this.m_meshHash = meshHash;
    this.m_appHash = appHash;
    this.m_app = selected.appearanceName;
    this.m_look = selected.meshAppearance;
    this.m_mask = selected.chunkMask;
    this.m_visible = Equals(selected.LODMode, entMeshComponentLODMode.AlwaysVisible);
    this.m_skin = skin.bindName;
    this.m_parent = parent.bindName;
    this.m_sourceTemplate = ResRef.GetHash(source.GetTemplatePath());
    if this.m_sourceTemplate == Cast<Uint64>(0u) {
      this.m_status = "source template unavailable";
      return this.m_status;
    }
    this.m_prepared = true;
    this.m_status = "prepared";
    return this.m_status;
  }

  public func Arm(
    target: ref<WeaponObject>,
    meshToken: ref<ResourceToken>,
    appearanceToken: ref<ResourceToken>
  ) -> String {
    return this.ArmScoped(target, meshToken, appearanceToken, n"world");
  }

  public func ArmScoped(
    target: ref<WeaponObject>,
    meshToken: ref<ResourceToken>,
    appearanceToken: ref<ResourceToken>,
    scope: CName
  ) -> String {
    this.Disarm();
    if !Equals(scope, n"world")
      && !Equals(scope, n"inventory")
      && !Equals(scope, n"observe")
      && !Equals(scope, n"exact-nonpreview")
      && !Equals(scope, n"exact-preview") {
      this.m_status = "invalid target context";
      return this.m_status;
    }
    this.m_scope = scope;
    if !this.m_prepared || this.m_attempted {
      this.m_status = "prepare a fresh probe first";
      return this.m_status;
    }
    if !IsDefined(target)
      || !target.IsAttached()
      || !ItemID.IsValid(target.GetItemID()) {
      this.m_status = "target unavailable";
      return this.m_status;
    }
    if ResRef.GetHash(target.GetTemplatePath()) != this.m_sourceTemplate {
      this.m_status = "target template differs";
      return this.m_status;
    }
    if !IsDefined(meshToken)
      || !IsDefined(appearanceToken)
      || !meshToken.IsLoaded()
      || !appearanceToken.IsLoaded() {
      this.m_status = "resource tokens not ready";
      return this.m_status;
    }
    if meshToken.GetHash()
      != this.m_meshHash
      || appearanceToken.GetHash() != this.m_appHash
      || !IsDefined((meshToken.GetResource() as CMesh)) {
      this.m_status = "resource token mismatch";
      return this.m_status;
    }
    this.m_item = target.GetItemID();
    let row = this.Record(target, n"TargetBaseline");
    if !IsDefined(row) || row.nameMatches != 0 || row.idMatches != 0 {
      this.m_status = "target already has component identity";
      return this.m_status;
    }
    if Equals(scope, n"exact-nonpreview")
      && (!Equals(row.context, n"world") || row.previewFlag || !row.exactItem) {
      this.m_status = "exact nonpreview requires confirmed world baseline";
      return this.m_status;
    }
    if Equals(scope, n"exact-preview")
      && (!Equals(row.context, n"inventory") || !row.previewFlag || !row.exactItem) {
      this.m_status = "exact preview requires confirmed inventory baseline";
      return this.m_status;
    }
    this.m_mesh = meshToken;
    this.m_appearance = appearanceToken;
    let system = GameInstance.GetCallbackSystem();
    if !IsDefined(system) {
      this.Disarm();
      this.m_status = "callback system unavailable";
      return this.m_status;
    }
    this.m_reassemble = system
      .RegisterCallback(n"Entity/Reassemble", this, n"OnReassemble")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    this.m_afterAttach = system
      .RegisterCallback(n"Entity/AfterAttach", this, n"OnAfterAttach")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    this.m_sessionEnd = system.RegisterCallback(n"Session/BeforeEnd", this, n"OnSessionEnd");
    if !IsDefined(this.m_reassemble)
      || !this.m_reassemble.IsRegistered()
      || !IsDefined(this.m_afterAttach)
      || !this.m_afterAttach.IsRegistered()
      || !IsDefined(this.m_sessionEnd)
      || !this.m_sessionEnd.IsRegistered() {
      this.Disarm();
      this.m_status = "callback registration failed";
      return this.m_status;
    }
    this.m_armed = true;
    this.m_status = "armed: " + NameToString(scope);
    return this.m_status;
  }

  private func Matches(weapon: ref<WeaponObject>) -> Bool {
    if !IsDefined(weapon) {
      return false;
    }
    let item = weapon.GetItemID();
    return ItemID.GetTDBID(item)
      == ItemID.GetTDBID(this.m_item)
      && ItemID.GetCombinedHash(item) == ItemID.GetCombinedHash(this.m_item)
      && ResRef.GetHash(weapon.GetTemplatePath()) == this.m_sourceTemplate;
  }

  private func Describe(row: ref<IFAdditionProbeRow>, component: ref<entSkinnedMeshComponent>) -> Void {
    if !IsDefined(row) || !IsDefined(component) {
      return;
    }
    row.componentName = component.GetName();
    row.componentID = CRUIDToHash(component.id);
    row.meshResourcePresent = IsDefined(component.meshResource);
    row.appearanceHash = ResRef.GetHash(component.appearancePath);
    row.appearanceName = component.appearanceName;
    row.meshAppearance = component.meshAppearance;
    row.enabled = component.IsEnabled();
    let owner = component.GetEntity();
    row.ownerPresent = IsDefined(owner);
    if row.ownerPresent {
      row.ownerID = owner.GetEntityID();
    }
    let skin = component.skinning as entSkinningBinding;
    let parent = component.parentTransform as entHardTransformBinding;
    if IsDefined(skin) {
      row.skinBinding = skin.bindName;
    }
    if IsDefined(parent) {
      row.parentBinding = parent.bindName;
    }
  }

  // Slot identity is positive evidence only. A missing slot at callback time
  // is unknown, not a reason to guess from a component count or item flag.
  private func ResolveContext(row: ref<IFAdditionProbeRow>) -> Void {
    row.context = n"unknown";
    row.previewFlag = ItemID.HasFlag(row.item, gameEItemIDFlag.Preview);
    let game = GetGameInstance();
    let ts = GameInstance.GetTransactionSystem(game);
    let ps = GameInstance.GetPlayerSystem(game);
    if !IsDefined(ts) || !IsDefined(ps) {
      return;
    }
    let player = GetPlayer(game);
    let puppet = ps.GetInventoryPuppet();
    let world: ref<WeaponObject>;
    let inventory: ref<WeaponObject>;
    if IsDefined(player) {
      world = ts.GetItemInSlot(player, t"AttachmentSlots.WeaponRight") as WeaponObject;
    }
    if IsDefined(puppet) {
      inventory = ts.GetItemInSlot(puppet, t"AttachmentSlots.WeaponRight") as WeaponObject;
    }
    row.worldSlotPresent = IsDefined(world);
    row.inventorySlotPresent = IsDefined(inventory);
    if row.worldSlotPresent {
      row.worldSlotEntity = world.GetEntityID();
    }
    if row.inventorySlotPresent {
      row.inventorySlotEntity = inventory.GetEntityID();
    }
    let worldMatch = row.worldSlotPresent && row.worldSlotEntity == row.entityID;
    let inventoryMatch = row.inventorySlotPresent && row.inventorySlotEntity == row.entityID;
    if worldMatch && inventoryMatch {
      row.context = n"ambiguous";
    } else {
      if worldMatch {
        row.context = n"world";
      }
      if inventoryMatch {
        row.context = n"inventory";
      }
    }
  }

  private func Record(weapon: ref<WeaponObject>, phase: CName) -> ref<IFAdditionProbeRow> {
    if !IsDefined(weapon) || ArraySize(this.m_rows) >= 32 {
      return null;
    }
    let row = new IFAdditionProbeRow();
    row.phase = phase;
    row.entityID = weapon.GetEntityID();
    row.item = weapon.GetItemID();
    row.exactItem = row.item == this.m_item;
    this.ResolveContext(row);
    let components = weapon.GetComponents();
    row.count = ArraySize(components);
    let c: ref<IComponent>;
    let selected: ref<entSkinnedMeshComponent>;
    for c in components {
      if IsDefined(c) {
        if Equals(c.GetName(), this.m_name) {
          row.nameMatches += 1;
          selected = c as entSkinnedMeshComponent;
        }
        if CRUIDToHash(c.id) == this.m_id {
          row.idMatches += 1;
        }
      }
    }
    if row.nameMatches == 1 {
      this.Describe(row, selected);
    }
    ArrayPush(this.m_rows, row);
    return row;
  }

  protected cb func OnReassemble(evt: ref<EntityLifecycleEvent>) -> Void {
    if !this.m_armed || this.m_attempted {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !this.Matches(weapon) {
      return;
    }
    let row = this.Record(weapon, n"ReassembleCandidate");
    if !IsDefined(row) {
      this.m_status = "observation limit reached; no further writes";
      this.Disarm();
      return;
    }
    if Equals(this.m_scope, n"observe") {
      return;
    }
    if Equals(this.m_scope, n"exact-nonpreview") {
      // Experimental item-identity targeting, not proof of host ownership.
      // An absent world slot is allowed only in this explicitly selected mode.
      if row.previewFlag || !row.exactItem {
        return;
      }
      if !Equals(row.context, n"world") && !Equals(row.context, n"unknown") {
        return;
      }
    } else {
      if Equals(this.m_scope, n"exact-preview") {
        // Unlike the world candidate, require the positively resolved puppet slot.
        if !Equals(row.context, n"inventory") || !row.previewFlag || !row.exactItem {
          return;
        }
      } else {
        if !Equals(row.context, this.m_scope) {
          return;
        }
      }
    }
    // Only the first candidate accepted by the selected gate consumes the probe.
    this.m_attempted = true;
    this.m_entityID = weapon.GetEntityID();
    row.phase = n"ReassembleBefore";
    if row.nameMatches != 0 || row.idMatches != 0 {
      this.m_mesh = null;
      this.m_appearance = null;
      this.m_status = "matching callback rejected: existing identity";
      return;
    }
    let fresh = IronFixerAssembly
      .BuildComponent(
        this.m_name,
        this.m_id,
        this.m_meshHash,
        this.m_app,
        this.m_look,
        this.m_mask,
        this.m_visible,
        this.m_skin,
        this.m_parent,
        this.m_mesh,
        this.m_appearance
      );
    if !IsDefined(fresh) {
      this.m_mesh = null;
      this.m_appearance = null;
      this.m_status = "construction failed";
      return;
    }
    let built = this.Record(weapon, n"ConstructedBeforeRegistration");
    this.Describe(built, fresh);
    weapon.AddComponent(fresh);
    this.m_added = true;
    this.Record(weapon, n"ReassembleAfterRegistration");
    this.m_status = "registered disabled; initialization unverified";
    // The entity now owns the registered handle (not necessarily component ownership).
    this.m_mesh = null;
    this.m_appearance = null;
  }

  protected cb func OnAfterAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    if !this.m_armed {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !this.Matches(weapon) {
      return;
    }
    if Equals(this.m_scope, n"observe") {
      this.Record(weapon, n"AfterAttachCandidate");
      return;
    }
    if !this.m_added || weapon.GetEntityID() != this.m_entityID {
      return;
    }
    let row = this.Record(weapon, n"AfterAttach");
    if Equals(this.m_scope, n"exact-nonpreview") {
      if IsDefined(row)
        && Equals(row.context, n"world")
        && row.exactItem
        && !row.previewFlag {
        this.m_status = "exact nonpreview candidate confirmed world after attach; no toggle issued";
      } else {
        this.m_status = "exact nonpreview candidate world context unconfirmed; no toggle issued";
      }
    } else {
      this.m_status = "after attach observed; no toggle issued";
    }
  }

  // Explicit observations after the native hook has returned; no engine writes.
  public func Inspect(weapon: ref<WeaponObject>, phase: CName) -> Bool {
    if !this.m_prepared || !this.Matches(weapon) {
      return false;
    }
    return IsDefined(this.Record(weapon, phase));
  }

  public func Status() -> String {
    return this.m_status;
  }

  public func Count() -> Int32 {
    return ArraySize(this.m_rows);
  }

  public func At(index: Int32) -> ref<IFAdditionProbeRow> {
    if index < 0 || index >= ArraySize(this.m_rows) {
      return null;
    }
    return this.m_rows[index];
  }

  public func Added() -> Bool {
    return this.m_added;
  }

  public func Disarm() -> Void {
    this.m_armed = false;
    if IsDefined(this.m_reassemble) {
      this.m_reassemble.Unregister();
    }
    if IsDefined(this.m_afterAttach) {
      this.m_afterAttach.Unregister();
    }
    if IsDefined(this.m_sessionEnd) {
      this.m_sessionEnd.Unregister();
    }
    this.m_reassemble = null;
    this.m_afterAttach = null;
    this.m_sessionEnd = null;
    this.m_mesh = null;
    this.m_appearance = null;
  }

  public func Clear() -> Void {
    this.Disarm();
    this.m_prepared = false;
    this.m_attempted = false;
    this.m_added = false;
    this.m_status = "idle";
    ArrayClear(this.m_rows);
  }

  protected cb func OnSessionEnd(evt: ref<GameSessionEvent>) -> Void {
    this.Clear();
  }
}

