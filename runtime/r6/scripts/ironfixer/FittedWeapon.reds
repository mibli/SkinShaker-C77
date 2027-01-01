module IronFixer

// [Temporary] GUI3. Only one operation may publish an extraction batch.
private enum FitPhase {
  Queued = 0,
  Loading = 1,
  Dispatched = 2,
}

// [Temporary] GUI3. A session retains attachment sources and runs one operation at a time.
// The preview and world can have different weapon objects for the same inventory item.
public class FittedAppearance extends IScriptable {
  private let sources: array<ref<FittedWeapon>>;
  private let active: ref<FittedWeapon>;
  private let item: ItemID;
  private let finish: TweakDBID;
  private let elapsed: Float;
  private let phase: FitPhase;

  // [Verified update] Keep one source per item and owner. Extraction replaces
  // the original provider stamps, even when a weapon is later drawn again.
  public func Request(item: ItemID, finish: TweakDBID, preview: Bool) -> Void {
    for source in this.sources {
      if source.IsSource(item, preview) {
        this.active = source;
        break;
      }
    }

    if !IsDefined(this.active) {
      this.active = new FittedWeapon();
      this.active.SetSource(item, preview);
      ArrayPush(this.sources, this.active);
    }

    this.item = item;
    this.finish = finish;
    this.elapsed = 0.0;
    this.phase = FitPhase.Queued;
  }

  // [Verified update] Report whether this operation still owns the extraction slot.
  public func Busy() -> Bool {
    return IsDefined(this.active);
  }

  // [Verified update] Return 1 to arm extraction, 2 while loading or settling,
  // 3 on completion or a negative error. A new request may start after completion.
  public func Advance(open: Bool, dt: Float) -> Int32 {
    let preview = this.active.IsPreview();
    let game = GetGameInstance();
    let owner: ref<GameObject> = GetPlayer(game);

    if preview {
      let players = GameInstance.GetPlayerSystem(game);
      owner = IsDefined(players) ? players.GetInventoryPuppet() : null;
    }

    let status: Int32;

    if NotEquals(this.phase, FitPhase.Dispatched) && NotEquals(open, preview) {
      status = -51;
    } else {
      if Equals(this.phase, FitPhase.Queued) {
        this.phase = FitPhase.Loading;
        status = this.active.Begin(owner, this.finish);
      } else {
        status = this.Continue(owner, preview);
      }
    }

    this.elapsed += dt;

    if status == 1 || status == 2 {
      if this.elapsed <= 10.0 {
        return status;
      }

      status = -50;
    }

    this.active.Release();
    this.active = null;
    return status;
  }

  private func Continue(owner: ref<GameObject>, preview: Bool) -> Int32 {
    let generation = SkinShakerWardrobeWatch();

    if generation == 0ul || !SkinShakerRequestContext(generation) {
      return -5;
    }

    if Equals(this.phase, FitPhase.Dispatched) {
      let settled = this.active.Settle(owner);
      return settled == 0 ? 2 : settled == 1 ? 3 : settled;
    }

    let prepared: ref<FittedAttachments>;
    let report: String;
    let status = this.active.Prepare(owner, prepared, report);

    if status == 0 {
      return 2;
    }

    let empty: ItemID;
    SkinShakerAssemblyEvidence(generation, owner.GetEntityID(), ItemID.GetTDBID(this.item),
      this.item, empty, "phase=GUI3Prepare alias=" + NameToString(this.active.Alias())
      + " preview=" + ToString(preview) + " code=" + ToString(status) + " " + report);

    if status != 1 {
      return status;
    }

    if !SkinShakerPublishAttachments(generation, this.active.Alias(), prepared) {
      return -38;
    }

    this.phase = FitPhase.Dispatched;
    this.active.Apply(owner);
    return 2;
  }
}

// [Temporary] GUI3. One weapon per item and owner. Preserve the original attachment
// providers across switches because extraction stamps every member with the body.
public class FittedWeapon extends IScriptable {
  private let preview: Bool;
  private let nue: Bool;
  private let bodyPath: ResRef;
  private let requested: ItemID;
  private let visual: ItemID;
  private let scopeID: ItemID;
  private let muzzleID: ItemID;
  private let samples: array<ref<PackageSample>>;
  private let root: ref<ResourceToken>;
  private let target: wref<WeaponObject>;
  private let scope: ResRef;
  private let scopeFinish: CName;
  private let muzzle: ResRef;
  private let muzzleFinish: CName;
  private let currentAlias: CName;
  private let nextAlias: CName;
  private let finish: CName;

