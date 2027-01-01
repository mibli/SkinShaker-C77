import IronFixer.ReplayScopeData
import IronFixer.DescribeMountedMember
import IronFixer.HasPreviewBarrels
import IronFixer.FittedAttachments
import IronFixer.PackageSample
import IronFixer.MountedPart

// [Temporary] AXL11c. Publish on the verified update thread, take once in the matching extraction.
public static native func SkinShakerPublishAttachments(generation: Uint64, attachments: ref<IScriptable>) -> Bool
public static native func SkinShakerTakeAttachments(generation: Uint64) -> ref<IScriptable>

// Value-only ingress. Owner registration and initial slot reads run on the verified native context.
public static native func SkinShakerNotify(kind: CName, epoch: Int32, context: Int32, binding: Int32, owner: EntityID, item: ItemID, part: ItemID) -> Void

// [Temporary] EAC only observes future extractions of the requested template.
public static native func SkinShakerWatchedTemplate() -> Uint64
public static native func SkinShakerExtractionEvidence(entity: EntityID, path: Uint64, count: Int32, components: String) -> Void

// [Temporary, VerifiedEngineContext] Forecast one occurrence from the current batch's authored metadata.
public static native func SkinShakerPredictAppearance(generation: Uint64, root: TweakDBID, record: TweakDBID) -> String

// [Temporary, ThreadSafe] Queue one observation without resolving the owner. False means no sample.
public static native func SkinShakerQueueChoice(generation: Uint64, mark: Uint64, owner: wref<IScriptable>, item: ItemID, part: ItemID) -> Bool
// [Temporary, ThreadSafe] Check the watch and update thread before transaction reads.
public static native func SkinShakerRequestContext(generation: Uint64) -> Bool

// [Temporary] ATS5 reads callback-local SDK fields only. An owner token never retains an entity.
public static native func SkinShakerComponentOrigin(component: ref<IComponent>) -> String
public static native func SkinShakerAssemblyTags(entity: ref<Entity>) -> String

// [Temporary, ThreadSafe] Returns the W1 generation or zero outside this probe.
public static native func SkinShakerWardrobeWatch() -> Uint64
// [Temporary] ATS4 passes only a weak weapon reference at Initialize.
public static native func SkinShakerAssemblyWatch() -> Uint64
// [Temporary, ThreadSafe] W2m. Bracket synchronous paperdoll calls on the current thread.
// Only the first matching armed right-hand choice can return a different world ID.
public static native func SkinShakerPaperdollScope(generation: Uint64, entry: Uint64, enter: Bool, eligible: Bool) -> Void
public static native func SkinShakerSelectPreviewItem(generation: Uint64, original: ItemID) -> ItemID

// [Temporary, ThreadSafe] W2h accepts copied transaction arguments only during the control.
public static native func SkinShakerTransactionObservation(generation: Uint64, slot: TweakDBID, item: ItemID, donor: ItemID, garment: CName, detail: String) -> Bool
public static native func SkinShakerObjectToken(instance: ref<IScriptable>) -> Uint64
public static native func SkinShakerAssemblyMark(generation: Uint64, entity: EntityID, object: Uint64, phase: CName, initialized: wref<IScriptable>) -> Uint64
public static native func SkinShakerAssemblyEvidence(generation: Uint64, entity: EntityID, record: TweakDBID, item: ItemID, dataID: ItemID, report: String) -> Void

// [Temporary] ATS4 compares both sources on the verified update thread.
// 0 neither, 1 lookup only, 2 lookup mismatch, 3 expired watch, 4 weak only,
// 5 both agree, 6 initialized weapon mismatch. Reject a mismatch before reading item data.
public static func SkinShakerSampleAssembly(generation: Uint64, entity: EntityID, expected: Uint64, sample: Uint64, captured: ref<IScriptable>) -> Int32 {
  if generation == 0ul || generation != SkinShakerAssemblyWatch() {
    return 3;
  }

  let found = GameInstance.FindEntityByID(GetGameInstance(), entity);
  let weapon = found as WeaponObject;
  let status = 0;

  if IsDefined(found) {
    if !IsDefined(weapon) || SkinShakerObjectToken(weapon) != expected || weapon.GetEntityID() != entity {
      return 2;
    }

    status = 1;
  }

  if IsDefined(captured) {
    let initialized = captured as WeaponObject;
    if !IsDefined(initialized) || SkinShakerObjectToken(initialized) != expected || initialized.GetEntityID() != entity
      || (IsDefined(weapon) && NotEquals(weapon, initialized)) {
      return 6;
    }

    status += 4;
    weapon = initialized;
  }

  if status == 0 {
    return 0;
  }

  let item = weapon.GetItemID();
  let data: ref<gameItemData> = weapon.GetItemData();
  let dataID: ItemID;
  let report = "phase=Sample begin=" + ToString(sample) + " source=" + IntToString(status) + " object=" + ToString(expected)
    + " valid=" + ToString(ItemID.IsValid(item)) + " hasData=" + ToString(IsDefined(data));

  if IsDefined(data) {
    dataID = data.GetID();
    report += " dataObject=" + ToString(SkinShakerObjectToken(data))
      + " dataValid=" + ToString(ItemID.IsValid(dataID));
  }

  SkinShakerAssemblyEvidence(generation, entity, ItemID.GetTDBID(item), item, dataID, report);
  return status;
}

// [Temporary, ThreadSafe] Keep the original callback order without reading live owner state.
public static func SkinShakerTraceChoice(stage: CName, owner: wref<GameObject>, item: ItemID, opt part: ItemID) -> Void {
  let generation = SkinShakerAssemblyWatch();

  if generation == 0ul || !ItemID.IsValid(item) {
    return;
  }

  let unknown: EntityID;
  let empty: wref<IScriptable>;
  let mark = SkinShakerAssemblyMark(generation, unknown, 0ul, n"Choice", empty);
  let queued = SkinShakerQueueChoice(generation, mark, owner, item, part);
  let report = "phase=Choice mark=" + ToString(mark) + " stage=" + NameToString(stage)
    + " queued=" + ToString(queued);
  let noData: ItemID;

  if ItemID.IsValid(part) {
    report += " partRecord=" + TDBID.ToStringDEBUG(ItemID.GetTDBID(part)) + " partSeed=" + ToString(ItemID.GetRngSeed(part));
  }

  SkinShakerAssemblyEvidence(generation, unknown, ItemID.GetTDBID(item), item, noData, report);
}

// [Temporary, VerifiedEngineContext] Sample current transaction state for the queued ID.
// 0 no data, 1 sampled, 2 stale owner, 3 expired watch, 4 missing eligible record, 5 no transaction, 6 ID mismatch.
public static func SkinShakerResolveChoice(generation: Uint64, mark: Uint64, captured: ref<IScriptable>, item: ItemID, part: ItemID) -> Int32 {
  if !SkinShakerRequestContext(generation) {
    return 3;
  }

  let owner = captured as GameObject;

  if !IsDefined(owner) {
    return 2;
  }

  let game = GetGameInstance();
  let context = n"world";

  if NotEquals(owner, GetPlayer(game)) {
    let players = GameInstance.GetPlayerSystem(game);

    let preview: ref<GameObject>;

    if IsDefined(players) {
      preview = players.GetInventoryPuppet();
    }

    if NotEquals(owner, preview) {
      return 2;
    }

    context = n"preview";
  }

  let wardrobe = SkinShakerWardrobeWatch() == generation;
  let record: ref<Item_Record>;

  if wardrobe {
    record = TweakDBInterface.GetItemRecord(ItemID.GetTDBID(item));
  } else {
    record = TweakDBInterface.GetWeaponItemRecord(ItemID.GetTDBID(item));
  }

  if !IsDefined(record) {
    return 4;
  }

  let transaction = GameInstance.GetTransactionSystem(game);

  if !IsDefined(transaction) {
    return 5;
  }

  let data: ref<gameItemData> = transaction.GetItemData(owner, item);
  let dataID: ItemID;
  let status = 0;
  let report = "phase=ResolvedChoice choice=" + ToString(mark) + " context=" + NameToString(context)
    + " entityName=" + NameToString(record.EntityName())
    + " resource=" + NameToString(record.AppearanceResourceName()) + " variants=" + ToString(record.UsesVariants())
    + " recordAppearance=" + NameToString(record.AppearanceName()) + " recordHash=" + ToString(NameToHash(record.AppearanceName()))
    + " recordTags=";

  for tag in record.VisualTags() {
    report += ToString(NameToHash(tag)) + ",";
  }

  report += " hasData=" + ToString(IsDefined(data));

  if IsDefined(data) {
    dataID = data.GetID();
    report += " dataObject=" + ToString(SkinShakerObjectToken(data));
    status = 6;

    if dataID == item {
      status = 1;
    }
  }

  if status == 1 {
    let appearance = transaction.GetItemAppearance(owner, item);
    report += " transactionAppearance=" + NameToString(appearance) + " transactionHash=" + ToString(NameToHash(appearance))
      + " transactionTags=";

    for visual in transaction.GetVisualTagsByItemID(item, owner) {
      report += ToString(NameToHash(visual)) + ",";
    }

    let parts: array<InnerItemData>;
    let partPresent = false;
    data.GetItemParts(parts);
    let root = ItemID.GetTDBID(item);
    report += " parts=" + IntToString(ArraySize(parts));

    if !wardrobe {
      report += " [root" + SkinShakerPredictAppearance(generation, root, root) + "]";
    }

    for entry in parts {
      let installed = InnerItemData.GetItemID(entry);
      let partRecord = InnerItemData.GetStaticData(entry);
      partPresent = partPresent || installed == part;
      report += " [" + TDBID.ToStringDEBUG(InnerItemData.GetSlotID(entry)) + "="
        + TDBID.ToStringDEBUG(ItemID.GetTDBID(installed)) + "/" + ToString(ItemID.GetRngSeed(installed));

      if IsDefined(partRecord) {
        report += " resource=" + NameToString(partRecord.AppearanceResourceName())
          + " appearance=" + NameToString(partRecord.AppearanceName());
      }

      if wardrobe {
        SkinShakerAssemblyEvidence(generation, owner.GetEntityID(), root, item, installed,
          "phase=W1Part choice=" + ToString(mark) + " slot=" + TDBID.ToStringDEBUG(InnerItemData.GetSlotID(entry)));
      } else {
        report += SkinShakerPredictAppearance(generation, root, ItemID.GetTDBID(installed));
      }

      report += "]";
    }

    if ItemID.IsValid(part) {
      report += " partPresent=" + ToString(partPresent);
    }
  }

  SkinShakerAssemblyEvidence(generation, owner.GetEntityID(), ItemID.GetTDBID(item), item, dataID, report);
  return status;
}

