
// Save only scalar descriptors; resource tokens and typed CRUIDs are rebuilt
// on each session. Version changes invalidate old reconstruction recipes.
public class SSStoredWeaponMesh extends IScriptable {
  public persistent let componentName: CName;
  public persistent let meshHash: Uint64;
  public persistent let meshLook: CName;
  public persistent let nameBytes: array<Uint8>;
  public persistent let lookBytes: array<Uint8>;
}

public class SSStoredWeaponDecal extends IScriptable {
  public persistent let componentName: CName;
  public persistent let meshHash: Uint64;
  public persistent let meshLook: CName;
  public persistent let componentHash: Uint64;
  public persistent let appearanceHash: Uint64;
  public persistent let appearanceName: CName;
  public persistent let chunkMask: Uint64;
  public persistent let skinBind: CName;
  public persistent let parentBind: CName;
  // Default false preserves the original Appearance-mode recipes in existing saves.
  public persistent let alwaysVisible: Bool;
  public persistent let marker: CName;
  public persistent let nameBytes: array<Uint8>;
}

public class SSStoredWeaponFinish extends IScriptable {
  public persistent let version: Int32;
  public persistent let item: ItemID;
  public persistent let variant: TweakDBID;
  public persistent let mapBytes: array<Uint8>;
  public persistent let geometry: array<ref<SSStoredWeaponMesh>>;
  public persistent let decals: array<ref<SSStoredWeaponDecal>>;
  public persistent let composition: Bool;
  public persistent let hidden: array<ref<SSStoredWeaponMesh>>;
}

public class SSStoredWeaponResources extends IScriptable {
  public let recipe: ref<SSStoredWeaponDecal>;
  public let mesh: ref<ResourceToken>;
  public let appearance: ref<ResourceToken>;
  public let attempts: Int32;
}

// Cosmetic weapon preferences keyed by the original full weapon ItemID.
// Separate from scope preferences so moving an attachment does not change the gun.
// No new item record is installed.
public class SSRuntimeWeaponSystem extends ScriptableSystem {
  private persistent let m_weapons: array<ItemID>;
  private persistent let m_looks: array<CName>;
  private persistent let m_variants: array<TweakDBID>;
  // Explicit one-item persistence experiment; never populated by normal play.
  private persistent let m_dexProbeStored: Bool;
  private persistent let m_dexProbeItem: ItemID;
  // Diagnostic control: only the CRUID persistence flag is disabled. Do not
  // use this build to test whether a save can restore the component ID.
  private let m_dexProbeID: CRUID;
  // A bounded session cache of engine-resolved component appearances.
  // Never contains entities, resource handles or inventory objects.
  private let m_resolvedVariants: array<TweakDBID>;
  private let m_resolvedMaps: array<String>;
  private persistent let m_equippedFinishes: array<ref<SSStoredWeaponFinish>>;
  private let m_restorePlans: array<ref<SSStoredWeaponFinish>>;
  private let m_restoreResources: array<ref<SSStoredWeaponResources>>;
  private let m_restoreExtract: ref<CallbackSystemHandler>;
  private let m_restoreAttach: ref<CallbackSystemHandler>;
  private let m_restored: Bool;
  private let m_interventionEnabled: Bool;
  // session-only, defaults off
  private let m_luaSessionClaimed: Bool;

  // Non-persistent handshake: Lua can survive a quickload, this system cannot.
  public func ClaimRuntimeSession() -> Bool {
    if this.m_luaSessionClaimed {
      return false;
    }
    this.m_luaSessionClaimed = true;
    return true;
  }

  private func OnRestored(saveVersion: Int32, gameVersion: Int32) -> Void {
    this.m_restored = false;
    if this.m_interventionEnabled {
      this.RestoreEquippedFinishes();
    }
  }

  // Session/Start occurs before persisted fields are necessarily loaded.
  // Set policy there, let OnRestored or Session/Ready restore actual recipes.
  public func SetInterventionPolicy(enabled: Bool) -> Void {
    if this.m_interventionEnabled
      && enabled
      || !this.m_interventionEnabled && !enabled {
      return;
    }
    this.m_interventionEnabled = enabled;
    this.m_restored = false;
    if !enabled {
      this.StopSavedAssembly();
    }
  }

  public func SetInterventionEnabled(enabled: Bool) -> Void {
    this.SetInterventionPolicy(enabled);
    if enabled {
      this.RestoreEquippedFinishes();
    }
  }