  // [Temporary, Resource/Load] Register the four experimental aliases on an empty root.
  public static func Install(root: ref<entEntityTemplate>) -> Void {
    let nue = FittedWeapon.BodyPath(true);
    let grad = FittedWeapon.BodyPath(false);
    FittedWeapon.AddMapping(root, nue, n"if_axl7_fitted", n"neon2");
    FittedWeapon.AddMapping(root, nue, n"if_axl10b_silver", n"default");
    FittedWeapon.AddMapping(root, grad, n"if_axl6_scoped", n"neon1");
    FittedWeapon.AddMapping(root, grad, n"if_gui2_military", n"military1");
  }

  private static func BodyPath(nue: Bool) -> ResRef {
    return nue ? r"base\\weapons\\firearms\\handgun\\tsunami_nue\\w_handgun__tsunami_nue.app"
      : r"base\\weapons\\firearms\\rifle_sniper\\techtronika_grad\\w_rifle_sniper__techtronika_grad.app";
  }

  private static func AddMapping(root: ref<entEntityTemplate>, path: ResRef, alias: CName, finish: CName) -> Void {
    let entry: entTemplateAppearance;
    let reference: ResourceAsyncRef;
    ResourceAsyncRef.SetPath(reference, path);
    entry.name = alias;
    entry.appearanceName = finish;
    entry.appearanceResource = reference;
    ArrayPush(root.appearances, entry);
  }

  // [Temporary] Only these aliases may claim a detached batch during extraction.
  public static func IsAlias(alias: CName) -> Bool {
    return Equals(alias, n"if_axl7_fitted") || Equals(alias, n"if_axl10b_silver")
      || Equals(alias, n"if_axl6_scoped") || Equals(alias, n"if_gui2_military");
  }

  private static func Definition(alias: CName) -> CName {
    if Equals(alias, n"if_axl7_fitted") {
      return n"neon2";
    }

    if Equals(alias, n"if_axl10b_silver") {
      return n"default";
    }

    if Equals(alias, n"if_axl6_scoped") {
      return n"neon1";
    }

    return Equals(alias, n"if_gui2_military") ? n"military1" : n"None";
  }

  // [Temporary] Restrict the trial to the two tested weapon presets.
  public static func Supports(record: TweakDBID) -> Bool {
    return record == t"Items.Preset_Nue_Default" || record == t"Items.Preset_Grad_Military";
  }

  // [Verified update] Match the selected inventory instance to the mounted copy.
  private static func Mounted(owner: ref<GameObject>, item: ItemID) -> ref<WeaponObject> {
    if !IsDefined(owner) || !FittedWeapon.Supports(ItemID.GetTDBID(item)) {
      return null;
    }

    let ts = GameInstance.GetTransactionSystem(owner.GetGame());

    if !IsDefined(ts) {
      return null;
    }

    let weapon = ts.GetItemInSlot(owner, t"AttachmentSlots.WeaponRight") as WeaponObject;

    if !IsDefined(weapon) || !weapon.IsAttached() {
      return null;
    }

    let physical = weapon.GetItemID();

    if ItemID.GetTDBID(physical) != ItemID.GetTDBID(item) || ItemID.GetRngSeed(physical) != ItemID.GetRngSeed(item)
      || NotEquals(ItemID.GetStructure(physical), ItemID.GetStructure(item)) {
      return null;
    }

    let data: ref<gameItemData> = weapon.GetItemData();

    if !IsDefined(data) || data.HasTag(n"Quest") || !data.HasPartInSlot(t"AttachmentSlots.Scope")
      || !weapon.HasScope() {
      return null;
    }

    let needsMuzzle = ItemID.GetTDBID(item) == t"Items.Preset_Nue_Default";

    if NotEquals(data.HasPartInSlot(t"AttachmentSlots.PowerModule"), needsMuzzle) {
      return null;
    }

    return weapon;
  }

  private func Part(weapon: ref<WeaponObject>, slot: TweakDBID) -> ItemID {
    let part: InnerItemData;
    weapon.GetItemData().GetItemPart(part, slot);
    return InnerItemData.GetItemID(part);
  }

  private func Matches(weapon: ref<WeaponObject>) -> Bool {
    let target: ref<WeaponObject> = this.target;
    return IsDefined(weapon) && Equals(target, weapon)
      && this.Part(weapon, t"AttachmentSlots.Scope") == this.scopeID
      && (!this.nue || this.Part(weapon, t"AttachmentSlots.PowerModule") == this.muzzleID);
  }