// [Temporary, ThreadSafe] W1 observes scripted callers only. Tag paired exits with
// their entry mark, even when world and paperdoll work overlap on different threads.
public static func SkinShakerWardrobeTrace(generation: Uint64, stage: CName, owner: wref<GameObject>, item: ItemID, detail: String, sample: Bool) -> Uint64 {
  if generation == 0ul {
    return 0ul;
  }

  let unknown: EntityID;
  let empty: wref<IScriptable>;
  let none: ItemID;
  let mark = SkinShakerAssemblyMark(generation, unknown, 0ul, n"Wardrobe", empty);
  let report = "phase=W1 mark=" + ToString(mark) + " stage=" + NameToString(stage) + " " + detail;

  if sample && ItemID.IsValid(item) {
    report += " queued=" + ToString(SkinShakerQueueChoice(generation, mark, owner, item, none));
  }

  SkinShakerAssemblyEvidence(generation, unknown, ItemID.GetTDBID(item), item, none, report);
  return mark;
}

// These two calls surround the equipment notification in vanilla EquipItem.
// The category check can also occur elsewhere and is not proof of a native call.
@wrapMethod(EquipmentSystem)
public final const func Debug_FillESSlotData(slotIndex: Int32, area: gamedataEquipmentArea, itemID: ItemID, ownerGameObject: wref<GameObject>) -> Void {
  wrappedMethod(slotIndex, area, itemID, ownerGameObject);
  let generation = SkinShakerWardrobeWatch();

  if generation != 0ul {
    SkinShakerWardrobeTrace(generation, n"SlotDataExit", ownerGameObject, itemID, "index=" + IntToString(slotIndex) + " area=" + ToString(area), true);
  }
}

@wrapMethod(EquipmentSystemPlayerData)
private final const func IsItemOfCategory(item: ItemID, category: gamedataItemCategory) -> Bool {
  if Equals(category, gamedataItemCategory.Cyberware) {
    SkinShakerWardrobeTrace(SkinShakerWardrobeWatch(), n"CyberwareCheck", this.m_owner, item, "", false);
  }

  return wrappedMethod(item, category);
}

@wrapMethod(EquipmentSystemPlayerData)
private final func AddItemToSlot(transactionSystem: ref<TransactionSystem>, slot: TweakDBID, itemID: ItemID, area: gamedataEquipmentArea) -> Bool {
  let generation = SkinShakerWardrobeWatch();
  let entry: Uint64;

  if generation != 0ul {
    entry = SkinShakerWardrobeTrace(generation, n"ScriptAddEnter", this.m_owner, itemID, "slot=" + TDBID.ToStringDEBUG(slot) + " area=" + ToString(area), true);
  }

  let success = wrappedMethod(transactionSystem, slot, itemID, area);

  if entry != 0ul {
    SkinShakerWardrobeTrace(generation, n"ScriptAddExit", this.m_owner, itemID, "entry=" + ToString(entry) + " success=" + ToString(success), false);
  }

  return success;
}

@wrapMethod(EquipmentSystemPlayerData)
public final const func GetSlotOverridenVisualItem(area: gamedataEquipmentArea) -> ItemID {
  let visual = wrappedMethod(area);
  let generation = SkinShakerWardrobeWatch();

  if generation != 0ul {
    SkinShakerWardrobeTrace(generation, n"VisualReturn", this.m_owner, visual, "area=" + ToString(area), false);
  }

  return visual;
}

// [Temporary] W2c. A queued choice is a later observation, never a call-time lookup.
public static func SkinShakerDonorAtChange(generation: Uint64, entry: Uint64, stage: CName, owner: wref<GameObject>, donor: ItemID) -> Void {
  if entry == 0ul {
    return;
  }

  let entity: EntityID;
  let returned: ItemID;
  let report = "phase=W2cChange entry=" + ToString(entry) + " stage=" + NameToString(stage);

  if SkinShakerRequestContext(generation) && IsDefined(owner) && ItemID.IsValid(donor) {
    let transaction = GameInstance.GetTransactionSystem(GetGameInstance());

    if IsDefined(transaction) {
      entity = owner.GetEntityID();
      let data: ref<gameItemData> = transaction.GetItemData(owner, donor);

      if IsDefined(data) {
        returned = data.GetID();
      }

      report += " immediate=true hasData=" + ToString(IsDefined(data));
    } else {
      report += " immediate=false reason=noTransaction";
    }
  } else {
    report += " immediate=false reason=contextOrIdentity";
  }

  SkinShakerAssemblyEvidence(generation, entity, ItemID.GetTDBID(donor), donor, returned, report);
}

@wrapMethod(EquipmentSystemPlayerData)
private final func ChangeAppearanceToItem(item: ItemID) -> Void {
  let generation = SkinShakerWardrobeWatch();
  let entry = SkinShakerWardrobeTrace(generation, n"ChangeEnter", this.m_owner, item, "", true);
  SkinShakerDonorAtChange(generation, entry, n"before", this.m_owner, item);
  wrappedMethod(item);

  if entry != 0ul {
    SkinShakerDonorAtChange(generation, entry, n"after", this.m_owner, item);
    SkinShakerWardrobeTrace(generation, n"ChangeExit", this.m_owner, item, "entry=" + ToString(entry), false);
  }
}

@wrapMethod(EquipmentSystemPlayerData)
private final func DrawItem(itemToDraw: ItemID, drawAnimationType: gameEquipAnimationType) -> Void {
  SkinShakerWardrobeTrace(SkinShakerWardrobeWatch(), n"Draw", this.m_owner, itemToDraw, "", true);
  wrappedMethod(itemToDraw, drawAnimationType);
}

@wrapMethod(EquipCycleInitEvents)
protected func OnEnter(stateContext: ref<StateContext>, scriptInterface: ref<StateGameScriptInterface>) -> Void {
  let generation = SkinShakerWardrobeWatch();
  let empty: ItemID;
  let owner: wref<GameObject>;
  let entry = SkinShakerWardrobeTrace(generation, n"CycleEnter", owner, empty, "", false);
  wrappedMethod(stateContext, scriptInterface);

  if entry != 0ul {
    SkinShakerWardrobeTrace(generation, n"CycleExit", owner, empty, "entry=" + ToString(entry), false);
  }
}

@wrapMethod(EquipmentBaseTransition)
protected final const func SetRightHandItemParam(stateContext: ref<StateContext>, item: ItemID) -> Void {
  let owner: wref<GameObject>;
  SkinShakerWardrobeTrace(SkinShakerWardrobeWatch(), n"RightHandParam", owner, item, "", false);
  wrappedMethod(stateContext, item);
}

// The local paperdoll script tests this only on its normal add branch, after preview creation.
@wrapMethod(EquipmentSystemPlayerData)
public final const func ShouldSlotBeHidden(area: gamedataEquipmentArea) -> Bool {
  let hidden = wrappedMethod(area);
  let generation = SkinShakerWardrobeWatch();

  if generation != 0ul {
    let empty: ItemID;
    SkinShakerWardrobeTrace(generation, n"PreviewAddBranch", this.m_owner, empty,
      "area=" + ToString(area) + " hidden=" + ToString(hidden), false);
  }

  return hidden;
}

// Initial population bypasses OnEquipmentChanged and its preview intent marker.
@wrapMethod(gameuiInGameMenuGameController)
protected cb func OnPuppetReady(sceneName: CName, puppet: ref<gamePuppet>) -> Bool {
  let generation = SkinShakerWardrobeWatch();
  let entry: Uint64;
  let empty: ItemID;

  if generation != 0ul && Equals(sceneName, n"inventory") {
    entry = SkinShakerWardrobeTrace(generation, n"PuppetReadyEnter", puppet, empty, "puppet=" + ToString(SkinShakerObjectToken(puppet)), false);
  }

  let success = wrappedMethod(sceneName, puppet);

  if entry != 0ul {
    SkinShakerWardrobeTrace(generation, n"PuppetReadyExit", puppet, empty, "entry=" + ToString(entry) + " returned=" + ToString(success), false);
  }

  return success;
}

@wrapMethod(gameuiInGameMenuGameController)
protected cb func OnEquipmentChanged(value: Variant) -> Bool {
  let generation = SkinShakerWardrobeWatch();
  let entry: Uint64;
  let empty: ItemID;
  let owner: wref<GameObject>;

  if generation != 0ul {
    let paperdoll = FromVariant<SPaperdollEquipData>(value);
    entry = SkinShakerWardrobeTrace(generation, n"PaperdollEnter", owner, empty,
      "area=" + ToString(paperdoll.equipArea.areaType) + " slot=" + TDBID.ToStringDEBUG(paperdoll.placementSlot)
      + " index=" + IntToString(paperdoll.slotIndex) + " equipped=" + ToString(paperdoll.equipped), false);

    if entry != 0ul {
      SkinShakerPaperdollScope(generation, entry, true, paperdoll.equipped
        && Equals(paperdoll.equipArea.areaType, gamedataEquipmentArea.Weapon)
        && paperdoll.placementSlot == t"AttachmentSlots.WeaponRight");
    }
  }

  let success = wrappedMethod(value);

  if entry != 0ul {
    SkinShakerPaperdollScope(generation, entry, false, false);
    SkinShakerWardrobeTrace(generation, n"PaperdollExit", owner, empty, "entry=" + ToString(entry) + " returned=" + ToString(success), false);
  }

  return success;
}

@wrapMethod(EquipmentSystemPlayerData)
private final func SetSlotActiveItem(slot: EquipmentManipulationRequestSlot, item: ItemID) -> Void {
  if Equals(slot, EquipmentManipulationRequestSlot.Right) || Equals(slot, EquipmentManipulationRequestSlot.Both) {
    SkinShakerTraceChoice(n"ActiveSlot", this.m_owner, item);
  }

  wrappedMethod(slot, item);
}

