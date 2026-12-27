
import Codeware.UI.*

// The menu passes actual ItemIDs, never a slot index or a record-name guess.
public class SSPaletteCommand extends IScriptable {
  public let weapon: ItemID;
  public let attachment: ItemID;
  public let isAttachment: Bool;
  // Compact attachment palette (scope or muzzle).
  public let isMuzzle: Bool;
  public let target: String;
}

public class SSHiddenHintState extends IScriptable {
  public let widget: wref<inkWidget>;
  public let visible: Bool;
  public let layout: Bool;
}

public class SSPaletteChromeEntry extends IScriptable {
  public let canvas: ref<inkCanvas>;
  public let width: Float;
  public let height: Float;
}

public class SSPaletteService extends ScriptableService {
  private let m_ready: Bool;
  private let m_settings: ref<SSUserSettings>;
  private let m_settingsRegistered: Bool;
  private let m_shapeAttempted: Bool;
  private let m_shapeToken: ref<ResourceToken>;
  private let m_pending: ref<SSPaletteCommand>;
  private let m_popup: wref<SSPalettePopup>;
  private let m_gradHeldAfterClose: array<Int32>;
  private let m_gradProbe: wref<SSGradGridProbe>;
  private let m_popupOwner: wref<InventoryWeaponItemChooser>;
  private let m_popupCommand: ref<SSPaletteCommand>;
  private let m_reopenRequested: Bool;
  private let m_reopenOwner: wref<InventoryWeaponItemChooser>;
  private let m_reopenCommand: ref<SSPaletteCommand>;
  private let m_reopenAge: Float;
  private let m_chromeCache: array<ref<SSPaletteChromeEntry>>;
  private let m_confirmGuard: Float;
  private let m_openCooldown: Float;
  private let m_nativeNotifications: wref<inkCompoundWidget>;
  private let m_lastNativeParent: wref<inkWidget>;
  private let m_nativeBaseline: Int32;
  private let m_nativeObserved: Bool;
  private let m_nativeReadyAge: Float;
  private let m_openWaitAge: Float;
  private let m_orphan: ref<SSPalettePopup>;
  private let m_screenHost: wref<gameuiInventoryGameController>;
  private let m_layoutReady: Bool;
  private let m_layoutAge: Float;
  private let m_layoutNext: Float;
  private let m_layoutRetries: Int32;
  private let m_rawRegistered: Bool;
  private let m_rawKey: EInputKey;
  private let m_padOpenGuard: Float;
  private let m_closeHeldKey: EInputKey;
  private let m_heldDirections: array<EInputKey>;
  private let m_navGuard: Float;
  private let m_hiddenHints: wref<inkWidget>;
  private let m_hintsWereVisible: Bool;
  private let m_pickerHintRow: wref<inkWidget>;
  private let m_pickerResetKey: EInputKey;
  private let m_pickerHintHolder: wref<inkCompoundWidget>;
  private let m_hiddenHintRows: array<ref<SSHiddenHintState>>;
  private let m_hintRow: wref<inkWidget>;
  private let m_hintController: wref<ButtonHints>;
  private let m_hintKey: EInputKey;
  private let m_hintRetry: Float;
  private let m_hoveredTile: wref<inkWidget>;
  private let m_focusOwner: wref<InventoryWeaponItemChooser>;
  private let m_gridFocus: Bool;
  private let m_focusMode: Int32;
  private let m_focusItem: ItemID;
  private let m_lastTabOwner: wref<InventoryWeaponItemChooser>;
  private let m_lastTabMode: Int32;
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
      this.m_pending = null;
      this.CancelUI();
    }
    if ready && !this.m_rawRegistered {
      let callbacks = GameInstance.GetCallbackSystem();
      if IsDefined(callbacks) {
        // A native keybinding can be changed to any button at runtime.
        // OnSSRawKey filters immediately to the active inventory and relevant keys.
        callbacks.RegisterCallback(n"Input/Key", this, n"OnSSRawKey");
        this.m_rawRegistered = true;
      }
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

  // [Temporary] [MainThread] Opens the grid at the source tile in inventory coordinates.
  public func OpenGradProbe(
    host: ref<gameuiInventoryGameController>,
    tile: wref<inkCompoundWidget>,
    item: InventoryItemData,
    options: array<ref<SSVariantOption>>,
    position: Vector2,
    tileSize: Vector2,
    isScope: Bool
  ) -> Void {
    let probe = new SSGradGridProbe();
    ArrayClear(this.m_gradHeldAfterClose);
    this.m_navGuard = 0.0;
    this.m_gradProbe = probe;
    probe.ShowOptions(host, tile, item, options, position, tileSize, isScope);
  }

  // [Temporary] [MainThread] Keep outstanding popup repeats out of the returning inventory.
  public func DetachGradProbe(probe: wref<SSGradGridProbe>, held: array<Int32>) -> Void {
    if !Equals(this.m_gradProbe, probe) {
      return;
    }

    this.m_gradProbe = null;
    this.m_gradHeldAfterClose = held;
    this.m_navGuard = 0.35;
    this.m_openCooldown = 0.35;
  }

  public func CanOpen() -> Bool {
    return this.m_ready
      && this.m_openCooldown <= 0.0
      && !IsDefined(this.m_gradProbe)
      && !IsDefined(this.m_popup)
      && !IsDefined(this.m_pending)
      && !IsDefined(this.m_openCommand);
  }

  // Observe the actual native host supplied by Codeware to our popup.
  // The first open must not depend on a private reflection probe.
  public func ObserveNativeLayer(host: wref<inkGameController>, root: wref<inkWidget>) -> Void {
    if !IsDefined(host) || !IsDefined(root) {
      return;
    }
    let notifications: wref<inkCompoundWidget> = host.GetChildWidgetByPath(n"NotificationsContainer") as inkCompoundWidget;
    let wrapper = root.GetParentWidget();
    let parent: wref<inkWidget>;
    if IsDefined(wrapper) {
      parent = wrapper.GetParentWidget();
    }
    if !IsDefined(notifications) && IsDefined(parent) {
      notifications = parent.GetParentWidget() as inkCompoundWidget;
    }
    if !IsDefined(notifications) {
      return;
    }
    if !this.m_nativeObserved || !Equals(this.m_nativeNotifications, notifications) {
      this.m_nativeBaseline = notifications.GetNumChildren() - 1;
      if this.m_nativeBaseline < 0 {
        this.m_nativeBaseline = 0;
      }
    }
    this.m_nativeNotifications = notifications;
    this.m_lastNativeParent = parent;

    this.m_nativeObserved = true;
  }

  private func OldNativeParentPresent() -> Bool {
    if !IsDefined(this.m_nativeNotifications)
      || !IsDefined(this.m_lastNativeParent) {
      return false;
    }
    let i = 0;
    while i < this.m_nativeNotifications.GetNumChildren() && i < 32 {
      let child = this.m_nativeNotifications.GetWidget(i);
      if Equals(child, this.m_lastNativeParent) {
        return true;
      }
      i += 1;
    }
    return false;
  }

  private func NativeLayerReady() -> Bool {
    let manager = CustomPopupManager.GetInstance();
    if !IsDefined(manager) || !manager.IsInitialized() {
      return false;
    }
    if !IsDefined(this.m_nativeNotifications) {
      return true;
    }
    if this.OldNativeParentPresent() {
      return false;
    }
    return this.m_nativeNotifications.GetNumChildren() <= this.m_nativeBaseline;
  }

  public func NativeOwnTokenMayRemain() -> Bool {
    // Never touch any foreign modal. Only the orphan's own token is eligible,
    // and only if a native notification child remains beyond the baseline.
    return IsDefined(this.m_orphan)
      && IsDefined(this.m_nativeNotifications)
      && this.m_nativeNotifications.GetNumChildren() > this.m_nativeBaseline;
  }

  public func MarkOrphan(popup: ref<SSPalettePopup>) -> Void {
    let weak: wref<SSPalettePopup> = popup;
    if !Equals(this.m_popup, weak) {
      return;
    }
    this.m_orphan = popup;
    this.m_reopenRequested = false;
  }

  public func SetPopup(
    popup: wref<SSPalettePopup>,
    owner: wref<InventoryWeaponItemChooser>,
    command: ref<SSPaletteCommand>
  ) -> Void {
    this.m_nativeReadyAge = 0.0;
    this.m_popup = popup;

    this.m_popupOwner = owner;
    this.m_popupCommand = command;
    this.m_reopenRequested = false;
    this.m_reopenOwner = null;
    this.m_reopenCommand = null;
    this.m_navGuard = 0.0;
    this.m_confirmGuard = 0.0;
    this.m_closeHeldKey = EInputKey.IK_None;
    ArrayClear(this.m_heldDirections);
  }

  public func AcquireChrome(width: Float, height: Float) -> ref<inkCanvas> {
    let i = 0;
    while i < ArraySize(this.m_chromeCache) {
      let entry = this.m_chromeCache[i];
      if AbsF(entry.width - width) < 0.1 && AbsF(entry.height - height) < 0.1 {
        let canvas = entry.canvas;
        ArrayErase(this.m_chromeCache, i);

        return canvas;
      }
      i += 1;
    }
    return null;
  }

  public func ReturnChrome(canvas: ref<inkCanvas>, width: Float, height: Float) -> Void {
    if !IsDefined(this.m_screenHost)
      || !IsDefined(canvas)
      || IsDefined(canvas.GetParentWidget()) {
      return;
    }
    if ArraySize(this.m_chromeCache) >= 6 {
      ArrayErase(this.m_chromeCache, 0);
    }
    let entry = new SSPaletteChromeEntry();
    entry.canvas = canvas;
    entry.width = width;
    entry.height = height;
    ArrayPush(this.m_chromeCache, entry);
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

  private func KeyboardKey() -> EInputKey {
    return IsDefined(this.m_settings) ? this.m_settings.KeyboardKey() : EInputKey.IK_V;
  }

  private func ControllerKey() -> EInputKey {
    return IsDefined(this.m_settings) ? this.m_settings.ControllerKey() : EInputKey.IK_Pad_RightThumb;
  }

  private func IsOpenKey(key: EInputKey) -> Bool {
    return !Equals(key, EInputKey.IK_None)
      && (Equals(key, this.KeyboardKey()) || Equals(key, this.ControllerKey()));
  }

  private func IsPadInput() -> Bool {
    let player = GetPlayer(GetGameInstance());
    return IsDefined(player) && player.PlayerLastUsedPad();
  }

  private func AppearanceHintKey() -> EInputKey {
    return this.IsPadInput() ? this.ControllerKey() : this.KeyboardKey();
  }

  private func ResetHintKey() -> EInputKey {
    return this.IsPadInput() ? EInputKey.IK_Pad_RightThumb : EInputKey.IK_X;
  }

  private func BlockPadOpenConflict(evt: ref<inkPointerEvent>) -> Bool {
    // Preserve the established default R3 behavior. Custom overlapping
    // bindings are left to the player rather than stealing native actions.
    return this.IsPadInput()
      && (evt.IsAction(n"sort_list") || evt.IsAction(n"sell_junk"))
      && (this.m_padOpenGuard
        > 0.0
        || IsDefined(this.m_popup)
        || this.IsOpenKey(EInputKey.IK_Pad_RightThumb)
          && this.m_layoutReady
          && !this.m_gridFocus
          && this.FocusValid());
  }

  public func BlockInventoryNavigation(host: wref<gameuiInventoryGameController>, evt: ref<inkPointerEvent>) -> Bool {
    if !this.IsScreenHost(host) || !IsDefined(evt) {
      return false;
    }
    if this.BlockPadOpenConflict(evt) {
      return true;
    }
    let direction = SSPaletteInput.Direction(evt) > 0;
    let confirm = SSPaletteInput.ConfirmCancel(evt);
    if IsDefined(this.m_popup) {
      return direction || confirm || SSPaletteInput.Wheel(evt) != 0;
    }
    return this.m_navGuard > 0.0 && direction || this.m_confirmGuard > 0.0 && confirm;
  }

  public func GuardHostInput(
    host: wref<gameuiInventoryGameController>,
    evt: ref<inkPointerEvent>,
    phase: Int32
  ) -> Bool {
    if this.IsScreenHost(host) && ArraySize(this.m_gradHeldAfterClose) > 0 {
      let direction = SSGradGridProbe.Direction(evt);

      if ArrayContains(this.m_gradHeldAfterClose, direction) {
        // A fresh press also recovers if the game dropped the release during layer teardown.
        if phase == 1 || phase == 2 {
          ArrayRemove(this.m_gradHeldAfterClose, direction);
        }

        if phase != 1 {
          evt.Consume();
          evt.Handle();
          return true;
        }

        this.m_navGuard = 0.0;
      }
    }

    if !this.BlockInventoryNavigation(host, evt) {
      return false;
    }
    if IsDefined(this.m_popup) {
      this.m_popup.Capture(evt, phase);
    }
    evt.Consume();
    evt.Handle();

    return true;
  }

  public func ClearPopup(popup: wref<SSPalettePopup>) -> Void {
    if !Equals(this.m_popup, popup) {
      return;
    }
    if this.m_reopenRequested && IsDefined(this.m_screenHost) {
      this.m_reopenOwner = this.m_popupOwner;
      this.m_reopenCommand = this.m_popupCommand;
      this.m_reopenAge = 0.0;
    }
    this.m_reopenRequested = false;

    this.m_popup = null;
    this.m_orphan = null;
    this.m_nativeReadyAge = 0.0;
    this.m_popupOwner = null;
    this.m_popupCommand = null;
    this.m_rawKey = EInputKey.IK_None;
    this.m_closeHeldKey = EInputKey.IK_None;
    ArrayClear(this.m_heldDirections);
    // Never leave any permanent input flag after releasing the native modal.
    this.m_navGuard = 0.35;
    this.m_confirmGuard = 0.35;
    this.m_openCooldown = 0.08;
    this.RestoreHints();
  }

  // Compact on-demand health status for support. Nothing is collected
  // or formatted on the normal input/render path.
  public func Diagnostics() -> String {
    let report = "Palette ready="
      + ToString(this.m_ready)
      + " | raw input="
      + ToString(this.m_rawRegistered)
      + " | detail screen="
      + ToString(IsDefined(this.m_screenHost))
      + " | eligible focus="
      + ToString(this.FocusValid())
      + " | modal="
      + ToString(IsDefined(this.m_popup))
      + " | orphan="
      + ToString(IsDefined(this.m_orphan))
      + " | queued open="
      + ToString(IsDefined(this.m_openCommand))
      + "\nShapes: "
      + this.ShapeStatus();
    if IsDefined(this.m_right) {
      report += "\nPrimary" + this.m_right.SSTabStatus();
    }
    if IsDefined(this.m_left) {
      report += "\nSecondary" + this.m_left.SSTabStatus();
    }
    return report;
  }

  public func IconDiagnostics() -> String {
    if !IsDefined(this.m_popup) {
      return "Open the appearance picker first";
    }
    return this.m_popup.IconDiagnostics();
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

  private func SetFocus(owner: wref<InventoryWeaponItemChooser>, mode: Int32) -> Void {
    this.m_focusOwner = owner;
    this.m_focusMode = mode;
    this.m_gridFocus = false;
    if IsDefined(owner) && mode > 0 {
      this.m_focusItem = owner.SSFocusIdentity(mode);
      this.m_gridFocus = mode == 2 || mode == 1 && SSGradGridProbe.Matches(this.m_focusItem);
    }
  }

  private func FocusFromTile(tile: wref<inkWidget>) -> Void {
    let rightMode: Int32;
    let leftMode: Int32;
    if IsDefined(this.m_right) {
      rightMode = this.m_right.SSModeForTile(tile);
    }
    if IsDefined(this.m_left) {
      leftMode = this.m_left.SSModeForTile(tile);
    }
    if rightMode > 0 && leftMode == 0 {
      this.SetFocus(this.m_right, rightMode);
    } else {
      if leftMode > 0 && rightMode == 0 {
        this.SetFocus(this.m_left, leftMode);
      } else {
        this.SetFocus(null, 0);
      }
    }
  }

  public func HoverTile(host: wref<gameuiInventoryGameController>, tile: wref<inkWidget>) -> Void {
    // Hover-out may be synthetic (tile refresh or opening a tooltip).
    // Only a new real item focus supersedes the last one.
    if !this.IsScreenHost(host) || !IsDefined(tile) || IsDefined(this.m_popup) {
      return;
    }
    this.m_hoveredTile = tile;
    this.FocusFromTile(tile);
  }

  private func UpdateFocusedTab() -> Void {
    if !IsDefined(this.m_focusOwner) && IsDefined(this.m_hoveredTile) {
      this.FocusFromTile(this.m_hoveredTile);
    }
    let rightMode: Int32;
    let leftMode: Int32;
    let owner: wref<InventoryWeaponItemChooser>;
    let mode: Int32;
    if IsDefined(this.m_right) {
      rightMode = this.m_right.SSHoveredTabMode();
    }
    if IsDefined(this.m_left) {
      leftMode = this.m_left.SSHoveredTabMode();
    }
    if rightMode > 0 && leftMode == 0 {
      owner = this.m_right;
      mode = rightMode;
    }
    if leftMode > 0 && rightMode == 0 {
      owner = this.m_left;
      mode = leftMode;
    }
    if IsDefined(owner)
      && (!Equals(owner, this.m_lastTabOwner) || mode != this.m_lastTabMode) {
      this.SetFocus(owner, mode);
    }
    this.m_lastTabOwner = owner;
    this.m_lastTabMode = mode;
  }

  private func FocusValid() -> Bool {
    return IsDefined(this.m_focusOwner)
      && (Equals(this.m_focusOwner, this.m_right)
        || Equals(this.m_focusOwner, this.m_left))
      && this.m_focusOwner.SSFocusMatches(this.m_focusMode, this.m_focusItem);
  }

  public func HasClosingKeyHeld() -> Bool {
    return !Equals(this.m_closeHeldKey, EInputKey.IK_None)
      || ArraySize(this.m_heldDirections) > 0;
  }

  private func IsDirectionKey(key: EInputKey) -> Bool {
    return Equals(key, EInputKey.IK_Left)
      || Equals(key, EInputKey.IK_Right)
      || Equals(key, EInputKey.IK_Up)
      || Equals(key, EInputKey.IK_Down);
  }

  private cb func OnSSRawKey(evt: ref<KeyInputEvent>) {
    if IsDefined(this.m_gradProbe)
      || !this.m_ready
      || !IsDefined(this.m_screenHost)
      || !IsDefined(evt) {
      return;
    }
    let key = evt.GetKey();
    let openKey = this.IsOpenKey(key);
    let reset = SSPaletteInput.IsResetKey(key) && IsDefined(this.m_popup);
    let padOpen = (openKey || reset) && Equals(key, EInputKey.IK_Pad_RightThumb);
    let direction = this.IsDirectionKey(key);
    let confirm = Equals(key, EInputKey.IK_Enter)
      || Equals(key, EInputKey.IK_C)
      || Equals(key, EInputKey.IK_Escape);
    let wheel = Equals(key, EInputKey.IK_MouseWheelUp)
      || Equals(key, EInputKey.IK_MouseWheelDown);
    if !openKey && !reset && !direction && !confirm && !wheel {
      return;
    }
    if Equals(evt.GetAction(), EInputAction.IACT_Release) {
      if padOpen && this.m_padOpenGuard > 0.0 {
        this.m_padOpenGuard = 0.1;
      }
      if Equals(key, this.m_closeHeldKey) {
        this.m_closeHeldKey = EInputKey.IK_None;
      }
      if ArrayContains(this.m_heldDirections, key) {
        ArrayRemove(this.m_heldDirections, key);
      }
      if IsDefined(this.m_popup) && (direction || confirm || reset) {
        this.m_popup.NoteInputActivity();
      }
      return;
    }
    if !Equals(evt.GetAction(), EInputAction.IACT_Press) {
      return;
    }
    // Mod Settings can bind a modifier itself. Do not discard the chosen
    // raw key merely because that modifier is currently down.
    if !openKey && !reset && (evt.IsShiftDown() || evt.IsControlDown() || evt.IsAltDown()) {
      return;
    }
    if padOpen
      && (IsDefined(this.m_popup)
        || this.m_layoutReady && !this.m_gridFocus && this.FocusValid()) {
      this.m_padOpenGuard = 0.2;
    }
    if IsDefined(this.m_popup) {
      // Reset takes priority over an identical configured open shortcut only
      // while the picker is active. A new press during closing can reopen it.
      if reset && !this.m_popup.IsClosing() {
        this.m_closeHeldKey = key;
        this.m_rawKey = key;
        return;
      }
      if openKey && !direction && !confirm && !wheel {
        if this.m_popup.IsClosing() {
          this.m_reopenRequested = true;
        }
        return;
      }
      if direction && !ArrayContains(this.m_heldDirections, key) {
        ArrayPush(this.m_heldDirections, key);
      }
      if confirm {
        this.m_closeHeldKey = key;
      }
      if direction || confirm {
        this.m_popup.NoteInputActivity();
      }
      if direction || confirm || wheel {
        this.m_rawKey = key;
      }
    } else {
      // A genuinely new physical press is not a delayed native event.
      if direction {
        this.m_navGuard = 0.0;
      }
      if confirm {
        this.m_confirmGuard = 0.0;
      }
      if openKey && !this.m_gridFocus {
        this.m_rawKey = key;
      }
    }
  }

  private func RemoveHint() -> Void {
    if IsDefined(this.m_hintRow) {
      let parent = this.m_hintRow.GetParentWidget() as inkCompoundWidget;
      if IsDefined(parent) {
        parent.RemoveChild(this.m_hintRow);
      }
    }
    this.m_hintRow = null;
    this.m_hintController = null;
    this.m_hintKey = EInputKey.IK_None;
  }

  private func RestoreHints() -> Void {
    if IsDefined(this.m_pickerHintRow) {
      let parent = this.m_pickerHintRow.GetParentWidget() as inkCompoundWidget;
      if IsDefined(parent) {
        parent.RemoveChild(this.m_pickerHintRow);
      }
    }
    this.m_pickerHintRow = null;
    this.m_pickerResetKey = EInputKey.IK_None;
    this.m_pickerHintHolder = null;
    let state: ref<SSHiddenHintState>;
    for state in this.m_hiddenHintRows {
      if IsDefined(state.widget) {
        state.widget.SetAffectsLayoutWhenHidden(state.layout);
        state.widget.SetVisible(state.visible);
      }
    }
    ArrayClear(this.m_hiddenHintRows);
    if IsDefined(this.m_hiddenHints) {
      this.m_hiddenHints.SetVisible(this.m_hintsWereVisible);
    }
    this.m_hiddenHints = null;
  }

  private func UpdatePickerHints(active: wref<InventoryItemModeLogicController>) -> Void {
    this.RemoveHint();
    if !IsDefined(active) {
      this.RestoreHints();
      return;
    }
    let hints = active.SSGetButtonHints();
    if !IsDefined(hints) {
      this.RestoreHints();
      return;
    }
    let holder = hints.SSPickerHintHolder();
    let root = hints.GetRootWidget();
    if !IsDefined(holder) || !IsDefined(root) {
      this.RestoreHints();
      return;
    }
    let resetKey = this.ResetHintKey();
    if !Equals(holder, this.m_pickerHintHolder)
      || !Equals(root, this.m_hiddenHints)
      || !IsDefined(this.m_pickerHintRow)
      || !Equals(this.m_pickerHintRow.GetParentWidget(), holder) {
      this.RestoreHints();
      this.m_hiddenHints = root;
      this.m_hintsWereVisible = root.IsVisible();
      this.m_pickerHintHolder = holder;
      this.m_pickerHintRow = hints.SSCreatePickerHints(resetKey);
      if !IsDefined(this.m_pickerHintRow) {
        this.RestoreHints();
        return;
      }
      this.m_pickerResetKey = resetKey;
    }
    if !Equals(this.m_pickerResetKey, resetKey)
      && hints.SSSetPickerResetHintKey(this.m_pickerHintRow, resetKey) {
      this.m_pickerResetKey = resetKey;
    }
    // Only the ordinary rows are hidden. Keep the actual native hint holder
    // and its own layout alive, rather than drawing into a different layer.
    root.SetVisible(true);
    let i = 0;
    let count = holder.GetNumChildren();
    while i < count && i < 64 {
      let widget = holder.GetWidget(i);
      if IsDefined(widget) && !Equals(widget, this.m_pickerHintRow) {
        let known = false;
        let saved: ref<SSHiddenHintState>;
        for saved in this.m_hiddenHintRows {
          if Equals(saved.widget, widget) {
            known = true;
            break;
          }
        }
        if !known {
          let state = new SSHiddenHintState();
          state.widget = widget;
          state.visible = widget.IsVisible();
          state.layout = widget.GetAffectsLayoutWhenHidden();
          ArrayPush(this.m_hiddenHintRows, state);
        }
        widget.SetAffectsLayoutWhenHidden(false);
        widget.SetVisible(false);
      }
      i += 1;
    }
    this.m_pickerHintRow.SetVisible(true);
  }

  private func UpdateHint(active: wref<InventoryItemModeLogicController>, step: Float) -> Void {
    if IsDefined(this.m_popup) {
      this.UpdatePickerHints(active);
      return;
    }
    if IsDefined(this.m_pickerHintRow) || IsDefined(this.m_hiddenHints) {
      this.RestoreHints();
    }
    let key = this.AppearanceHintKey();
    let show = !this.m_gridFocus
      && !IsDefined(this.m_gradProbe)
      && this.m_layoutReady
      && this.FocusValid()
      && !Equals(key, EInputKey.IK_None);
    if !show || !IsDefined(active) {
      if IsDefined(this.m_hintRow) {
        this.RemoveHint();
      }
      this.m_hintRetry = 0.0;

      return;
    }
    let hints = active.SSGetButtonHints();
    if !IsDefined(hints) {
      if IsDefined(this.m_hintRow) {
        this.RemoveHint();
      }

      return;
    }
    let holder = hints.SSPickerHintHolder();
    if IsDefined(holder)
      && IsDefined(this.m_hintRow)
      && Equals(this.m_hintController, hints)
      && Equals(this.m_hintRow.GetParentWidget(), holder) {
      // Do not call native AddButtonHint/SetData again on repeated hover
      // notifications. Change just our glyph if the active device changed.
      if !Equals(this.m_hintKey, key)
        && hints.SSSetAppearanceHintKey(this.m_hintRow, key) {
        this.m_hintKey = key;
      }
      if !hints.IsVisible() {
        hints.Show();
      }

      return;
    }
    this.RemoveHint();
    if this.m_hintRetry > 0.0 {
      this.m_hintRetry -= step;
      return;
    }
    let row = hints.SSCreateAppearanceHint(key);
    if IsDefined(row) {
      this.m_hintRow = row;
      this.m_hintController = hints;
      this.m_hintKey = key;
      if !hints.IsVisible() {
        hints.Show();
      }

      this.m_hintRetry = 0.1;
    } else {
      this.m_hintRetry = 0.15;
    }
  }

  private func ProcessRawKey() -> Void {
    if !IsDefined(this.m_popup)
      && this.m_openCooldown > 0.0
      && this.IsOpenKey(this.m_rawKey) {
      return;
    }
    let key = this.m_rawKey;
    this.m_rawKey = EInputKey.IK_None;
    if Equals(key, EInputKey.IK_None) || !IsDefined(this.m_screenHost) {
      return;
    }
    if IsDefined(this.m_popup) {
      this.m_popup.QueueRawKey(key);
      return;
    }
    if !this.IsOpenKey(key) {
      return;
    }
    if !this.CanOpen() {
      return;
    }
    if this.FocusValid() {
      this.m_focusOwner.SSRequestHotkey(this.m_focusMode);
    }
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

    this.m_hoveredTile = null;
    this.SetFocus(null, 0);
    this.m_lastTabOwner = null;
    this.m_lastTabMode = 0;
    this.m_padOpenGuard = 0.0;
    this.m_rawKey = EInputKey.IK_None;
    this.m_closeHeldKey = EInputKey.IK_None;
    ArrayClear(this.m_heldDirections);
    ArrayClear(this.m_gradHeldAfterClose);
    this.m_navGuard = 0.0;
    this.m_confirmGuard = 0.0;
    this.m_openCooldown = 0.0;
    this.m_nativeReadyAge = 0.0;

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
    this.m_openWaitAge = 0.0;

    return true;
  }

  public func CancelUI() -> Void {
    this.m_screenHost = null;
    this.m_layoutReady = false;
    this.m_layoutRetries = 0;
    this.m_hoveredTile = null;
    this.SetFocus(null, 0);
    this.m_lastTabOwner = null;
    this.m_lastTabMode = 0;
    this.m_padOpenGuard = 0.0;
    this.m_rawKey = EInputKey.IK_None;
    this.m_closeHeldKey = EInputKey.IK_None;
    ArrayClear(this.m_heldDirections);
    ArrayClear(this.m_gradHeldAfterClose);
    this.m_navGuard = 0.0;
    this.m_confirmGuard = 0.0;
    this.m_openCooldown = 0.0;
    this.m_nativeReadyAge = 0.0;
    this.m_reopenRequested = false;
    this.m_reopenOwner = null;
    this.m_reopenCommand = null;
    ArrayClear(this.m_chromeCache);
    this.m_update = null;
    this.m_openOwner = null;
    this.m_openCommand = null;
    this.m_removeOverlay = true;
    // Do not change widget visibility on the native event stack.
    if IsDefined(this.m_popup) {
      this.m_popup.Invalidate();
    }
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

  public func Queue(command: ref<SSPaletteCommand>) -> Bool {
    if !this.m_ready || !IsDefined(command) || IsDefined(this.m_pending) {
      return false;
    }
    this.m_pending = command;
    return true;
  }

  public func Refresh(command: ref<SSPaletteCommand>) -> Void {
    let host = SSSelectionService.Get();
    if IsDefined(host) {
      let controller = host.GetItemModeController();
      if IsDefined(controller) {
        controller.SSRefreshPaletteItem(command);
      }
    }
  }

  // Pure state gate: don't run UI timing, lookup or widget updates in world view.
  public func NeedsUpdate() -> Bool {
    return IsDefined(this.m_screenHost)
      || IsDefined(this.m_pending)
      || IsDefined(this.m_popup)
      || IsDefined(this.m_orphan)
      || this.m_removeOverlay
      || IsDefined(this.m_openCommand);
  }

  public func Take(dt: Float) -> ref<SSPaletteCommand> {
    let step = dt;
    if step <= 0.0 {
      step = 0.016;
    }
    if step > 0.05 {
      step = 0.05;
    }

    let nativeReady = IsDefined(this.m_screenHost) && this.NativeLayerReady();
    if !IsDefined(this.m_popup) && nativeReady {
      this.m_nativeReadyAge += step;
    } else {
      this.m_nativeReadyAge = 0.0;
    }
    if this.m_navGuard > 0.0 {
      this.m_navGuard -= step;
    }
    if this.m_confirmGuard > 0.0 {
      this.m_confirmGuard -= step;
    }
    if this.m_openCooldown > 0.0 {
      this.m_openCooldown -= step;
    }
    if this.m_padOpenGuard > 0.0 {
      this.m_padOpenGuard -= step;
    }
    if !IsDefined(this.m_popup) && this.m_navGuard <= 0.0 {
      ArrayClear(this.m_heldDirections);
    }
    if this.m_removeOverlay {
      if IsDefined(this.m_gradProbe) {
        this.m_gradProbe.Close();
      }

      if IsDefined(this.m_popup) {
        this.m_popup.Cancel();
      }
      this.RemoveHint();
      this.RestoreHints();
      this.RemoveOverlay();
      this.m_hintRetry = 0.0;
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
      if IsDefined(this.m_reopenCommand) && this.CanOpen() {
        this.m_reopenAge += step;
        if IsDefined(this.m_reopenOwner)
          && (Equals(this.m_reopenOwner, this.m_right)
            || Equals(this.m_reopenOwner, this.m_left)) {
          if this.m_reopenOwner.SSRequestReopen(this.m_reopenCommand) {
            this.m_reopenOwner = null;
            this.m_reopenCommand = null;
          }
        }
        if this.m_reopenAge >= 0.65 || IsDefined(this.m_popup) {
          this.m_reopenOwner = null;
          this.m_reopenCommand = null;
        }
      }
      if !IsDefined(this.m_popup) {
        this.UpdateFocusedTab();
      }
      this.ProcessRawKey();
    }
    // Finish a queued native detach even if the inventory has just exited.
    if IsDefined(this.m_orphan) {
      this.m_orphan.TickInput(step);
    } else {
      if IsDefined(this.m_popup) {
        this.m_popup.TickInput(step);
      }
    }
    if IsDefined(this.m_screenHost) {
      this.UpdateHint(active, step);
    }
    if IsDefined(this.m_openCommand) {
      this.m_openWaitAge += step;
      if !IsDefined(this.m_screenHost)
        || !IsDefined(active)
        || !IsDefined(this.m_openOwner)
        || !Equals(this.m_openOwner, this.m_right)
          && !Equals(this.m_openOwner, this.m_left) {
        this.m_openOwner = null;
        this.m_openCommand = null;
      } else {
        // Wait for the observed native wrapper and notification parent
        // to detach, not merely for our own popup flag to clear.
        if !IsDefined(this.m_popup)
          && this.m_nativeReadyAge >= 0.05
          && this.m_openCooldown <= 0.0
          && !IsDefined(this.m_pending) {
          let owner = this.m_openOwner;
          let openCommand = this.m_openCommand;
          this.m_openOwner = null;
          this.m_openCommand = null;
          owner.SSOpenPalette(openCommand);
        } else {
          if this.m_openWaitAge >= 1.5 {
            this.m_openOwner = null;
            this.m_openCommand = null;
          }
        }
      }
    }
    let command = this.m_pending;
    this.m_pending = null;
    return command;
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

