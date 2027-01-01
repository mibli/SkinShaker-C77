
import Codeware.UI.*

// Inventory finish picker using wardrobe slots and popup-owned controls.
public class SSPalettePopup extends InMenuPopup {
  private let m_host: wref<gameuiInventoryGameController>;
  private let m_tile: wref<inkCompoundWidget>;
  private let m_position: Vector2;
  private let m_tileWidth: Float;
  private let m_isAttachment: Bool;
  private let m_cellWidth: Float;
  private let m_gridWidth: Float;
  private let m_inventoryCanvas: wref<inkCanvas>;
  private let m_inventoryHints: wref<inkWidget>;
  private let m_hintOpacity: Float;
  private let m_item: InventoryItemData;
  private let m_options: array<ref<SkinOption>>;
  private let m_slots: array<wref<inkWidget>>;
  private let m_label: ref<inkText>;
  private let m_notice: ref<inkText>;
  private let m_scroll: ref<inkScrollController>;
  private let m_index: Int32;
  private let m_directions: array<Int32>;
  private let m_selected: Int32;

  // [MainThread] Opens the host's finish list and remembers the source tile for focus restoration.
  public func ShowOptions(
    host: ref<gameuiInventoryGameController>,
    tile: wref<inkCompoundWidget>,
    item: InventoryItemData,
    options: array<ref<SkinOption>>,
    position: Vector2,
    tileSize: Vector2,
    isAttachment: Bool
  ) -> Void {
    this.m_host = host;
    this.m_tile = tile;
    this.m_isAttachment = isAttachment;
    this.m_cellWidth = (isAttachment ? 194.0 * 96.0 / 98.0 : 650.0);
    this.m_gridWidth = Cast<Float>(Min(3, ArraySize(options))) * (this.m_cellWidth + 16.0);
    this.m_position = position;
    this.m_tileWidth = tileSize.X;

    // Wardrobe UpdateEquipped reads the display copy even when BindVisualSlot starts unselected.
    this.m_item = item;
    InventoryItemData.SetIsEquipped(this.m_item, false);
    this.m_options = options;
    this.m_selected = -1;
    this.Open(host);
  }

  protected func CreateContainer() {
    // The notification layer includes the letterbox bars. Match the inventory's layout bounds.
    let canvas = new inkCanvas();
    let bounds = this.m_host.GetRootWidget().GetSize();
    canvas.SetSize(bounds);
    canvas.SetAnchor(inkEAnchor.Centered);
    canvas.SetAnchorPoint(Vector2(0.5, 0.5));
    canvas.Reparent(this.GetRootCompoundWidget());
    this.m_inventoryCanvas = canvas;

    let panel = new inkCanvas();
    let size = Vector2(this.m_gridWidth + 114.0, 864.0);
    panel.SetSize(size);
    panel.SetAnchor(inkEAnchor.TopLeft);
    panel.SetAnchorPoint(Vector2(0.0, 0.0));
    // Leave room for the SKIN tab on the right, or use the free side of the tile.
    let x = this.m_position.X + this.m_tileWidth + 64.0;

    if x + size.X > bounds.X && this.m_position.X >= size.X + 16.0 {
      x = this.m_position.X - size.X - 16.0;
    }

    panel
      .SetTranslation(
        ClampF(x, 0.0, bounds.X - size.X),
        ClampF(this.m_position.Y, 0.0, bounds.Y - size.Y)
      );
    panel.SetInteractive(true);
    panel.Reparent(canvas);
    this.m_container = panel;
    this.SetContainerWidget(panel);

    // Keep the frame's draw order independent of the interactive grid and footer.
    let chrome = new inkCanvas();
    chrome.SetName(n"SSPaletteChrome");
    chrome.SetSize(size);
    chrome.SetAnchor(inkEAnchor.TopLeft);
    chrome.SetAnchorPoint(Vector2(0.0, 0.0));
    chrome.SetInteractive(false);
    chrome.Reparent(panel);

    // visualTooltip/backgroundFlex uses a 32-unit strip and overlaps its seam by two units.
    chrome
      .SetStyle(r"base\\gameplay\\gui\\common\\tooltip\\tooltip_style.inkstyle");
    this.FrameLayer(chrome, n"color_flip_bg", n"Tooltip.frameBG", 0.0, 32.0);
    this
      .FrameLayer(
        chrome,
        n"unified_tooltip_fill",
        n"Tooltip.backgroundColor",
        30.0,
        size.X - 30.0
      );
    this
      .FrameLayer(
        chrome,
        n"unified_tooltip_stroke",
        n"Tooltip.frameColor",
        32.0,
        size.X - 32.0
      )
      .SetOpacity(0.5);
    this
      .FrameLayer(
        chrome,
        n"unified_tooltip_outline",
        n"Tooltip.frameEquippedColor",
        0.0,
        size.X
      );

    let edge = new HDRColor(0.941176, 0.298039, 0.27451, 1.0);
    SSPaletteShapes
      .Rect(chrome, 48.0, 728.0, size.X - 96.0, 2.0, edge)
      .BindProperty(n"tintColor", n"Tooltip.frameColor");
  }