@wrapMethod(EquipmentSystemPlayerData)
public final const func GetVisualItemInSlot(area: gamedataEquipmentArea, opt slot: TweakDBID, opt isItemValid: Bool) -> ItemID {
  let generation: Uint64;
  let entry: Uint64;
  let empty: ItemID;

  if Equals(area, gamedataEquipmentArea.Weapon) {
    generation = SkinShakerWardrobeWatch();

    if generation != 0ul {
      entry = SkinShakerWardrobeTrace(generation, n"W2lVisualEnter", this.m_owner, empty,
        "equipment=" + ToString(SkinShakerObjectToken(this)) + " slot=" + TDBID.ToStringDEBUG(slot)
        + " validArg=" + ToString(isItemValid), false);
    }
  }

  let item = wrappedMethod(area, slot, isItemValid);

  if entry != 0ul {
    SkinShakerWardrobeTrace(generation, n"W2lVisualExit", this.m_owner, item, "entry=" + ToString(entry), false);

    // Keep the original result visible above and the effective result in VisualChoice below.
    if isItemValid && slot == t"AttachmentSlots.WeaponRight" && ItemID.IsValid(item) {
      let selected = SkinShakerSelectPreviewItem(generation, item);

      if ItemID.IsValid(selected) {
        item = selected;
      }
    }
  }

  if Equals(area, gamedataEquipmentArea.Weapon) {
    SkinShakerTraceChoice(n"VisualChoice", this.m_owner, item);
  }

  return item;
}

// The inventory equipment callback passes its actual preview ID here before reset or add.
@wrapMethod(gameuiInGameMenuGameController)
public final static func SetAnimWrapperBasedOnItemFriendlyName(puppet: ref<gamePuppet>, itemID: ItemID, value: Float) -> Void {
  let generation = SkinShakerWardrobeWatch();

  if generation != 0ul {
    SkinShakerWardrobeTrace(generation, n"W2lPreviewID", puppet, itemID,
      "puppet=" + ToString(SkinShakerObjectToken(puppet)) + " equip=" + ToString(value > 0.00), false);
  }

  if value > 0.00 {
    SkinShakerTraceChoice(n"PreviewIntent", puppet, itemID);
  }

  wrappedMethod(puppet, itemID, value);
}

public class SkinShakerSlotCallback extends AttachmentSlotsScriptCallback {
  public let epoch: Int32;
  public let context: Int32;
  public let binding: Int32;
  public let owner: EntityID;

  private func Emit(kind: CName, slot: TweakDBID, item: ItemID) -> Void {
    if slot == t"AttachmentSlots.WeaponRight" {
      let part: ItemID;
      // [Temporary] Mark delivery before queueing. Never re-enter the transaction system here.
      let generation = SkinShakerAssemblyWatch();

      if generation != 0ul {
        let empty: wref<IScriptable>;
        let mark = SkinShakerAssemblyMark(generation, this.owner, 0ul, n"Slot", empty);
        let report = "phase=Slot mark=" + ToString(mark) + " stage=" + NameToString(kind)
          + " context=" + IntToString(this.context) + " binding=" + IntToString(this.binding);
        SkinShakerAssemblyEvidence(generation, this.owner, ItemID.GetTDBID(item), item, part, report);
      }

      SkinShakerNotify(kind, this.epoch, this.context, this.binding, this.owner, item, part);
    }
  }

  public func OnItemEquipped(slot: TweakDBID, item: ItemID) -> Void {
    this.Emit(n"Slot/Equipped", slot, item);
  }

  public func OnItemEquippedVisual(slot: TweakDBID, item: ItemID) -> Void {
    this.Emit(n"Slot/Visual", slot, item);
  }

  public func OnItemUnequipped(slot: TweakDBID, item: ItemID) -> Void {
    this.Emit(n"Slot/Unequipped", slot, item);
  }
}

public class SkinShakerInventoryCallback extends InventoryScriptCallback {
  public let epoch: Int32;
  public let binding: Int32;
  public let owner: EntityID;

  // [Temporary] W3. Copy only the notification values from the bound world inventory.
  public func OnItemAdded(item: ItemID, itemData: wref<gameItemData>, flaggedAsSilent: Bool) -> Void {
    let unknown: wref<GameObject>;
    SkinShakerWardrobeTrace(SkinShakerWardrobeWatch(), n"W3InventoryAdded", unknown, item,
      "epoch=" + IntToString(this.epoch) + " binding=" + IntToString(this.binding) + " silent=" + ToString(flaggedAsSilent), false);
  }

  public func OnItemRemoved(item: ItemID, difference: Int32, currentQuantity: Int32) -> Void {
    let unknown: wref<GameObject>;
    SkinShakerWardrobeTrace(SkinShakerWardrobeWatch(), n"W3InventoryRemoved", unknown, item,
      "epoch=" + IntToString(this.epoch) + " binding=" + IntToString(this.binding)
      + " delta=" + IntToString(difference) + " remaining=" + IntToString(currentQuantity), false);
  }

  public func OnPartRemoved(partID: ItemID, formerItemID: ItemID) -> Void {
    SkinShakerNotify(n"Inventory/PartRemoved", this.epoch, 1, this.binding, this.owner, formerItemID, partID);
  }
}

// The callbacks keep immutable session/registration identities even when delivered late.
public class SkinShakerOwnerListeners extends IScriptable {
  private let owner: wref<GameObject>;
  private let ownerID: EntityID;
  private let epoch: Int32;
  private let context: Int32;
  private let binding: Int32;
  private let slots: ref<SkinShakerSlotCallback>;
  private let inventory: ref<SkinShakerInventoryCallback>;
  private let slotListener: ref<AttachmentSlotsScriptListener>;
  private let inventoryListener: ref<InventoryScriptListener>;

  public func Matches(owner: wref<GameObject>) -> Bool {
    return IsDefined(this.owner) && Equals(this.owner, owner);
  }

  // The registration's immutable identity is retained across the wrapped operation.
  public func NotifyInstalledPart(item: ItemID, part: ItemID) -> Void {
    SkinShakerNotify(n"Inventory/PartAdded", this.epoch, this.context, this.binding, this.ownerID, item, part);
  }

  public func Bind(owner: ref<GameObject>, epoch: Int32, context: Int32, binding: Int32) -> Bool {
    let transaction = GameInstance.GetTransactionSystem(owner.GetGame());
    if !IsDefined(transaction) {
      return false;
    }

    this.owner = owner;
    this.ownerID = owner.GetEntityID();
    this.epoch = epoch;
    this.context = context;
    this.binding = binding;

    this.slots = new SkinShakerSlotCallback();
    this.slots.epoch = epoch;
    this.slots.context = context;
    this.slots.binding = binding;
    this.slots.owner = this.ownerID;
    this.slotListener = transaction.RegisterAttachmentSlotListener(owner, this.slots);

    if context == 1 {
      this.inventory = new SkinShakerInventoryCallback();
      this.inventory.epoch = epoch;
      this.inventory.binding = binding;
      this.inventory.owner = this.ownerID;
      this.inventoryListener = transaction.RegisterInventoryListener(owner, this.inventory);
    }

    if !IsDefined(this.slotListener) || (context == 1 && !IsDefined(this.inventoryListener)) {
      this.Unbind();
      return false;
    }

    let empty: ItemID;
    SkinShakerNotify(n"Owner/Bound", epoch, context, binding, this.ownerID, empty, empty);

    // Registration can occur after an existing weapon is mounted (especially the retained puppet).
    // Seed only the logical target; this is not a visual-ready notification.
    let weapon = transaction.GetItemInSlot(owner, t"AttachmentSlots.WeaponRight") as WeaponObject;
    if IsDefined(weapon) {
      SkinShakerNotify(n"Slot/Seeded", epoch, context, binding, this.ownerID, weapon.GetItemID(), empty);
    }

    return true;
  }

  public func Unbind() -> Void {
    if IsDefined(this.owner) {
      let transaction = GameInstance.GetTransactionSystem(this.owner.GetGame());
      if IsDefined(transaction) {
        if IsDefined(this.slotListener) {
          transaction.UnregisterAttachmentSlotListener(this.owner, this.slotListener);
        }
        if IsDefined(this.inventoryListener) {
          transaction.UnregisterInventoryListener(this.owner, this.inventoryListener);
        }
      }
    }

    this.slotListener = null;
    this.inventoryListener = null;
    this.slots = null;
    this.inventory = null;
    this.owner = null;
    let empty: ItemID;
    SkinShakerNotify(n"Owner/Unbound", this.epoch, this.context, this.binding, this.ownerID, empty, empty);
  }
}

public class SkinShakerNotificationService extends ScriptableService {
  private let epoch: Int32;
  private let nextBinding: Int32;
  private let enabled: Bool;
  private let active: Bool;
  private let world: ref<SkinShakerOwnerListeners>;
  private let preview: ref<SkinShakerOwnerListeners>;
  private let handlers: array<ref<CallbackSystemHandler>>;

  public static func Get() -> ref<SkinShakerNotificationService> {
    return GameInstance.GetScriptableServiceContainer().GetService(n"SkinShakerNotificationService") as SkinShakerNotificationService;
  }

  private func Emit(kind: CName) -> Void {
    let owner: EntityID;
    let item: ItemID;
    SkinShakerNotify(kind, this.epoch, 0, 0, owner, item, item);
  }

  public func Note(kind: CName) -> Void {
    if this.active {
      this.Emit(kind);
    }
  }

  private func Register(kind: CName, method: CName, opt weaponOnly: Bool) -> Bool {
    let system = GameInstance.GetCallbackSystem();
    if IsDefined(system) {
      let handler = system.RegisterCallback(kind, this, method);
      if IsDefined(handler) && handler.IsRegistered() {
        if weaponOnly {
          handler.AddTarget(EntityTarget.Type(n"WeaponObject"));
        }

        ArrayPush(this.handlers, handler);
        return true;
      }
    }
    return false;
  }

