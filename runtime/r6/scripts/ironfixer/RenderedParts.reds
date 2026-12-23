
// Expose occupied item-data slots without caching or retaining native objects.
// A used slot does not imply a separately rendered entity: compiled parts may
// instead contribute components directly to the root weapon.
public class IronFixerRenderedParts extends IScriptable {
  public static func UsedSlots(item: ref<ItemObject>) -> array<TweakDBID> {
    let slots: array<TweakDBID>;
    if IsDefined(item) && IsDefined(item.GetItemData()) {
      item.GetItemData().GetUsedSlotsOnItem(slots);
    }
    return slots;
  }
}

