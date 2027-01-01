module IronFixer

// [Temporary] GUI3. Only one operation may publish an extraction batch.
private enum FitPhase {
  Queued = 0,
  Loading = 1,
  Dispatched = 2,
  Holstered = 3,
}

// [Temporary] GUI8b. Each owner retains its attachment sources and advances one operation.
public class FittedAppearance extends IScriptable {
  private let sources: array<ref<FittedWeapon>>;
  private let active: ref<FittedWeapon>;
  private let item: ItemID;
  private let finish: TweakDBID;
  private let elapsed: Float;
  private let phase: FitPhase;
  private let redraw: ItemID;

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

  // [Verified update] Return the item awaiting a draw after an instant holster.
  public func PendingDraw() -> ItemID {
    return this.redraw;
  }

  // [Verified update] Validate the fitted world weapon while it is still in hand.
  // The preview and world can have different items, even in the same inventory.
  public func HolsterForReset(item: ItemID) -> Void {
    if this.Busy() || ItemID.IsValid(this.redraw) {
      return;
    }

    let player = GetPlayer(GetGameInstance());
    let data = IsDefined(player) ? EquipmentSystem.GetData(player) : null;

    if !IsDefined(data) || data.GetSlotActiveWeapon() != item {
      return;
    }

    for source in this.sources {
      if source.IsSource(item, false) && source.Begin(player, t"") == 1 {
        this.QueueHolster(item);
        return;
      }
    }
  }

  private func QueueHolster(item: ItemID) -> Void {
    let player = GetPlayer(GetGameInstance());
    let equipment = EquipmentSystem.GetInstance(player);

    if !IsDefined(equipment) || ItemID.IsValid(this.redraw) {
      return;
    }

    let holster = new EquipmentSystemWeaponManipulationRequest();
    holster.owner = player;
    holster.requestType = EquipmentManipulationAction.UnequipWeapon;
    holster.equipAnimType = gameEquipAnimationType.Instant;
    this.redraw = item;
    equipment.QueueRequest(holster);
  }

  // [Temporary] GUI7. [Verified update] Consume a pending redraw once the world
  // equipment state and slot agree. Return 1 to arm a stock rebuild, 5 on draw,
  // 4 while awaiting a notification, or 0 to reconcile the current slot.
  public func ResumeDraw(mounted: ItemID, rightHandClear: Bool, reset: Bool) -> Int32 {
    if !ItemID.IsValid(this.redraw) {
      return 0;
    }

    let empty: ItemID;

    if ItemID.IsValid(mounted) && mounted != this.redraw {
      this.redraw = empty;
      return 0;
    }

    if !rightHandClear {
      return 4;
    }

    let item = this.redraw;
    this.redraw = empty;
    let player = GetPlayer(GetGameInstance());
    let equipment = IsDefined(player) ? EquipmentSystem.GetInstance(player) : null;
    let transaction = GameInstance.GetTransactionSystem(GetGameInstance());

    if !IsDefined(equipment) || !IsDefined(transaction) || !equipment.IsEquipped(player, item)
      || IsDefined(transaction.GetItemInSlot(player, t"AttachmentSlots.WeaponRight")) {
      return 0;
    }

    if reset {
      this.Request(item, t"", false);
      this.phase = FitPhase.Holstered;
      return 1;
    }

    let draw = new DrawItemRequest();
    draw.owner = player;
    draw.itemID = item;
    draw.assignOnly = false;
    draw.equipAnimationType = gameEquipAnimationType.Default;
    equipment.QueueRequest(draw);
    return 5;
  }

  // [Verified update] Report whether this operation still owns the extraction slot.
  public func Busy() -> Bool {
    return IsDefined(this.active);
  }

  // [Verified update] Get the inventory item for the current operation.
  public func Item() -> ItemID {
    return this.item;
  }

  // [Verified update] Get the requested finish. An invalid ID requests stock.
  public func Finish() -> TweakDBID {
    return this.finish;
  }