  private func OnDetach() -> Void {
    this.StopSavedAssembly();
  }

  public func SavedFinishCount() -> Int32 {
    return ArraySize(this.m_equippedFinishes);
  }

  public func SavedRestoreCount() -> Int32 {
    return ArraySize(this.m_restorePlans);
  }

  public func SavedFinish(item: ItemID) -> ref<SSStoredWeaponFinish> {
    let finish: ref<SSStoredWeaponFinish>;
    for finish in this.m_equippedFinishes {
      if IsDefined(finish)
        && finish.version == 1
        && this.SameInstance(item, finish.item)
        && this.Variant(item) == finish.variant {
        return finish;
      }
    }
    return null;
  }

  public func SavedVariant(variant: TweakDBID) -> ref<SSStoredWeaponFinish> {
    let finish: ref<SSStoredWeaponFinish>;
    for finish in this.m_equippedFinishes {
      if IsDefined(finish)
        && finish.version == 1
        && finish.variant == variant
        && this.Variant(finish.item) == variant {
        return finish;
      }
    }
    return null;
  }

  public func StoreEquippedFinish(finish: ref<SSStoredWeaponFinish>) -> Bool {
    if !IsDefined(finish)
      || finish.version != 1
      || !ItemID.IsValid(finish.item)
      || !TDBID.IsValid(finish.variant)
      || this.Variant(finish.item) != finish.variant
      || ArraySize(finish.mapBytes) == 0
      || ArraySize(finish.mapBytes) > 65536
      || ArraySize(finish.geometry) == 0
      || ArraySize(finish.geometry) > 128
      || ArraySize(finish.decals) > 32
      || ArraySize(finish.hidden) > 128 {
      return false;
    }
    this.DropEquippedFinish(finish.item);
    if ArraySize(this.m_equippedFinishes) >= 3 {
      return false;
    }
    ArrayPush(this.m_equippedFinishes, finish);
    return true;
  }

  public func PruneEquippedFinishes(items: array<ItemID>) -> Void {
    let i = ArraySize(this.m_equippedFinishes) - 1;
    let item: ItemID;
    let found: Bool;
    while i >= 0 {
      found = false;
      if IsDefined(this.m_equippedFinishes[i]) {
        for item in items {
          if this.SameInstance(item, this.m_equippedFinishes[i].item) {
            found = true;
          }
        }
        if !found {
          this.ReleaseSavedAssembly(this.m_equippedFinishes[i].item);
        }
      }
      if !found {
        ArrayErase(this.m_equippedFinishes, i);
      }
      i -= 1;
    }
  }

  private func DropEquippedFinish(item: ItemID) -> Void {
    let i = ArraySize(this.m_equippedFinishes) - 1;
    while i >= 0 {
      if !IsDefined(this.m_equippedFinishes[i])
        || this.SameInstance(item, this.m_equippedFinishes[i].item) {
        ArrayErase(this.m_equippedFinishes, i);
      }
      i -= 1;
    }
    this.ReleaseSavedAssembly(item);
  }

  // Accept the exact class/binding/transform shape from the successful
  // extraction experiment. Other shapes stay on the preview fallback.
  public func SavedDecalRejection(mesh: ref<entSkinnedMeshComponent>, hash: Uint64, appHash: Uint64) -> String {
    return IronFixerAssembly.RecipeRejection(mesh, hash, appHash);
  }

  public func CaptureSavedDecal(mesh: ref<entSkinnedMeshComponent>, hash: Uint64, appHash: Uint64) -> ref<SSStoredWeaponDecal> {
    if StrLen(this.SavedDecalRejection(mesh, hash, appHash)) > 0 {
      return null;
    }
    let skin = mesh.skinning as entSkinningBinding;
    let parent = mesh.parentTransform as entHardTransformBinding;
    let recipe = new SSStoredWeaponDecal();
    recipe.componentName = mesh.GetName();
    recipe.meshHash = hash;
    recipe.meshLook = mesh.meshAppearance;
    recipe.componentHash = CRUIDToHash(mesh.id);
    recipe.appearanceHash = appHash;
    recipe.appearanceName = mesh.appearanceName;
    recipe.chunkMask = mesh.chunkMask;
    recipe.skinBind = (IsDefined(skin) ? skin.bindName : n"");
    recipe.parentBind = parent.bindName;
    recipe.alwaysVisible = Equals(mesh.LODMode, entMeshComponentLODMode.AlwaysVisible);
    return recipe;
  }

