module SkinShaker.Dependencies

// Never instantiated. Check the TweakXL reads used by AppearanceCatalogue.reds.
class TweakXLContract extends IScriptable {
  private func CheckFlat(id: TweakDBID) -> Variant {
    return TweakDBInterface.GetFlat(id);
  }

  private func CheckRecord(id: TweakDBID) -> ref<TweakDBRecord> {
    return TweakDBInterface.GetRecord(id);
  }

  private func CheckRecords(recordType: CName) -> array<ref<TweakDBRecord>> {
    return TweakDBInterface.GetRecords(recordType);
  }
}
