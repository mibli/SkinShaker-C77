// [Temporary] EN read-only event relay. Install only with the matching diagnostic DLL.
public static native func SSENNotify(kind: CName, epoch: Int32, context: Int32, owner: EntityID, entity: EntityID, item: ItemID, part: ItemID, slot: TweakDBID, detail: Int32) -> Void

public static func SSENEmit(kind: CName, epoch: Int32, opt context: Int32, opt owner: EntityID, opt entity: EntityID, opt item: ItemID, opt part: ItemID, opt slot: TweakDBID, opt detail: Int32) -> Void {
  SSENNotify(kind, epoch, context, owner, entity, item, part, slot, detail);
}

public class SSENSlotCallback extends AttachmentSlotsScriptCallback {
  public let epoch: Int32;
  public let context: Int32;
  public let owner: EntityID;

  private func Emit(kind: CName, slot: TweakDBID, item: ItemID) -> Void {
    if slot == t"AttachmentSlots.WeaponRight" || slot == t"AttachmentSlots.WeaponLeft" {
      let emptyEntity: EntityID;
      let emptyItem: ItemID;
      SSENEmit(kind, this.epoch, this.context, this.owner, emptyEntity, item, emptyItem, slot);
    }
  }

  public func OnItemEquipped(slot: TweakDBID, item: ItemID) -> Void {
    this.Emit(n"Slot/Equipped", slot, item);
  }

  public func OnItemEquippedVisual(slot: TweakDBID, item: ItemID) -> Void {
    this.Emit(n"Slot/EquippedVisual", slot, item);
  }

  public func OnItemUnequipped(slot: TweakDBID, item: ItemID) -> Void {
    this.Emit(n"Slot/Unequipped", slot, item);
  }

  public func OnItemUnequippedComplete(slot: TweakDBID, item: ItemID) -> Void {
    this.Emit(n"Slot/UnequippedComplete", slot, item);
  }

  public func OnAttachmentRefreshed(slot: TweakDBID, item: ItemID) -> Void {
    this.Emit(n"Slot/Refreshed", slot, item);
  }
}

public class SSENInventoryCallback extends InventoryScriptCallback {
  public let epoch: Int32;
  public let context: Int32;
  public let owner: EntityID;

  public func OnPartAdded(item: ItemID, partID: ItemID) -> Void {
    let empty: EntityID;
    SSENEmit(n"Inventory/PartAdded", this.epoch, this.context, this.owner, empty, item, partID);
  }

  public func OnPartRemoved(partID: ItemID, formerItemID: ItemID) -> Void {
    let empty: EntityID;
    SSENEmit(n"Inventory/PartRemoved", this.epoch, this.context, this.owner, empty, formerItemID, partID);
  }
}

// Session-scoped owning listener references, weak owner. No weapon or item-data handles retained.
public class SSENOwnerListeners extends IScriptable {
  private let owner: wref<GameObject>;
  private let slotCallback: ref<SSENSlotCallback>;
  private let inventoryCallback: ref<SSENInventoryCallback>;
  private let slotListener: ref<AttachmentSlotsScriptListener>;
  private let inventoryListener: ref<InventoryScriptListener>;

  public func Matches(owner: wref<GameObject>) -> Bool {
    return IsDefined(this.owner) && Equals(this.owner, owner);
  }

  public func Bind(owner: ref<GameObject>, epoch: Int32, context: Int32) -> Void {
    let transaction = GameInstance.GetTransactionSystem(owner.GetGame());
    if !IsDefined(transaction) {
      return;
    }
    this.owner = owner;
    this.slotCallback = new SSENSlotCallback();
    this.slotCallback.epoch = epoch;
    this.slotCallback.context = context;
    this.slotCallback.owner = owner.GetEntityID();
    this.slotListener = transaction.RegisterAttachmentSlotListener(owner, this.slotCallback);
    this.inventoryCallback = new SSENInventoryCallback();
    this.inventoryCallback.epoch = epoch;
    this.inventoryCallback.context = context;
    this.inventoryCallback.owner = owner.GetEntityID();
    this.inventoryListener = transaction.RegisterInventoryListener(owner, this.inventoryCallback);
    let status: Int32 = 0;
    if IsDefined(this.slotListener) {
      status += 1;
    }
    if IsDefined(this.inventoryListener) {
      status += 2;
    }
    let empty: EntityID;
    let item: ItemID;
    let slot: TweakDBID;
    SSENNotify(n"Listener/Bound", epoch, context, owner.GetEntityID(), empty, item, item, slot, status);
  }

