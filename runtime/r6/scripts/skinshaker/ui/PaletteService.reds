
import Codeware.UI.*

// The menu passes actual ItemIDs, never a slot index or a record-name guess.
public class SSPaletteCommand extends IScriptable {
  public let weapon: ItemID;
  public let attachment: ItemID;
  public let isAttachment: Bool;
  // Compact attachment palette (scope or muzzle).
  public let isMuzzle: Bool;
}

// Owns inventory overlays and defers picker creation until the triggering event has returned.
public class SSPaletteService extends ScriptableService {
  private let m_ready: Bool;
  private let m_settings: ref<SSUserSettings>;
  private let m_settingsRegistered: Bool;
  private let m_shapeAttempted: Bool;
  private let m_shapeToken: ref<ResourceToken>;
  private let m_heldAfterClose: array<Int32>;
  private let m_picker: wref<SSPalettePopup>;
  private let m_openCooldown: Float;
  private let m_screenHost: wref<gameuiInventoryGameController>;
  private let m_layoutReady: Bool;
  private let m_layoutAge: Float;
  private let m_layoutNext: Float;
  private let m_layoutRetries: Int32;
  private let m_update: wref<InventoryItemModeLogicController>;
  private let m_openOwner: wref<InventoryWeaponItemChooser>;
  private let m_openCommand: ref<SSPaletteCommand>;
  private let m_overlay: ref<inkCanvas>;
  private let m_right: wref<InventoryWeaponItemChooser>;
  private let m_left: wref<InventoryWeaponItemChooser>;
  private let m_removeOverlay: Bool;

  public static func Get() -> ref<SSPaletteService> {
    return GameInstance.GetScriptableServiceContainer().GetService(n"SSPaletteService") as SSPaletteService;
  }

  public func SetReady(ready: Bool) -> Void {
    this.m_ready = ready;
    if ready && !IsDefined(this.m_settings) {
      this.m_settings = new SSUserSettings();
    }
    if ready && !this.m_settingsRegistered {
      this.m_settingsRegistered = SSRegisterUserSettings(this.m_settings);
    }
    if !ready && this.m_settingsRegistered {
      SSUnregisterUserSettings(this.m_settings);
      this.m_settingsRegistered = false;
    }
    if ready && !this.m_shapeAttempted {
      this.m_shapeAttempted = true;
      this.m_shapeToken = SSPaletteShapes.Prepare();
    }
    if !ready {
      this.CancelUI();
    }
  }

  public func ShapeResourceReady() -> Bool {
    return IsDefined(this.m_shapeToken) && this.m_shapeToken.IsLoaded();
  }

  public func ShapeStatus() -> String {
    if !this.m_shapeAttempted {
      return "not requested";
    }
    if !IsDefined(this.m_shapeToken) {
      return "creation/load request failed";
    }
    if this.m_shapeToken.IsFailed() {
      return "resource load failed";
    }
    if this.m_shapeToken.IsLoaded() {
      return "named presets ready";
    }
    return "loading";
  }

  public func IsReady() -> Bool {
    return this.m_ready;
  }

  // [MainThread] Opens the grid at the source tile in inventory coordinates.
  public func OpenPicker(
    host: ref<gameuiInventoryGameController>,
    tile: wref<inkCompoundWidget>,
    item: InventoryItemData,
    options: array<ref<SSVariantOption>>,
    position: Vector2,
    tileSize: Vector2,
    isAttachment: Bool
  ) -> Void {
    let picker = new SSPalettePopup();
    ArrayClear(this.m_heldAfterClose);
    this.m_picker = picker;
    picker
      .ShowOptions(host, tile, item, options, position, tileSize, isAttachment);
  }

  // [MainThread] Keep outstanding popup repeats out of the returning inventory.
  public func DetachPicker(picker: wref<SSPalettePopup>, held: array<Int32>) -> Void {
    if !Equals(this.m_picker, picker) {
      return;
    }

    this.m_picker = null;
    this.m_heldAfterClose = held;
    this.m_openCooldown = 0.35;
  }

  public func CanOpen() -> Bool {
    return this.m_ready
      && this.m_openCooldown <= 0.0
      && !IsDefined(this.m_picker)
      && !IsDefined(this.m_openCommand);
  }

