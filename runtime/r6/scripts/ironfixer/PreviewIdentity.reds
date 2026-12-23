
// Stateless comparison, preserving all native ItemID fields except the
// per-display uniqueCounter. No item creation or ownership changes.
public abstract class IronFixerPreviewIdentity {
  public static func Matches(expected: ItemID, actual: ItemID) -> Bool {
    if !ItemID.IsValid(expected) || !ItemID.IsValid(actual) {
      return false;
    }
    if !ItemID.HasFlag(expected, gameEItemIDFlag.Preview)
      || !ItemID.HasFlag(actual, gameEItemIDFlag.Preview) {
      return false;
    }
    actual.uniqueCounter = expected.uniqueCounter;
    return actual == expected;
  }
}