  private func FrameLayer(parent: ref<inkCanvas>, part: CName, tint: CName, left: Float, width: Float) -> ref<inkImage> {
    let image = new inkImage();
    image.SetInteractive(false);
    image.SetAnchor(inkEAnchor.TopLeft);
    image.SetAnchorPoint(Vector2(0.0, 0.0));
    image.SetTranslation(left, 0.0);
    let size = parent.GetSize();
    image.SetSize(Vector2(width, size.Y));
    image
      .SetAtlasResource(r"base\\gameplay\\gui\\common\\shapes\\atlas_shapes_sync.inkatlas");
    image.SetTexturePart(part);
    image.SetNineSliceScale(true);
    image.Reparent(parent);
    image.BindProperty(n"tintColor", tint);
    return image;
  }

  private func Label(y: Float, width: Float) -> ref<inkText> {
    let label = new inkText();
    label.SetFontFamily("base\\gameplay\\gui\\fonts\\raj\\raj.inkfontfamily");
    label.SetFontStyle(n"Medium");
    label.SetFontSize(46);
    label.SetSize(Vector2(width, 64.0));
    label.SetTranslation(56.0, y);
    label.SetOverflowPolicy(textOverflowPolicy.DotsEnd);
    label.SetInteractive(false);
    label.Reparent(this.m_container);
    return label;
  }

  protected cb func OnCreate() {
    super.OnCreate();
    let title = this.Label(20.0, this.m_gridWidth);
    let name = InventoryItemData.GetName(this.m_item);
    let localized = GetLocalizedText(name);
    title
      .SetText((StrLen(localized) > 0 ? localized : name) + "   /   FINISHES");
    title.SetTintColor(new HDRColor(1.0, 0.38, 0.34, 1.0));
    this.m_label = this.Label(782.0, this.m_gridWidth - 398.0);
    this.m_label.SetTintColor(new HDRColor(0.45, 0.94, 1.0, 1.0));

    let area = new inkScrollArea();
    area.SetTranslation(48.0, 100.0);
    area.SetSize(Vector2(this.m_gridWidth, 600.0));
    area.fitToContentDirection = inkFitToContentDirection.Horizontal;
    area.SetUseInternalMask(true);
    area.SetConstrainContentPosition(true);
    area.Reparent(this.m_container);

    let grid = new inkUniformGrid();
    grid.SetOrientation(inkEOrientation.Horizontal);
    grid.SetWrappingWidgetCount(3u);
    grid.SetFitToContent(true);
    grid.Reparent(area);

    for option in this.m_options {
      let slot = ItemDisplayUtils.SpawnCommonSlotController(this, grid, n"visualDisplay") as InventoryItemDisplayController;

      if !IsDefined(slot) {
        title.SetText("Wardrobe slot unavailable");
        break;
      }

      this.BindSlot(slot, option);
    }

    this.m_notice = this.Label(724.0, this.m_gridWidth - 350.0);
    this.m_notice.SetText("Select a finish to apply");
    this.m_notice.SetFontSize(30);
    this.AddHints();
    this.AttachScroll(area);

    let selected = SkinSelection.Get().Selected(this.m_item.ID);
    let index = 0;

    while index < ArraySize(this.m_slots) {
      if this.m_options[index].record == selected {
        this.Highlight(index);
        break;
      }

      index += 1;
    }

    if ArraySize(this.m_slots) > 0 {
      this.ShowLabel(Max(0, this.m_selected));
    }

    let closeButton = PopupButton.Create();
    closeButton.SetText("Close");
    closeButton.SetInputAction(n"cancel");
    closeButton.Reparent(this.m_container, this.GetGameController());
    closeButton.GetRootWidget().SetAnchor(inkEAnchor.BottomRight);
    closeButton.GetRootWidget().SetAnchorPoint(Vector2(1.0, 1.0));
    closeButton.GetRootWidget().SetTranslation(-48.0, -28.0);
  }

