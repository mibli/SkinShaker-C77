
import Codeware.UI.*

// Bounded widget walks; never recurse without a depth and node budget.
public abstract class SSPaletteUI {
  public static func Visible(widget: wref<inkWidget>) -> Bool {
    let depth = 0;
    let parent: wref<inkWidget>;
    while IsDefined(widget) && depth < 64 {
      if !widget.IsVisible() {
        return false;
      }
      parent = widget.GetParentWidget();
      if Equals(parent, widget) {
        return false;
      }
      widget = parent;
      depth += 1;
    }
    return depth > 0 && !IsDefined(widget);
  }

  public static func Contains(root: wref<inkWidget>, target: wref<inkWidget>) -> Bool {
    if !IsDefined(root) || !IsDefined(target) {
      return false;
    }
    let depth = 0;
    while IsDefined(target) && depth < 64 {
      if Equals(target, root) {
        return true;
      }
      let parent = target.GetParentWidget();
      if Equals(parent, target) {
        return false;
      }
      target = parent;
      depth += 1;
    }
    return false;
  }

  public static func FindTile(widget: wref<inkWidget>, id: ItemID, depth: Int32, out budget: Int32) -> wref<inkCompoundWidget> {
    if !IsDefined(widget) || !ItemID.IsValid(id) || depth >= 32 || budget <= 0 {
      return null;
    }
    budget -= 1;
    let container = widget as inkCompoundWidget;
    if !IsDefined(container) {
      return null;
    }
    let display = widget.GetController() as InventoryItemDisplayController;
    if !IsDefined(display) {
      display = widget.GetControllerByType(n"InventoryItemDisplayController") as InventoryItemDisplayController;
    }
    if IsDefined(display) && display.GetItemID() == id && SSPaletteUI.Visible(widget) {
      return container;
    }
    let i = 0;
    let count = container.GetNumChildren();
    let found: wref<inkCompoundWidget>;
    while i < count && i < 512 && budget > 0 {
      found = SSPaletteUI.FindTile(container.GetWidget(i), id, depth + 1, budget);
      if IsDefined(found) {
        return found;
      }
      i += 1;
    }
    return null;
  }

  // Layout coordinates relative to the inventory root; the tab itself is
  // outside the item's hit-test ancestry, so it cannot bubble item hover.
  public static func Locate(
    root: wref<inkCompoundWidget>,
    tile: wref<inkCompoundWidget>,
    out position: Vector2,
    out size: Vector2
  ) -> Bool {
    if !IsDefined(root) || !SSPaletteUI.Visible(tile) {
      return false;
    }
    let widget: wref<inkWidget> = tile;
    let parent: wref<inkCompoundWidget>;
    let offset: Vector2;
    let depth = 0;
    position = Vector2(0.0, 0.0);
    size = tile.GetSize();
    while IsDefined(widget) && !Equals(widget, root) && depth < 64 {
      parent = widget.GetParentWidget() as inkCompoundWidget;
      if !IsDefined(parent) || Equals(widget, parent) {
        return false;
      }
      offset = parent.GetChildPosition(widget);
      if depth == 0 {
        let measured = parent.GetChildSize(widget);
        if measured.X > 0.0 && measured.Y > 0.0 {
          size = measured;
        }
      }
      position.X += offset.X;
      position.Y += offset.Y;
      widget = parent;
      depth += 1;
    }
    if !Equals(widget, root) || size.X <= 0.0 || size.Y <= 0.0 {
      return false;
    }
    let bounds = root.GetSize();
    if bounds.X
      > 0.0
      && (position.X + size.X < 0.0 || position.X + size.X > bounds.X) {
      return false;
    }
    if bounds.Y > 0.0 && (position.Y + size.Y < 0.0 || position.Y > bounds.Y) {
      return false;
    }
    return true;
  }
}

