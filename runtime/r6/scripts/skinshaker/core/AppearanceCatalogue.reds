
// Cosmetic packs declare source records; execution never depends on pack names.
// Everything that executes or persists belongs to Skin Shaker.
public class SSVariantOption extends IScriptable {
  public let id: String;
  public let label: String;
  public let record: TweakDBID;
  public let tag: String;
  public let provenance: String;

  public static func Create(id: String, label: String) -> ref<SSVariantOption> {
    let v = new SSVariantOption();
    v.id = id;
    v.label = label;
    v.record = TDBID.Create(id);
    return v;
  }

  public func Source() -> String {
    return this.provenance;
  }

  public static func Native(id: TweakDBID, label: String) -> ref<SSVariantOption> {
    let v = new SSVariantOption();
    v.id = "native:" + ToString(SSRecordNames.Key(id));
    v.label = label;
    v.record = id;
    v.provenance = "native";
    return v;
  }
}

// Vanilla housing appearances audited from the 16 original scope .app/.mesh
// pairs. These are cosmetic keys, not TweakDB item records.
public abstract class SSNativeScopes {
  public static func Models() -> array<String> {
    return [
      "long_01",
      "long_02",
      "long_03",
      "long_04",
      "long_05",
      "long_06",
      "short_01",
      "short_02",
      "short_03",
      "short_04",
      "short_05",
      "short_06",
      "short_07",
      "sniper_01",
      "sniper_02",
      "sniper_03"
    ];
  }

  public static func Looks(model: String) -> array<String> {
    let tags: array<String>;
    let models = SSNativeScopes.Models();
    if !ArrayContains(models, model) {
      return tags;
    }
    if Equals(model, "short_06") {
      return ["default", "neon1", "neon2"];
    }
    tags = ["default", "military1", "military2", "neon1", "neon2", "pimp1", "pimp2"];
    if Equals(model, "short_03") {
      ArrayPush(tags, "frank");
    }
    if Equals(model, "sniper_01") {
      ArrayPush(tags, "breakthrough");
      ArrayPush(tags, "buck");
      ArrayPush(tags, "panam");
      ArrayPush(tags, "reed");
    }
    return tags;
  }
}

// The stock audit describes eligible physical families, independently of
// third-party cosmetic names. Compare actual record identities; the suffix
// list enumerates known native quality aliases, not arbitrary prefixed items.
public class SSAttachmentFamily extends IScriptable {
  public let source: TweakDBID;
  public let model: String;
  public let role: String;
}

public abstract class SSAttachmentCatalogue {
  public static func Muzzles() -> array<String> {
    return ["02", "03", "04"];
  }

  public static func Suffixes() -> array<String> {
    return ["", "_Common", "_Uncommon", "_Rare", "_Epic", "_Legendary", "_Generated"];
  }

  public static func Tier5(model: String) -> Bool {
    let models: array<String> = ["long_04", "long_05", "short_06", "short_07", "sniper_01", "sniper_03"];
    return ArrayContains(models, model);
  }

  private static func Make(source: String, model: String, role: String) -> ref<SSAttachmentFamily> {
    let result = new SSAttachmentFamily();
    result.source = TDBID.Create(source);
    result.model = model;
    result.role = role;
    return result;
  }