  private func AddHints() -> Void {
    let selection = SSSelectionService.Get();

    if !IsDefined(selection) || !IsDefined(selection.GetItemModeController()) {
      return;
    }

    let hints = selection.GetItemModeController().SSGetButtonHints();

    if !IsDefined(hints) {
      return;
    }

    let row = new inkHorizontalPanel();
    row.SetFitToContent(true);
    row.SetAnchor(inkEAnchor.BottomRight);
    row.SetAnchorPoint(Vector2(1.0, 1.0));
    row.SetTranslation(-102.0, -46.0);
    row.SetChildMargin(new inkMargin(12.0, 0.0, 12.0, 0.0));
    row.SetInteractive(false);
    row.Reparent(this.m_inventoryCanvas);
    this.AddHint(hints, row, n"proceed", "Apply");
    this.AddHint(hints, row, n"secondaryAction", "Reset");
    this.AddHint(hints, row, n"cancel", "Close");

    if row.GetNumChildren() > 0 {
      this.m_inventoryHints = hints.GetRootWidget();
      this.m_hintOpacity = this.m_inventoryHints.GetOpacity();
      this.m_inventoryHints.SetOpacity(0.0);
    }
  }

  private func AddHint(
    hints: ref<ButtonHints>,
    row: ref<inkHorizontalPanel>,
    action: CName,
    label: String
  ) -> Void {
    // Borrow the library only. The popup owns the hint widgets and their lifetime.
    let widget = hints.SpawnFromLocal(row, n"ButtonHintListItem");

    if IsDefined(widget) {
      let hint = widget.GetController() as ButtonHintListItem;

      if IsDefined(hint) {
        hint.SetData(action, label);

        widget.SetOpacity(0.8);
        widget.SetInteractive(false);
      }
    }
  }

  private func BindSlot(slot: ref<InventoryItemDisplayController>, option: ref<SkinOption>) -> Void {
    let root = slot.GetRootWidget();

    // Keep the stock button states but prevent delayed inventory tooltips and inventory actions.
    slot.UnregisterFromCallback(n"OnHoverOver", slot, n"OnDisplayHoverOver");
    slot.UnregisterFromCallback(n"OnHoverOut", slot, n"OnDisplayHoverOut");
    slot.UnregisterFromCallback(n"OnPress", slot, n"OnDisplayPressed");
    slot.UnregisterFromCallback(n"OnRelease", slot, n"OnDisplayClicked");
    slot.UnregisterFromCallback(n"OnHold", slot, n"OnDisplayHold");

    // Setup owns asynchronous image loading. Supply the finish before it starts.
    let display = this.m_item;
    let resolver = IconsNameResolver.GetIconsNameResolver();

    if IsDefined(resolver) {
      let icon = resolver.TranslateItemToIconName(option.record, false);

      if NotEquals(icon, n"None") && NotEquals(icon, n"undefined") {
        display.IconPath = NameToString(icon);
      }
    }

    slot
      .BindVisualSlot(gamedataEquipmentArea.Weapon, 0, display, 0, ItemDisplayContext.GearPanel);
    slot.SetHighlighted(false);
    slot.HideSelectionArrow();
    // FocusSlot moves the cursor. A second native navigation pass would skip a cell.
    slot.SetNavigable(false);

    // Keep the wardrobe template's authored height and preserve the attachment aspect ratio.
    let size = root.GetSize();
    root.SetSize(Vector2(this.m_cellWidth, size.Y));
    root.SetMargin(new inkMargin(8.0, 3.0, 8.0, 3.0));
    root.SetInteractive(true);
    root.RegisterToCallback(n"OnHoverOver", this, n"OnPaletteHover");
    root.RegisterToCallback(n"OnRelease", this, n"OnPaletteRelease");
    ArrayPush(this.m_slots, root);
  }