@addMethod(InventoryGenericItemChooser)
public final func SSWeaponTile(id: ItemID) -> wref<inkCompoundWidget> {
  if !ItemID.IsValid(id) {
    return null;
  }
  let display = this.GetModifiedItem();
  if IsDefined(display) && display.GetItemID() == id {
    let root = display.GetRootWidget() as inkCompoundWidget;
    if SSPaletteUI.Visible(root) {
      return root;
    }
  }
  if IsDefined(this.itemDisplay)
    && this.itemDisplay.GetItemID() == id
    && SSPaletteUI.Visible(this.itemDisplay.GetRootWidget()) {
    return this.itemDisplay.GetRootWidget() as inkCompoundWidget;
  }
  return null;
}

public class SSPaletteTab extends CustomButton {
  private let m_frame: ref<inkWidget>;
  private let m_fill: ref<inkWidget>;
  private let m_shapeHeight: Float;
  private let m_appliedLook: Bool;
  private let m_trackingTile: wref<inkCompoundWidget>;
  private let m_sample: Bool;
  private let m_x: Float;
  private let m_y: Float;
  private let m_w: Float;
  private let m_h: Float;
  private let m_stable: Float;
  private let m_alpha: Float;
  private let m_showTab: Bool = true;

  public static func Build() -> ref<SSPaletteTab> {
    let tab = new SSPaletteTab();
    tab.CreateInstance();
    tab.SetText("SKIN");
    tab.m_root.SetAnchor(inkEAnchor.TopLeft);
    tab.m_root.SetAnchorPoint(Vector2(0.0, 0.0));
    tab.m_root.SetAffectsLayoutWhenHidden(false);
    tab.m_label.SetFitToContent(false);
    tab.m_label.SetAnchor(inkEAnchor.Centered);
    tab.m_label.SetAnchorPoint(Vector2(0.5, 0.5));
    tab.m_label.SetRenderTransformPivot(Vector2(0.5, 0.5));
    tab.m_label.SetRotation(-90.0);
    tab.m_label.SetFontSize(24);
    tab.m_label.SetInteractive(false);
    tab.m_label.BindProperty(n"tintColor", n"MainColors.Red");
    tab.m_root.SetOpacity(0.0);
    tab.m_root.SetVisible(false);
    tab.m_root.SetInteractive(false);
    return tab;
  }

  protected func CreateWidgets() {
    let root = new inkCanvas();
    root.SetInteractive(true);
    root.SetSize(Vector2(42.0, 64.0));
    let dark = new HDRColor(0.058824, 0.054902, 0.086275, 1.0);
    this.m_frame = SSPaletteShapes.Tab(root, 64.0, false, dark);
    this.m_fill = SSPaletteShapes.Tab(root, 64.0, true, dark);
    this.m_shapeHeight = 64.0;
    let label = new inkText();
    label.SetName(n"label");
    label.SetFontFamily("base\\gameplay\\gui\\fonts\\raj\\raj.inkfontfamily");
    label.SetFontStyle(n"Medium");
    label.SetLetterCase(textLetterCase.UpperCase);
    label.SetStyle(r"base\\gameplay\\gui\\common\\main_colors.inkstyle");
    label.SetHorizontalAlignment(textHorizontalAlignment.Center);
    label.SetVerticalAlignment(textVerticalAlignment.Center);
    label.SetInteractive(false);
    label.Reparent(root);
    this.m_root = root;
    this.m_label = label;
    this.SetRootWidget(root);
    this.ApplyTabColors();
  }

  public func Place(position: Vector2, size: Vector2) -> Void {
    let height = size.Y * 0.68;
    if height < 64.0 {
      height = 64.0;
    }
    if height > 150.0 {
      height = 150.0;
    }
    height = Cast<Float>(Cast<Int32>(height + 0.5));
    if height != this.m_shapeHeight {
      SSPaletteShapes.ResizeTab(this.m_frame, height, false);
      SSPaletteShapes.ResizeTab(this.m_fill, height, true);
      this.m_shapeHeight = height;
    }
    this.m_root.SetSize(Vector2(42.0, height));
    this
      .m_root
      .SetTranslation(position.X + size.X + 4.0, position.Y + size.Y * 0.73 - height - 2.0);
    this.m_label.SetSize(Vector2(height, 40.0));
    this.m_label.BindProperty(n"tintColor", n"MainColors.Red");
  }