  public func StopSavedAssembly() -> Void {
    if IsDefined(this.m_restoreExtract) {
      this.m_restoreExtract.Unregister();
    }
    if IsDefined(this.m_restoreAttach) {
      this.m_restoreAttach.Unregister();
    }
    this.m_restoreExtract = null;
    this.m_restoreAttach = null;
    ArrayClear(this.m_restorePlans);
    ArrayClear(this.m_restoreResources);
  }

  // Both a freshly selected finish and a loaded save use the same
  // request-scoped extraction plan. Keep existing plans for other items.
  private func EnsureSavedCallbacks() -> Bool {
    if IsDefined(this.m_restoreExtract)
      && this.m_restoreExtract.IsRegistered()
      && IsDefined(this.m_restoreAttach)
      && this.m_restoreAttach.IsRegistered() {
      return true;
    }
    let callbacks = GameInstance.GetCallbackSystem();
    if !IsDefined(callbacks) {
      return false;
    }
    if IsDefined(this.m_restoreExtract) {
      this.m_restoreExtract.Unregister();
    }
    if IsDefined(this.m_restoreAttach) {
      this.m_restoreAttach.Unregister();
    }
    this.m_restoreExtract = callbacks.RegisterCallback(n"Entity/Extract", this, n"OnSavedExtract");
    this.m_restoreAttach = callbacks
      .RegisterCallback(n"Entity/AfterAttach", this, n"OnSavedAttach")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    return IsDefined(this.m_restoreExtract)
      && this.m_restoreExtract.IsRegistered()
      && IsDefined(this.m_restoreAttach)
      && this.m_restoreAttach.IsRegistered();
  }

  private func ArmStoredFinish(finish: ref<SSStoredWeaponFinish>) -> Bool {
    if !this.m_interventionEnabled {
      return false;
    }
    if !IsDefined(finish)
      || finish.version != 1
      || ArraySize(finish.mapBytes) == 0
      || ArraySize(finish.mapBytes) > 65536
      || ArraySize(finish.decals) > 32
      || ArraySize(finish.hidden) > 128
      || ArraySize(finish.geometry) > 128
      || !TDBID.IsValid(finish.variant)
      || this.Variant(finish.item) != finish.variant
      || !IsDefined(TweakDBInterface.GetRecord(finish.variant)) {
      return false;
    }
    this.ReleaseSavedAssembly(finish.item);
    if ArraySize(this.m_restorePlans) >= 3 {
      return false;
    }
    let depot = GameInstance.GetResourceDepot();
    if ArraySize(finish.decals)
      > 0
      && (!IsDefined(depot) || !this.EnsureSavedCallbacks()) {
      return false;
    }
    let recipe: ref<SSStoredWeaponDecal>;
    let resources: ref<SSStoredWeaponResources>;
    ArrayPush(this.m_restorePlans, finish);
    for recipe in finish.decals {
      if !IsDefined(recipe)
        || recipe.componentHash == Cast<Uint64>(0u)
        || recipe.meshHash == Cast<Uint64>(0u)
        || recipe.appearanceHash == Cast<Uint64>(0u) {
        this.ReleaseSavedAssembly(finish.item);
        return false;
      }
      resources = new SSStoredWeaponResources();
      resources.recipe = recipe;
      resources.mesh = depot.LoadResource(ResRef.FromHash(recipe.meshHash));
      resources.appearance = depot.LoadResource(ResRef.FromHash(recipe.appearanceHash));
      if !IsDefined(resources.mesh) || !IsDefined(resources.appearance) {
        this.ReleaseSavedAssembly(finish.item);
        return false;
      }
      ArrayPush(this.m_restoreResources, resources);
    }
    return true;
  }

  public func ArmSavedAssembly(item: ItemID) -> Bool {
    let finish = this.SavedFinish(item);
    return IsDefined(finish) && this.ArmStoredFinish(finish);
  }

  public func RestoreEquippedFinishes() -> Void {
    if !this.m_interventionEnabled || this.m_restored {
      return;
    }
    let callbacks = GameInstance.GetCallbackSystem();
    if !IsDefined(callbacks) {
      return;
    }
    this.m_restored = true;
    this.StopSavedAssembly();
    let finish: ref<SSStoredWeaponFinish>;
    for finish in this.m_equippedFinishes {
      this.ArmStoredFinish(finish);
    }
  }