  public static func Family(id: TweakDBID) -> ref<SSAttachmentFamily> {
    for model in SSNativeScopes.Models() {
      let base = "Items.w_att_scope_" + model;
      if SSAttachmentCatalogue.Tier5(model)
        && Equals(id, TDBID.Create(base + "_legendary")) {
        return SSAttachmentCatalogue.Make(base + "_legendary", model, "scope");
      }
      for suffix in SSAttachmentCatalogue.Suffixes() {
        if Equals(id, TDBID.Create(base + suffix)) {
          return SSAttachmentCatalogue.Make(base, model, "scope");
        }
      }
    }
    for number in SSAttachmentCatalogue.Muzzles() {
      let base = "Items.w_silencer_" + number;
      for suffix in SSAttachmentCatalogue.Suffixes() {
        if Equals(id, TDBID.Create(base + suffix)) {
          return SSAttachmentCatalogue.Make(base, "power_" + number, "muzzle");
        }
      }
    }
    // Third-party attachment models use their exact record, not a guessed
    // vanilla family. Only authored pack declarations can offer choices
    // for them until their actual provider is inspected.
    let item = TweakDBInterface.GetItemRecord(id);
    if !IsDefined(item) || !IsDefined(item.ItemType()) {
      return null;
    }
    let kind = item.ItemType().GetID();
    let role: String;
    if Equals(kind, t"ItemType.Prt_ShortScope")
      || Equals(kind, t"ItemType.Prt_LongScope")
      || Equals(kind, t"ItemType.Prt_Scope") {
      role = "scope";
    }
    if Equals(kind, t"ItemType.Prt_Muzzle") {
      role = "muzzle";
    }
    if StrLen(role) == 0 {
      return null;
    }
    let family = new SSAttachmentFamily();
    family.source = id;
    family.model = "";
    family.role = role;
    return family;
  }

  public static func Names() -> array<CName> {
    return TweakDBInterface.GetCNameArray(t"SkinShaker.attachmentLookNames");
  }

  private static func NativeLooks(family: ref<SSAttachmentFamily>) -> array<String> {
    let empty: array<String>;
    if Equals(family.role, "scope") {
      return SSNativeScopes.Looks(family.model);
    }
    // Default is restored with the original command. Muzzles have no other
    // observed native finishes at present.
    return empty;
  }

  private static func NativeKey(tag: String) -> String {
    return "native:attachment:" + tag;
  }

  private static func NativeOption(tag: String) -> ref<SSVariantOption> {
    let option = SSVariantOption.Create(SSAttachmentCatalogue.NativeKey(tag), tag);
    option.tag = tag;
    option.provenance = "native";
    return option;
  }

  // Resolve a synthetic native choice ID against its actual fitted family.
  // Never recover a tag by parsing a TweakDBID or a pack record name.
  public static func NativeTag(family: ref<SSAttachmentFamily>, variant: TweakDBID) -> String {
    if !IsDefined(family) {
      return "";
    }
    for tag in SSAttachmentCatalogue.NativeLooks(family) {
      if Equals(variant, TDBID.Create(SSAttachmentCatalogue.NativeKey(tag))) {
        return tag;
      }
    }
    return "";
  }

  // Pack record identity, source and sole visual tag are independent fields.
  // The provider alias can be private and entirely unrelated to the original.
  private static func Declared(family: ref<SSAttachmentFamily>, name: String) -> ref<SSVariantOption> {
    let id = TDBID.Create(name);
    if !IsDefined(TweakDBInterface.GetItemRecord(id)) {
      return null;
    }
    let source = SSRecordNames.AttachmentSource(id);
    if !Equals(source, family.source) {
      return null;
    }
    let tags = TweakDBInterface.GetCNameArray(id + t".visualTags");
    if ArraySize(tags) != 1 || Equals(tags[0], n"") {
      return null;
    }
    let tag = NameToString(tags[0]);
    if StrLen(tag) == 0 || Equals(tag, "None") {
      return null;
    }
    let label = TweakDBInterface.GetString(id + t".skinShakerLabel", "");
    if StrLen(label) == 0 {
      label = StrReplace(tag, "_", " ");
    }
    let option = SSVariantOption.Create(name, label);
    option.tag = tag;
    option.provenance = SSRecordNames.Pack(id, "PACK");
    return option;
  }

  // Persistent CNames may not have their dynamically generated strings
  // interned after a cold start. Match native choice keys freshly generated
  // from the catalogue; use the live manifest for pack record names.
  public static func ChoiceName(base: TweakDBID, key: CName) -> String {
    if Equals(key, n"") {
      return "";
    }
    let family = SSAttachmentCatalogue.Family(base);
    if !IsDefined(family) {
      return "";
    }
    for tag in SSAttachmentCatalogue.NativeLooks(family) {
      let choice = SSAttachmentCatalogue.NativeKey(tag);
      if Equals(StringToName(choice), key) {
        return choice;
      }
    }
    let names = SSAttachmentCatalogue.Names();
    if ArraySize(names) <= 2048 {
      for name in names {
        if Equals(name, key) {
          return NameToString(name);
        }
      }
    }
    return "";
  }