  private func AttachScroll(area: ref<inkScrollArea>) -> Void {
    let rail = new inkCanvas();
    rail.SetSize(Vector2(10.0, 600.0));
    rail.SetTranslation(this.m_gridWidth + 66.0, 100.0);
    rail.SetInteractive(true);
    rail.Reparent(this.m_container);
    SSPaletteShapes
      .Rect(rail, 0.0, 0.0, 10.0, 600.0, new HDRColor(0.18, 0.05, 0.06, 1.0));
    let thumb = SSPaletteShapes
      .Rect(rail, 0.0, 0.0, 10.0, 48.0, new HDRColor(1.0, 0.38, 0.34, 1.0));
    thumb.SetInteractive(true);
    let slider = new inkSliderController();
    slider.slidingAreaRef = inkWidgetRef.Create(rail);
    slider.handleRef = inkWidgetRef.Create(thumb);
    slider.direction = inkESliderDirection.Vertical;
    slider.autoSizeHandle = true;
    slider.minHandleSize = 18.0;
    slider.Setup(0, 1, 0, 0);
    rail.AttachController(slider);

    this.m_scroll = new inkScrollController();
    this.m_scroll.ScrollArea = inkScrollAreaRef.Create(area);
    this.m_scroll.VerticalScrollBarRef = inkWidgetRef.Create(rail);
    this.m_scroll.autoHideVertical = true;
    this.m_scroll.useGlobalInput = false;
    this.m_container.AttachController(this.m_scroll);
  }

  protected cb func OnAttach() {
    super.OnAttach();
    this
      .RegisterToGlobalInputCallback(n"OnPreOnPress", this, n"OnPaletteNavigate");
    this
      .RegisterToGlobalInputCallback(n"OnPreOnRepeat", this, n"OnPaletteRepeat");
    this
      .RegisterToGlobalInputCallback(n"OnPreOnHold", this, n"OnPaletteRepeat");
    this
      .RegisterToGlobalInputCallback(n"OnPreOnRelease", this, n"OnPaletteDirectionRelease");
    this.RegisterToGlobalInputCallback(n"OnPreOnAxis", this, n"OnPaletteWheel");
    this
      .RegisterToGlobalInputCallback(n"OnPreOnRelative", this, n"OnPaletteWheel");
  }

  protected cb func OnShown() {
    super.OnShown();

    this.m_scroll.UpdateScrollPositionFromScrollArea();
    this.FocusSlot(this.m_index);
  }

  private func FocusSlot(index: Int32) -> Void {
    if index < 0 || index >= ArraySize(this.m_slots) {
      return;
    }

    this.ShowLabel(index);
    this.m_scroll.EnsureVisible(this.m_slots[index]);
    this.SetCursorOverWidget(this.m_slots[index]);
  }

  private func ShowLabel(index: Int32) -> Void {
    this.m_index = index;
    this.m_label.SetText(this.m_options[index].label);
  }

  protected cb func OnPaletteHover(evt: ref<inkPointerEvent>) -> Bool {
    let index = ArrayFindFirst(this.m_slots, evt.GetCurrentTarget());

    if index >= 0 {
      this.ShowLabel(index);
    }

    return true;
  }

  private func MarkSelection(index: Int32, selected: Bool) -> Void {
    let slot = this.m_slots[index].GetController() as InventoryItemDisplayController;
    let display = slot.GetItemData();
    InventoryItemData.SetIsEquipped(display, selected);
    slot.InvalidateVisualContent(display, 0, selected);
  }

