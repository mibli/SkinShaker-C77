
// Native inventory host and refresh helpers. Service names are kept for compatibility.
// The preview worker needs an inventory notification host, not the old picker.
public class SSSelectionService extends ScriptableService {
  private let m_controller: wref<InventoryItemModeLogicController>;

  public static func Get() -> ref<SSSelectionService> {
    return GameInstance
      .GetScriptableServiceContainer()
      .GetService(n"SSSelectionService") as SSSelectionService;
  }

  public func SetItemModeController(controller: ref<InventoryItemModeLogicController>) -> Void {
    this.m_controller = controller;
  }

  public func GetItemModeController() -> wref<InventoryItemModeLogicController> {
    return this.m_controller;
  }
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnInitialize() -> Bool {
  let result = wrappedMethod();
  let service = SSSelectionService.Get();
  if IsDefined(service) {
    service.SetItemModeController(this);
  }
  return result;
}

@wrapMethod(InventoryItemModeLogicController)
private final func SetEquipmentArea(equipmentArea: gamedataEquipmentArea) -> Void {
  wrappedMethod(equipmentArea);
  let service = SSSelectionService.Get();
  if IsDefined(service) {
    service.SetItemModeController(this);
  }
}

// Release the generic host even when SkinShaker is not installed. Run after
// wrapped cleanup so SkinShaker can cancel its own palette before we clear.
@wrapMethod(InventoryItemModeLogicController)
protected cb func OnUninitialize() -> Bool {
  let controller: wref<InventoryItemModeLogicController> = this;
  let result = wrappedMethod();
  let host = SSSelectionService.Get();
  if IsDefined(host) && Equals(host.GetItemModeController(), controller) {
    host.SetItemModeController(null);
  }
  return result;
}

// The one equipment helper formerly embedded in GameplayExtras. It queues a
// normal instant holster, never changes a record, stat, attachment or slot.
public class SSWeaponRefreshService extends ScriptableSystem {
  public func HolsterWeapon() -> Bool {
    let player: ref<GameObject> = GetPlayer(GetGameInstance());
    let es: ref<EquipmentSystem>;
    let req: ref<EquipmentSystemWeaponManipulationRequest>;
    if !IsDefined(player) {
      return false;
    }
    es = EquipmentSystem.GetInstance(player);
    if !IsDefined(es) {
      return false;
    }
    req = new EquipmentSystemWeaponManipulationRequest();
    req.owner = player;
    req.requestType = EquipmentManipulationAction.UnequipWeapon;
    req.equipAnimType = gameEquipAnimationType.Instant;
    es.QueueRequest(req);
    return true;
  }
}