  // Keep the tab understated: no standard cyan flash or animated solid fill.
  private func ApplyTabColors() -> Void {
    let focused = this.IsHovered() || this.IsPressed();
    let border = this.m_appliedLook ? focused ? new HDRColor(0.286275, 1.0, 1.0, 1.0) : new HDRColor(0.141176, 0.364706, 0.384314, 1.0) : focused ? new HDRColor(0.87451, 0.27451, 0.25098, 1.0) : new HDRColor(0.34902, 0.105882, 0.101961, 1.0);
    let bg = this.m_appliedLook ? focused ? new HDRColor(0.078431, 0.121569, 0.145098, 1.0) : new HDRColor(0.058824, 0.054902, 0.086275, 1.0) : focused ? new HDRColor(0.113725, 0.058824, 0.094118, 1.0) : new HDRColor(0.058824, 0.054902, 0.086275, 1.0);
    this.m_fill.SetTintColor(bg);
    this.m_fill.SetOpacity(1.0);
    this.m_frame.SetTintColor(border);
    this.m_label.BindProperty(n"tintColor", n"MainColors.Red");
  }

  public func SetAppliedLook(applied: Bool) -> Void {
    if !Equals(this.m_appliedLook, applied) {
      this.m_appliedLook = applied;
      this.ApplyTabColors();
    }
  }

  public func SetTile(tile: wref<inkCompoundWidget>) -> Void {
    if !Equals(this.m_trackingTile, tile) {
      this.m_trackingTile = tile;
      this.m_sample = false;
      this.m_stable = 0.0;
      this.m_alpha = 0.0;
      this.m_root.SetInteractive(false);
      this.m_root.SetOpacity(0.0);
      this.m_root.SetVisible(false);
    }
  }

  // Never leave a clickable tab at an old animated position. Wait for
  // consecutive stable real-time layout samples, then reveal in 90 ms.
  // This is a geometric check only; it performs no catalogue lookup.
  public func Track(root: wref<inkCompoundWidget>, dt: Float, allow: Bool, showTab: Bool) -> Void {
    this.m_showTab = showTab;
    let pos: Vector2;
    let size: Vector2;
    let valid = allow && SSPaletteUI.Locate(root, this.m_trackingTile, pos, size);
    let unchanged = valid
      && this.m_sample
      && AbsF(pos.X - this.m_x) <= 0.5
      && AbsF(pos.Y - this.m_y) <= 0.5
      && AbsF(size.X - this.m_w) <= 0.5
      && AbsF(size.Y - this.m_h) <= 0.5;
    if valid {
      if !unchanged {
        this.m_x = pos.X;
        this.m_y = pos.Y;
        this.m_w = size.X;
        this.m_h = size.Y;
      }
      this.m_sample = true;
    } else {
      this.m_sample = false;
    }
    if unchanged {
      if this.m_stable < 0.1 {
        this.m_stable += dt;
      }
    } else {
      this.m_stable = 0.0;
    }
    // Hide only the decoration. Continue sampling the equipped tile so
    // a keyboard/controller-only player can still open at the same anchor.
    if !showTab {
      if this.m_alpha > 0.0 || this.m_root.IsVisible() {
        this.m_root.SetInteractive(false);
        this.m_root.SetOpacity(0.0);
        this.m_root.SetVisible(false);
        this.m_alpha = 0.0;
      }
      return;
    }
    if !valid || this.m_stable < 0.09 {
      if this.m_alpha <= 0.0 && !this.m_root.IsVisible() {
        return;
      }
      this.m_root.SetInteractive(false);
      this.m_alpha -= dt / 0.06;
      if this.m_alpha <= 0.0 {
        this.m_alpha = 0.0;
        this.m_root.SetVisible(false);
      }
      this.m_root.SetOpacity(this.m_alpha);
      return;
    }
    if this.m_alpha >= 1.0 && this.m_root.IsVisible() {
      return;
    }
    // Place from absolute coordinates, not previous tab translation.
    if this.m_alpha <= 0.0 || !this.m_root.IsVisible() {
      this.Place(Vector2(this.m_x, this.m_y), Vector2(this.m_w, this.m_h));
      this.m_root.SetVisible(true);
    }
    this.m_alpha += dt / 0.09;
    if this.m_alpha >= 1.0 {
      this.m_alpha = 1.0;
      this.m_root.SetInteractive(true);
    }
    this.m_root.SetOpacity(this.m_alpha);
  }

