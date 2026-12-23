
// Look up the selected cosmetic record by the original inventory ItemID.
// No preview entity, Lua observer, record-name recovery or TweakDB mutation.
public abstract class SSInventoryIcons {
  private static func ValidIcon(id: TweakDBID) -> Bool {
    if !TDBID.IsValid(id) {
      return false;
    }
    let icon = TweakDBInterface.GetUIIconRecord(id);
    return IsDefined(icon)
      && ResRef.IsValid(icon.AtlasResourcePath())
      && !Equals(icon.AtlasPartName(), n"")
      && !Equals(icon.AtlasPartName(), n"undefined");
  }

  private static func Explicit(item: TweakDBID, out path: String) -> TweakDBID {
    let explicit = TweakDBInterface.GetString(item + t".iconPath", "");
    if StrLen(explicit) == 0 || Equals(explicit, "None") {
      return t"";
    }
    let qualified = StrBeginsWith(explicit, "UIIcon.") ? explicit : "UIIcon." + explicit;
    let id = TDBID.Create(qualified);
    if !SSInventoryIcons.ValidIcon(id) {
      return t"";
    }
    path = (StrBeginsWith(explicit, "UIIcon.") ? StrMid(explicit, 7, StrLen(explicit) - 7) : explicit);
    return id;
  }

  private static func ResolveCandidate(
    item: TweakDBID,
    resolver: ref<IconsNameResolver>,
    out path: String,
    preferExplicit: Bool
  ) -> TweakDBID {
    if !TDBID.IsValid(item) || !IsDefined(TweakDBInterface.GetItemRecord(item)) {
      return t"";
    }
    if preferExplicit {
      let authored = SSInventoryIcons.Explicit(item, path);
      if TDBID.IsValid(authored) {
        return authored;
      }
    }
    if IsDefined(resolver) {
      let icon = resolver.TranslateItemToIconTweak(item, false);
      if SSInventoryIcons.ValidIcon(icon) {
        return icon;
      }
    }
    // Native records retain automatic appearance resolution first.
    // Pack donors have already tried their authored path.
    if preferExplicit {
      return t"";
    }
    return SSInventoryIcons.Explicit(item, path);
  }

  // Artwork-only overlays use SkinShaker's audited physical scope model
  // and existing native appearance key, independent of tier or pack name.
  private static func NativeScopeOverlay(variant: TweakDBID, base: TweakDBID, out path: String) -> TweakDBID {
    if !TDBID.IsValid(base) {
      return t"";
    }
    let family = SSAttachmentCatalogue.Family(base);
    if !IsDefined(family) || !Equals(family.role, "scope") {
      return t"";
    }
    let tag = SSAttachmentCatalogue.NativeTag(family, variant);
    if StrLen(tag) == 0 {
      return t"";
    }
    let settings = SSPaletteService.Get();
    if IsDefined(settings) && !settings.HideCoveredNativeLooks() {
      return t"";
    }
    let name = "SkinShaker_scope_" + family.model + "_" + tag;
    let icon = TDBID.Create("UIIcon." + name);
    if !SSInventoryIcons.ValidIcon(icon) {
      return t"";
    }
    path = name;
    return icon;
  }

  private static func Resolve(
    variant: TweakDBID,
    resolver: ref<IconsNameResolver>,
    out source: TweakDBID,
    out path: String,
    opt attachmentBase: TweakDBID
  ) -> TweakDBID {
    path = "";
    source = variant;
    if !TDBID.IsValid(variant) {
      return t"";
    }
    if !IsDefined(TweakDBInterface.GetItemRecord(variant)) {
      // A native scope selection is not an item record. An absent overlay
      // leaves the inventory to vanilla and the picker to its base fallback.
      return SSInventoryIcons.NativeScopeOverlay(variant, attachmentBase, path);
    }
    let parent = SSRecordNames.CosmeticSource(variant);
    let pack = SSRecordNames.Pack(variant, "PACK");
    let icon = SSInventoryIcons
      .ResolveCandidate(variant, resolver, path, TDBID.IsValid(parent) && !Equals(pack, "native"));
    if TDBID.IsValid(icon) {
      return icon;
    }
    // Reuse the same typed relationship that establishes family eligibility.
    // Only the specific appearance's icon may be missing, not its source.
    source = parent;
    if TDBID.IsValid(source) && !Equals(source, variant) {
      return SSInventoryIcons.ResolveCandidate(source, resolver, path, false);
    }
    return t"";
  }