  protected cb func OnPaletteRelease(evt: ref<inkPointerEvent>) -> Bool {
    let index = ArrayFindFirst(this.m_slots, evt.GetCurrentTarget());

    if index < 0 || !evt.IsAction(n"click") {
      return false;
    }

    this.Choose(index);
    evt.Handle();
    return true;
  }

  private func Choose(index: Int32) -> Void {
    if index < 0 || index >= ArraySize(this.m_slots) {
      return;
    }

    this.ShowLabel(index);
    SkinSelection.Get().Select(this.m_item.ID, this.m_options[index].record);
    this.Highlight(index);
    this.m_notice.SetText("Selected " + this.m_options[index].label);
  }

  private func Highlight(index: Int32) -> Void {
    if this.m_selected == index {
      return;
    }

    if this.m_selected >= 0 {
      this.MarkSelection(this.m_selected, false);
    }

    this.m_selected = index;
    this.MarkSelection(index, true);
  }

  // [MainThread] Only the matching item and finish receive this preview result.
  public func PreviewStatus(item: ItemID, finish: TweakDBID, status: Int32) -> Void {
    if item == this.m_item.ID && this.m_selected >= 0 && this.m_options[this.m_selected].record == finish {
      this.m_notice.SetText(status == 3 ? "Preview applied" : "Preview unavailable (" + ToString(status) + ")");
    }
  }

  // [MainThread] Map overlapping notification and menu actions to one direction, or zero.
  public static func Direction(evt: ref<inkPointerEvent>) -> Int32 {
    if !IsDefined(evt) {
      return 0;
    }

    if evt.IsAction(n"popup_moveLeft")
      || evt.IsAction(n"navigate_left")
      || evt.IsAction(n"popup_navigate_left")
      || evt.IsAction(n"left_button")
      || evt.IsAction(n"UI_MoveLeft")
      || evt.IsAction(n"dpad_left") {
      return 1;
    }
    if evt.IsAction(n"popup_moveRight")
      || evt.IsAction(n"navigate_right")
      || evt.IsAction(n"popup_navigate_right")
      || evt.IsAction(n"right_button")
      || evt.IsAction(n"UI_MoveRight")
      || evt.IsAction(n"dpad_right") {
      return 2;
    }
    if evt.IsAction(n"popup_moveUp")
      || evt.IsAction(n"navigate_up")
      || evt.IsAction(n"popup_navigate_up")
      || evt.IsAction(n"up_button")
      || evt.IsAction(n"UI_MoveUp")
      || evt.IsAction(n"dpad_up") {
      return 3;
    }
    if evt.IsAction(n"popup_moveDown")
      || evt.IsAction(n"navigate_down")
      || evt.IsAction(n"popup_navigate_down")
      || evt.IsAction(n"down_button")
      || evt.IsAction(n"UI_MoveDown")
      || evt.IsAction(n"dpad_down") {
      return 4;
    }
    return 0;
  }

  private func ConsumeDirection(evt: ref<inkPointerEvent>) -> Int32 {
    if !this.IsTopPopup() {
      return 0;
    }

    let direction = SSPalettePopup.Direction(evt);

    if direction > 0 {
      evt.Consume();
      evt.Handle();
    }

    return direction;
  }

  protected cb func OnPaletteRepeat(evt: ref<inkPointerEvent>) -> Bool {
    return this.ConsumeDirection(evt) > 0;
  }

  protected cb func OnPaletteDirectionRelease(evt: ref<inkPointerEvent>) -> Bool {
    let direction = this.ConsumeDirection(evt);

    if direction > 0 {
      ArrayRemove(this.m_directions, direction);
      return true;
    }

    return false;
  }