  // [Verified update] Return 1 to arm extraction, 2 while loading or settling,
  // 3 on completion or a negative error. A new request may start after completion.
  public func Advance(open: Bool, dt: Float, slotClear: Bool) -> Int32 {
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
        status = this.Continue(owner, open, dt, slotClear);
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

  private func Continue(owner: ref<GameObject>, open: Bool, dt: Float, slotClear: Bool) -> Int32 {
    let generation = SkinShakerWardrobeWatch();

    if generation == 0ul || !SkinShakerRequestContext(generation) {
      return -5;
    }

    if !TDBID.IsValid(this.finish) {
      if NotEquals(this.phase, FitPhase.Dispatched) {
        let holstered = Equals(this.phase, FitPhase.Holstered);
        this.phase = FitPhase.Dispatched;
        let result = this.active.Restore(owner, holstered);
        let empty: ItemID;
        SkinShakerAssemblyEvidence(generation, owner.GetEntityID(), ItemID.GetTDBID(this.item),
          this.item, empty, "phase=GUI8Reset preview=" + ToString(this.active.IsPreview())
          + " holstered=" + ToString(holstered) + " code=" + ToString(result));
        return result;
      }

      return this.active.Restored(owner, slotClear, dt, generation);
    }

    if Equals(this.phase, FitPhase.Dispatched) {
      let settled = this.active.Settle(owner);

      if settled == 1 && !open && this.active.NeedsRedraw() && !ItemID.IsValid(this.redraw) {
        this.QueueHolster(this.item);
        let player = GetPlayer(GetGameInstance());
        let empty: ItemID;
        SkinShakerAssemblyEvidence(generation, player.GetEntityID(), ItemID.GetTDBID(this.item),
          this.item, empty, "phase=GUI7Holster animation=Instant alias=" + NameToString(this.active.Alias()));
      }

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
      + " preview=" + ToString(this.active.IsPreview()) + " code=" + ToString(status) + " " + report);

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

// [Temporary] GUI5. One weapon per item and owner. Preserve the original attachment
// providers across switches because extraction stamps every member with the body.
public class FittedWeapon extends IScriptable {
  private let preview: Bool;
  private let pistol: Bool;
  private let hasMuzzle: Bool;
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
  private let restoreOwner: wref<GameObject>;
  private let restoringItem: ItemID;
  private let restoreSlot: Int32;
  private let restoreDraw: Bool;
  private let drawDelay: Float;
  // [Temporary] GUI8b. Report only changes in the slot predicates.
  private let vacancy: String;

  // [Temporary, Resource/Load] Register the experimental aliases on an empty root.
  public static func Install(root: ref<entEntityTemplate>) -> Void {
    let nue = FittedWeapon.BodyPath(true);
    let grad = FittedWeapon.BodyPath(false);
    FittedWeapon.AddMapping(root, nue, n"if_axl7_fitted", n"neon2");
    FittedWeapon.AddMapping(root, nue, n"if_axl10b_silver", n"default");
    FittedWeapon.AddMapping(root, nue, n"if_gui5_tamayura_default", n"tamayura_default");
    FittedWeapon.AddMapping(root, nue, n"if_gui5_tamayura_2077", n"tamayura_2077");
    FittedWeapon.AddMapping(root, grad, n"if_axl6_scoped", n"neon1");
    FittedWeapon.AddMapping(root, grad, n"if_gui2_military", n"military1");
  }

  private static func BodyPath(pistol: Bool) -> ResRef {
    return pistol ? r"base\\weapons\\firearms\\handgun\\tsunami_nue\\w_handgun__tsunami_nue.app"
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
    return NotEquals(FittedWeapon.Definition(alias), n"None");
  }

  private static func Definition(alias: CName) -> CName {
    if Equals(alias, n"if_axl7_fitted") {
      return n"neon2";
    }

    if Equals(alias, n"if_axl10b_silver") {
      return n"default";
    }

    if Equals(alias, n"if_gui5_tamayura_default") {
      return n"tamayura_default";
    }

    if Equals(alias, n"if_gui5_tamayura_2077") {
      return n"tamayura_2077";
    }

    if Equals(alias, n"if_axl6_scoped") {
      return n"neon1";
    }

    return Equals(alias, n"if_gui2_military") ? n"military1" : n"None";
  }

  // [Temporary, MainThread] Nue and Tamayura share the same root appearance resource.
  public static func Supports(record: TweakDBID) -> Bool {
    let weapon = TweakDBInterface.GetWeaponItemRecord(record);
    return IsDefined(weapon) && Equals(weapon.EntityName(), n"weapon_root")
      && (Equals(weapon.AppearanceResourceName(), n"Preset_Nue_Default") || record == t"Items.Preset_Grad_Military");
  }

  // [Temporary] GUI7. [Verified update] Called after a successful extraction.
  // A repeat world pistol swap replaces the controller of an already drawn gun.
  public func NeedsRedraw() -> Bool {
    return !this.preview && this.pistol && NotEquals(this.currentAlias, n"None");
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

    return weapon;
  }

  private func Part(weapon: ref<WeaponObject>, slot: TweakDBID) -> ItemID {
    let part: InnerItemData;
    weapon.GetItemData().GetItemPart(part, slot);
    return InnerItemData.GetItemID(part);
  }

  private func MatchesParts(weapon: ref<WeaponObject>) -> Bool {
    return this.Part(weapon, t"AttachmentSlots.Scope") == this.scopeID
      && Equals(weapon.GetItemData().HasPartInSlot(t"AttachmentSlots.PowerModule"), this.hasMuzzle)
      && (!this.hasMuzzle || this.Part(weapon, t"AttachmentSlots.PowerModule") == this.muzzleID);
  }

  private func Matches(weapon: ref<WeaponObject>) -> Bool {
    let target: ref<WeaponObject> = this.target;
    return IsDefined(weapon) && Equals(target, weapon) && this.MatchesParts(weapon);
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

    return !this.hasMuzzle || (MountedPart(weapon, n"Muzzle", power, powerLook)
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

    if finish == t"Items.Preset_Nue_Arasaka_2020" {
      return t"Items.IF_GUI5_Tamayura_Default";
    }

    if finish == t"Items.Preset_Nue_Arasaka_2077" {
      return t"Items.IF_GUI5_Tamayura_2077";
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

    let family = TweakDBInterface.GetWeaponItemRecord(ItemID.GetTDBID(this.requested)).AppearanceResourceName();
    this.pistol = Equals(family, n"Preset_Nue_Default");
    this.bodyPath = FittedWeapon.BodyPath(this.pistol);

    if !TDBID.IsValid(selected) {
      if Equals(this.currentAlias, n"None") {
        return this.StockBarrel(weapon) ? 3 : -28;
      }

      return this.Matches(weapon) && this.Fitted(weapon, this.currentAlias) ? 1 : -40;
    }

    let recordID = FittedWeapon.VisualRecord(selected);
    let record = TweakDBInterface.GetWeaponItemRecord(recordID);
    this.visual = ItemID.FromTDBID(recordID);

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

      this.hasMuzzle = weapon.GetItemData().HasPartInSlot(t"AttachmentSlots.PowerModule");

      if this.hasMuzzle {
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

    if this.hasMuzzle {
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
    let empty: ItemID;
    this.restoringItem = empty;
    this.restoreOwner = null;
    this.restoreDraw = false;
    this.vacancy = "";
  }

  // [Temporary] GUI8b. [Verified update] Clear the override and request removal.
  // Return 2 while awaiting vacancy or a negative refusal.
  public func Restore(owner: ref<GameObject>, holstered: Bool) -> Int32 {
    let transaction = GameInstance.GetTransactionSystem(owner.GetGame());
    let physical = this.requested;
    let expected = this.preview ? transaction.CreatePreviewItemID(this.requested) : this.requested;

    if !holstered {
      let weapon = FittedWeapon.Mounted(owner, this.requested);

      if !this.Matches(weapon) || !this.Fitted(weapon, this.currentAlias) {
        return -40;
      }

      physical = weapon.GetItemID();
    }

    // Holstering can clear the transaction alias before the equipment slot is rebuilt.
    let appearance = transaction.GetItemAppearance(owner, physical);

    if physical != expected || (NotEquals(appearance, this.currentAlias) && !(holstered && Equals(appearance, n"None"))) {
      return -46;
    }

    this.restoreOwner = owner;
    this.restoringItem = physical;

    if this.preview {
      transaction.ResetItemAppearance(owner, physical);

      if !transaction.RemoveItemFromSlot(owner, t"AttachmentSlots.WeaponRight", true, false, true) {
        return -54;
      }

      return 2;
    }

    let equipment = EquipmentSystem.GetInstance(owner);
    let data = EquipmentSystem.GetData(owner);

    if !IsDefined(equipment) || !IsDefined(data) || !transaction.HasItem(owner, physical) {
      return -55;
    }

    let slot = data.GetSlotIndex(physical, gamedataEquipmentArea.Weapon);

    if slot < 0 || equipment.GetItemInEquipSlot(owner, gamedataEquipmentArea.Weapon, slot) != physical {
      return -55;
    }

    let unequip = new UnequipRequest();
    unequip.owner = owner;
    unequip.areaType = gamedataEquipmentArea.Weapon;
    unequip.slotIndex = slot;
    this.restoreSlot = slot;
    this.restoreDraw = holstered || data.GetSlotActiveWeapon() == physical;
    transaction.ResetItemAppearance(owner, physical);
    equipment.QueueRequest(unequip);
    return 2;
  }

  // [Temporary] GUI8b. [Verified update] Reattach the original physical item after
  // vacancy, then verify the stock assembly. Return 2 while pending, 3 on success.
  public func Restored(owner: ref<GameObject>, slotClear: Bool, dt: Float, generation: Uint64) -> Int32 {
    let originalOwner: ref<GameObject> = this.restoreOwner;

    if !IsDefined(owner) || NotEquals(owner, originalOwner) {
      return -44;
    }

    let transaction = GameInstance.GetTransactionSystem(owner.GetGame());
    let slot = t"AttachmentSlots.WeaponRight";
    let mounted = transaction.GetItemInSlot(owner, slot);
    let expected = this.preview ? transaction.CreatePreviewItemID(this.requested) : this.requested;

    if IsDefined(mounted) && mounted.GetItemID() != expected {
      return -44;
    }

    if ItemID.IsValid(this.restoringItem) {
      let spawning = transaction.IsSlotSpawningAnyItem(owner, slot);
      let owned = transaction.HasItem(owner, expected);
      let report = "phase=GUI8bVacancy preview=" + ToString(this.preview)
        + " slotClear=" + ToString(slotClear) + " mounted=" + ToString(IsDefined(mounted))
        + " empty=" + ToString(transaction.IsSlotEmpty(owner, slot))
        + " emptySpawning=" + ToString(transaction.IsSlotEmptySpawningItem(owner, slot))
        + " spawning=" + ToString(spawning) + " owned=" + ToString(owned);
      let equipped: ItemID;
      let equipment = EquipmentSystem.GetInstance(owner);

      if !this.preview {
        equipped = equipment.GetItemInEquipSlot(owner, gamedataEquipmentArea.Weapon, this.restoreSlot);

        if ItemID.IsValid(equipped) && equipped != expected {
          return -55;
        }

        report += " slot=" + ToString(this.restoreSlot) + " equipped=" + ToString(ItemID.IsValid(equipped))
          + " wasDrawn=" + ToString(this.restoreDraw);
      }

      let empty: ItemID;

      if NotEquals(this.vacancy, report) {
        this.vacancy = report;
        SkinShakerAssemblyEvidence(generation, owner.GetEntityID(), ItemID.GetTDBID(this.requested),
          this.requested, empty, report);
      }

      // A paperdoll refresh can already have reattached the same item.
      let original: ref<ItemObject> = this.target;

      if this.preview && IsDefined(mounted) && NotEquals(mounted, original) {
        this.restoringItem = empty;
        return 2;
      }

      if !slotClear || IsDefined(mounted) || spawning || ItemID.IsValid(equipped) {
        return 2;
      }

      if this.restoringItem != expected || !owned {
        return -56;
      }

      this.restoringItem = empty;

      if this.preview {
        let object: wref<ItemObject>;
        let added = transaction.AddItemToSlot(owner, slot, expected, false, object, ERenderingPlane.RPl_Scene,
          false, false, n"None", expected, true);
        SkinShakerAssemblyEvidence(generation, owner.GetEntityID(), ItemID.GetTDBID(this.requested),
          this.requested, empty, "phase=GUI8bAdd accepted=" + ToString(added));
        return added ? 2 : -56;
      }

      let equip = new EquipRequest();
      equip.owner = owner;
      equip.itemID = expected;
      equip.slotIndex = this.restoreSlot;
      equip.addToInventory = false;
      equip.equipToCurrentActiveSlot = false;
      this.drawDelay = 0.2;
      equipment.QueueRequest(equip);
      SkinShakerAssemblyEvidence(generation, owner.GetEntityID(), ItemID.GetTDBID(this.requested),
        this.requested, empty, "phase=GUI8bEquip slot=" + ToString(equip.slotIndex));
      return 2;
    }

    if !IsDefined(mounted) && this.restoreDraw {
      let data = EquipmentSystem.GetData(owner);
      let equipment = EquipmentSystem.GetInstance(owner);
      let active = data.GetSlotActiveWeapon();
      let equipped = equipment.GetItemInEquipSlot(owner, gamedataEquipmentArea.Weapon, this.restoreSlot);

      if (ItemID.IsValid(active) && active != expected) || (ItemID.IsValid(equipped) && equipped != expected) {
        return -55;
      }

      // EquipRequest can start the draw itself. Give it time to claim the hand.
      this.drawDelay -= dt;

      if this.drawDelay <= 0.0 && slotClear && !ItemID.IsValid(active)
        && !transaction.IsSlotSpawningAnyItem(owner, slot) && equipped == expected {
        let draw = new DrawItemRequest();
        draw.owner = owner;
        draw.itemID = expected;
        draw.assignOnly = false;
        draw.equipAnimationType = gameEquipAnimationType.Default;
        this.restoreDraw = false;
        equipment.QueueRequest(draw);
        let empty: ItemID;
        SkinShakerAssemblyEvidence(generation, owner.GetEntityID(), ItemID.GetTDBID(this.requested),
          this.requested, empty, "phase=GUI8bDraw animation=Default");
      }
    }

    if !IsDefined(mounted) {
      return 2;
    }

    let weapon = FittedWeapon.Mounted(owner, this.requested);

    if !IsDefined(weapon) || !this.MatchesParts(weapon) {
      return 2;
    }

    if NotEquals(weapon.GetCurrentAppearanceName(), n"None")
      || NotEquals(transaction.GetItemAppearance(owner, weapon.GetItemID()), n"None")
      || !this.StockBarrel(weapon) {
      return 2;
    }

    return 3;
  }

  // [Verified update] Return 0 while pending, 1 with a validated batch or a negative refusal.
  public func Prepare(owner: ref<GameObject>, out prepared: ref<FittedAttachments>, out report: String) -> Int32 {
    let weapon = FittedWeapon.Mounted(owner, this.requested);

    if !this.Matches(weapon) || NotEquals(weapon.GetCurrentAppearanceName(), this.currentAlias)
      || ArraySize(this.samples) != (this.hasMuzzle ? 3 : 2) {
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

  // [Verified update] Confirm mounted parts and replay the pistol rail once.
  public func Settle(owner: ref<GameObject>) -> Int32 {
    let weapon = FittedWeapon.Mounted(owner, this.requested);

    if !this.Matches(weapon) {
      return -44;
    }

    if !this.Fitted(weapon, this.nextAlias)
      || NotEquals(GameInstance.GetTransactionSystem(owner.GetGame()).GetItemAppearance(owner, weapon.GetItemID()), this.nextAlias) {
      return 0;
    }

    // Both pistols have scope-driven rails. The Grad scope uses imported animation data.
    if !this.pistol {
      return 1;
    }

    let report: String;
    return ReplayScopeData(weapon, report);
  }

  private func StockBarrel(weapon: ref<WeaponObject>) -> Bool {
    let expected: CName;
    let whole = 0;
    let installed = 0;

    for component in weapon.GetComponents() {
      if IsDefined(component) && Equals(component.GetName(), n"Barrel") {
        let provider = ResRef.GetHash(component.appearancePath);

        if provider == 0ul || Equals(component.appearanceName, n"None") || !component.IsEnabled()
          || (installed + whole > 0 && NotEquals(component.appearanceName, expected)) {
          return false;
        }

        expected = component.appearanceName;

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