  // Programmatic selection validates the same declaration as the UI,
  // independent of the UI's duplicate-hiding preference.
  public static func Resolve(base: TweakDBID, target: String) -> ref<SSVariantOption> {
    let family = SSAttachmentCatalogue.Family(base);
    if !IsDefined(family) {
      return null;
    }
    for tag in SSAttachmentCatalogue.NativeLooks(family) {
      if Equals(target, SSAttachmentCatalogue.NativeKey(tag)) {
        return SSAttachmentCatalogue.NativeOption(tag);
      }
    }
    let names = SSAttachmentCatalogue.Names();
    if ArraySize(names) > 2048 {
      return null;
    }
    if ArrayContains(names, StringToName(target)) {
      return SSAttachmentCatalogue.Declared(family, target);
    }
    return null;
  }

  public static func Options(base: TweakDBID, hideCovered: Bool) -> array<ref<SSVariantOption>> {
    let result: array<ref<SSVariantOption>>;
    let family = SSAttachmentCatalogue.Family(base);
    if !IsDefined(family) {
      return result;
    }
    let names = SSAttachmentCatalogue.Names();
    let seen: array<CName>;
    let covered: array<String>;
    if ArraySize(names) <= 2048 {
      for name in names {
        if !ArrayContains(seen, name) {
          ArrayPush(seen, name);
          let option = SSAttachmentCatalogue.Declared(family, NameToString(name));
          if IsDefined(option) {
            ArrayPush(result, option);
            ArrayPush(covered, option.tag);
          }
        }
      }
    }
    for tag in SSAttachmentCatalogue.NativeLooks(family) {
      if !hideCovered || !ArrayContains(covered, tag) {
        ArrayPush(result, SSAttachmentCatalogue.NativeOption(tag));
      }
    }
    if ArraySize(result) > 64 {
      ArrayClear(result);
    }
    return result;
  }

  public static func Variants(base: TweakDBID) -> array<ref<SSVariantOption>> {
    let settings = SSPaletteService.Get();
    return SSAttachmentCatalogue
      .Options(base, !IsDefined(settings) || settings.HideCoveredNativeLooks());
  }
}

public class SSNameEntry extends IScriptable {
  public let name: String;
}

public class SSRecordNames extends ScriptableService {
  private let m_names: ref<inkHashMap>;
  private let m_built: Bool;

  public static func Get() -> ref<SSRecordNames> {
    return GameInstance.GetScriptableServiceContainer().GetService(n"SSRecordNames") as SSRecordNames;
  }

  public static func WeaponLooks() -> array<String> {
    let values = TweakDBInterface.GetStringArray(t"SkinShaker.weaponLookNames");
    return values;
  }

  public static func Key(id: TweakDBID) -> Uint64 {
    return TDBID.ToNumber(id) & 1099511627775ul;
  }

  // Attachment declarations still use the existing source-name flat.
  // Convert at this boundary, then consumers use only typed record IDs.
  public static func AttachmentSource(id: TweakDBID) -> TweakDBID {
    let source = TweakDBInterface.GetString(id + t".skinShakerSource", "");
    return StrLen(source) > 0 ? TDBID.Create(source) : t"";
  }

  public static func WeaponSource(id: TweakDBID) -> TweakDBID {
    let value = TweakDBInterface.GetFlat(id + t".skinShakerSourceID");
    if IsDefined(value) {
      let source: TweakDBID = FromVariant(value);
      return source;
    }
    return t"";
  }

  // Pack identity is independent of the cosmetic source and saved choice.
  public static func Pack(id: TweakDBID, fallback: String) -> String {
    let pack = TweakDBInterface.GetString(id + t".skinShakerPack", "");
    return StrLen(pack) > 0 ? pack : fallback;
  }