  private func Fitted(weapon: ref<WeaponObject>, alias: CName) -> Bool {
    let barrel: ResRef;
    let optic: ResRef;
    let power: ResRef;
    let bodyLook: CName;
    let opticLook: CName;
    let powerLook: CName;
    let expected = FittedWeapon.Definition(alias);

    if !FittedWeapon.IsAlias(alias) || NotEquals(weapon.GetCurrentAppearanceName(), alias)
      || !MountedPart(weapon, n"Barrel", barrel, bodyLook) || NotEquals(bodyLook, expected)
      || !MountedPart(weapon, n"Scope", optic, opticLook) || NotEquals(opticLook, expected)
      || ResRef.GetHash(barrel) != ResRef.GetHash(this.bodyPath) || ResRef.GetHash(barrel) != ResRef.GetHash(optic) {
      return false;
    }

    return !this.nue || (MountedPart(weapon, n"Muzzle", power, powerLook)
      && Equals(powerLook, expected) && ResRef.GetHash(barrel) == ResRef.GetHash(power));
  }

  // [Verified update] Associate the source with the owned item and its mount context.
  public func SetSource(item: ItemID, preview: Bool) -> Void {
    this.requested = item;
    this.preview = preview;
  }

  // [Verified update] Match the original item and the owner of the source stamps.
  public func IsSource(item: ItemID, preview: Bool) -> Bool {
    return this.requested == item && Equals(this.preview, preview);
  }

  // [Verified update] Identify the owner of the current operation.
  public func IsPreview() -> Bool {
    return this.preview;
  }

  // [Temporary] Translate the selected finish into a private, unowned visual item.
  private static func VisualRecord(finish: TweakDBID) -> TweakDBID {
    if finish == t"Items.Preset_Grad_Neon" {
      return t"Items.IF_AXL6_Grad";
    }

    if finish == t"Items.Preset_Grad_Military" {
      return t"Items.IF_GUI2_Grad_Military";
    }

    if finish == t"Items.Preset_Nue_Neon" {
      return t"Items.IF_AXL7_Nue";
    }

    return finish == t"Items.Preset_Nue_Default" ? t"Items.IF_AXL10b_Nue_Default" : t"";
  }

  // [Verified update] Request detached resources. Returns 1 for loading, 3 if
  // already mounted, or a negative refusal without changing the weapon.
  public func Begin(owner: ref<GameObject>, selected: TweakDBID) -> Int32 {
    let weapon = FittedWeapon.Mounted(owner, this.requested);

    if !IsDefined(weapon) {
      return -7;
    }

    this.currentAlias = weapon.GetCurrentAppearanceName();
    let transaction = GameInstance.GetTransactionSystem(owner.GetGame());

    if NotEquals(transaction.GetItemAppearance(owner, weapon.GetItemID()), this.currentAlias) {
      return -46;
    }

    this.nue = ItemID.GetTDBID(this.requested) == t"Items.Preset_Nue_Default";
    this.bodyPath = FittedWeapon.BodyPath(this.nue);
    let recordID = FittedWeapon.VisualRecord(selected);
    let record = TweakDBInterface.GetWeaponItemRecord(recordID);
    this.visual = ItemID.FromTDBID(recordID);
    let family = this.nue ? n"Preset_Nue_Default" : n"Preset_Grad_Default";

    if !IsDefined(record) || !ItemID.IsValid(this.visual) || NotEquals(record.EntityName(), n"weapon_root")
      || NotEquals(record.AppearanceResourceName(), family) || !FittedWeapon.IsAlias(record.AppearanceName()) {
      return -9;
    }

    this.nextAlias = record.AppearanceName();
    this.finish = FittedWeapon.Definition(this.nextAlias);

    if Equals(this.currentAlias, n"None") {
      if !MountedPart(weapon, n"Scope", this.scope, this.scopeFinish) || !this.StockBarrel(weapon) {
        return -28;
      }

      if this.nue {
        if !MountedPart(weapon, n"Muzzle", this.muzzle, this.muzzleFinish) {
          return -28;
        }

        this.muzzleID = this.Part(weapon, t"AttachmentSlots.PowerModule");
      }

      this.target = weapon;
      this.scopeID = this.Part(weapon, t"AttachmentSlots.Scope");
    } else {
      if !this.Matches(weapon) || !this.Fitted(weapon, this.currentAlias) {
        return -40;
      }
    }

    if Equals(this.currentAlias, this.nextAlias) {
      return 3;
    }

    let body = new PackageSample();
    let optic = new PackageSample();
    this.root = GameInstance.GetResourceDepot().LoadResource(r"base\\weapons\\weapon_root.ent");
    body.Begin(this.bodyPath, this.finish, n"None");
    optic.Begin(this.scope, this.scopeFinish, n"Scope");
    this.samples = [body, optic];

    if this.nue {
      let power = new PackageSample();
      power.Begin(this.muzzle, this.muzzleFinish, n"Power Module");
      ArrayPush(this.samples, power);
    }

    return 1;
  }

