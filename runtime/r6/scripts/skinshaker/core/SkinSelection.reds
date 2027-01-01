import IronFixer.FittedAppearance
import IronFixer.FittedWeapon

// A presentation record doubles as the public finish key for the current picker.
public class SkinOption extends IScriptable {
  public let record: TweakDBID;
  public let label: String;

  // [MainThread] Pair a finish key with its inventory label.
  public static func Create(record: TweakDBID, label: String) -> ref<SkinOption> {
    let option = new SkinOption();
    option.record = record;
    option.label = label;
    return option;
  }
}

private struct SkinChoice {
  public let item: ItemID;
  public let finish: TweakDBID;
  public let previewRestored: Bool;
  public let worldRestored: Bool;
}

// Session choices belong to player inventory items. The puppet uses a different ItemID.
public class SkinSelection extends ScriptableService {
  private let choices: array<SkinChoice>;
  private let previewAppearance: ref<FittedAppearance>;
  private let worldAppearance: ref<FittedAppearance>;
  private let changed: Bool;

  // [MainThread] Get the current session's selection service.
  public static func Get() -> ref<SkinSelection> {
    return GameInstance.GetScriptableServiceContainer().GetService(n"SkinSelection") as SkinSelection;
  }

  // [MainThread] Start or end a gameplay session, releasing its choices and resources.
  public func SetReady(ready: Bool) -> Void {
    ArrayClear(this.choices);
    this.changed = false;
    this.previewAppearance = ready ? new FittedAppearance() : null;
    this.worldAppearance = ready ? new FittedAppearance() : null;
  }

  // [Temporary] GUI5. Offer the tested visual records on the shared pistol provider.
  public static func Options(item: ItemID) -> array<ref<SkinOption>> {
    let result: array<ref<SkinOption>>;
    let record = ItemID.GetTDBID(item);

    if record == t"Items.Preset_Grad_Military" {
      ArrayPush(result, SkinOption.Create(t"Items.Preset_Grad_Neon", "Neon 1"));
      ArrayPush(result, SkinOption.Create(t"Items.Preset_Grad_Military", "Military 1"));
    } else {
      if FittedWeapon.Supports(record) {
        ArrayPush(result, SkinOption.Create(t"Items.Preset_Nue_Neon", "Neon 2"));
        ArrayPush(result, SkinOption.Create(t"Items.Preset_Nue_Default", "Silver"));
        ArrayPush(result, SkinOption.Create(t"Items.Preset_Nue_Arasaka_2020", "Tamayura 2020"));
        ArrayPush(result, SkinOption.Create(t"Items.Preset_Nue_Arasaka_2077", "Tamayura 2077"));
      }
    }

    return result;
  }

  // [MainThread] Return the chosen finish for this exact item, or an invalid ID.
  public func Selected(item: ItemID) -> TweakDBID {
    for choice in this.choices {
      if choice.item == item {
        return choice.finish;
      }
    }

    return t"";
  }

  // [MainThread] Clear the chosen finish and keep its item until both owners
  // have restored stock. A holstered weapon can be reconciled on a later draw.
  public func Reset(item: ItemID) -> Void {
    if TDBID.IsValid(this.Selected(item)) {
      this.Select(item, t"");
    }
  }

  private func Restored(item: ItemID, preview: Bool) -> Void {
    let index = 0;

    while index < ArraySize(this.choices) {
      if this.choices[index].item == item && !TDBID.IsValid(this.choices[index].finish) {
        if preview {
          this.choices[index].previewRestored = true;
        } else {
          this.choices[index].worldRestored = true;
        }

        if this.choices[index].previewRestored && this.choices[index].worldRestored {
          ArrayErase(this.choices, index);
        }

        return;
      }

      index += 1;
    }
  }

  // [MainThread] Record a picker choice immediately, even while another finish is loading.
  public func Select(item: ItemID, finish: TweakDBID) -> Void {
    let choice: SkinChoice;
    choice.item = item;
    choice.finish = finish;
    let index = 0;

    while index < ArraySize(this.choices) {
      if this.choices[index].item == item {
        this.choices[index] = choice;
        this.changed = true;
        return;
      }

      index += 1;
    }

    ArrayPush(this.choices, choice);
    this.changed = true;
  }

  private func MountedChoice(mounted: ItemID, preview: Bool) -> SkinChoice {
    let empty: SkinChoice;

    if !ItemID.IsValid(mounted) {
      return empty;
    }

    let transaction = GameInstance.GetTransactionSystem(GetGameInstance());

    if preview && !IsDefined(transaction) {
      return empty;
    }

    for choice in this.choices {
      let target = preview ? transaction.CreatePreviewItemID(choice.item) : choice.item;

      if target == mounted {
        return choice;
      }
    }

    return empty;
  }

  // [Verified update] Reconcile a changed choice or slot, then advance the current
  // operation. Status 4 keeps the event subscription alive between requests.
  // A failed preview leaves the player's choice available for later draws.
  public func Advance(open: Bool, preview: Bool, mounted: ItemID, changed: Bool, dt: Float,
    slotClear: Bool, rightHandClear: Bool, out item: ItemID, out finish: TweakDBID) -> Int32 {
    let appearance = preview ? this.previewAppearance : this.worldAppearance;
    let other = preview ? this.worldAppearance : this.previewAppearance;

    if !IsDefined(appearance) || ArraySize(this.choices) == 0 {
      return 0;
    }

    if Equals(open, preview) {
      this.changed = this.changed || changed;
    }

    if !appearance.Busy() {
      if NotEquals(open, preview) || !this.changed {
        return 4;
      }

      let redraw = appearance.PendingDraw();

      if !preview && ItemID.IsValid(redraw) {
        let pending = this.MountedChoice(redraw, false);
        let reset = ItemID.IsValid(pending.item) && !TDBID.IsValid(pending.finish);
        let draw = appearance.ResumeDraw(mounted, rightHandClear, reset);

        if draw != 0 {
          return draw;
        }
      }

      let choice = this.MountedChoice(mounted, preview);

      // Both owners may restore stock together. A finish needs exclusive use of extraction.
      if other.Busy() && (TDBID.IsValid(choice.finish) || TDBID.IsValid(other.Finish())) {
        return 4;
      }

      this.changed = false;

      if !ItemID.IsValid(choice.item) {
        return 4;
      }

      if preview && !TDBID.IsValid(choice.finish) {
        this.worldAppearance.HolsterForReset(choice.item);
      }

      appearance.Request(choice.item, choice.finish, preview);
    }

    item = appearance.Item();
    finish = appearance.Finish();
    let status = appearance.Advance(open, dt, slotClear);

    if status == 3 && !TDBID.IsValid(finish) {
      this.Restored(item, preview);
    }

    return status;
  }
}