  public func HasTarget() -> Bool {
    return IsDefined(this.m_trackingTile);
  }

  public func IsSettled() -> Bool {
    return this.m_sample
      && this.m_stable >= 0.09
      && (!this.m_showTab || this.m_alpha >= 1.0 && SSPaletteUI.Visible(this.m_root));
  }

  protected func ApplyHoveredState() {
    this.ApplyTabColors();
  }

  protected func ApplyPressedState() {
    this.ApplyTabColors();
  }
}

@addField(InventoryWeaponItemChooser)
private let ssWeaponPalette: ref<SSPaletteTab>;

@addField(InventoryWeaponItemChooser)
private let ssScopePalette: ref<SSPaletteTab>;

@addField(InventoryWeaponItemChooser)
private let ssMuzzlePalette: ref<SSPaletteTab>;

@addField(InventoryWeaponItemChooser)
private let ssPaletteHost: wref<gameuiInventoryGameController>;

@addField(InventoryWeaponItemChooser)
private let ssWeaponID: ItemID;

@addField(InventoryWeaponItemChooser)
private let ssScopeID: ItemID;

@addField(InventoryWeaponItemChooser)
private let ssMuzzleID: ItemID;

@addField(InventoryWeaponItemChooser)
private let ssWeaponTile: wref<inkCompoundWidget>;

@addField(InventoryWeaponItemChooser)
private let ssScopeTile: wref<inkCompoundWidget>;

@addField(InventoryWeaponItemChooser)
private let ssMuzzleTile: wref<inkCompoundWidget>;

@addMethod(InventoryWeaponItemChooser)
public final func SSTrackPalettes(dt: Float, allow: Bool, showTab: Bool) -> Void {
  if !IsDefined(this.ssPaletteHost) {
    return;
  }
  let root = this.ssPaletteHost.GetRootCompoundWidget();
  if IsDefined(this.ssWeaponPalette) {
    this.ssWeaponPalette.Track(root, dt, allow, showTab);
  }
  if IsDefined(this.ssScopePalette) {
    this.ssScopePalette.Track(root, dt, allow, showTab);
  }
  if IsDefined(this.ssMuzzlePalette) {
    this.ssMuzzlePalette.Track(root, dt, allow, showTab);
  }
}

@addMethod(InventoryWeaponItemChooser)
public final func SSTabStatus() -> String {
  let weapon = IsDefined(this.ssWeaponPalette) && this.ssWeaponPalette.IsSettled();
  let scope = IsDefined(this.ssScopePalette) && this.ssScopePalette.IsSettled();
  return " | settled weapon: "
    + ToString(weapon)
    + " | settled scope: "
    + ToString(scope);
}

