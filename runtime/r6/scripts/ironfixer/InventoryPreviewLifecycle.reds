
// One inventory refresh lease. Observe only the exact mounted preview and
// the retirement of the exact old entity. No item or component mutation.
public class IFInventoryPreviewDeadline extends DelayCallback {
  public let owner: wref<IFInventoryPreviewLifecycle>;
  public let generation: Int32;

  public func Call() -> Void {
    if IsDefined(this.owner) {
      this.owner.Timeout(this.generation);
    }
  }
}

public class IFInventoryPreviewLifecycle extends ScriptableService {
  private let m_expected: ItemID;
  private let m_puppet: EntityID;
  private let m_old: EntityID;
  private let m_retiring: Bool;
  private let m_armed: Bool;
  private let m_generation: Int32;
  private let m_lastReady: EntityID;
  private let m_lastRetired: EntityID;
  private let m_lastReason: CName;
  private let m_reassemble: ref<CallbackSystemHandler>;
  private let m_uninitialize: ref<CallbackSystemHandler>;
  private let m_sessionEnd: ref<CallbackSystemHandler>;
  private let m_deadline: DelayID;
  private let m_hasDeadline: Bool;

  public func Arm(expected: ItemID, puppet: EntityID) -> Bool {
    this.Disarm();
    if !ItemID.IsValid(expected)
      || !ItemID.HasFlag(expected, gameEItemIDFlag.Preview) {
      return false;
    }
    let system = GameInstance.GetCallbackSystem();
    if !IsDefined(system) {
      return false;
    }
    this.m_expected = expected;
    this.m_puppet = puppet;
    this.m_generation += 1;
    this.m_reassemble = system
      .RegisterCallback(n"Entity/Reassemble", this, n"OnReassemble")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    this.m_uninitialize = system
      .RegisterCallback(n"Entity/Uninitialize", this, n"OnUninitializeEntity")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    this.m_sessionEnd = system.RegisterCallback(n"Session/BeforeEnd", this, n"OnSessionEnd");
    if !IsDefined(this.m_reassemble)
      || !this.m_reassemble.IsRegistered()
      || !IsDefined(this.m_uninitialize)
      || !this.m_uninitialize.IsRegistered()
      || !IsDefined(this.m_sessionEnd)
      || !this.m_sessionEnd.IsRegistered() {
      this.Disarm();
      return false;
    }
    this.m_armed = true;
    let delay = GameInstance.GetDelaySystem(GetGameInstance());
    if IsDefined(delay) {
      let callback = new IFInventoryPreviewDeadline();
      callback.owner = this;
      callback.generation = this.m_generation;
      this.m_deadline = delay.DelayCallback(callback, 10.0, false);
      this.m_hasDeadline = true;
    }
    return true;
  }

  public func WatchRetirement(entity: EntityID) -> Void {
    if this.m_armed {
      this.m_old = entity;
      this.m_retiring = true;
    }
  }

  public func Disarm() -> Void {
    this.m_armed = false;
    this.m_retiring = false;
    if IsDefined(this.m_reassemble) {
      this.m_reassemble.Unregister();
    }
    if IsDefined(this.m_uninitialize) {
      this.m_uninitialize.Unregister();
    }
    if IsDefined(this.m_sessionEnd) {
      this.m_sessionEnd.Unregister();
    }
    this.m_reassemble = null;
    this.m_uninitialize = null;
    this.m_sessionEnd = null;
    if this.m_hasDeadline {
      let delay = GameInstance.GetDelaySystem(GetGameInstance());
      if IsDefined(delay) {
        delay.CancelCallback(this.m_deadline);
      }
      this.m_hasDeadline = false;
    }
  }

  protected cb func OnReassemble(evt: ref<EntityLifecycleEvent>) -> Void {
    if !this.m_armed {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon)
      || !weapon.IsAttached()
      || !IronFixerPreviewIdentity.Matches(this.m_expected, weapon.GetItemID()) {
      return;
    }
    let game = GetGameInstance();
    let ps = GameInstance.GetPlayerSystem(game);
    let ts = GameInstance.GetTransactionSystem(game);
    if !IsDefined(ps) || !IsDefined(ts) {
      return;
    }
    let puppet = ps.GetInventoryPuppet();
    if !IsDefined(puppet) || puppet.GetEntityID() != this.m_puppet {
      return;
    }
    let mounted = ts.GetItemInSlot(puppet, t"AttachmentSlots.WeaponRight");
    if IsDefined(mounted) && mounted.GetEntityID() == weapon.GetEntityID() {
      this.Ready(weapon.GetEntityID());
    }
  }

  protected cb func OnUninitializeEntity(evt: ref<EntityLifecycleEvent>) -> Void {
    if !this.m_armed || !this.m_retiring {
      return;
    }
    let entity = evt.GetEntity();
    if IsDefined(entity) && entity.GetEntityID() == this.m_old {
      this.m_retiring = false;
      this.Retired(this.m_old);
    }
  }

  // Observation surface for CET, only value IDs cross callback boundaries.
  public func Ready(entity: EntityID) -> Void {
    this.m_lastReady = entity;
  }

  public func Retired(entity: EntityID) -> Void {
    this.m_lastRetired = entity;
  }

  public func Aborted(reason: CName) -> Void {
    this.m_lastReason = reason;
  }

  public func Timeout(generation: Int32) -> Void {
    if !this.m_armed || generation != this.m_generation {
      return;
    }
    this.m_hasDeadline = false;
    this.Disarm();
    this.Aborted(n"timeout");
  }

  protected cb func OnSessionEnd(evt: ref<GameSessionEvent>) -> Void {
    this.Disarm();
    this.Aborted(n"session-ended");
  }
}