  public func IsSavedAssembly(item: ItemID) -> Bool {
    let finish: ref<SSStoredWeaponFinish>;
    for finish in this.m_restorePlans {
      if this.SameInstance(item, finish.item)
        && this.Variant(item) == finish.variant {
        return true;
      }
    }
    return false;
  }

  public func SavedAssemblyReady(item: ItemID) -> Bool {
    if !this.IsSavedAssembly(item)
      || !IsDefined(this.m_restoreExtract)
      || !this.m_restoreExtract.IsRegistered() {
      return false;
    }
    let finish = this.SavedFinish(item);
    if !IsDefined(finish) || ArraySize(finish.decals) == 0 {
      return false;
    }
    let recipe: ref<SSStoredWeaponDecal>;
    let resource: ref<SSStoredWeaponResources>;
    let ready: Bool;
    for recipe in finish.decals {
      ready = false;
      for resource in this.m_restoreResources {
        if Equals(resource.recipe, recipe)
          && resource.attempts < 64
          && IsDefined(resource.mesh)
          && resource.mesh.IsLoaded()
          && IsDefined(resource.appearance)
          && resource.appearance.IsLoaded()
          && !this.SavedRecipeAmbiguous(recipe) {
          ready = true;
        }
      }
      if !ready {
        return false;
      }
    }
    return true;
  }

  // A missed/late assembly may fall back to the existing resolver.
  public func ReleaseSavedAssembly(item: ItemID) -> Void {
    let i = ArraySize(this.m_restorePlans) - 1;
    let j: Int32;
    let recipe: ref<SSStoredWeaponDecal>;
    while i >= 0 {
      if this.SameInstance(item, this.m_restorePlans[i].item) {
        // Release only tokens belonging to this plan. Repeated selections
        // must not accumulate stale resources or disarm another weapon.
        for recipe in this.m_restorePlans[i].decals {
          j = ArraySize(this.m_restoreResources) - 1;
          while j >= 0 {
            if Equals(this.m_restoreResources[j].recipe, recipe) {
              ArrayErase(this.m_restoreResources, j);
            }
            j -= 1;
          }
        }
        ArrayErase(this.m_restorePlans, i);
      }
      i -= 1;
    }
  }

  private func SavedRecipeActive(recipe: ref<SSStoredWeaponDecal>) -> Bool {
    let finish: ref<SSStoredWeaponFinish>;
    let candidate: ref<SSStoredWeaponDecal>;
    for finish in this.m_restorePlans {
      if this.Variant(finish.item) == finish.variant {
        for candidate in finish.decals {
          if Equals(candidate, recipe) {
            return true;
          }
        }
      }
    }
    return false;
  }

  private func SavedRecipeAmbiguous(recipe: ref<SSStoredWeaponDecal>) -> Bool {
    let resource: ref<SSStoredWeaponResources>;
    for resource in this.m_restoreResources {
      let other = resource.recipe;
      if IsDefined(other)
        && this.SavedRecipeActive(other)
        && Equals(other.marker, recipe.marker)
        && Equals(other.componentName, recipe.componentName)
        && (other.componentHash
          != recipe.componentHash
          || other.meshHash != recipe.meshHash
          || other.appearanceHash != recipe.appearanceHash
          || other.chunkMask != recipe.chunkMask
          || (other.alwaysVisible
            && !recipe.alwaysVisible
            || !other.alwaysVisible && recipe.alwaysVisible)
          || !Equals(other.meshLook, recipe.meshLook)
          || !Equals(other.appearanceName, recipe.appearanceName)
          || !Equals(other.skinBind, recipe.skinBind)
          || !Equals(other.parentBind, recipe.parentBind)) {
        return true;
      }
    }
    return false;
  }

  private func SavedParentRequired(recipe: ref<SSStoredWeaponDecal>) -> Bool {
    let finish: ref<SSStoredWeaponFinish>;
    let candidate: ref<SSStoredWeaponDecal>;
    let owned: Bool;
    for finish in this.m_restorePlans {
      owned = false;
      for candidate in finish.decals {
        if Equals(candidate, recipe) {
          owned = true;
          break;
        }
      }
      if owned {
        for candidate in finish.decals {
          if IsDefined(candidate)
            && Equals(candidate.componentName, recipe.parentBind) {
            return true;
          }
        }
      }
    }
    return false;
  }