@addMethod(InventoryWeaponItemChooser)
private final func SSUpdateTab(
  button: ref<SSPaletteTab>,
  show: Bool,
  tile: wref<inkCompoundWidget>,
  overlay: wref<inkCompoundWidget>,
  name: CName,
  callback: CName
) -> ref<SSPaletteTab> {
  if !show || !IsDefined(overlay) || !IsDefined(tile) {
    if IsDefined(button) {
      button.SetTile(null);
    }
    return button;
  }
  if !IsDefined(button) || !Equals(button.GetRootWidget().GetParentWidget(), overlay) {
    if IsDefined(button) {
      button.SetTile(null);
    }
    button = SSPaletteTab.Build();
    button.SetName(name);
    button.RegisterToCallback(n"OnBtnClick", this, callback);
    button.Reparent(overlay, this.ssPaletteHost);
  }
  button.SetTile(tile);
  return button;
}

@addMethod(InventoryWeaponItemChooser)
public final func SSRunPalettes(host: wref<gameuiInventoryGameController>, overlay: wref<inkCompoundWidget>) -> Void {
  this.ssPaletteHost = host;
  let service = SSPaletteService.Get();
  let data = this.GetModifiedItemData();
  let scope = SSPaletteItems.Scope(data);
  this.ssWeaponID = data.ID;
  this.ssScopeID = scope;
  let muzzle = SSPaletteItems.Muzzle(data);
  this.ssMuzzleID = muzzle;
  let weaponTile = this.SSWeaponTile(data.ID);
  let budget = 1024;
  if !IsDefined(weaponTile) {
    weaponTile = SSPaletteUI.FindTile(this.GetRootWidget(), data.ID, 0, budget);
  }
  let weaponOptions: array<ref<SSVariantOption>> = SSPaletteItems.WeaponOptions(data.ID);
  let scopeOptions: array<ref<SSVariantOption>> = SSPaletteItems.AttachmentOptions(scope);
  let weaponCount = ArraySize(weaponOptions);
  let scopeCount = ArraySize(scopeOptions);
  let scopeTile: wref<inkCompoundWidget>;
  budget = 1024;
  if ItemID.IsValid(scope) {
    scopeTile = SSPaletteUI.FindTile(this.GetRootWidget(), scope, 0, budget);
  }
  let muzzleTile: wref<inkCompoundWidget>;
  budget = 1024;
  if ItemID.IsValid(muzzle) {
    muzzleTile = SSPaletteUI.FindTile(this.GetRootWidget(), muzzle, 0, budget);
  }
  this.ssMuzzleTile = muzzleTile;
  let muzzleOptions = SSPaletteItems.AttachmentOptions(muzzle);
  this.ssWeaponTile = weaponTile;
  this.ssScopeTile = scopeTile;
  let ready = IsDefined(service)
    && service.IsReady()
    && service.IsScreenHost(host)
    && SSPaletteUI.Visible(this.GetRootWidget());
  this.ssWeaponPalette = this
    .SSUpdateTab(
      this.ssWeaponPalette,
      ready && SSPaletteItems.ValidCount(weaponCount, false),
      weaponTile,
      overlay,
      n"SSWeaponPalette",
      n"OnSSWeaponPalette"
    );
  this.ssScopePalette = this
    .SSUpdateTab(
      this.ssScopePalette,
      ready && SSPaletteItems.ValidCount(scopeCount, true),
      scopeTile,
      overlay,
      n"SSScopePalette",
      n"OnSSScopePalette"
    );
  this.ssMuzzlePalette = this
    .SSUpdateTab(
      this.ssMuzzlePalette,
      ready && SSPaletteItems.ValidCount(ArraySize(muzzleOptions), true),
      muzzleTile,
      overlay,
      n"SSMuzzlePalette",
      n"OnSSMuzzlePalette"
    );
  let weapons = SSRuntimeWeaponSystem.Get();
  let scopes = SSRuntimeAttachmentSystem.Get();
  if IsDefined(this.ssWeaponPalette) {
    this
      .ssWeaponPalette
      .SetAppliedLook(
        IsDefined(weapons)
          && ItemID.IsValid(data.ID)
          && TDBID.IsValid(weapons.Variant(data.ID))
      );
  }
  if IsDefined(this.ssScopePalette) {
    this
      .ssScopePalette
      .SetAppliedLook(
        IsDefined(scopes)
          && ItemID.IsValid(scope)
          && TDBID.IsValid(scopes.Variant(scope))
      );
  }
  if IsDefined(this.ssMuzzlePalette) {
    this
      .ssMuzzlePalette
      .SetAppliedLook(
        IsDefined(scopes)
          && ItemID.IsValid(muzzle)
          && TDBID.IsValid(scopes.Variant(muzzle))
      );
  }
}