  // Both cosmetic catalogues expose their actual source record to shared
  // presentation code. No icon-specific metadata or item-type switch.
  public static func CosmeticSource(id: TweakDBID) -> TweakDBID {
    let source = SSRecordNames.WeaponSource(id);
    return TDBID.IsValid(source) ? source : SSRecordNames.AttachmentSource(id);
  }

  private func Remember(name: String) -> Void {
    let key: Uint64 = SSRecordNames.Key(TDBID.Create(name));
    let entry: ref<SSNameEntry>;
    if StrLen(name) == 0 {
      return;
    }
    if this.m_names.KeyExist(key) {
      entry = this.m_names.Get(key) as SSNameEntry;
      // Avoid guessing at an ambiguous hash: remove the name instead.
      if IsDefined(entry) && !Equals(entry.name, name) {
        entry.name = "";
      }
      return;
    }
    entry = new SSNameEntry();
    entry.name = name;
    this.m_names.Insert(key, entry);
  }

  private func Build() -> Void {
    let name: String;
    this.m_names = new inkHashMap();
    this.m_built = true;
    // Resolve stock scopes even without any SCP/SSS cosmetic records.
    for model in SSNativeScopes.Models() {
      let prefix = "Items.w_att_scope_" + model;
      let suffixes: array<String> = [
        "",
        "_legendary",
        "_Common",
        "_Uncommon",
        "_Rare",
        "_Epic",
        "_Legendary",
        "_Generated"
      ];
      for suffix in suffixes {
        let base = prefix + suffix;
        if IsDefined(TweakDBInterface.GetRecord(TDBID.Create(base))) {
          this.Remember(base);
        }
      }
    }
    for muzzleModel in SSAttachmentCatalogue.Muzzles() {
      for muzzleSuffix in SSAttachmentCatalogue.Suffixes() {
        let muzzleBase = "Items.w_silencer_" + muzzleModel + muzzleSuffix;
        if IsDefined(TweakDBInterface.GetRecord(TDBID.Create(muzzleBase))) {
          this.Remember(muzzleBase);
        }
      }
    }
    let looks = SSRecordNames.WeaponLooks();
    let count = ArraySize(looks);
    if count < 0 || count > 20000 {
      return;
    }
    for value in looks {
      name = value;
      if IsDefined(TweakDBInterface.GetRecord(TDBID.Create(name))) {
        this.Remember(name);
      }
    }
  }

  public static func Of(id: TweakDBID) -> String {
    let name: String = TDBID.ToStringDEBUG(id);
    let service: ref<SSRecordNames>;
    let entry: ref<SSNameEntry>;
    let key: Uint64;
    if StrLen(name) > 0 && !StrBeginsWith(name, "<") && !Equals(name, "None") {
      return name;
    }
    service = SSRecordNames.Get();
    if !IsDefined(service) {
      return name;
    }
    if !service.m_built {
      service.Build();
    }
    key = SSRecordNames.Key(id);
    if service.m_names.KeyExist(key) {
      entry = service.m_names.Get(key) as SSNameEntry;
      if IsDefined(entry) && StrLen(entry.name) > 0 {
        return entry.name;
      }
    }
    for candidate in SSRecordNames.WeaponLooks() {
      if Equals(TDBID.Create(candidate), id) {
        service.Remember(candidate);
        return candidate;
      }
    }
    return name;
  }
}

public class SSNativeFamily extends IScriptable {
  public let resource: String;
  public let records: array<TweakDBID>;
}

public class SSNativeCatalogue extends ScriptableService {
  private let m_families: ref<inkHashMap>;

  public static func Get() -> ref<SSNativeCatalogue> {
    return GameInstance
      .GetScriptableServiceContainer()
      .GetService(n"SSNativeCatalogue") as SSNativeCatalogue;
  }