  private func AddSavedGroup(
    group: ref<EntityBuilderAppearanceWrapper>,
    out handled: array<ref<SSStoredWeaponDecal>>
  ) -> Bool {
    if !IsDefined(group) {
      return false;
    }
    let added = false;
    let components = group.GetComponents();
    let resource: ref<SSStoredWeaponResources>;
    let c: ref<IComponent>;
    let marker: Bool;
    let exists: Bool;
    let parentReady: Bool;
    let mesh: ref<entSkinnedMeshComponent>;
    let alreadyHandled: Bool;
    let prior: ref<SSStoredWeaponDecal>;
    for resource in this.m_restoreResources {
      let recipe = resource.recipe;
      alreadyHandled = false;
      for prior in handled {
        if Equals(prior, recipe) {
          alreadyHandled = true;
          break;
        }
      }
      if !alreadyHandled
        && resource.attempts < 64
        && this.SavedRecipeActive(recipe)
        && !this.SavedRecipeAmbiguous(recipe)
        && IsDefined(resource.mesh)
        && resource.mesh.IsLoaded()
        && IsDefined(resource.appearance)
        && resource.appearance.IsLoaded() {
        marker = false;
        exists = false;
        parentReady = !this.SavedParentRequired(recipe);
        for c in components {
          if IsDefined(c) {
            if Equals(c.GetName(), recipe.marker) {
              marker = true;
            }
            if Equals(c.GetName(), recipe.componentName) {
              exists = true;
            }
            if Equals(c.GetName(), recipe.parentBind) {
              parentReady = true;
            }
          }
        }
        if marker && !exists && parentReady {
          mesh = IronFixerAssembly
            .BuildComponent(
              recipe.componentName,
              recipe.componentHash,
              recipe.meshHash,
              recipe.appearanceName,
              recipe.meshLook,
              recipe.chunkMask,
              recipe.alwaysVisible,
              recipe.skinBind,
              recipe.parentBind,
              resource.mesh,
              resource.appearance
            );
          group.AddComponent(mesh);
          ArrayPush(components, mesh);
          resource.attempts += 1;
          ArrayPush(handled, recipe);
          added = true;
        }
      }
    }
    return added;
  }

  protected cb func OnSavedExtract(evt: ref<EntityBuilderEvent>) -> Void {
    let builder = evt.GetEntityBuilder();
    if !IsDefined(builder) {
      return;
    }
    let handled: array<ref<SSStoredWeaponDecal>>;
    if builder.HasCustomAppearances() {
      let group: ref<EntityBuilderAppearanceWrapper>;
      for group in builder.GetCustomAppearances() {
        this.AddSavedGroup(group, handled);
      }
    }
    if builder.HasAppearance() {
      this.AddSavedGroup(builder.GetAppearance(), handled);
    }
  }