@addMethod(InventoryWeaponItemChooser)
public final func SSRequestPalette(mode: Int32) -> Bool {
  // Queue the same picker for a SKIN click or the native preview action.

  let service = SSPaletteService.Get();
  if !IsDefined(service)
    || !service.CanOpen()
    || !service.IsScreenHost(this.ssPaletteHost) {
    return false;
  }
  let tab = this.SSTabForMode(mode);
  if !IsDefined(tab) || !tab.HasTarget() {
    return false;
  }
  let command = new SSPaletteCommand();
  command.weapon = this.ssWeaponID;
  command.attachment = (mode == 3 ? this.ssMuzzleID : this.ssScopeID);
  command.isAttachment = mode != 1;
  command.isMuzzle = mode == 3;
  return service.RequestOpen(this, command);
}

@addMethod(InventoryWeaponItemChooser)
private final func SSTabForMode(mode: Int32) -> ref<SSPaletteTab> {
  if mode == 3 {
    return this.ssMuzzlePalette;
  }
  if mode == 2 {
    return this.ssScopePalette;
  }
  return this.ssWeaponPalette;
}

// Record the identity of the last real item focus, independently of tab
// settling and transient native hover-out / hover-in refreshes.
@addMethod(InventoryWeaponItemChooser)
public final func SSModeForTile(target: wref<inkWidget>) -> Int32 {
  if !IsDefined(target) {
    return 0;
  }
  if SSPaletteUI.Contains(this.ssMuzzleTile, target) {
    return 3;
  }
  if SSPaletteUI.Contains(this.ssScopeTile, target) {
    return 2;
  }
  if SSPaletteUI.Contains(this.ssWeaponTile, target) {
    return 1;
  }
  return 0;
}

@addMethod(InventoryWeaponItemChooser)
public final func SSFocusIdentity(mode: Int32) -> ItemID {
  if mode == 3 {
    return this.ssMuzzleID;
  }
  return mode == 2 ? this.ssScopeID : this.ssWeaponID;
}

@addMethod(InventoryWeaponItemChooser)
public final func SSFocusMatches(mode: Int32, id: ItemID) -> Bool {
  if mode
    < 1
    || mode > 3
    || !ItemID.IsValid(id)
    || this.SSFocusIdentity(mode) != id {
    return false;
  }
  let tab = this.SSTabForMode(mode);
  return IsDefined(tab) && tab.HasTarget();
}

@addMethod(InventoryWeaponItemChooser)
public final func SSOpenPalette(command: ref<SSPaletteCommand>) -> Void {
  let service = SSPaletteService.Get();
  if !IsDefined(service)
    || !service.CanOpen()
    || !service.IsScreenHost(this.ssPaletteHost)
    || !IsDefined(command)
    || !SSPaletteUI.Visible(this.GetRootWidget()) {
    return;
  }
  let data = this.GetModifiedItemData();
  if data.ID != command.weapon || !SSPaletteItems.Equipped(data.ID) {
    return;
  }
  let options: array<ref<SSVariantOption>>;
  if command.isAttachment {
    if (command.isMuzzle ? SSPaletteItems.Muzzle(data) : SSPaletteItems.Scope(data))
      != command.attachment {
      return;
    }
    options = SSPaletteItems.AttachmentOptions(command.attachment);
  } else {
    options = SSPaletteItems.WeaponOptions(command.weapon);
  }
  let count = ArraySize(options);
  if !SSPaletteItems.ValidCount(count, command.isAttachment) {
    return;
  }
  let tile = command.isAttachment ? this.ssScopeTile : this.ssWeaponTile;
  if command.isMuzzle {
    tile = this.ssMuzzleTile;
  }
  let root = this.ssPaletteHost.GetRootCompoundWidget();
  let position: Vector2;
  let size: Vector2;
  if !SSPaletteUI.Locate(root, tile, position, size) {
    return;
  }

  if command.isAttachment {
    let display = tile.GetController() as InventoryItemDisplayController;

    if !IsDefined(display) {
      display = tile.GetControllerByType(n"InventoryItemDisplayController") as InventoryItemDisplayController;
    }

    if IsDefined(display) && display.GetItemID() == command.attachment {
      service
        .OpenPicker(
          this.ssPaletteHost,
          tile,
          display.GetItemData(),
          options,
          position,
          size,
          true
        );
    }

    return;
  }

  service
    .OpenPicker(this.ssPaletteHost, tile, data, options, position, size, false);
}

