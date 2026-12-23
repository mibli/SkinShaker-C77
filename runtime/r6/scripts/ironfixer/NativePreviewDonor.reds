
// One request at a time, native lifecycle only. No component modification,
// inventory transaction, resource loading, or persistent state.
public class IFNativeDonorDeadline extends DelayCallback {
  public let owner: wref<IFNativePreviewDonor>;
  public let generation: Int32;

  public func Call() -> Void {
    if IsDefined(this.owner) {
      this.owner.Timeout(this.generation);
    }
  }
}

public class IFNativePreviewDonor extends ScriptableService {
  private let m_expected: ItemID;
  private let m_entity: EntityID;
  private let m_hasEntity: Bool;
  private let m_reassembled: Bool;
  private let m_attached: Bool;
  private let m_ready: Bool;
  private let m_armed: Bool;
  private let m_generation: Int32;
  private let m_mismatches: Int32;
  private let m_lastReason: CName;
  private let m_afterAttach: ref<CallbackSystemHandler>;
  private let m_reassemble: ref<CallbackSystemHandler>;
  private let m_sessionEnd: ref<CallbackSystemHandler>;
  private let m_deadline: DelayID;
  private let m_hasDeadline: Bool;

  public func Arm(expected: ItemID) -> Bool {
    if this.m_armed
      || !ItemID.IsValid(expected)
      || !ItemID.HasFlag(expected, gameEItemIDFlag.Preview) {
      return false;
    }
    let system = GameInstance.GetCallbackSystem();
    if !IsDefined(system) {
      return false;
    }
    this.m_expected = expected;
    this.m_hasEntity = false;
    this.m_reassembled = false;
    this.m_attached = false;
    this.m_ready = false;
    this.m_mismatches = 0;
    this.m_generation += 1;
    this.m_lastReason = n"None";
    this.m_afterAttach = system
      .RegisterCallback(n"Entity/AfterAttach", this, n"OnAfterAttach")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    this.m_reassemble = system
      .RegisterCallback(n"Entity/Reassemble", this, n"OnReassemble")
      .AddTarget(EntityTarget.Type(n"WeaponObject"));
    this.m_sessionEnd = system.RegisterCallback(n"Session/BeforeEnd", this, n"OnSessionEnd");
    if !IsDefined(this.m_afterAttach)
      || !this.m_afterAttach.IsRegistered()
      || !IsDefined(this.m_reassemble)
      || !this.m_reassemble.IsRegistered()
      || !IsDefined(this.m_sessionEnd)
      || !this.m_sessionEnd.IsRegistered() {
      this.Disarm();
      return false;
    }
    this.m_armed = true;
    // One deadline, not a periodic tick. Some menu states can suspend
    // DelaySystem; explicit cancellation/notification close still work.
    let delay = GameInstance.GetDelaySystem(GetGameInstance());
    if IsDefined(delay) {
      let callback = new IFNativeDonorDeadline();
      callback.owner = this;
      callback.generation = this.m_generation;
      this.m_deadline = delay.DelayCallback(callback, 10.0, false);
      this.m_hasDeadline = true;
    }
    return true;
  }

  public func IsArmed() -> Bool {
    return this.m_armed;
  }

  public func Mismatches() -> Int32 {
    return this.m_mismatches;
  }

  public func LastReason() -> CName {
    return this.m_lastReason;
  }

  public func Disarm() -> Void {
    this.m_armed = false;
    if IsDefined(this.m_afterAttach) {
      this.m_afterAttach.Unregister();
    }
    if IsDefined(this.m_reassemble) {
      this.m_reassemble.Unregister();
    }
    if IsDefined(this.m_sessionEnd) {
      this.m_sessionEnd.Unregister();
    }
    this.m_afterAttach = null;
    this.m_reassemble = null;
    this.m_sessionEnd = null;
    if this.m_hasDeadline {
      let delay = GameInstance.GetDelaySystem(GetGameInstance());
      if IsDefined(delay) {
        delay.CancelCallback(this.m_deadline);
      }
      this.m_hasDeadline = false;
    }
  }

  // Exclude the actual inventory puppet's weapon even if a preview ID
  // coincides. These are targeted slot reads, only after an exact ID match.
  private func IsInventoryWeapon(weapon: ref<WeaponObject>) -> Bool {
    let game = GetGameInstance();
    let ps = GameInstance.GetPlayerSystem(game);
    let ts = GameInstance.GetTransactionSystem(game);
    if !IsDefined(ps) || !IsDefined(ts) {
      return false;
    }
    let puppet = ps.GetInventoryPuppet();
    if !IsDefined(puppet) {
      return false;
    }
    let right = ts.GetItemInSlot(puppet, t"AttachmentSlots.WeaponRight");
    let left = ts.GetItemInSlot(puppet, t"AttachmentSlots.WeaponLeft");
    return IsDefined(right)
      && right.GetEntityID() == weapon.GetEntityID()
      || IsDefined(left) && left.GetEntityID() == weapon.GetEntityID();
  }

  private func Capture(evt: ref<EntityLifecycleEvent>, reassemble: Bool) -> Void {
    if !this.m_armed || this.m_ready {
      return;
    }
    let weapon = evt.GetEntity() as WeaponObject;
    if !IsDefined(weapon) {
      return;
    }
    let actual = weapon.GetItemID();
    if !IronFixerPreviewIdentity.Matches(this.m_expected, actual) {
      if ItemID.IsValid(actual)
        && ItemID.GetTDBID(actual) == ItemID.GetTDBID(this.m_expected) {
        this.m_mismatches += 1;
      }
      return;
    }
    if this.IsInventoryWeapon(weapon) {
      return;
    }
    if !this.m_hasEntity {
      this.m_entity = weapon.GetEntityID();
      this.m_hasEntity = true;
    } else {
      if this.m_entity != weapon.GetEntityID() {
        return;
      }
    }
    if reassemble {
      this.m_reassembled = true;
    } else {
      this.m_attached = true;
    }
    // These callbacks can arrive in either order. The receiver validates
    // actual visual completeness; never assume a fixed component count.
    if this.m_reassembled && this.m_attached && weapon.IsAttached() {
      this.m_ready = true;
      this.Ready(weapon);
    }
  }

  // Observation surface for CET. No component handles are retained here.
  public func Ready(weapon: ref<WeaponObject>) -> Void {
    this.m_ready = IsDefined(weapon);
  }

  public func Aborted(reason: CName) -> Void {
    this.m_lastReason = reason;
  }

  protected cb func OnAfterAttach(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, false);
  }

  protected cb func OnReassemble(evt: ref<EntityLifecycleEvent>) -> Void {
    this.Capture(evt, true);
  }

  protected cb func OnSessionEnd(evt: ref<GameSessionEvent>) -> Void {
    this.Disarm();
    this.Aborted(n"session-ended");
  }

  public func Timeout(generation: Int32) -> Void {
    if !this.m_armed || generation != this.m_generation {
      return;
    }
    this.m_hasDeadline = false;
    this.Disarm();
    this.Aborted(n"timeout");
  }
}

