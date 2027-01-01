
// The inventory item controller can outlive a single picker.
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
  SSSelectionService.Get().SetItemModeController(this);
  this.SSUpdatePalettes();
  return result;
}

@wrapMethod(InventoryItemModeLogicController)
private final func SetEquipmentArea(equipmentArea: gamedataEquipmentArea) -> Void {
  wrappedMethod(equipmentArea);
  SSSelectionService.Get().SetItemModeController(this);
  this.SSUpdatePalettes();
}

// Actual inventory screen transitions. The item-mode controller can persist
// when the overview is displayed, so its lifetime alone is not sufficient.
@wrapMethod(gameuiInventoryGameController)
private final func OpenItemMode(displayData: InventoryItemDisplayData) -> Void {
  wrappedMethod(displayData);
  let service = SSPaletteService.Get();
  if IsDefined(service) {
    service.EnterScreen(this);
  }
}

@wrapMethod(gameuiInventoryGameController)
private final func OpenDefaultMode(opt openingMenu: Bool) -> Void {
  let service = SSPaletteService.Get();
  if IsDefined(service) {
    service.LeaveScreen(this);
  }
  wrappedMethod(openingMenu);
}

@wrapMethod(gameuiInventoryGameController)
protected cb func OnItemModeFadeInComplete(anim: ref<inkAnimProxy>) -> Bool {
  let result = wrappedMethod(anim);
  let service = SSPaletteService.Get();
  if IsDefined(service) {
    service.ScreenLayoutReady(this);
  }
  return result;
}

@wrapMethod(gameuiInventoryGameController)
protected cb func OnDefaultToItemModeComplete(anim: ref<inkAnimProxy>) -> Bool {
  let result = wrappedMethod(anim);
  let service = SSPaletteService.Get();
  if IsDefined(service) {
    service.ScreenLayoutReady(this);
  }
  return result;
}

@wrapMethod(gameuiInventoryGameController)
protected cb func OnDelayedSetItemModeShown(evt: ref<DelayedSetItemModeShown>) -> Bool {
  let result = wrappedMethod(evt);
  let service = SSPaletteService.Get();
  if IsDefined(service) {
    service.ScreenLayoutReady(this);
  }
  return result;
}