@addMethod(InventoryWeaponItemChooser)
protected cb func OnSSWeaponPalette(widget: wref<inkWidget>) {
  this.SSRequestPalette(1);
}

@addMethod(InventoryWeaponItemChooser)
protected cb func OnSSScopePalette(widget: wref<inkWidget>) {
  this.SSRequestPalette(2);
}

@addMethod(InventoryWeaponItemChooser)
protected cb func OnSSMuzzlePalette(widget: wref<inkWidget>) {
  this.SSRequestPalette(3);
}

// Native callbacks only mark dirty. Widget construction and popup opening
// happen on the existing CET update after the native event has unwound.
@addMethod(InventoryItemModeLogicController)
public final func SSUpdatePalettes() -> Void {
  let service = SSPaletteService.Get();
  if IsDefined(service) {
    service.RequestUpdate(this);
  }
}

@addMethod(InventoryItemModeLogicController)
public final func SSRunPaletteUpdate() -> Void {
  if !IsDefined(this.m_inventoryController) {
    return;
  }
  let service = SSPaletteService.Get();
  if !IsDefined(service) || !service.IsScreenHost(this.m_inventoryController) {
    return;
  }
  let right = this.itemChooser as InventoryWeaponItemChooser;
  let left = this.m_leftItemChooser as InventoryWeaponItemChooser;
  if Equals(left, right) {
    left = null;
  }
  let overlay = service.EnsureOverlay(this.m_inventoryController, right, left);
  if IsDefined(right) {
    right.SSRunPalettes(this.m_inventoryController, overlay);
  }
  if IsDefined(left) {
    left.SSRunPalettes(this.m_inventoryController, overlay);
  }
}

@addMethod(InventoryItemModeLogicController)
public final func SSGetButtonHints() -> wref<ButtonHints> {
  return this.m_buttonHintsController;
}