  public static func ForVariantTweak(variant: TweakDBID, opt attachmentBase: TweakDBID) -> TweakDBID {
    if !TDBID.IsValid(variant) {
      return t"";
    }
    let source: TweakDBID;
    let path: String;
    return SSInventoryIcons
      .Resolve(
        variant,
        IconsNameResolver.GetIconsNameResolver(),
        source,
        path,
        attachmentBase
      );
  }

  // The two native presentation APIs require different string forms of the
  // same validated UIIcon. Legacy display structs use the unqualified name;
  // UIInventoryItem.GetIconPath passes the fully qualified record name.
  public static func ForVariant(variant: TweakDBID, opt qualified: Bool, opt attachmentBase: TweakDBID) -> String {
    if !TDBID.IsValid(variant) {
      return "";
    }
    let source: TweakDBID;
    let path: String;
    let resolver = IconsNameResolver.GetIconsNameResolver();
    let icon = SSInventoryIcons.Resolve(variant, resolver, source, path, attachmentBase);
    if !TDBID.IsValid(icon) {
      return "";
    }
    if StrLen(path) == 0 && IsDefined(resolver) {
      path = NameToString(resolver.TranslateItemToIconName(source, false));
    }
    if StrLen(path) == 0 || Equals(path, "None") || Equals(path, "undefined") {
      return "";
    }
    let fullPath = StrBeginsWith(path, "UIIcon.") ? path : "UIIcon." + path;
    // The string adapter must identify exactly the UIIcon already validated,
    // not a different native name or an unresolved explicit path.
    if !Equals(TDBID.Create(fullPath), icon) {
      return "";
    }
    return qualified ? fullPath : StrMid(fullPath, 7, StrLen(fullPath) - 7);
  }

  public static func ForItem(id: ItemID, opt qualified: Bool) -> String {
    if !ItemID.IsValid(id)
      || !IsDefined(GameInstance.GetScriptableSystemsContainer(GetGameInstance())) {
      return "";
    }
    let weapons = SSRuntimeWeaponSystem.Get();
    if IsDefined(weapons) && weapons.HasPreferences() {
      let icon = SSInventoryIcons.ForVariant(weapons.Variant(id), qualified);
      if StrLen(icon) > 0 {
        return icon;
      }
    }
    let scopes = SSRuntimeAttachmentSystem.Get();
    if IsDefined(scopes) && scopes.HasPreferences() {
      return SSInventoryIcons
        .ForVariant(scopes.Variant(id), qualified, ItemID.GetTDBID(id));
    }
    return "";
  }

  // Copy the display struct only. The original gameItemData and item record
  // are never changed, so the normal UI construction path owns the icon.
  public static func Apply(data: InventoryItemData) -> InventoryItemData {
    let result = data;
    let icon = SSInventoryIcons.ForItem(result.ID, false);
    if StrLen(icon) > 0 {
      result.IconPath = icon;
    }
    return result;
  }
}

// Supply the selected icon when the legacy inventory display data is built,
// rather than temporarily replacing a field during asynchronous icon loading.
@wrapMethod(InventoryDataManagerV2)
private final func GetInventoryItemDataInternal(
  owner: wref<GameObject>,
  itemData: wref<gameItemData>,
  opt itemRecord: wref<Item_Record>
) -> InventoryItemData {
  let data = wrappedMethod(owner, itemData, itemRecord);
  return SSInventoryIcons.Apply(data);
}

// Fitted scopes use their own inventory item instance, not the parent weapon.
@wrapMethod(InventoryDataManagerV2)
private final func GetPartInventoryItemData(
  owner: wref<GameObject>,
  innerItemData: InnerItemData,
  opt parentItemData: wref<gameItemData>
) -> InventoryItemData {
  let data = wrappedMethod(owner, innerItemData, parentItemData);
  return SSInventoryIcons.Apply(data);
}

// Newer UI inventory items expect the qualified UIIcon record name, not the
// legacy iconPath. Resolve on request, leaving untouched items to vanilla.
@wrapMethod(UIInventoryItem)
public final func GetIconPath() -> String {
  let icon = SSInventoryIcons.ForItem(this.ID, true);
  if StrLen(icon) > 0 {
    return icon;
  }
  return wrappedMethod();
}