  public func HasModSettings() -> Bool {
    return this.m_settingsRegistered;
  }

  public func DebugLoggingEnabled() -> Bool {
    return IsDefined(this.m_settings) && this.m_settings.debugLogging;
  }

  public func ReassemblyAnimationMode() -> String {
    return IsDefined(this.m_settings) ? this.m_settings.AnimationMode() : "instant";
  }

  public func HideCoveredNativeLooks() -> Bool {
    return !IsDefined(this.m_settings) || this.m_settings.hideCoveredNativeLooks;
  }

  public func ShowSkinButtons() -> Bool {
    return !IsDefined(this.m_settings) || this.m_settings.showSkinButtons;
  }

  // [MainThread] Consume repeats and releases carried over from a closing picker.
  public func GuardHostInput(
    host: wref<gameuiInventoryGameController>,
    evt: ref<inkPointerEvent>,
    phase: Int32
  ) -> Bool {
    if this.IsScreenHost(host) && ArraySize(this.m_heldAfterClose) > 0 {
      let direction = SSPalettePopup.Direction(evt);

      if ArrayContains(this.m_heldAfterClose, direction) {
        // A fresh press also recovers if the game dropped the release during layer teardown.
        if phase == 1 || phase == 2 {
          ArrayRemove(this.m_heldAfterClose, direction);
        }

        if phase != 1 {
          evt.Consume();
          evt.Handle();
          return true;
        }
      }
    }

    return false;
  }

  // [MainThread] Reports the current picker and inventory tab state for CET.
  public func Diagnostics() -> String {
    let report = "Palette ready="
      + ToString(this.m_ready)
      + " | modal="
      + ToString(IsDefined(this.m_picker))
      + " | shapes="
      + this.ShapeStatus();
    if IsDefined(this.m_right) {
      report += "\nPrimary" + this.m_right.SSTabStatus();
    }
    if IsDefined(this.m_left) {
      report += "\nSecondary" + this.m_left.SSTabStatus();
    }
    return report;
  }

  // The atlas exposes its three slots as a fixed-size native array.
  // CET cannot iterate or index that array; copy only its part descriptors
  // into an ordinary dynamic array for the read-only console probe.
  public func AtlasSlotParts(atlas: ref<inkTextureAtlas>, slot: Int32) -> array<inkTextureAtlasMapper> {
    let empty: array<inkTextureAtlasMapper>;
    if !IsDefined(atlas) {
      return empty;
    }
    if slot == -1 {
      return atlas.parts;
    }
    if slot < 0 || slot >= 3 {
      return empty;
    }
    return atlas.slots[slot].parts;
  }

  public func AtlasSlotTextureHash(atlas: ref<inkTextureAtlas>, slot: Int32) -> Uint64 {
    if !IsDefined(atlas) {
      return 0ul;
    }
    if slot == -1 {
      return ResourceAsyncRef.GetHash(atlas.texture);
    }
    if slot < 0 || slot >= 3 {
      return 0ul;
    }
    return ResourceAsyncRef.GetHash(atlas.slots[slot].texture);
  }

  public func IsScreenHost(host: wref<gameuiInventoryGameController>) -> Bool {
    return IsDefined(host) && Equals(host, this.m_screenHost);
  }

  public func EnterScreen(host: wref<gameuiInventoryGameController>) -> Void {
    if !IsDefined(host) {
      return;
    }
    if IsDefined(this.m_screenHost) && !Equals(host, this.m_screenHost) {
      this.CancelUI();
    }
    this.m_screenHost = host;
    host.SSRegisterPaletteGuard();

    ArrayClear(this.m_heldAfterClose);
    this.m_openCooldown = 0.0;

    this.m_layoutReady = false;
    this.m_layoutAge = 0.0;
    this.m_layoutNext = 0.1;
    this.m_layoutRetries = 3;
    let selection = SSSelectionService.Get();
    if IsDefined(selection) {
      this.m_update = selection.GetItemModeController();
    }
  }