  private func Build() -> Void {
    this.m_families = new inkHashMap();
    let keys = SSNativeWeapons.Keys();
    let records = TweakDBInterface.GetRecords(n"gamedataWeaponItem_Record");
    for record in records {
      if IsDefined(record) {
        let id = record.GetID();
        if SSNativeWeapons.Has(keys, id) {
          let resource = SSInventoryVariants.Resource(id);
          if StrLen(resource) > 0 {
            let key = SSRecordNames.Key(TDBID.Create(resource));
            let family: ref<SSNativeFamily>;
            if this.m_families.KeyExist(key) {
              family = this.m_families.Get(key) as SSNativeFamily;
            } else {
              family = new SSNativeFamily();
              family.resource = resource;
              this.m_families.Insert(key, family);
            }
            if IsDefined(family) && Equals(family.resource, resource) {
              ArrayPush(family.records, id);
              let i = ArraySize(family.records) - 1;
              while i
                > 0
                && SSRecordNames.Key(family.records[i - 1]) > SSRecordNames.Key(id) {
                family.records[i] = family.records[i - 1];
                i -= 1;
              }
              family.records[i] = id;
            }
          }
        }
      }
    }
  }

  public func Candidates(resource: String) -> array<TweakDBID> {
    let empty: array<TweakDBID>;
    if !IsDefined(this.m_families) {
      this.Build();
    }
    let key = SSRecordNames.Key(TDBID.Create(resource));
    if this.m_families.KeyExist(key) {
      let family = this.m_families.Get(key) as SSNativeFamily;
      if IsDefined(family) && Equals(family.resource, resource) {
        return family.records;
      }
    }
    return empty;
  }
}

public abstract class SSInventoryVariants {
  public static func Resource(id: TweakDBID) -> String {
    let res: String = NameToString(TweakDBInterface.GetCName(id + t".appearanceResourceName", n""));
    return Equals(res, "None") ? "" : res;
  }

  private static func IsIconic(id: TweakDBID) -> Bool {
    let tags = TweakDBInterface.GetCNameArray(id + t".tags");
    return ArrayContains(tags, n"IconicWeapon");
  }

  public static func Appearance(id: TweakDBID) -> String {
    let result = NameToString(TweakDBInterface.GetCName(id + t".appearanceName", n""));
    return Equals(result, "None") ? "" : result;
  }

  // Native donors are selected from actual TweakDB dependencies, not names.
  // CNames compare by hash; only label construction needs their text.
  private static func SameTags(a: array<CName>, b: array<CName>) -> Bool {
    for tag in a {
      if !ArrayContains(b, tag) {
        return false;
      }
    }
    for tag in b {
      if !ArrayContains(a, tag) {
        return false;
      }
    }
    return true;
  }

  private static func NativeAppearance(id: TweakDBID) -> CName {
    return TweakDBInterface.GetCName(id + t".appearanceName", n"");
  }

  private static func Covered(id: TweakDBID, seen: array<TweakDBID>) -> Bool {
    let tags = TweakDBInterface.GetCNameArray(id + t".visualTags");
    let explicit = SSInventoryVariants.NativeAppearance(id);
    for other in seen {
      if id == other {
        return true;
      }
      // Explicit native appearances are retained unless the same explicit
      // appearance and visual tags are already represented. An implicit
      // donor is a member of its tag group, not a specific pack sub-variant.
      if SSInventoryVariants
        .SameTags(tags, TweakDBInterface.GetCNameArray(other + t".visualTags")) {
        if Equals(explicit, n"")
          || Equals(explicit, SSInventoryVariants.NativeAppearance(other)) {
          return true;
        }
      }
    }
    return false;
  }

  private static func NativeLabel(id: TweakDBID) -> String {
    let label = SSInventoryVariants.Appearance(id);
    if StrLen(label) > 0 {
      return StrReplace(label, "_", " ");
    }
    let tags = TweakDBInterface.GetCNameArray(id + t".visualTags");
    for tag in tags {
      let name = NameToString(tag);
      if StrLen(name) > 0 && !Equals(name, "None") {
        if StrLen(label) > 0 {
          label = label + " / ";
        }
        label = label + StrReplace(name, "_", " ");
      }
    }
    return StrLen(label) > 0 ? label : "Native appearance";
  }