  protected cb func OnPaletteNavigate(evt: ref<inkPointerEvent>) -> Bool {
    let direction = this.ConsumeDirection(evt);

    if direction == 0 {
      return false;
    }

    if ArrayContains(this.m_directions, direction) {
      return true;
    }

    ArrayPush(this.m_directions, direction);
    let next = this.m_index;

    switch direction {
      case 1:
        if next % 3 > 0 {
          next -= 1;
        }
        break;
      case 2:
        if next % 3 < 2 {
          next += 1;
        }
        break;
      case 3:
        next -= 3;
        break;
      case 4:
        let nextRow = next - next % 3 + 3;
        let count = ArraySize(this.m_slots);

        if nextRow < count {
          next = Min(next + 3, count - 1);
        }

        break;
      default:
        return false;
    }

    if next < ArraySize(this.m_slots) && next >= 0 && next != this.m_index {
      this.FocusSlot(next);
    }

    return true;
  }

  protected cb func OnPaletteWheel(evt: ref<inkPointerEvent>) -> Bool {
    if !this.IsTopPopup()
      || evt.IsHandled()
      || !evt.IsAction(n"mouse_wheel")
      || evt.GetAxisData() == 0.0 {
      return false;
    }

    let extraRows = (ArraySize(this.m_slots) + 2) / 3 - 3;

    if extraRows > 0 {
      let step = (evt.GetAxisData() > 0.0 ? -1.0 : 1.0) / Cast<Float>(extraRows);
      this
        .m_scroll
        .SetScrollPosition(ClampF(this.m_scroll.GetScrollPosition() + step, 0.0, 1.0));
    }

    evt.Handle();
    return true;
  }

  protected cb func OnGlobalReleaseInput(evt: ref<inkPointerEvent>) -> Bool {
    if this.IsTopPopup() && !evt.IsHandled() && evt.IsAction(n"secondaryAction") {
      evt.Handle();
      SkinSelection.Get().Reset(this.m_item.ID);
      this.Close();
      return true;
    }

    if this.IsTopPopup()
      && !evt.IsAction(n"cancel")
      && evt.IsAction(n"proceed") {
      if !evt.IsHandled() {
        this.Choose(this.m_index);
      }

      evt.Handle();
      return true;
    }

    return super.OnGlobalReleaseInput(evt);
  }

  protected cb func OnHidden() {
    // Codeware clears focus on detach and releases the notification token here.
    super.OnHidden();

    if IsDefined(this.m_inventoryHints) {
      this.m_inventoryHints.SetOpacity(this.m_hintOpacity);
    }

    let service = SSPaletteService.Get();

    if !IsDefined(service)
      || !IsDefined(this.m_host)
      || !service.IsScreenHost(this.m_host)
      || !IsDefined(this.m_tile) {
      return;
    }

    let tile = this.m_tile;

    if IsDefined(tile) && SSPaletteUI.Contains(this.m_host.GetRootWidget(), tile) {
      if tile.CanSupportFocus() {
        this.m_host.RequestSetFocus(tile);
      }

      this.m_host.SetCursorOverWidget(tile, 0.0, true);
    }
  }

  protected cb func OnDetach() {
    let service = SSPaletteService.Get();

    if IsDefined(service) {
      service.DetachPicker(this, this.m_directions);
    }

    this
      .UnregisterFromGlobalInputCallback(n"OnPreOnPress", this, n"OnPaletteNavigate");
    this
      .UnregisterFromGlobalInputCallback(n"OnPreOnRepeat", this, n"OnPaletteRepeat");
    this
      .UnregisterFromGlobalInputCallback(n"OnPreOnHold", this, n"OnPaletteRepeat");
    this
      .UnregisterFromGlobalInputCallback(n"OnPreOnRelease", this, n"OnPaletteDirectionRelease");
    this
      .UnregisterFromGlobalInputCallback(n"OnPreOnAxis", this, n"OnPaletteWheel");
    this
      .UnregisterFromGlobalInputCallback(n"OnPreOnRelative", this, n"OnPaletteWheel");

    for slot in this.m_slots {
      slot.UnregisterFromCallback(n"OnHoverOver", this, n"OnPaletteHover");
      slot.UnregisterFromCallback(n"OnRelease", this, n"OnPaletteRelease");
    }

    super.OnDetach();
  }
}