  public func ScreenLayoutReady(host: wref<gameuiInventoryGameController>) -> Void {
    if !this.IsScreenHost(host) {
      return;
    }
    let selection = SSSelectionService.Get();
    if IsDefined(selection) {
      this.m_update = selection.GetItemModeController();
    }
    this.m_layoutReady = true;
    // The animation callback is not a guarantee of valid geometry.
    // Retry catalogue discovery at spaced intervals, then track the
    // cached live tiles separately every tick.
    this.m_layoutAge = 0.0;
    this.m_layoutNext = 0.1;
    this.m_layoutRetries = 3;
  }

  public func LeaveScreen(host: wref<gameuiInventoryGameController>) -> Void {
    if !this.IsScreenHost(host) {
      return;
    }
    this.CancelUI();
  }

  public func RequestUpdate(controller: wref<InventoryItemModeLogicController>) -> Void {
    if IsDefined(this.m_screenHost) {
      this.m_update = controller;
    }
  }

  public func RequestOpen(owner: wref<InventoryWeaponItemChooser>, command: ref<SSPaletteCommand>) -> Bool {
    if !this.CanOpen()
      || !IsDefined(this.m_screenHost)
      || !IsDefined(owner)
      || !IsDefined(command) {
      return false;
    }
    this.m_openOwner = owner;
    this.m_openCommand = command;

    return true;
  }

  public func CancelUI() -> Void {
    this.m_screenHost = null;
    this.m_layoutReady = false;
    this.m_layoutRetries = 0;

    ArrayClear(this.m_heldAfterClose);
    this.m_openCooldown = 0.0;
    this.m_update = null;
    this.m_openOwner = null;
    this.m_openCommand = null;
    this.m_removeOverlay = true;
  }

  private func RemoveOverlay() -> Void {
    if IsDefined(this.m_overlay) {
      this.m_overlay.SetVisible(false);
      let parent = this.m_overlay.GetParentWidget() as inkCompoundWidget;
      if IsDefined(parent) {
        parent.RemoveChild(this.m_overlay);
      }
      this.m_overlay = null;
    }
    this.m_right = null;
    this.m_left = null;
    this.m_removeOverlay = false;
  }

  public func EnsureOverlay(
    host: wref<gameuiInventoryGameController>,
    right: wref<InventoryWeaponItemChooser>,
    left: wref<InventoryWeaponItemChooser>
  ) -> wref<inkCompoundWidget> {
    let root = host.GetRootCompoundWidget();
    if !IsDefined(root)
      || !this.IsScreenHost(host)
      || !this.m_ready
      || !IsDefined(right) && !IsDefined(left) {
      this.RemoveOverlay();
      return null;
    }
    if IsDefined(this.m_overlay)
      && (!Equals(this.m_overlay.GetParentWidget(), root)
        || !Equals(this.m_right, right)
        || !Equals(this.m_left, left)) {
      this.RemoveOverlay();
    }
    if !IsDefined(this.m_overlay) {
      this.m_overlay = new inkCanvas();
      this.m_overlay.SetName(n"SSInventoryOverlay");
      this.m_overlay.SetAnchor(inkEAnchor.Fill);
      this.m_overlay.SetInteractive(false);
      this.m_overlay.SetAffectsLayoutWhenHidden(false);
      this.m_overlay.Reparent(root);
      this.m_right = right;
      this.m_left = left;
    }
    this.m_overlay.SetVisible(true);
    return this.m_overlay;
  }

  // [MainThread] Returns whether CET needs to advance the inventory layout.
  public func NeedsUpdate() -> Bool {
    return IsDefined(this.m_screenHost) || this.m_removeOverlay;
  }