// Match only the actual equipped tile. The backpack can contain the same ItemID.
@addMethod(InventoryItemModeLogicController)
private final func SSGridOwner(display: wref<InventoryItemDisplayController>) -> wref<InventoryWeaponItemChooser> {
  if !IsDefined(display) {
    return null;
  }

  let tile = display.GetRootWidget();
  let owner = this.itemChooser as InventoryWeaponItemChooser;

  if !IsDefined(owner) || owner.SSModeForTile(tile) == 0 {
    owner = this.m_leftItemChooser as InventoryWeaponItemChooser;
  }

  if IsDefined(owner)
    && owner.SSFocusMatches(owner.SSModeForTile(tile), display.GetItemID())
    && SSPaletteItems.Equipped(owner.GetModifiedItemID()) {
    return owner;
  }

  return null;
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnItemChooserItemHoverOver(evt: ref<ItemChooserItemHoverOver>) -> Bool {
  let result = wrappedMethod(evt);
  let service = SSPaletteService.Get();

  if IsDefined(service) && IsDefined(evt) && IsDefined(evt.targetItem) {
    if service.IsScreenHost(this.m_inventoryController)
      && IsDefined(this.SSGridOwner(evt.targetItem))
      && IsDefined(this.m_buttonHintsController) {
      this
        .m_buttonHintsController
        .AddButtonHint(n"preview_item", "Preview finishes");
    }
  }

  return result;
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnItemDisplayClick(evt: ref<ItemDisplayClickEvent>) -> Bool {
  if evt.actionName.IsAction(n"preview_item") {
    let owner = this.SSGridOwner(evt.display);
    let service = SSPaletteService.Get();

    if IsDefined(owner)
      && IsDefined(service)
      && service.IsScreenHost(this.m_inventoryController)
      && evt.display.GetItemID() == evt.itemData.ID {
      if owner.SSRequestPalette(owner.SSModeForTile(evt.display.GetRootWidget())) {
        return true;
      }
    }
  }

  return wrappedMethod(evt);
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnUninitialize() -> Bool {
  let host = SSSelectionService.Get();
  let controller: wref<InventoryItemModeLogicController> = this;
  if IsDefined(host) && Equals(host.GetItemModeController(), controller) {
    host.SetItemModeController(null);
    let service = SSPaletteService.Get();
    if IsDefined(service) {
      service.CancelUI();
    }
  }
  return wrappedMethod();
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnItemChooserItemChanged(e: ref<ItemChooserItemChanged>) -> Bool {
  let result = wrappedMethod(e);
  this.SSUpdatePalettes();
  return result;
}

@wrapMethod(InventoryItemModeLogicController)
protected cb func OnDelayedItemEquipped(evt: ref<DelayedItemEquipped>) -> Bool {
  let result = wrappedMethod(evt);
  this.SSUpdatePalettes();
  return result;
}

@wrapMethod(InventoryItemModeLogicController)
private final func RefreshAvailableItems(opt keepCurrentFilter: Bool) -> Void {
  wrappedMethod(keepCurrentFilter);
  this.SSUpdatePalettes();
}

// Real attachment changes are allowed to refresh the button state; the picker
// itself never emits this gameplay signal.
@wrapMethod(InventoryItemModeLogicController)
protected cb func OnItemModUpdatedEquiped(value: Variant) -> Bool {
  let result = wrappedMethod(value);
  this.SSUpdatePalettes();
  return result;
}

@addField(gameuiInventoryGameController)
private let ssPaletteGuardRegistered: Bool;

@addMethod(gameuiInventoryGameController)
public final func SSRegisterPaletteGuard() -> Void {
  if this.ssPaletteGuardRegistered {
    return;
  }
  this
    .RegisterToGlobalInputCallback(n"OnPreOnPress", this, n"SSPaletteGuardPress");
  this
    .RegisterToGlobalInputCallback(n"OnPreOnRelease", this, n"SSPaletteGuardRelease");
  this
    .RegisterToGlobalInputCallback(n"OnPreOnHold", this, n"SSPaletteGuardOther");
  this
    .RegisterToGlobalInputCallback(n"OnPreOnRepeat", this, n"SSPaletteGuardOther");
  this.ssPaletteGuardRegistered = true;
}

@addMethod(gameuiInventoryGameController)
protected cb func SSPaletteGuardPress(evt: ref<inkPointerEvent>) -> Bool {
  let service = SSPaletteService.Get();
  return IsDefined(service) && service.GuardHostInput(this, evt, 1);
}

@addMethod(gameuiInventoryGameController)
protected cb func SSPaletteGuardOther(evt: ref<inkPointerEvent>) -> Bool {
  let service = SSPaletteService.Get();
  return IsDefined(service) && service.GuardHostInput(this, evt, 3);
}

@addMethod(gameuiInventoryGameController)
protected cb func SSPaletteGuardRelease(evt: ref<inkPointerEvent>) -> Bool {
  let service = SSPaletteService.Get();
  return IsDefined(service) && service.GuardHostInput(this, evt, 2);
}

