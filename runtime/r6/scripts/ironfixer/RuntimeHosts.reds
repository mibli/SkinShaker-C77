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

