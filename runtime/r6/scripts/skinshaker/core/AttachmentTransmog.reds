
// Cosmetic selection by original attachment ItemID; not a replacement item.
// Preserve the opaque choice as a persistent CName. Native keys and pack IDs are resolved
// afresh against the same catalogue used by the picker.
public class SSRuntimeAttachmentSystem extends ScriptableSystem {
  private persistent let m_items: array<ItemID>;
  private persistent let m_choices: array<CName>;

  public static func Get() -> ref<SSRuntimeAttachmentSystem> {
    return GameInstance
      .GetScriptableSystemsContainer(GetGameInstance())
      .Get(n"SSRuntimeAttachmentSystem") as SSRuntimeAttachmentSystem;
  }

  private func Find(id: ItemID) -> Int32 {
    let i: Int32 = 0;
    while i < ArraySize(this.m_items) {
      if this.m_items[i] == id {
        return i;
      }
      i += 1;
    }
    return -1;
  }

  public func HasPreferences() -> Bool {
    return ArraySize(this.m_items) > 0;
  }

  public func Remember(id: ItemID, choice: String) -> Bool {
    if !ItemID.IsValid(id) || StrLen(choice) == 0 {
      return false;
    }
    let key = StringToName(choice);
    if Equals(key, n"") {
      return false;
    }
    let i = this.Find(id);
    if i < 0 {
      ArrayPush(this.m_items, id);
      ArrayPush(this.m_choices, key);
    } else {
      this.m_choices[i] = key;
    }
    return true;
  }

  public func VariantName(id: ItemID) -> String {
    let i = this.Find(id);
    return i >= 0 ? SSAttachmentCatalogue.ChoiceName(ItemID.GetTDBID(id), this.m_choices[i]) : "";
  }

  public func Variant(id: ItemID) -> TweakDBID {
    let choice = this.VariantName(id);
    if StrLen(choice) == 0 {
      return t"";
    }
    let option = SSAttachmentCatalogue.Resolve(ItemID.GetTDBID(id), choice);
    return IsDefined(option) ? option.record : t"";
  }

  public func Forget(id: ItemID) -> Void {
    let i = this.Find(id);
    if i >= 0 {
      ArrayErase(this.m_items, i);
      ArrayErase(this.m_choices, i);
    }
  }
}

