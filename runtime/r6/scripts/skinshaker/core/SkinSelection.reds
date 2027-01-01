import IronFixer.FittedAppearance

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
}

// Session choices belong to player inventory items. The puppet uses a different ItemID.
public class SkinSelection extends ScriptableService {
  private let choices: array<SkinChoice>;
  private let appearance: ref<FittedAppearance>;
  private let changed: Bool;
  private let applying: SkinChoice;

  // [MainThread] Get the current session's selection service.
  public static func Get() -> ref<SkinSelection> {
    return GameInstance.GetScriptableServiceContainer().GetService(n"SkinSelection") as SkinSelection;
  }

  // [MainThread] Start or end a gameplay session, releasing its choices and resources.
  public func SetReady(ready: Bool) -> Void {
    ArrayClear(this.choices);
    this.changed = false;
    this.appearance = ready ? new FittedAppearance() : null;
  }

  // [Temporary] GUI3. Return the selectable finishes for this inventory item.
  public static func Options(item: ItemID) -> array<ref<SkinOption>> {
    let result: array<ref<SkinOption>>;
    let record = ItemID.GetTDBID(item);

    if record == t"Items.Preset_Grad_Military" {
      ArrayPush(result, SkinOption.Create(t"Items.Preset_Grad_Neon", "Neon 1"));
      ArrayPush(result, SkinOption.Create(t"Items.Preset_Grad_Military", "Military 1"));
    } else {
      if record == t"Items.Preset_Nue_Default" {
        ArrayPush(result, SkinOption.Create(t"Items.Preset_Nue_Neon", "Neon 2"));
        ArrayPush(result, SkinOption.Create(t"Items.Preset_Nue_Default", "Silver"));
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
  public func Advance(open: Bool, mounted: ItemID, changed: Bool, dt: Float,
    out item: ItemID, out finish: TweakDBID) -> Int32 {
    if !IsDefined(this.appearance) || ArraySize(this.choices) == 0 {
      return 0;
    }

    this.changed = this.changed || changed;

    if !this.appearance.Busy() {
      if !this.changed {
        return 4;
      }

      this.changed = false;
      this.applying = this.MountedChoice(mounted, open);

      if !TDBID.IsValid(this.applying.finish) {
        return 4;
      }

      this.appearance.Request(this.applying.item, this.applying.finish, open);
    }

    item = this.applying.item;
    finish = this.applying.finish;
    return this.appearance.Advance(open, dt);
  }
}