  public func Unbind(epoch: Int32, context: Int32) -> Void {
    let status: Int32 = 0;
    let id: EntityID;
    if IsDefined(this.owner) {
      id = this.owner.GetEntityID();
      let transaction = GameInstance.GetTransactionSystem(this.owner.GetGame());
      if IsDefined(transaction) {
        if IsDefined(this.slotListener) {
          transaction.UnregisterAttachmentSlotListener(this.owner, this.slotListener);
          status += 1;
        }
        if IsDefined(this.inventoryListener) {
          transaction.UnregisterInventoryListener(this.owner, this.inventoryListener);
          status += 2;
        }
      }
    }
    this.slotListener = null;
    this.inventoryListener = null;
    this.slotCallback = null;
    this.inventoryCallback = null;
    this.owner = null;
    let empty: EntityID;
    let item: ItemID;
    let slot: TweakDBID;
    SSENNotify(n"Listener/Unbound", epoch, context, id, empty, item, item, slot, status);
  }
}

public class SSENService extends ScriptableService {
  private let epoch: Int32;
  private let active: Bool;
  private let startPending: Bool;
  private let world: ref<SSENOwnerListeners>;
  private let preview: ref<SSENOwnerListeners>;
  private let menuBoard: wref<IBlackboard>;
  private let menuListener: ref<CallbackHandle>;
  private let handlers: array<ref<CallbackSystemHandler>>;

  public static func Get() -> ref<SSENService> {
    return GameInstance.GetScriptableServiceContainer().GetService(n"SSENService") as SSENService;
  }

  public func Note(kind: CName, opt detail: Int32) -> Void {
    let empty: EntityID;
    let item: ItemID;
    let slot: TweakDBID;
    SSENNotify(kind, this.epoch, 0, empty, empty, item, item, slot, detail);
  }

  private func Register(kind: CName, method: CName, weapon: Bool) -> Void {
    let system = GameInstance.GetCallbackSystem();
    if !IsDefined(system) {
      this.Note(kind, -2);
      return;
    }
    let handler = system.RegisterCallback(kind, this, method);
    if IsDefined(handler) {
      if weapon {
        handler = handler.AddTarget(EntityTarget.Type(n"WeaponObject"));
      }
      if IsDefined(handler) && handler.IsRegistered() {
        ArrayPush(this.handlers, handler);
        this.Note(kind, -1);
        return;
      }
    }
    this.Note(kind, -2);
  }

  private cb func OnLoad() -> Void {
    this.Note(n"Bridge/ServiceLoad");
    this.Register(n"Session/BeforeStart", n"OnBeforeStart", false);
    this.Register(n"Session/Start", n"OnStart", false);
    this.Register(n"Session/Ready", n"OnReady", false);
    this.Register(n"Session/BeforeEnd", n"OnBeforeEnd", false);
    this.Register(n"Session/End", n"OnEnd", false);
    this.Register(n"Entity/Attach", n"OnAttach", true);
    this.Register(n"Entity/AfterAttach", n"OnAfterAttach", true);
    this.Register(n"Entity/Reassemble", n"OnReassemble", true);
    this.Register(n"Entity/Detach", n"OnDetach", true);
    this.Register(n"Entity/Uninitialize", n"OnUninitialize", true);
  }

  private func SessionDetail(evt: ref<GameSessionEvent>) -> Int32 {
    let status: Int32 = 0;
    if evt.IsPreGame() {
      status += 1;
    }
    if evt.IsRestored() {
      status += 2;
    }
    return status;
  }

  private cb func OnBeforeStart(evt: ref<GameSessionEvent>) -> Void {
    this.ReleaseListeners();
    this.epoch += 1;
    this.startPending = true;
    this.active = !evt.IsPreGame();
    this.Note(n"Session/BeforeStart", this.SessionDetail(evt));
  }

