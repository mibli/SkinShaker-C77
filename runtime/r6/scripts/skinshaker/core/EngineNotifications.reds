// Value-only ingress. Owner registration and initial slot reads run on the verified native context.
public static native func SkinShakerNotify(kind: CName, epoch: Int32, context: Int32, binding: Int32, owner: EntityID, item: ItemID, part: ItemID) -> Void

// [Temporary] EAC only observes future extractions of the requested template.
public static native func SkinShakerWatchedTemplate() -> Uint64
public static native func SkinShakerExtractionEvidence(entity: EntityID, path: Uint64, count: Int32, components: String) -> Void

public class SkinShakerSlotCallback extends AttachmentSlotsScriptCallback {
  public let epoch: Int32;
  public let context: Int32;
  public let binding: Int32;
  public let owner: EntityID;

  private func Emit(kind: CName, slot: TweakDBID, item: ItemID) -> Void {
    if slot == t"AttachmentSlots.WeaponRight" {
      let part: ItemID;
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

  private func Register(kind: CName, method: CName) -> Bool {
    let system = GameInstance.GetCallbackSystem();
    if IsDefined(system) {
      let handler = system.RegisterCallback(kind, this, method);
      if IsDefined(handler) && handler.IsRegistered() {
        ArrayPush(this.handlers, handler);
        return true;
      }
    }
    return false;
  }

  private cb func OnLoad() -> Void {
    this.enabled = this.Register(n"Session/BeforeStart", n"OnBeforeStart") &&
      this.Register(n"Session/Ready", n"OnReady") &&
      this.Register(n"Session/BeforeEnd", n"OnBeforeEnd");
    if this.enabled {
      this.Emit(n"Bridge/Ready");
      if !this.Register(n"Entity/Extract", n"OnTemplateExtract") {
        this.Emit(n"Bridge/TemplateUnavailable");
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

  // Read only callback-local Codeware wrappers. Entity IDs may be zero at extraction.
  private cb func OnTemplateExtract(evt: ref<EntityBuilderEvent>) -> Void {
    let path = SkinShakerWatchedTemplate();
    if path == 0ul {
      return;
    }

    let builder = evt.GetEntityBuilder();
    if !IsDefined(builder) || ResRef.GetHash(builder.GetTemplatePath()) != path {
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
  let result = wrappedMethod(obj, itemID, partItemID, slotID);
  if result && IsDefined(listeners) {
    listeners.NotifyInstalledPart(itemID, partItemID);
  }
  return result;
}