  private static func EligibleDonor(id: TweakDBID) -> Bool {
    let tags = TweakDBInterface.GetCNameArray(id + t".tags");
    if ArrayContains(tags, n"Quest")
      || ArrayContains(tags, n"HideInUI")
      || ArrayContains(tags, n"IgnoreInventory")
      || ArrayContains(tags, n"HideInBackpackUI")
      || ArrayContains(tags, n"Left_Hand")
      || ArrayContains(tags, n"CPO") {
      return false;
    }
    let visual = TweakDBInterface.GetCNameArray(id + t".visualTags");
    if ArraySize(visual)
      == 0
      && Equals(SSInventoryVariants.NativeAppearance(id), n"") {
      return false;
    }
    return TDBID.IsValid(SSInventoryIcons.ForVariantTweak(id));
  }

  private static func SameNativeModel(a: TweakDBID, b: TweakDBID) -> Bool {
    let source = TweakDBInterface.GetItemRecord(a);
    let donor = TweakDBInterface.GetItemRecord(b);
    if !IsDefined(source)
      || !IsDefined(donor)
      || !IsDefined(source.ItemType())
      || !IsDefined(donor.ItemType()) {
      return false;
    }
    return Equals(
      TweakDBInterface.GetCName(a + t".appearanceResourceName", n""),
      TweakDBInterface.GetCName(b + t".appearanceResourceName", n"")
    )
      && Equals(
        TweakDBInterface.GetCName(a + t".entityName", n""),
        TweakDBInterface.GetCName(b + t".entityName", n"")
      )
      && source.ItemType().GetID() == donor.ItemType().GetID();
  }

  private static func NativeOptions(baseId: TweakDBID, resource: String, seen: array<TweakDBID>) -> array<ref<SSVariantOption>> {
    let result: array<ref<SSVariantOption>>;
    let catalogue = SSNativeCatalogue.Get();
    if !IsDefined(catalogue) || !SSNativeWeapons.IsKnown(baseId) {
      return result;
    }
    let nativeSeen: array<TweakDBID>;
    ArrayPush(nativeSeen, baseId);
    let settings = SSPaletteService.Get();
    let hideCovered = !IsDefined(settings) || settings.HideCoveredNativeLooks();
    let candidates = catalogue.Candidates(resource);
    for id in candidates {
      if SSInventoryVariants.SameNativeModel(baseId, id)
        && !SSInventoryVariants.Covered(id, nativeSeen)
        && (!hideCovered || !SSInventoryVariants.Covered(id, seen))
        && SSInventoryVariants.EligibleDonor(id) {
        ArrayPush(result, SSVariantOption.Native(id, SSInventoryVariants.NativeLabel(id)));
        ArrayPush(nativeSeen, id);
      }
    }
    return result;
  }

  // Read-only diagnostic: inspect the entire resource family before model,
  // eligibility and duplicate filtering.
  public static func NativeCandidateDiagnostics(baseId: TweakDBID) -> array<String> {
    let rows: array<String>;
    let resource = SSInventoryVariants.Resource(baseId);
    let catalogue = SSNativeCatalogue.Get();
    ArrayPush(
      rows,
      "Base: "
        + SSRecordNames.Of(baseId)
        + " | resource: "
        + resource
        + " | known: "
        + ToString(SSNativeWeapons.IsKnown(baseId))
    );
    if !IsDefined(catalogue) || StrLen(resource) == 0 {
      return rows;
    }
    let original: array<TweakDBID>;
    ArrayPush(original, baseId);
    for id in catalogue.Candidates(resource) {
      let tags = "";
      for tag in TweakDBInterface.GetCNameArray(id + t".visualTags") {
        if StrLen(tags) > 0 {
          tags += ",";
        }
        tags += NameToString(tag);
      }
      ArrayPush(
        rows,
        SSRecordNames.Of(id)
          + " | key: "
          + ToString(SSRecordNames.Key(id))
          + " | entity: "
          + NameToString(TweakDBInterface.GetCName(id + t".entityName", n""))
          + " | app: "
          + SSInventoryVariants.Appearance(id)
          + " | tags: "
          + tags
          + " | same model: "
          + ToString(SSInventoryVariants.SameNativeModel(baseId, id))
          + " | same look as base: "
          + ToString(SSInventoryVariants.Covered(id, original))
          + " | eligible: "
          + ToString(SSInventoryVariants.EligibleDonor(id))
      );
    }
    return rows;
  }