  // [Verified update] Release pending resources while retaining source stamps.
  public func Release() -> Void {
    ArrayClear(this.samples);
    this.root = null;
  }

  // [Verified update] Return 0 while pending, 1 with a validated batch or a negative refusal.
  public func Prepare(owner: ref<GameObject>, out prepared: ref<FittedAttachments>, out report: String) -> Int32 {
    let weapon = FittedWeapon.Mounted(owner, this.requested);

    if !this.Matches(weapon) || NotEquals(weapon.GetCurrentAppearanceName(), this.currentAlias)
      || ArraySize(this.samples) != (this.nue ? 3 : 2) {
      return -32;
    }

    let combined = NotEquals(this.currentAlias, n"None");
    let ts = GameInstance.GetTransactionSystem(owner.GetGame());

    if !IsDefined(this.root) || this.root.IsFailed() {
      return -21;
    }

    if !this.root.IsLoaded() {
      return 0;
    }

    let template = this.root.GetResource() as entEntityTemplate;

    if !IsDefined(template) || ResRef.GetHash(template.path) != ResRef.GetHash(weapon.GetTemplatePath())
      {
      return -24;
    }

    let matches = 0;

    for mapped in template.appearances {
      if Equals(mapped.name, this.nextAlias) {
        if NotEquals(mapped.appearanceName, this.finish)
          || ResourceAsyncRef.GetHash(mapped.appearanceResource) != ResRef.GetHash(this.bodyPath) {
          return -25;
        }

        matches += 1;
      }
    }

    if matches != 1 {
      return -25;
    }

    let pending = false;

    for sample in this.samples {
      let details: String;
      let status = sample.Read(details);

      if status < 0 {
        report = details;
        return status;
      }

      pending = pending || status == 0;
    }

    if pending {
      return 0;
    }

    let player = GetPlayer(owner.GetGame());

    if !IsDefined(player) || ts.GetItemQuantity(player, this.visual) != 0
      || this.preview && ts.GetItemQuantity(owner, this.visual) != 0 {
      return -15;
    }

    if NotEquals(ts.GetItemAppearance(owner, weapon.GetItemID()), this.currentAlias)
      || combined && !this.Fitted(weapon, this.currentAlias)
      || !combined && !this.StockBarrel(weapon) {
      return -46;
    }

    let index = 1;

    while index < ArraySize(this.samples) {
      if !this.samples[index].MatchesMounted(weapon, combined) {
        report = "attachment=" + ToString(index) + " combined=" + ToString(combined);
        return -33;
      }

      index += 1;
    }

    prepared = new FittedAttachments();
    return prepared.Prepare(weapon, this.samples, this.bodyPath, this.finish, this.preview, report) ? 1 : -34;
  }

  // [Verified update] Identify the exact extraction that may claim this batch.
  public func Alias() -> CName {
    return this.nextAlias;
  }

  // [Verified update] Dispatch immediately after publishing the detached batch.
  public func Apply(owner: ref<GameObject>) -> Void {
    let weapon: ref<WeaponObject> = this.target;
    GameInstance.GetTransactionSystem(owner.GetGame()).ChangeItemAppearanceByItemID(owner, weapon.GetItemID(), this.visual);
  }

  // [Verified update] Confirm mounted parts and replay the Nue rail once.
  public func Settle(owner: ref<GameObject>) -> Int32 {
    let weapon = FittedWeapon.Mounted(owner, this.requested);

    if !this.Matches(weapon) {
      return -44;
    }

    if !this.Fitted(weapon, this.nextAlias)
      || NotEquals(GameInstance.GetTransactionSystem(owner.GetGame()).GetItemAppearance(owner, weapon.GetItemID()), this.nextAlias) {
      return 0;
    }

    // The Nue has a scope-driven rail. The Grad scope uses imported animation data.
    if !this.nue {
      return 1;
    }

    let report: String;
    return ReplayScopeData(weapon, report);
  }

  private func StockBarrel(weapon: ref<WeaponObject>) -> Bool {
    let expected = this.nue ? n"default" : n"military1";
    let whole = 0;
    let installed = 0;

    for component in weapon.GetComponents() {
      if IsDefined(component) && Equals(component.GetName(), n"Barrel") {
        let provider = ResRef.GetHash(component.appearancePath);

        if provider == 0ul || NotEquals(component.appearanceName, expected) || !component.IsEnabled() {
          return false;
        }

        if provider == ResRef.GetHash(this.bodyPath) {
          whole += 1;
        } else {
          installed += 1;
        }
      }
    }

    return installed == 1 && whole == (this.preview ? 1 : 0);
  }
}