  private cb func OnStart(evt: ref<GameSessionEvent>) -> Void {
    if !this.startPending {
      this.epoch += 1;
    }
    this.startPending = false;
    this.active = !evt.IsPreGame();
    this.Note(n"Session/Start", this.SessionDetail(evt));
  }

  private cb func OnReady(evt: ref<GameSessionEvent>) -> Void {
    this.active = !evt.IsPreGame();
    this.Note(n"Session/Ready", this.SessionDetail(evt));
  }

  private cb func OnBeforeEnd(evt: ref<GameSessionEvent>) -> Void {
    this.active = false;
    this.startPending = false;
    this.Note(n"Session/BeforeEnd", this.SessionDetail(evt));
    this.ReleaseListeners();
  }

  private cb func OnEnd(evt: ref<GameSessionEvent>) -> Void {
    this.active = false;
    this.Note(n"Session/End", this.SessionDetail(evt));
  }

  private func WeaponEvent(kind: CName, evt: ref<EntityLifecycleEvent>) -> Void {
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) {
      return;
    }
    let item = weapon.GetItemID();
    let context = 1;
    if ItemID.HasFlag(item, gameEItemIDFlag.Preview) {
      context = 2;
    }
    let empty: EntityID;
    SSENEmit(kind, this.epoch, context, empty, weapon.GetEntityID(), item);
  }

  private cb func OnAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    this.WeaponEvent(n"Entity/Attach", evt);
  }

  private cb func OnAfterAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    this.WeaponEvent(n"Entity/AfterAttach", evt);
  }

  private cb func OnReassemble(evt: ref<EntityLifecycleEvent>) -> Void {
    this.WeaponEvent(n"Entity/Reassemble", evt);
  }

  private cb func OnDetach(evt: ref<EntityLifecycleEvent>) -> Void {
    this.WeaponEvent(n"Entity/Detach", evt);
  }

  private cb func OnUninitialize(evt: ref<EntityLifecycleEvent>) -> Void {
    this.WeaponEvent(n"Entity/Uninitialize", evt);
  }

  private cb func OnMenu(value: Bool) -> Void {
    let status = 0;
    if value {
      status = 1;
    }
    this.Note(n"Menu/IsInMenu", status);
  }

  private func ReleaseListeners() -> Void {
    if IsDefined(this.world) {
      this.world.Unbind(this.epoch, 1);
      this.world = null;
    }
    if IsDefined(this.preview) {
      this.preview.Unbind(this.epoch, 2);
      this.preview = null;
    }
    if IsDefined(this.menuBoard) && IsDefined(this.menuListener) {
      this.menuBoard.UnregisterListenerBool(GetAllBlackboardDefs().UI_System.IsInMenu, this.menuListener);
      this.Note(n"Listener/MenuUnbound");
    }
    this.menuBoard = null;
    this.menuListener = null;
  }

  // Invoked only by the verified native Running update in response to a notification.
  public func Inspect(readInventory: Bool) -> Int32 {
    if !this.active {
      return -1;
    }
    let game = GetGameInstance();
    let player = GetPlayer(game);
    let players = GameInstance.GetPlayerSystem(game);
    let transaction = GameInstance.GetTransactionSystem(game);
    if !IsDefined(players) || !IsDefined(transaction) {
      return -2;
    }
    if IsDefined(player) {
      if !IsDefined(this.world) || !this.world.Matches(player) {
        if IsDefined(this.world) {
          this.world.Unbind(this.epoch, 1);
        }
        this.world = new SSENOwnerListeners();
        this.world.Bind(player, this.epoch, 1);
      }
    }
    let puppet = players.GetInventoryPuppet();
    if IsDefined(puppet) {
      if !IsDefined(this.preview) || !this.preview.Matches(puppet) {
        if IsDefined(this.preview) {
          this.preview.Unbind(this.epoch, 2);
        }
        this.preview = new SSENOwnerListeners();
        this.preview.Bind(puppet, this.epoch, 2);
      }
    } else {
      if IsDefined(this.preview) {
        this.preview.Unbind(this.epoch, 2);
        this.preview = null;
      }
    }
    let blackboards = GameInstance.GetBlackboardSystem(game);
    if !IsDefined(this.menuListener) && IsDefined(blackboards) {
      let board = blackboards.Get(GetAllBlackboardDefs().UI_System);
      if IsDefined(board) {
        this.menuBoard = board;
        this.menuListener = board.RegisterListenerBool(GetAllBlackboardDefs().UI_System.IsInMenu, this, n"OnMenu", true);
        if IsDefined(this.menuListener) {
          this.Note(n"Listener/MenuBound");
        }
      }
    }
    if !readInventory {
      return -3;
    }
    if !IsDefined(player) {
      return -4;
    }
    let items: array<wref<gameItemData>>;
    let count: Int32 = -5;
    if transaction.GetItemList(player, items) {
      count = ArraySize(items);
    }
    let equipmentSystem = EquipmentSystem.GetInstance(player);
    if !IsDefined(equipmentSystem) {
      return count;
    }
    let equipment = EquipmentSystem.GetData(player);
    if IsDefined(equipment) {
      let slots = equipment.GetNumberOfSlots(gamedataEquipmentArea.Weapon);
      let i: Int32 = 0;
      let empty: EntityID;
      let part: ItemID;
      let slot: TweakDBID;
      while i < slots && i < 16 {
        let item = equipment.GetItemInEquipSlot(gamedataEquipmentArea.Weapon, i);
        SSENNotify(n"Equipment/LogicalSlot", this.epoch, 1, player.GetEntityID(), empty, item, part, slot, i);
        i += 1;
      }
      this.Note(n"Equipment/SlotCount", slots);
    }
    return count;
  }
}