  protected cb func OnSavedAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) {
      return;
    }
    let finish: ref<SSStoredWeaponFinish>;
    let recipe: ref<SSStoredWeaponDecal>;
    let c: ref<IComponent>;
    for finish in this.m_restorePlans {
      if this.SameInstance(weapon.GetItemID(), finish.item)
        && this.Variant(finish.item) == finish.variant {
        for recipe in finish.decals {
          for c in weapon.GetComponents() {
            let decal = c as entSkinnedMeshComponent;
            if IsDefined(decal)
              && Equals(decal.GetName(), recipe.componentName)
              && CRUIDToHash(decal.id) == recipe.componentHash {
              // Full compositions become visible together in the exact-item Lua reconciler.
              if !finish.composition {
                c.Toggle(true);
              }
              let resource: ref<SSStoredWeaponResources>;
              for resource in this.m_restoreResources {
                if Equals(resource.recipe, recipe) {
                  resource.attempts = 0;
                }
              }
            }
          }
        }
      }
    }
  }

  public static func Get() -> ref<SSRuntimeWeaponSystem> {
    return GameInstance
      .GetScriptableSystemsContainer(GetGameInstance())
      .Get(n"SSRuntimeWeaponSystem") as SSRuntimeWeaponSystem;
  }

  // Reassembled copies can compare unequal as full ItemID values despite
  // sharing the same record and combined inventory instance hash.
  private func SameInstance(a: ItemID, b: ItemID) -> Bool {
    return ItemID.IsValid(a)
      && ItemID.IsValid(b)
      && ItemID.GetTDBID(a) == ItemID.GetTDBID(b)
      && ItemID.GetCombinedHash(a) == ItemID.GetCombinedHash(b);
  }

  private func Find(id: ItemID) -> Int32 {
    let i: Int32 = ArraySize(this.m_weapons) - 1;
    while i >= 0 {
      if this.SameInstance(this.m_weapons[i], id) {
        return i;
      }
      i -= 1;
    }
    return -1;
  }

  public func HasPreferences() -> Bool {
    return ArraySize(this.m_weapons) > 0;
  }

  public func Remember(id: ItemID, look: CName, variant: TweakDBID) -> Bool {
    if !ItemID.IsValid(id) || Equals(look, n"") || !TDBID.IsValid(variant) {
      return false;
    }
    // Remove any duplicate historical entries for this exact instance.
    this.Forget(id);
    ArrayPush(this.m_weapons, id);
    ArrayPush(this.m_looks, look);
    ArrayPush(this.m_variants, variant);
    return true;
  }

  public func Variant(id: ItemID) -> TweakDBID {
    let i = this.Find(id);
    if i >= 0 {
      return this.m_variants[i];
    }
    return t"";
  }

  public func Look(id: ItemID) -> CName {
    let i = this.Find(id);
    if i >= 0 && IsDefined(TweakDBInterface.GetRecord(this.m_variants[i])) {
      return this.m_looks[i];
    }
    return n"";
  }

  public func LookName(id: ItemID) -> String {
    let look = this.Look(id);
    return Equals(look, n"") ? "" : NameToString(look);
  }

  public func VariantName(id: ItemID) -> String {
    return SSRecordNames.Of(this.Variant(id));
  }

  public func StoreDexProbeID(item: ItemID, componentID: CRUID) -> Bool {
    let i = this.Find(item);
    if i < 0 {
      return false;
    }
    if this.m_variants[i] != t"Items.SCP_Preset_Liberty_Default__dex" {
      return false;
    }
    this.m_dexProbeItem = this.m_weapons[i];
    this.m_dexProbeID = componentID;
    this.m_dexProbeStored = true;
    return true;
  }

  public func HasDexProbeID(item: ItemID) -> Bool {
    return this.m_dexProbeStored
      && this.SameInstance(this.m_dexProbeItem, item)
      && this.Variant(item) == t"Items.SCP_Preset_Liberty_Default__dex";
  }

  public func ApplyDexProbeID(item: ItemID, assembler: ref<SSWeaponDecalAssembler>) -> Bool {
    if !this.HasDexProbeID(item) || !IsDefined(assembler) {
      return false;
    }
    return assembler.SetFreshDexID(this.m_dexProbeID);
  }

  public func ClearDexProbeID() -> Void {
    // The validity bit gates the fixed-size probe. No default CRUID local.
    this.m_dexProbeStored = false;
  }

  public func ResolvedMap(variant: TweakDBID) -> String {
    let i: Int32 = 0;
    while i < ArraySize(this.m_resolvedVariants) {
      if this.m_resolvedVariants[i] == variant {
        return this.m_resolvedMaps[i];
      }
      i += 1;
    }
    return "";
  }

  public func StoreResolvedMap(variant: TweakDBID, map: String) -> Bool {
    if !TDBID.IsValid(variant) || StrLen(map) == 0 || StrLen(map) > 65536 {
      return false;
    }
    let i: Int32 = 0;
    while i < ArraySize(this.m_resolvedVariants) {
      if this.m_resolvedVariants[i] == variant {
        this.m_resolvedMaps[i] = map;
        return true;
      }
      i += 1;
    }
    if ArraySize(this.m_resolvedVariants) >= 128 {
      ArrayErase(this.m_resolvedVariants, 0);
      ArrayErase(this.m_resolvedMaps, 0);
    }
    ArrayPush(this.m_resolvedVariants, variant);
    ArrayPush(this.m_resolvedMaps, map);
    return true;
  }

  public func Forget(id: ItemID) -> Void {
    this.DropEquippedFinish(id);
    if this.m_dexProbeStored && this.SameInstance(this.m_dexProbeItem, id) {
      this.ClearDexProbeID();
    }
    let i = this.Find(id);
    while i >= 0 {
      ArrayErase(this.m_weapons, i);
      ArrayErase(this.m_looks, i);
      ArrayErase(this.m_variants, i);
      i = this.Find(id);
    }
  }
}

