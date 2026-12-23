
// Production invalidation only: no recording, component reads or mutations.
// Relay relevant mounted weapon and session lifecycle signals to CET.
public class SSRuntimeEvents extends ScriptableService {
  private let m_handlers: array<ref<CallbackSystemHandler>>;
  private let m_worldRight: EntityID;
  private let m_worldLeft: EntityID;
  private let m_previewRight: EntityID;
  private let m_previewLeft: EntityID;
  private let m_armed: Bool;
  private let m_enabled: Bool;
  private let m_sessionActive: Bool;
  private let m_lastSignal: CName;

  private func Register(event: CName, method: CName, weapon: Bool) -> Bool {
    let handler = GameInstance.GetCallbackSystem().RegisterCallback(event, this, method);
    if !IsDefined(handler) {
      return false;
    }
    if weapon {
      handler = handler.AddTarget(EntityTarget.Type(n"WeaponObject"));
    }
    if !IsDefined(handler) {
      return false;
    }
    ArrayPush(this.m_handlers, handler);
    return handler.IsRegistered();
  }

  public func Start() -> Bool {
    if this.m_armed {
      return true;
    }
    if !IsDefined(GameInstance.GetCallbackSystem()) {
      return false;
    }
    if !this.Register(n"Session/Start", n"OnStart", false)
      || !this.Register(n"Session/Ready", n"OnReady", false)
      || !this.Register(n"Session/BeforeEnd", n"OnEnd", false)
      || !this.Register(n"Entity/AfterAttach", n"OnMounted", true)
      || !this.Register(n"Entity/Reassemble", n"OnMounted", true)
      || !this.Register(n"Entity/Detach", n"OnRetired", true)
      || !this.Register(n"Entity/Uninitialize", n"OnRetired", true) {
      this.Stop();
      return false;
    }
    this.m_armed = true;
    return true;
  }

  public func SetEnabled(enabled: Bool) -> Void {
    this.m_enabled = enabled;
    if enabled {
      this.m_sessionActive = IsDefined(GetPlayer(GetGameInstance()));
      if this.m_sessionActive {
        this.Prime();
      }
    } else {
      this.ClearIdentities();
    }
  }

  public func Stop() -> Void {
    this.m_armed = false;
    this.m_enabled = false;
    let handler: ref<CallbackSystemHandler>;
    for handler in this.m_handlers {
      if IsDefined(handler) {
        handler.Unregister();
      }
    }
    ArrayClear(this.m_handlers);
    this.ClearIdentities();
  }

  private func ClearIdentities() -> Void {
    let empty: EntityID;
    this.m_worldLeft = empty;
    this.m_worldRight = empty;
    this.m_previewLeft = empty;
    this.m_previewRight = empty;
  }

  private func MountedID(owner: wref<GameObject>, slot: TweakDBID) -> EntityID {
    let empty: EntityID;
    if !IsDefined(owner) {
      return empty;
    }
    let ts = GameInstance.GetTransactionSystem(GetGameInstance());
    if !IsDefined(ts) {
      return empty;
    }
    let item = ts.GetItemInSlot(owner, slot) as WeaponObject;
    if IsDefined(item) {
      return item.GetEntityID();
    }
    return empty;
  }

  private func Known(id: EntityID) -> Bool {
    let empty: EntityID;
    if id == empty {
      return false;
    }
    return id
      == this.m_worldRight
      || id == this.m_worldLeft
      || id == this.m_previewRight
      || id == this.m_previewLeft;
  }

  private func Prime() -> Void {
    let player = GetPlayer(GetGameInstance());
    let ps = GameInstance.GetPlayerSystem(GetGameInstance());
    if !IsDefined(ps) {
      return;
    }
    let puppet = ps.GetInventoryPuppet();
    this.m_worldRight = this.MountedID(player, t"AttachmentSlots.WeaponRight");
    this.m_worldLeft = this.MountedID(player, t"AttachmentSlots.WeaponLeft");
    this.m_previewRight = this.MountedID(puppet, t"AttachmentSlots.WeaponRight");
    this.m_previewLeft = this.MountedID(puppet, t"AttachmentSlots.WeaponLeft");
  }

  protected cb func OnMounted(evt: ref<EntityLifecycleEvent>) -> Void {
    if !this.m_armed || !this.m_enabled || !this.m_sessionActive {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) || !weapon.IsAttached() {
      return;
    }
    let item = weapon.GetItemID();
    if !ItemID.IsValid(item) {
      return;
    }
    let id = weapon.GetEntityID();
    let empty: EntityID;
    if id == empty {
      return;
    }
    if ItemID.HasFlag(item, gameEItemIDFlag.Preview) {
      let ps = GameInstance.GetPlayerSystem(GetGameInstance());
      if !IsDefined(ps) {
        return;
      }
      let puppet = ps.GetInventoryPuppet();
      let right = this.MountedID(puppet, t"AttachmentSlots.WeaponRight");
      let left = this.MountedID(puppet, t"AttachmentSlots.WeaponLeft");
      if id != right && id != left {
        return;
      }
      this.m_previewRight = right;
      this.m_previewLeft = left;
    } else {
      let player = GetPlayer(GetGameInstance());
      let ts = GameInstance.GetTransactionSystem(GetGameInstance());
      if !IsDefined(player) || !IsDefined(ts) || !ts.HasItem(player, item) {
        return;
      }
      let right = this.MountedID(player, t"AttachmentSlots.WeaponRight");
      let left = this.MountedID(player, t"AttachmentSlots.WeaponLeft");
      if id != right && id != left {
        return;
      }
      this.m_worldRight = right;
      this.m_worldLeft = left;
    }
    this.Signal(n"assembly");
  }

  protected cb func OnRetired(evt: ref<EntityLifecycleEvent>) -> Void {
    if !this.m_armed || !this.m_enabled || !this.m_sessionActive {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) || !this.Known(weapon.GetEntityID()) {
      return;
    }
    let id = weapon.GetEntityID();
    let empty: EntityID;
    if id == this.m_worldRight {
      this.m_worldRight = empty;
    }
    if id == this.m_worldLeft {
      this.m_worldLeft = empty;
    }
    if id == this.m_previewRight {
      this.m_previewRight = empty;
    }
    if id == this.m_previewLeft {
      this.m_previewLeft = empty;
    }
    this.Signal(n"retired");
  }

  protected cb func OnStart(evt: ref<GameSessionEvent>) -> Void {
    this.ClearIdentities();
    this.m_sessionActive = true;
    this.Signal(n"session-start");
  }

  protected cb func OnReady(evt: ref<GameSessionEvent>) -> Void {
    this.m_sessionActive = true;
    if this.m_enabled {
      this.Prime();
    }
    this.Signal(n"session-ready");
  }

  protected cb func OnEnd(evt: ref<GameSessionEvent>) -> Void {
    this.m_sessionActive = false;
    this.ClearIdentities();
    this.Signal(n"session-end");
  }

  // CET observation endpoint. Native callbacks retain only value identities.
  public func Signal(reason: CName) -> Void {
    this.m_lastSignal = reason;
  }
}