  // [Temporary, Resource/Load] Edit only this callback-local vanilla root before postload.
  // Never append to an already published template or replace another mod's entries.
  private cb func OnAXL11cRootLoad(evt: ref<ResourceEvent>) -> Void {
    let path = ResRef.GetHash(r"base\\weapons\\weapon_root.ent");

    if ResRef.GetHash(evt.GetPath()) != path {
      return;
    }

    let root = evt.GetResource() as entEntityTemplate;

    if !IsDefined(root) || ResRef.GetHash(root.path) != path || ArraySize(root.appearances) != 0
      || ArraySize(root.includes) != 0 || NotEquals(root.defaultAppearance, n"default") {
      return;
    }

    let entry: entTemplateAppearance;
    let reference: ResourceAsyncRef;
    ResourceAsyncRef.SetPath(reference, r"base\\weapons\\firearms\\handgun\\tsunami_nue\\w_handgun__tsunami_nue.app");
    entry.name = n"if_axl7_fitted";
    entry.appearanceName = n"neon2";
    entry.appearanceResource = reference;
    ArrayPush(root.appearances, entry);
    entry.name = n"if_axl10b_silver";
    entry.appearanceName = n"default";
    ArrayPush(root.appearances, entry);
  }

  private cb func OnLoad() -> Void {
    this.enabled = this.Register(n"Session/BeforeStart", n"OnBeforeStart") &&
      this.Register(n"Session/Ready", n"OnReady") &&
      this.Register(n"Session/BeforeEnd", n"OnBeforeEnd");
    if this.enabled {
      let rootLoad = GameInstance.GetCallbackSystem()
        .RegisterCallback(n"Resource/Load", this, n"OnAXL11cRootLoad");

      if IsDefined(rootLoad) && rootLoad.IsRegistered() {
        rootLoad.AddTarget(ResourceTarget.Path(r"base\\weapons\\weapon_root.ent"));
        ArrayPush(this.handlers, rootLoad);
      }

      this.Emit(n"Bridge/Ready");
      if !this.Register(n"Entity/Extract", n"OnTemplateExtract") {
        this.Emit(n"Bridge/TemplateUnavailable");
      }

      if !this.Register(n"Entity/Assemble", n"OnWeaponAssemble", true)
        || !this.Register(n"Entity/Initialize", n"OnWeaponInitialize", true)
        || !this.Register(n"Entity/Attach", n"OnWeaponAttach", true)
        || !this.Register(n"Entity/Reassemble", n"OnWeaponReassemble", true)
        || !this.Register(n"Entity/AfterAttach", n"OnWeaponAfterAttach", true) {
        this.Emit(n"Bridge/AssemblyUnavailable");
      }
    } else {
      this.Emit(n"Bridge/RegistrationFailed");
    }
  }

  // [Temporary] EAC keeps each extraction in one log entry. The budget spans all groups.
  private func ExtractComponents(components: array<ref<IComponent>>, out remaining: Int32) -> String {
    let rows = " count=" + IntToString(ArraySize(components));
    let index = 0;
    while index < ArraySize(components) {
      if remaining <= 0 {
        return rows + " [truncated]";
      }

      let component = components[index];
      rows += " | " + IntToString(index);
      if IsDefined(component) {
        rows += " name=" + NameToString(component.GetName()) + " class=" + NameToString(component.GetClassName())
          + " enabled=" + ToString(component.IsEnabled())
          + " stamp=" + ToString(ResRef.GetHash(component.appearancePath)) + "/" + NameToString(component.appearanceName);
        let skinned = component as entSkinnedMeshComponent;
        let rigid = component as MeshComponent;
        if IsDefined(skinned) {
          rows += " mesh=" + ToString(ResourceAsyncRef.GetHash(skinned.mesh)) + " look=" + NameToString(skinned.meshAppearance);
        } else {
          if IsDefined(rigid) {
            rows += " mesh=" + ToString(ResourceAsyncRef.GetHash(rigid.mesh)) + " look=" + NameToString(rigid.meshAppearance);
          }
        }
      } else {
        rows += " [null]";
      }

      remaining -= 1;
      index += 1;
    }

    return rows;
  }

  private func ExtractGroup(group: ref<EntityBuilderAppearanceWrapper>, out remaining: Int32) -> String {
    if !IsDefined(group) {
      return " [wrapper unavailable]";
    }

    let header = "";
    let definition = group.GetDefinition();
    if IsDefined(definition) {
      header += " definition=" + NameToString(definition.name)
        + " proxy=" + ToString(ResourceAsyncRef.GetHash(definition.proxyMesh))
        + " dependencies=" + IntToString(ArraySize(definition.resolvedDependencies));
    } else {
      header += " [definition unavailable]";
    }

    let resource = group.GetResource();
    if IsDefined(resource) {
      header += " provider=" + ToString(ResRef.GetHash(resource.path)) + " partType=" + NameToString(resource.partType);
    } else {
      header += " [resource unavailable]";
    }

    return header + this.ExtractComponents(group.GetComponents(), remaining);
  }

  // [Temporary] ATS compares object identity within a single assembly. Names can repeat.
  private func AssemblyComponents(components: array<ref<IComponent>>, out remaining: Int32) -> String {
    let report = " count=" + IntToString(ArraySize(components));
    let index = 0;
    while index < ArraySize(components) {
      if remaining <= 0 {
        return report + " [truncated]";
      }

      let component = components[index];
      if IsDefined(component) {
        report += " | " + ToString(SkinShakerObjectToken(component)) + "=" + NameToString(component.GetName())
          + SkinShakerComponentOrigin(component);
      } else {
        report += " | null";
      }

      remaining -= 1;
      index += 1;
    }

    return report;
  }

  private func AssemblyGroup(group: ref<EntityBuilderAppearanceWrapper>, out remaining: Int32) -> String {
    if !IsDefined(group) {
      return " [no wrapper]";
    }

    let report = "";
    let resource = group.GetResource();
    let definition = group.GetDefinition();

    if IsDefined(resource) {
      report += " provider=" + ToString(ResRef.GetHash(resource.path)) + " part=" + NameToString(resource.partType);
    }

    if IsDefined(definition) {
      report += " definition=" + NameToString(definition.name) + " definitionHash=" + ToString(NameToHash(definition.name))
        + " parent=" + NameToString(definition.parentAppearance) + " tags=";

      for tag in definition.visualTags.tags {
        report += ToString(NameToHash(tag)) + ",";
      }

      report += " inherited=";

      for inherited in definition.inheritedVisualTags.tags {
        report += ToString(NameToHash(inherited)) + ",";
      }
    }

    return report + this.AssemblyComponents(group.GetComponents(), remaining);
  }

  private func AssemblyExtract(builder: ref<EntityBuilderWrapper>, generation: Uint64) -> Void {
    let remaining = 256;
    let item: ItemID;
    let phase = n"Template";
    if builder.HasCustomAppearances() {
      phase = n"Custom";
    }

    let empty: wref<IScriptable>;
    let mark = SkinShakerAssemblyMark(generation, builder.GetEntityID(), 0ul, phase, empty);
    let report = "phase=Extract mark=" + ToString(mark) + " type=" + NameToString(builder.GetEntityType())
      + " requested=" + NameToString(builder.GetAppearanceName()) + " hasEntity=" + ToString(builder.HasEntity());
    report += " builderPath=" + ToString(ResRef.GetHash(builder.GetTemplatePath()));
    let params = builder.GetEntityParams();

    if IsDefined(params) {
      report += " params=" + IntToString(ArraySize(params.parameters));
      for parameter in params.parameters {
        if IsDefined(parameter) {
          report += " " + NameToString(parameter.GetClassName());
        }
      }
    }

    let template = builder.GetTemplate();
    if IsDefined(template) {
      let templateResource = template.GetResource();

      if IsDefined(templateResource) {
        report += " resourcePath=" + ToString(ResRef.GetHash(templateResource.path));
      }

      report += " templateAppearance=" + NameToString(template.GetAppearanceName());

      if builder.HasEntity() {
        let entity = template.GetEntity();
        if IsDefined(entity) {
          report += " object=" + ToString(SkinShakerObjectToken(entity)) + SkinShakerAssemblyTags(entity);
        }
      }

      report += " || template" + this.AssemblyComponents(template.GetComponents(), remaining);
    }

    if builder.HasAppearance() {
      report += " || main" + this.AssemblyGroup(builder.GetAppearance(), remaining);
    }

    if builder.HasCustomAppearances() {
      for group in builder.GetCustomAppearances() {
        if remaining <= 0 {
          report += " [truncated]";
          break;
        }

        report += " || custom" + this.AssemblyGroup(group, remaining);
      }
    }

    SkinShakerAssemblyEvidence(generation, builder.GetEntityID(), builder.GetRecordID(), item, item, report);
  }

  private func AssemblyPhase(evt: ref<EntityLifecycleEvent>, phase: CName) -> Void {
    let generation = SkinShakerAssemblyWatch();
    if generation == 0ul {
      return;
    }

    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) || ResRef.GetHash(weapon.GetTemplatePath()) != SkinShakerWatchedTemplate() {
      return;
    }

    let remaining = 256;
    let token = SkinShakerObjectToken(weapon);
    let initialized: wref<IScriptable>;
    if Equals(phase, n"Initialize") {
      initialized = weapon;
    }

    let mark = SkinShakerAssemblyMark(generation, weapon.GetEntityID(), token, phase, initialized);
    let item = weapon.GetItemID();
    let dataID: ItemID;
    let report = "phase=" + NameToString(phase) + " mark=" + ToString(mark)
      + " valid=" + ToString(ItemID.IsValid(item)) + " object=" + ToString(token);

    // [Temporary] ATS2 checks the independent item-data reference even when GetItemID is empty.
    if NotEquals(phase, n"Assemble") {
      let data: ref<gameItemData> = weapon.GetItemData();
      report += " hasData=" + ToString(IsDefined(data));

      if IsDefined(data) {
        dataID = data.GetID();
        report += " dataObject=" + ToString(SkinShakerObjectToken(data))
          + " dataValid=" + ToString(ItemID.IsValid(dataID));
      }

      report += " appearance=" + NameToString(weapon.GetCurrentAppearanceName())
        + " color=" + NameToString(weapon.GetCurrentColorVariantName());
    }