  public static func GetVariants(base: String) -> array<ref<SSVariantOption>> {
    let options = SSInventoryVariants.Options(TDBID.Create(base), false);
    return options;
  }

  public static func GetIconicVariants(base: String) -> array<ref<SSVariantOption>> {
    let options = SSInventoryVariants.Options(TDBID.Create(base), true);
    return options;
  }

  public static func GetVariantsById(id: TweakDBID) -> array<ref<SSVariantOption>> {
    return SSInventoryVariants.Options(id, false);
  }

  public static func GetIconicVariantsById(id: TweakDBID) -> array<ref<SSVariantOption>> {
    return SSInventoryVariants.Options(id, true);
  }

  // Private appearance providers are independent of eligibility. The
  // generated donor carries the typed source record, never a pack prefix.
  private static func PackMatches(baseId: TweakDBID, variant: TweakDBID) -> Bool {
    let parentId = SSRecordNames.WeaponSource(variant);
    if !TDBID.IsValid(parentId) {
      return false;
    }
    let source = TweakDBInterface.GetItemRecord(parentId);
    let donor = TweakDBInterface.GetItemRecord(variant);
    if !IsDefined(source)
      || !IsDefined(donor)
      || !IsDefined(source.ItemType())
      || !IsDefined(donor.ItemType())
      || source.ItemType().GetID() != donor.ItemType().GetID() {
      return false;
    }
    if Equals(baseId, parentId) {
      return true;
    }
    return Equals(TweakDBInterface.GetString(variant + t".skinShakerFamily", ""), "native")
      && SSNativeWeapons.IsKnown(baseId)
      && SSInventoryVariants.SameNativeModel(parentId, baseId);
  }

  private static func Options(baseId: TweakDBID, iconic: Bool) -> array<ref<SSVariantOption>> {
    let result: array<ref<SSVariantOption>>;
    let seenRecords: array<TweakDBID>;
    let resource = SSInventoryVariants.Resource(baseId);
    let source = TweakDBInterface.GetItemRecord(baseId);
    let isIconic = SSInventoryVariants.IsIconic(baseId);
    if !IsDefined(source)
      || StrLen(resource) == 0
      || TDBID.IsValid(SSRecordNames.WeaponSource(baseId))
      || iconic && !isIconic
      || !iconic && isIconic {
      return result;
    }
    let looks = SSRecordNames.WeaponLooks();
    if ArraySize(looks) > 20000 {
      return result;
    }
    for name in looks {
      let variant = name;
      let id = TDBID.Create(variant);
      if StrLen(variant)
        > 0
        && !ArrayContains(seenRecords, id)
        && SSInventoryVariants.PackMatches(baseId, id) {
        let tag = SSInventoryVariants.Appearance(id);
        let label = TweakDBInterface.GetString(id + t".skinShakerLabel", "");
        if StrLen(label) == 0 {
          label = SSInventoryVariants.NativeLabel(id);
        }
        if (StrLen(tag)
          > 0
          || ArraySize(TweakDBInterface.GetCNameArray(id + t".visualTags")) > 0)
          && ArraySize(result) < 128 {
          let option = SSVariantOption.Create(variant, label);
          option.tag = tag;
          option.provenance = SSRecordNames.Pack(id, "PACK");
          ArrayPush(result, option);
          ArrayPush(seenRecords, id);
        }
      }
    }
    let native = SSInventoryVariants.NativeOptions(baseId, resource, seenRecords);
    for option in native {
      if ArraySize(result) < 128 {
        ArrayPush(result, option);
      }
    }
    return result;
  }
}