// Return signed count/negative status; native calls only from the verified context.
public static func SSENInspect(readInventory: Bool) -> Int32 {
  let service = SSENService.Get();
  if IsDefined(service) {
    return service.Inspect(readInventory);
  }
  return -6;
}

public static func SSENNote(kind: CName, opt detail: Int32) -> Void {
  let service = SSENService.Get();
  if IsDefined(service) {
    service.Note(kind, detail);
  }
}

@wrapMethod(PlayerPuppet)
protected cb func OnGameAttached() -> Bool {
  SSENNote(n"Player/AttachPre");
  let result = wrappedMethod();
  SSENNote(n"Player/AttachPost");
  return result;
}

@wrapMethod(PlayerPuppet)
protected cb func OnMakePlayerVisibleAfterSpawn(evt: ref<EndGracePeriodAfterSpawn>) -> Bool {
  let result = wrappedMethod(evt);
  SSENNote(n"Player/VisiblePost");
  return result;
}

@wrapMethod(EquipmentSystemPlayerData)
public final func OnRestored() -> Void {
  wrappedMethod();
  SSENNote(n"Equipment/Restored");
}

@wrapMethod(gameuiInventoryGameController)
protected cb func OnInitialize() -> Bool {
  SSENNote(n"InventoryUI/InitializePre");
  let result = wrappedMethod();
  SSENNote(n"InventoryUI/InitializePost");
  return result;
}

@wrapMethod(gameuiInventoryGameController)
protected cb func OnUninitialize() -> Bool {
  SSENNote(n"InventoryUI/UninitializePre");
  let result = wrappedMethod();
  SSENNote(n"InventoryUI/UninitializePost");
  return result;
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnInitialize() -> Bool {
  SSENNote(n"Chooser/InitializePre");
  let result = wrappedMethod();
  SSENNote(n"Chooser/InitializePost");
  return result;
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnUninitialize() -> Bool {
  SSENNote(n"Chooser/UninitializePre");
  let result = wrappedMethod();
  SSENNote(n"Chooser/UninitializePost");
  return result;
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnItemChooserItemChanged(evt: ref<ItemChooserItemChanged>) -> Bool {
  SSENNote(n"Chooser/ChangedPre");
  let result = wrappedMethod(evt);
  SSENNote(n"Chooser/ChangedPost");
  return result;
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnDelayedItemEquipped(evt: ref<DelayedItemEquipped>) -> Bool {
  let result = wrappedMethod(evt);
  SSENNote(n"Chooser/DelayedEquipPost");
  return result;
}