  // [MainThread] Advance tab layout by dt seconds and dispatch a queued open once.
  public func Tick(dt: Float) -> Void {
    let step = ClampF(dt, 0.0, 0.05);
    this.m_openCooldown = MaxF(0.0, this.m_openCooldown - step);

    if this.m_removeOverlay {
      if IsDefined(this.m_picker) {
        this.m_picker.Close();
      }

      this.RemoveOverlay();
    }

    let selection = SSSelectionService.Get();
    let active: wref<InventoryItemModeLogicController>;
    if IsDefined(selection) {
      active = selection.GetItemModeController();
    }
    let update = this.m_update;
    this.m_update = null;
    if IsDefined(this.m_screenHost) {
      this.m_layoutAge += step;
      if this.m_layoutRetries > 0 && this.m_layoutAge >= this.m_layoutNext {
        this.m_layoutRetries -= 1;
        this.m_layoutNext += 0.25;
        update = active;
      }
      // Fallback for screen variants whose fade-complete callback does not
      // run. The same geometry settling gate still applies.
      if !this.m_layoutReady && this.m_layoutAge >= 0.65 {
        this.m_layoutReady = true;
        update = active;
      }
      if IsDefined(update) && Equals(active, update) {
        update.SSRunPaletteUpdate();
      }
      let showSkin = this.ShowSkinButtons();
      if IsDefined(this.m_right) {
        this.m_right.SSTrackPalettes(step, this.m_layoutReady, showSkin);
      }
      if IsDefined(this.m_left) {
        this.m_left.SSTrackPalettes(step, this.m_layoutReady, showSkin);
      }

      if IsDefined(this.m_openCommand) {
        let owner = this.m_openOwner;
        let command = this.m_openCommand;
        this.m_openOwner = null;
        this.m_openCommand = null;

        if IsDefined(active)
          && IsDefined(owner)
          && (Equals(owner, this.m_right) || Equals(owner, this.m_left)) {
          owner.SSOpenPalette(command);
        }
      }
    }
  }
}

public abstract class SSPaletteItems {
  public static func ValidCount(count: Int32, attachmentMode: Bool) -> Bool {
    return count > 0 && count <= (attachmentMode ? 64 : 128);
  }

  public static func Equipped(id: ItemID) -> Bool {
    let player = GetPlayer(GetGameInstance());
    if !IsDefined(player) || !ItemID.IsValid(id) {
      return false;
    }
    let data = EquipmentSystem.GetData(player);
    return IsDefined(data) && data.IsEquipped(id);
  }

  public static func WeaponOptions(id: ItemID) -> array<ref<SSVariantOption>> {
    let result: array<ref<SSVariantOption>>;
    if !SSPaletteItems.Equipped(id) {
      return result;
    }
    let base = ItemID.GetTDBID(id);
    result = SSInventoryVariants.GetVariantsById(base);
    if ArraySize(result) == 0 {
      result = SSInventoryVariants.GetIconicVariantsById(base);
    }
    return result;
  }

  // The actual inventory attachment descriptor and owned slot must agree.
  private static func Fitted(data: InventoryItemData, slot: TweakDBID, role: String) -> ItemID {
    let empty: ItemID;
    let result: ItemID;
    let player = GetPlayer(GetGameInstance());
    if !IsDefined(player) || !SSPaletteItems.Equipped(data.ID) {
      return empty;
    }
    let ts = GameInstance.GetTransactionSystem(GetGameInstance());
    if !IsDefined(ts) {
      return empty;
    }
    let weapon = ts.GetItemData(player, data.ID);
    if !IsDefined(weapon) {
      return empty;
    }
    let part: InnerItemData;
    let attachments = InventoryItemData.GetAttachments(data);
    if ArraySize(attachments) > 128 {
      return empty;
    }
    for attachment in attachments {
      if IsDefined(attachment)
        && Equals(attachment.SlotID, slot)
        && weapon.HasPartInSlot(slot) {
        weapon.GetItemPart(part, slot);
        let id = InnerItemData.GetItemID(part);
        if ItemID.IsValid(id) {
          let family = SSAttachmentCatalogue.Family(ItemID.GetTDBID(id));
          if IsDefined(family) && Equals(family.role, role) {
            if ItemID.IsValid(result) {
              return empty;
            }
            result = id;
          }
        }
      }
    }
    return result;
  }

  public static func Scope(data: InventoryItemData) -> ItemID {
    return SSPaletteItems.Fitted(data, t"AttachmentSlots.Scope", "scope");
  }

  public static func Muzzle(data: InventoryItemData) -> ItemID {
    return SSPaletteItems.Fitted(data, t"AttachmentSlots.PowerModule", "muzzle");
  }

  public static func AttachmentOptions(id: ItemID) -> array<ref<SSVariantOption>> {
    let result: array<ref<SSVariantOption>>;
    if ItemID.IsValid(id) {
      return SSAttachmentCatalogue.Variants(ItemID.GetTDBID(id));
    }
    return result;
  }
}