    report += SkinShakerAssemblyTags(weapon) + this.AssemblyComponents(weapon.GetComponents(), remaining);
    SkinShakerAssemblyEvidence(generation, weapon.GetEntityID(), ItemID.GetTDBID(item), item, dataID, report);
  }

  private cb func OnWeaponAssemble(evt: ref<EntityLifecycleEvent>) -> Void {
    this.AssemblyPhase(evt, n"Assemble");
  }

  private cb func OnWeaponInitialize(evt: ref<EntityLifecycleEvent>) -> Void {
    this.AssemblyPhase(evt, n"Initialize");
  }

  private cb func OnWeaponAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    this.AssemblyPhase(evt, n"Attach");
  }

  private cb func OnWeaponReassemble(evt: ref<EntityLifecycleEvent>) -> Void {
    this.AssemblyPhase(evt, n"Reassemble");
  }

  private cb func OnWeaponAfterAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    this.AssemblyPhase(evt, n"AfterAttach");
  }

  // [Temporary, Entity/Extract] Only the private alias may claim this watch's detached attachments.
  private func AppendAttachments(builder: ref<EntityBuilderWrapper>, generation: Uint64) -> String {
    if !builder.HasAppearance() || builder.HasCustomAppearances() {
      return " unexpected groups";
    }

    let group = builder.GetAppearance();
    let expected = Equals(builder.GetAppearanceName(), n"if_axl10b_silver") ? n"default" : n"neon2";

    if !IsDefined(group) || !IsDefined(group.GetResource()) || !IsDefined(group.GetDefinition())
      || ResRef.GetHash(group.GetResource().path) != ResRef.GetHash(r"base\\weapons\\firearms\\handgun\\tsunami_nue\\w_handgun__tsunami_nue.app")
      || NotEquals(group.GetDefinition().name, expected) {
      return " wrong main";
    }

    let attachments = SkinShakerTakeAttachments(generation) as FittedAttachments;

    if !IsDefined(attachments) {
      return " unarmed";
    }

    return attachments.Append(group);
  }

  private cb func OnTemplateExtract(evt: ref<EntityBuilderEvent>) -> Void {
    let path = SkinShakerWatchedTemplate();
    if path == 0ul {
      return;
    }

    let builder = evt.GetEntityBuilder();
    if !IsDefined(builder) || ResRef.GetHash(builder.GetTemplatePath()) != path {
      return;
    }

    let generation = SkinShakerAssemblyWatch();
    if generation != 0ul {
      if Equals(builder.GetAppearanceName(), n"if_axl7_fitted") || Equals(builder.GetAppearanceName(), n"if_axl10b_silver") {
        let empty: ItemID;
        let detail = this.AppendAttachments(builder, generation);
        SkinShakerAssemblyEvidence(generation, builder.GetEntityID(), builder.GetRecordID(), empty, empty,
          "phase=AXL11cExtract alias=" + NameToString(builder.GetAppearanceName()) + detail);
      }

      this.AssemblyExtract(builder, generation);
      return;
    }

    let remaining = 256;
    let report = "requested=" + NameToString(builder.GetAppearanceName()) + " || template";
    let template: ref<EntityBuilderTemplateWrapper> = builder.GetTemplate();
    if IsDefined(template) {
      report += this.ExtractComponents(template.GetComponents(), remaining);
    } else {
      report += " [wrapper unavailable]";
    }

    report += " || main";
    if builder.HasAppearance() {
      report += this.ExtractGroup(builder.GetAppearance(), remaining);
    } else {
      report += " [absent]";
    }

    if builder.HasCustomAppearances() {
      let groups = builder.GetCustomAppearances();
      report += " || customCount=" + IntToString(ArraySize(groups));
      let index = 0;
      while index < ArraySize(groups) {
        if index >= 32 || remaining <= 0 {
          report += " [truncated]";
          break;
        }

        report += " || custom=" + IntToString(index) + this.ExtractGroup(groups[index], remaining);
        index += 1;
      }
    } else {
      report += " || customCount=0";
    }

    SkinShakerExtractionEvidence(builder.GetEntityID(), path, 256 - remaining, report);
  }

  private cb func OnBeforeStart(evt: ref<GameSessionEvent>) -> Void {
    if !this.enabled {
      return;
    }
    this.active = false;
    this.ReleaseListeners();
    this.epoch += 1;
    this.nextBinding = 0;
    this.active = !evt.IsPreGame();
    if this.active {
      this.Emit(n"Session/Begin");
    } else {
      this.Emit(n"Session/Pregame");
    }
  }

  private cb func OnReady(evt: ref<GameSessionEvent>) -> Void {
    if this.active && !evt.IsPreGame() {
      this.Emit(n"Session/Ready");
    }
  }

  private cb func OnBeforeEnd(evt: ref<GameSessionEvent>) -> Void {
    if this.active {
      this.active = false;
      this.Emit(n"Session/End");
    }
    this.ReleaseListeners();
  }

  private func ReleaseListeners() -> Void {
    if IsDefined(this.world) {
      this.world.Unbind();
      this.world = null;
    }
    if IsDefined(this.preview) {
      this.preview.Unbind();
      this.preview = null;
    }
  }

  // Capture the active player's registration before entering the part operation.
  public func WorldListeners(owner: ref<GameObject>) -> ref<SkinShakerOwnerListeners> {
    let listeners = this.world;
    if this.active && IsDefined(listeners) && listeners.Matches(owner) {
      return listeners;
    }
    return null;
  }

  // Called on the verified native context only, in response to attach/ready or inventory demand.
  public func BindOwner(epoch: Int32, context: Int32) -> Int32 {
    if !this.active || epoch != this.epoch {
      return -1;
    }

    let game = GetGameInstance();
    let owner: ref<GameObject>;
    let listeners: ref<SkinShakerOwnerListeners>;
    if context == 1 {
      owner = GetPlayer(game);
      listeners = this.world;
    } else {
      if context != 2 {
        return -1;
      }
      let players = GameInstance.GetPlayerSystem(game);
      if IsDefined(players) {
        owner = players.GetInventoryPuppet();
      }
      listeners = this.preview;
    }

    if IsDefined(owner) && IsDefined(listeners) && listeners.Matches(owner) {
      return 0;
    }

    if IsDefined(listeners) {
      listeners.Unbind();
    }
    if context == 1 {
      this.world = null;
    } else {
      this.preview = null;
    }

    if !IsDefined(owner) {
      return -2;
    }

    this.nextBinding += 1;
    listeners = new SkinShakerOwnerListeners();
    if !listeners.Bind(owner, epoch, context, this.nextBinding) {
      return -3;
    }

    if context == 1 {
      this.world = listeners;
    } else {
      this.preview = listeners;
    }
    return 1;
  }
}

public static func SkinShakerBindOwner(epoch: Int32, context: Int32) -> Int32 {
  let service = SkinShakerNotificationService.Get();
  if IsDefined(service) {
    return service.BindOwner(epoch, context);
  }
  return -1;
}

public static func SkinShakerNotifyLifecycle(kind: CName) -> Void {
  let service = SkinShakerNotificationService.Get();
  if IsDefined(service) {
    service.Note(kind);
  }
}

@wrapMethod(PlayerPuppet)
protected cb func OnGameAttached() -> Bool {
  let result = wrappedMethod();
  SkinShakerNotifyLifecycle(n"Player/Attached");
  return result;
}

@wrapMethod(gameuiInventoryGameController)
protected cb func OnInitialize() -> Bool {
  let result = wrappedMethod();
  SkinShakerNotifyLifecycle(n"Inventory/Open");
  return result;
}

@wrapMethod(gameuiInventoryGameController)
protected cb func OnUninitialize() -> Bool {
  let result = wrappedMethod();
  SkinShakerNotifyLifecycle(n"Inventory/Close");
  return result;
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnDelayedItemEquipped(evt: ref<DelayedItemEquipped>) -> Bool {
  let result = wrappedMethod(evt);
  SkinShakerNotifyLifecycle(n"Inventory/BindingOpportunity");
  return result;
}

// EN follow-up: installations and replacements both entered this method, without
// InventoryScriptCallback.OnPartAdded. Preserve the original outcome and registration scope.
@wrapMethod(ItemModificationSystem)
private final func InstallItemPart(obj: ref<GameObject>, itemID: ItemID, partItemID: ItemID, opt slotID: TweakDBID) -> Bool {
  let listeners: ref<SkinShakerOwnerListeners>;
  let service = SkinShakerNotificationService.Get();
  if IsDefined(service) {
    listeners = service.WorldListeners(obj);
  }
  if IsDefined(listeners) {
    SkinShakerTraceChoice(n"BeforeInstall", obj, itemID, partItemID);
  }

  let result = wrappedMethod(obj, itemID, partItemID, slotID);

  if result && IsDefined(listeners) {
    SkinShakerTraceChoice(n"AfterInstall", obj, itemID, partItemID);
    listeners.NotifyInstalledPart(itemID, partItemID);
  }
  return result;
}

// [Temporary] W2c. Called only by the verified update. The two logged identities are
// the saved visual and the actual GetItemData result, including their original flags.
public static func SkinShakerWardrobeSets(sample: Uint64) -> Int32 {
  let generation = SkinShakerWardrobeWatch();

  if generation == 0ul || !SkinShakerRequestContext(generation) {
    return -1;
  }

  let game = GetGameInstance();
  let player = GetPlayer(game);
  let wardrobe = GameInstance.GetWardrobeSystem(game);
  let transaction = GameInstance.GetTransactionSystem(game);

  if !IsDefined(player) || !IsDefined(wardrobe) || !IsDefined(transaction) {
    return -2;
  }

  let count = 0;
  let sets = wardrobe.GetClothingSets();

  for outfit in sets {
    if IsDefined(outfit) {
      for entry in outfit.clothingList {
        let donor = entry.visualItem;

        if ItemID.IsValid(donor) {
          let data: ref<gameItemData> = transaction.GetItemData(player, donor);
          let returned = ItemID.None();

          if IsDefined(data) {
            returned = data.GetID();
          }

          SkinShakerAssemblyEvidence(generation, player.GetEntityID(), ItemID.GetTDBID(donor), donor, returned,
            "phase=W2cSet read=" + ToString(sample) + " set=" + ToString(outfit.setID)
            + " area=" + ToString(entry.areaType) + " hasData=" + ToString(IsDefined(data)));
          count += 1;
        }
      }
    }
  }

  return count;
}

// [Temporary] W2c. Observe the actual slot-zero return inside ChangeEnter/ChangeExit.
// Other callers also reach this getter. Only interpret nested marks on the same thread.
@wrapMethod(EquipmentSystemPlayerData)
public final const func GetItemInEquipSlot(areaType: gamedataEquipmentArea, slotIndex: Int32) -> ItemID {
  let target = wrappedMethod(areaType, slotIndex);
  let generation = SkinShakerWardrobeWatch();

  if generation != 0ul && Equals(areaType, gamedataEquipmentArea.Weapon) {
    SkinShakerWardrobeTrace(generation, n"W3EquipSlot", this.m_owner, target, "index=" + IntToString(slotIndex), false);
  }

  return target;
}

@wrapMethod(EquipmentSystemPlayerData)
private final func ClearPreviewItem(area: gamedataEquipmentArea) -> Void {
  let generation = SkinShakerWardrobeWatch();
  let empty: ItemID;

  if generation != 0ul {
    SkinShakerWardrobeTrace(generation, n"W2cClearPreview", this.m_owner, empty, "area=" + ToString(area), false);
  }

  wrappedMethod(area);
}

@wrapMethod(EquipmentSystemPlayerData)
public final func OnResetItemAppearance(resetItemID: ItemID) -> Void {
  let generation = SkinShakerWardrobeWatch();
  let entry = SkinShakerWardrobeTrace(generation, n"W2cResetEvent", this.m_owner, resetItemID, "", false);
  wrappedMethod(resetItemID);

  if entry != 0ul {
    SkinShakerWardrobeTrace(generation, n"W2cResetEventExit", this.m_owner, resetItemID, "entry=" + ToString(entry), true);
  }
}

@wrapMethod(EquipmentSystemPlayerData)
private final func ResetItemAppearance(area: gamedataEquipmentArea, opt force: Bool) -> Void {
  let generation = SkinShakerWardrobeWatch();
  let empty: ItemID;
  let entry: Uint64;

  if generation != 0ul {
    entry = SkinShakerWardrobeTrace(generation, n"W2cResetEnter", this.m_owner, empty, "area=" + ToString(area) + " force=" + ToString(force), false);
  }

  wrappedMethod(area, force);

  if entry != 0ul {
    SkinShakerWardrobeTrace(generation, n"W2cResetExit", this.m_owner, empty, "entry=" + ToString(entry), false);
  }
}

@wrapMethod(EquipmentSystemPlayerData)
public final func OnEquipProcessVisualTags(itemID: ItemID) -> Void {
  SkinShakerWardrobeTrace(SkinShakerWardrobeWatch(), n"W2cEquipTags", this.m_owner, itemID, "", false);
  wrappedMethod(itemID);
}

// [Temporary] W2n. Only sample on explicit reads, outside the visual selector.
public static func SkinShakerWeaponStats(sample: Uint64) -> Int32 {
  let generation = SkinShakerWardrobeWatch();

  if generation == 0ul || !SkinShakerRequestContext(generation) {
    return -1;
  }

  let game = GetGameInstance();
  let players = GameInstance.GetPlayerSystem(game);

  if !IsDefined(players) || !IsDefined(GameInstance.GetTransactionSystem(game))
    || !IsDefined(GameInstance.GetStatsSystem(game)) {
    return -2;
  }

  let count = SkinShakerMountedStats(generation, sample, GetPlayer(game), "world");
  return count + SkinShakerMountedStats(generation, sample, players.GetInventoryPuppet(), "preview");
}

// The entity and item can have distinct stat objects. Capture both and the scope on the mounted data.
public static func SkinShakerMountedStats(generation: Uint64, sample: Uint64, owner: ref<GameObject>, context: String) -> Int32 {
  if !IsDefined(owner) {
    return 0;
  }

  let transaction = GameInstance.GetTransactionSystem(owner.GetGame());
  let weapon = transaction.GetItemInSlot(owner, t"AttachmentSlots.WeaponRight") as WeaponObject;

  if !IsDefined(weapon) {
    return 0;
  }

  let data: ref<gameItemData> = weapon.GetItemData();

  if !IsDefined(data) {
    return 0;
  }

  let item = weapon.GetItemID();
  let entity = weapon.GetEntityID();
  let root = ItemID.GetTDBID(item);
  let prefix = "phase=W2n read=" + ToString(sample) + " context=" + context;
  let installed: array<InnerItemData>;
  data.GetItemParts(installed);

  for entry in installed {
    SkinShakerAssemblyEvidence(generation, entity, root, item, InnerItemData.GetItemID(entry),
      prefix + " installed=" + TDBID.ToStringDEBUG(InnerItemData.GetSlotID(entry)));
  }

  let scope: ItemID;
  let part: InnerItemData;
  let scopeReport = " scope=absent";

  if data.HasPartInSlot(t"AttachmentSlots.Scope") {
    data.GetItemPart(part, t"AttachmentSlots.Scope");
    scope = InnerItemData.GetItemID(part);
    scopeReport = " scope=" + TDBID.ToStringDEBUG(ItemID.GetTDBID(scope));

    if InnerItemData.HasStatData(part, gamedataStatType.ZoomLevel) {
      scopeReport += " zoom=" + ToString(InnerItemData.GetStatValueByType(part, gamedataStatType.ZoomLevel));
    }
  }

  SkinShakerAssemblyEvidence(generation, entity, root, item, scope, prefix + " hasScope=" + ToString(weapon.HasScope()) + scopeReport);

  let stats = GameInstance.GetStatsSystem(owner.GetGame());
  let itemStats = data.GetStatsObjectID();
  let entityStats = Cast<StatsObjectID>(entity);
  let selected: array<gamedataStatType> = [
    gamedataStatType.DamagePerHit, gamedataStatType.EffectiveDamagePerHit,
    gamedataStatType.ArmorPenetrationBonus, gamedataStatType.CanWeaponIgnoreArmor,
    gamedataStatType.HeadshotDamageMultiplier, gamedataStatType.ScopeFOV, gamedataStatType.ScopeOffset,
    gamedataStatType.CritChance, gamedataStatType.ZoomLevel, gamedataStatType.EffectiveRange,
    gamedataStatType.Handling, gamedataStatType.CycleTime, gamedataStatType.SpreadDefaultX,
    gamedataStatType.RecoilKickMax, gamedataStatType.RecoilDir, gamedataStatType.RecoilAngle,
    gamedataStatType.SwaySideMaximumAngleDistance, gamedataStatType.SwaySideBottomAngleLimit
  ];

  for source in ["entity", "item"] {
    let id = Equals(source, "entity") ? entityStats : itemStats;
    let label = prefix + " source=" + source + " stats=" + ToString(id.entityHash) + "/" + ToString(id.idType);

    if !StatsObjectID.IsDefined(id) {
      SkinShakerAssemblyEvidence(generation, entity, root, item, data.GetID(), label + " undefined");
    } else {
      let details = stats.GetStatDetails(id);
      SkinShakerAssemblyEvidence(generation, entity, root, item, data.GetID(), label + " details=" + IntToString(ArraySize(details)));

      for kind in selected {
        let report = label + " stat=" + ToString(kind) + " effective=" + ToString(stats.GetStatValue(id, kind));

        if Equals(source, "item") && data.HasStatData(kind) {
          report += " data=" + ToString(data.GetStatValueByType(kind)) + " bare=" + ToString(data.GetBareStatValueByType(kind));
        }

        let found = false;

        for detail in details {
          if Equals(detail.statType, kind) {
            found = true;
            report += " detail=" + ToString(detail.value) + " modifiers=" + IntToString(ArraySize(detail.modifiers));

            for modifier in detail.modifiers {
              report += " [" + ToString(modifier.modifierType) + "=" + ToString(modifier.value) + "]";
            }
          }
        }

        if !found {
          report += " detail=unavailable";
        }

        SkinShakerAssemblyEvidence(generation, entity, root, item, data.GetID(), report);
      }
    }
  }

  return 1;
}

// [Temporary] W3. Observe the hand assignment, state-machine choice and gameplay consumer.
// No extra equipment queries from state-machine or inventory callbacks.
@wrapMethod(EquipmentSystemPlayerData)
private final func SetSlotActiveItem(slot: EquipmentManipulationRequestSlot, item: ItemID) -> Void {
  if Equals(slot, EquipmentManipulationRequestSlot.Right) || Equals(slot, EquipmentManipulationRequestSlot.Both) {
    SkinShakerWardrobeTrace(SkinShakerWardrobeWatch(), n"W3SetHand", this.m_owner, item,
      "slot=" + ToString(slot) + " owner=" + ToString(SkinShakerObjectToken(this.m_owner)), false);
  }

  wrappedMethod(slot, item);
}

@wrapMethod(EquipmentBaseTransition)
protected final const func GetSlotActiveItem(const scriptInterface: ref<StateGameScriptInterface>, stateMachineInstanceData: StateMachineInstanceData) -> ItemID {
  let item = wrappedMethod(scriptInterface, stateMachineInstanceData);
  let generation = SkinShakerWardrobeWatch();

  if generation != 0ul && IsDefined(this as EquipCycleInitEvents) {
    SkinShakerWardrobeTrace(generation, n"W3Transition", scriptInterface.executionOwner, item,
      "machine=" + NameToString(stateMachineInstanceData.referenceName)
      + " owner=" + ToString(SkinShakerObjectToken(scriptInterface.executionOwner)), false);
  }

  return item;
}

@wrapMethod(EquipmentBaseTransition)
protected final const func HandleWeaponEquip(scriptInterface: ref<StateGameScriptInterface>, stateContext: ref<StateContext>, stateMachineInstanceData: StateMachineInstanceData, item: ItemID, isLeftWeapon: Bool) -> Void {
  let generation = SkinShakerWardrobeWatch();

  if generation != 0ul && !isLeftWeapon {
    SkinShakerWardrobeTrace(generation, n"W3GameplayEquip", scriptInterface.executionOwner, item,
      "owner=" + ToString(SkinShakerObjectToken(scriptInterface.executionOwner)), false);
  }

  wrappedMethod(scriptInterface, stateContext, stateMachineInstanceData, item, isLeftWeapon);
}

// [Temporary, VerifiedEngineContext] Bracket diagnostic getter calls so they cannot be
// mistaken for natural visual selection. Return the number of mounted stat samples.
public static func SkinShakerWorldSelection(sample: Uint64) -> Int32 {
  let generation = SkinShakerWardrobeWatch();

  if generation == 0ul || !SkinShakerRequestContext(generation) {
    return -1;
  }

  let game = GetGameInstance();
  let player = GetPlayer(game);
  let transaction = GameInstance.GetTransactionSystem(game);

  if !IsDefined(player) || !IsDefined(transaction) {
    return -2;
  }

  let equipment = EquipmentSystem.GetData(player);

  if !IsDefined(equipment) {
    return -2;
  }

  let area = gamedataEquipmentArea.Weapon;
  let right = t"AttachmentSlots.WeaponRight";
  let label = "read=" + ToString(sample) + " owner=" + ToString(SkinShakerObjectToken(player));
  let empty: ItemID;
  SkinShakerWardrobeTrace(generation, n"W3ReadBegin", player, empty, label, false);
  let index = 0;

  for item in EquipmentSystem.GetItemsInArea(player, area) {
    let report = label + " index=" + IntToString(index);
    let returned = ItemID.None();

    if ItemID.IsValid(item) {
      let data: ref<gameItemData> = transaction.GetItemData(player, item);

      if IsDefined(data) {
        returned = data.GetID();
        let id = data.GetStatsObjectID();
        report += " quest=" + ToString(data.HasTag(n"Quest")) + " stats=" + ToString(id.entityHash) + "/" + ToString(id.idType);
      }
    }

    SkinShakerAssemblyEvidence(generation, player.GetEntityID(), ItemID.GetTDBID(item), item, returned, "phase=W3Slot " + report);
    index += 1;
  }

  SkinShakerWardrobeTrace(generation, n"W3Area", player, equipment.GetActiveItem(area), label, false);
  SkinShakerWardrobeTrace(generation, n"W3Wheel", player, equipment.GetActiveWeapon(), label, false);
  SkinShakerWardrobeTrace(generation, n"W3Hand", player, equipment.GetSlotActiveWeapon(), label, false);
  SkinShakerWardrobeTrace(generation, n"W3Visual", player, equipment.GetVisualItemInSlot(area, right, true), label, false);
  SkinShakerWardrobeTrace(generation, n"W3ReadEnd", player, empty, label, false);
  return SkinShakerWeaponStats(sample);
}

// [Temporary] W3b. Only pass copied values between the update thread and CET.
public static native func SkinShakerArmRegistration(generation: Uint64, owner: Uint64, target: ItemID, donor: ItemID) -> Bool
public static native func SkinShakerRegistrationAppearance(generation: Uint64, owner: Uint64, item: ItemID, garment: CName, original: ItemID) -> ItemID

// [Temporary, VerifiedEngineContext] Pin the unique equipped Neon target and the drawn
// Default donor for this watch. No item creation, equipment or transaction writes.
public static func SkinShakerWorldRegistration(sample: Uint64) -> Int32 {
  let generation = SkinShakerWardrobeWatch();

  if generation == 0ul || !SkinShakerRequestContext(generation) {
    return -1;
  }

  let game = GetGameInstance();
  let player = GetPlayer(game);
  let transaction = GameInstance.GetTransactionSystem(game);

  if !IsDefined(player) || !IsDefined(transaction) {
    return -2;
  }

  let weapon = transaction.GetItemInSlot(player, t"AttachmentSlots.WeaponRight") as WeaponObject;

  if !IsDefined(weapon) || ItemID.GetTDBID(weapon.GetItemID()) != t"Items.Preset_Nue_Default" {
    return -5;
  }

  let target: ItemID;
  let donor: ItemID;

  for item in EquipmentSystem.GetItemsInArea(player, gamedataEquipmentArea.Weapon) {
    if ItemID.GetTDBID(item) == t"Items.Preset_Nue_Neon" {
      if ItemID.IsValid(target) {
        return -6;
      }

      target = item;
    }

    if item == weapon.GetItemID() {
      donor = item;
    }
  }

  if !ItemID.IsValid(target) || !ItemID.IsValid(donor) {
    return -7;
  }

  let targetData: ref<gameItemData> = transaction.GetItemData(player, target);
  let donorData: ref<gameItemData> = transaction.GetItemData(player, donor);

  if !IsDefined(targetData) || !IsDefined(donorData)
    || targetData.GetID() != target || donorData.GetID() != donor {
    return -8;
  }

  if targetData.HasTag(n"Quest") || donorData.HasTag(n"Quest") {
    return -9;
  }

  if !SkinShakerArmRegistration(generation, SkinShakerObjectToken(player), target, donor) {
    return -10;
  }

  SkinShakerAssemblyEvidence(generation, player.GetEntityID(), ItemID.GetTDBID(target), target, donor,
    "phase=W3bArmed afterRead=" + ToString(sample));
  return 1;
}

// [Temporary] AXL11c. Hold only pending reads on the player, never live component handles.
public class SkinShakerNueObservation extends IScriptable {
  private let generation: Uint64;
  private let samples: array<ref<PackageSample>>;
  private let root: ref<ResourceToken>;
  private let verified: Bool;
  private let target: wref<WeaponObject>;

  private let scope: ResRef;
  private let scopeFinish: CName;
  private let muzzle: ResRef;
  private let muzzleFinish: CName;
  public let currentAlias: CName;
  public let nextAlias: CName;
  public let finish: CName;

  // [Verified update] Capture the original providers before extraction replaces their stamps.
  public func Capture(weapon: ref<WeaponObject>, scope: ResRef, scopeFinish: CName, muzzle: ResRef, muzzleFinish: CName) -> Void {
    this.target = weapon;
    this.scope = scope;
    this.scopeFinish = scopeFinish;
    this.muzzle = muzzle;
    this.muzzleFinish = muzzleFinish;
  }

  // [Verified update] Require the same weapon and the previously requested appearance.
  public func IsCurrent(weapon: ref<WeaponObject>) -> Bool {
    let target: ref<WeaponObject> = this.target;
    return Equals(target, weapon) && Equals(weapon.GetCurrentAppearanceName(), this.currentAlias);
  }

  // [Verified update] Load new detached packages for every pass.
  public func Begin(generation: Uint64, silver: Bool) -> Void {
    this.generation = generation;
    this.verified = false;
    this.nextAlias = silver ? n"if_axl10b_silver" : n"if_axl7_fitted";
    this.finish = silver ? n"default" : n"neon2";
    let body = new PackageSample();
    let optic = new PackageSample();
    let power = new PackageSample();
    this.root = GameInstance.GetResourceDepot().LoadResource(r"base\\weapons\\weapon_root.ent");
    body.Begin(r"base\\weapons\\firearms\\handgun\\tsunami_nue\\w_handgun__tsunami_nue.app", this.finish, n"None");
    optic.Begin(this.scope, this.scopeFinish, n"Scope");
    power.Begin(this.muzzle, this.muzzleFinish, n"Power Module");
    this.samples = [body, optic, power];
  }

  private func Trace(weapon: ref<WeaponObject>, report: String) -> Void {
    let empty: ItemID;
    let physical = weapon.GetItemID();
    SkinShakerAssemblyEvidence(this.generation, weapon.GetEntityID(), ItemID.GetTDBID(physical),
      physical, empty, "phase=AXL11c " + report);
  }

  // [Verified update] Check the private alias and live attachments again before handoff.
  public func Compare(generation: Uint64, weapon: ref<WeaponObject>, scope: ResRef, scopeFinish: CName,
    muzzle: ResRef, muzzleFinish: CName, apply: Bool) -> Int32 {
    let combined = NotEquals(this.currentAlias, n"None");

    if !this.IsCurrent(weapon) || generation != this.generation || ArraySize(this.samples) != 3 {
      return -32;
    }

    if !combined && (!this.samples[1].Matches(scope, scopeFinish) || !this.samples[2].Matches(muzzle, muzzleFinish)) {
      return -32;
    }

    if apply && !this.verified {
      return -27;
    }

    this.verified = false;

    if !IsDefined(this.root) || this.root.IsFailed() {
      return -21;
    }

    if !this.root.IsLoaded() {
      return 0;
    }

    let template = this.root.GetResource() as entEntityTemplate;

    if !IsDefined(template) || ResRef.GetHash(template.path) != ResRef.GetHash(weapon.GetTemplatePath())
      || ArraySize(template.appearances) != 2 {
      return -24;
    }

    let mapped = template.appearances[Equals(this.finish, n"default") ? 1 : 0];

    if NotEquals(mapped.name, this.nextAlias) || NotEquals(mapped.appearanceName, this.finish)
      || ResourceAsyncRef.GetHash(mapped.appearanceResource) != ResRef.GetHash(r"base\\weapons\\firearms\\handgun\\tsunami_nue\\w_handgun__tsunami_nue.app") {
      return -25;
    }

    let pending = false;
    let labels = ["body", "scope", "muzzle"];
    let index = 0;

    for sample in this.samples {
      let report: String;
      let status = sample.Read(report);
      this.Trace(weapon, "group=" + labels[index] + " status=" + ToString(status) + report);

      if status < 0 {
        return status;
      }

      pending = pending || status == 0;
      index += 1;
    }

    if pending {
      return 0;
    }

    index = 0;

    for group in this.samples {
      let rows = "";

      for component in group.rows {
        rows += " |" + group.Describe(component);
      }

      this.Trace(weapon, "decoded=" + labels[index] + rows);

      if index > 0 && !group.MatchesMounted(weapon, combined) {
        this.Trace(weapon, "mismatch=" + labels[index]);
        return -33;
      }

      index += 1;
    }

    let prepared = new FittedAttachments();
    let projection: String;
    let valid = prepared.Prepare(weapon, this.samples, this.finish, projection);
    this.Trace(weapon, "valid=" + ToString(valid) + " apply=" + ToString(apply) + projection);

    if !valid {
      return -34;
    }

    if !apply {
      this.verified = true;
      return 1;
    }

    if !SkinShakerPublishAttachments(generation, prepared) {
      return -38;
    }

    ArrayClear(this.samples);
    this.root = null;
    this.currentAlias = this.nextAlias;
    return 1;
  }
}

@addField(PlayerPuppet)
public let ssNueObservation: ref<SkinShakerNueObservation>;

// [Temporary, verified update] Fit the inventory weapon or reset then equip its active item.
public static func SkinShakerArchiveRequest(mode: Uint64) -> Int32 {
  let generation = SkinShakerWardrobeWatch();

  if !SkinShakerRequestContext(generation) || mode == 8ul || mode > 9ul {
    return -5;
  }

  let game = GetGameInstance();
  let player = GetPlayer(game);
  if mode == 0ul && IsDefined(player) {
    player.ssNueObservation = null;
    return 1;
  }

  let transaction = GameInstance.GetTransactionSystem(game);

  if !IsDefined(player) || !IsDefined(transaction) {
    return -6;
  }

  let players = GameInstance.GetPlayerSystem(game);

  if !IsDefined(players) {
    return -6;
  }

  let owner: ref<GameObject> = players.GetInventoryPuppet();

  if !IsDefined(owner) || Equals(owner, player) {
    return -7;
  }

  let right = t"AttachmentSlots.WeaponRight";
  let weapon = transaction.GetItemInSlot(owner, right) as WeaponObject;
  let world = transaction.GetItemInSlot(player, right) as WeaponObject;

  if !IsDefined(weapon) || !weapon.IsAttached() || !IsDefined(world) || Equals(weapon, world) {
    return -7;
  }

  let physical = weapon.GetItemID();
  let original = world.GetItemID();
  let data: ref<gameItemData> = weapon.GetItemData();
  let source: ref<gameItemData> = world.GetItemData();

  if ItemID.GetTDBID(physical) != t"Items.Preset_Nue_Default" || ItemID.GetTDBID(original) != ItemID.GetTDBID(physical)
    || ItemID.GetRngSeed(original) != ItemID.GetRngSeed(physical) || !IsDefined(data) || !IsDefined(source)
    || source.HasTag(n"Quest") || data.HasTag(n"Quest") {
    return -8;
  }

  let scope: ResRef;
  let scopeFinish: CName;
  let muzzle: ResRef;
  let muzzleFinish: CName;

  if !data.HasPartInSlot(t"AttachmentSlots.Scope") || !data.HasPartInSlot(t"AttachmentSlots.PowerModule")
    || !MountedPart(weapon, n"Scope", scope, scopeFinish) || !MountedPart(weapon, n"Muzzle", muzzle, muzzleFinish) {
    return -28;
  }

  if mode == 1ul {
    player.ssNueObservation = new SkinShakerNueObservation();
    player.ssNueObservation.Capture(weapon, scope, scopeFinish, muzzle, muzzleFinish);
  }

  let trial = player.ssNueObservation;

  if !IsDefined(trial) || !trial.IsCurrent(weapon) {
    return -44;
  }

  if Equals(trial.currentAlias, n"None") {
    if !HasPreviewBarrels(weapon, r"base\\weapons\\firearms\\handgun\\tsunami_nue\\w_handgun__tsunami_nue.app") {
      return -41;
    }
  } else {
    let barrel: ResRef;
    let finish: CName;
    let expected = Equals(trial.currentAlias, n"if_axl10b_silver") ? n"default" : n"neon2";

    if !MountedPart(weapon, n"Barrel", barrel, finish) || NotEquals(finish, expected)
      || NotEquals(scopeFinish, finish) || NotEquals(muzzleFinish, finish)
      || ResRef.GetHash(barrel) != ResRef.GetHash(scope) || ResRef.GetHash(barrel) != ResRef.GetHash(muzzle) {
      return -40;
    }
  }

  if mode == 7ul || mode == 9ul {
    if NotEquals(trial.currentAlias, n"if_axl7_fitted") {
      return -45;
    }

    let empty: ItemID;
    let operation = mode == 7ul ? "ResetItemAppearance" : "EquipActiveItemInSlot";
    SkinShakerAssemblyEvidence(generation, weapon.GetEntityID(), ItemID.GetTDBID(physical), physical, empty,
      "phase=AXL11cRestore operation=" + operation + " owner=" + ToString(SkinShakerObjectToken(owner))
      + " weapon=" + ToString(SkinShakerObjectToken(weapon)));

    if mode == 7ul {
      transaction.ResetItemAppearance(owner, physical);
    } else {
      if NotEquals(transaction.GetItemAppearance(owner, physical), trial.currentAlias) {
        return -46;
      }

      // Capture the original entity before the call can replace the mounted weapon.
      let entity = weapon.GetEntityID();
      let equipped = transaction.EquipActiveItemInSlot(owner, right, true);
      SkinShakerAssemblyEvidence(generation, entity, ItemID.GetTDBID(physical), physical, empty,
        "phase=AXL11cEquip slot=" + TDBID.ToStringDEBUG(right)
        + " highPriority=true returned=" + ToString(equipped));
      return equipped ? 1 : 0;
    }

    return 1;
  }

  if mode == 4ul {
    let report = "";
    let result = ReplayScopeData(weapon, report);
    let empty: ItemID;
    SkinShakerAssemblyEvidence(generation, weapon.GetEntityID(), ItemID.GetTDBID(physical), physical, empty,
      "phase=AXL11cRail result=" + ToString(result) + report);
    return result;
  }

  if mode == 1ul || mode == 5ul || mode == 6ul {
    trial.Begin(generation, mode == 5ul);
    return 1;
  }

  let recordID = Equals(trial.finish, n"default") ? t"Items.IF_AXL10b_Nue_Default" : t"Items.IF_AXL7_Nue";
  let record = TweakDBInterface.GetWeaponItemRecord(recordID);
  let visual = ItemID.FromTDBID(recordID);

  if !IsDefined(record) || !ItemID.IsValid(visual) || NotEquals(record.EntityName(), n"weapon_root")
    || NotEquals(record.AppearanceResourceName(), n"Preset_Nue_Default")
    || NotEquals(record.AppearanceName(), trial.nextAlias) {
    return -9;
  }

  if transaction.GetItemQuantity(player, visual) != 0 || transaction.GetItemQuantity(owner, visual) != 0 {
    return -15;
  }

  let status = trial.Compare(generation, weapon, scope, scopeFinish, muzzle, muzzleFinish, mode == 3ul);

  if status < 0 {
    player.ssNueObservation = null;
  }

  if status != 1 || mode != 3ul {
    return status;
  }

  SkinShakerAssemblyEvidence(generation, weapon.GetEntityID(), recordID, physical, visual, "phase=AXL11c dispatch");
  transaction.ChangeItemAppearanceByItemID(owner, physical, visual);
  SkinShakerWardrobeTrace(generation, n"AXL11cReturned", owner, physical, NameToString(trial.nextAlias), false);
  return 1;
}

// [Temporary] AXL11c. [Verified update] Keep both right-hand observations under one
// sample number. Object tokens distinguish equal CRUIDs within a live snapshot.
private static func SkinShakerNueComponents(generation: Uint64, sample: Uint64, owner: ref<GameObject>, context: String) -> Int32 {
  let prefix = "phase=AXL11c sample=" + ToString(sample) + " context=" + context;
  let empty: ItemID;
  let noEntity: EntityID;
  let noRecord: TweakDBID;

  if !IsDefined(owner) {
    SkinShakerAssemblyEvidence(generation, noEntity, noRecord, empty, empty, prefix + " noOwner");
    return 0;
  }

  let transaction = GameInstance.GetTransactionSystem(owner.GetGame());

  if !IsDefined(transaction) {
    return -2;
  }

  let weapon = transaction.GetItemInSlot(owner, t"AttachmentSlots.WeaponRight") as WeaponObject;
  prefix += " owner=" + ToString(SkinShakerObjectToken(owner));

  if !IsDefined(weapon) {
    SkinShakerAssemblyEvidence(generation, noEntity, noRecord, empty, empty, prefix + " noWeapon");
    return 0;
  }

  let entity = weapon.GetEntityID();
  let item = weapon.GetItemID();
  let root = ItemID.GetTDBID(item);

  if root != t"Items.Preset_Nue_Default" || !weapon.IsAttached() {
    SkinShakerAssemblyEvidence(generation, entity, root, item, empty, prefix + " skipped attached=" + ToString(weapon.IsAttached()));
    return 0;
  }

  let components = weapon.GetComponents();
  let data = weapon.GetItemData();
  prefix += " weapon=" + ToString(SkinShakerObjectToken(weapon));
  SkinShakerAssemblyEvidence(generation, entity, root, item, empty, prefix + " count=" + ToString(ArraySize(components))
    + " transaction=" + NameToString(transaction.GetItemAppearance(owner, item))
    + " appearance=" + NameToString(weapon.GetCurrentAppearanceName()) + " hasScope=" + ToString(weapon.HasScope()));

  if IsDefined(data) {
    let parts: array<InnerItemData>;
    data.GetItemParts(parts);

    for part in parts {
      SkinShakerAssemblyEvidence(generation, entity, root, item, InnerItemData.GetItemID(part),
        prefix + " installed=" + TDBID.ToStringDEBUG(InnerItemData.GetSlotID(part)));
    }
  }

  let index = 0;

  for component in components {
    let row = prefix + " ordinal=" + ToString(index);

    if IsDefined(component) {
      row += " object=" + ToString(SkinShakerObjectToken(component)) + SkinShakerComponentOrigin(component)
        + DescribeMountedMember(component);
    } else {
      row += " null";
    }

    SkinShakerAssemblyEvidence(generation, entity, root, item, empty, row);
    index += 1;
  }

  return index;
}

// [Temporary, verified update] Return the number of world Nue entries sampled, or a negative error.
public static func SkinShakerWorldComponents(sample: Uint64) -> Int32 {
  let generation = SkinShakerWardrobeWatch();

  if generation == 0ul || !SkinShakerRequestContext(generation) {
    return -1;
  }

  return SkinShakerNueComponents(generation, sample, GetPlayer(GetGameInstance()), "world");
}

// [Temporary, verified update] Read the existing inventory puppet if present. Zero means no attached Nue.
public static func SkinShakerPreviewComponents(sample: Uint64) -> Int32 {
  let generation = SkinShakerWardrobeWatch();

  if generation == 0ul || !SkinShakerRequestContext(generation) {
    return -1;
  }

  let players = GameInstance.GetPlayerSystem(GetGameInstance());

  if !IsDefined(players) {
    return -2;
  }

  return SkinShakerNueComponents(generation, sample, players.GetInventoryPuppet(), "preview");
}
