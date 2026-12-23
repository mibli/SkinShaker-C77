
import Codeware.UI.*

// Several different action names can be emitted for the same menu arrows.
public abstract class SSPaletteInput {
  public static func IsResetKey(key: EInputKey) -> Bool {
    return Equals(key, EInputKey.IK_X) || Equals(key, EInputKey.IK_Pad_RightThumb);
  }

  public static func Wheel(evt: ref<inkPointerEvent>) -> Int32 {
    if !IsDefined(evt) {
      return 0;
    }
    if evt.IsAction(n"MouseWheelUp")
      || evt.IsAction(n"mouse_wheel_up")
      || evt.IsAction(n"scroll_up") {
      return -1;
    }
    if evt.IsAction(n"MouseWheelDown")
      || evt.IsAction(n"mouse_wheel_down")
      || evt.IsAction(n"scroll_down") {
      return 1;
    }
    if evt.IsAction(n"MouseWheel") && evt.GetAxisData() != 0.0 {
      return evt.GetAxisData() > 0.0 ? -1 : 1;
    }
    return 0;
  }

  public static func ConfirmCancel(evt: ref<inkPointerEvent>) -> Bool {
    return IsDefined(evt)
      && !evt.IsAction(n"click")
      && !evt.IsAction(n"mouse_left")
      && (evt.IsAction(n"proceed")
        || evt.IsAction(n"select")
        || evt.IsAction(n"proceed_popup")
        || evt.IsAction(n"UI_Apply")
        || evt.IsAction(n"one_click_confirm")
        || evt.IsAction(n"cancel")
        || evt.IsAction(n"back")
        || evt.IsAction(n"cancel_popup")
        || evt.IsAction(n"UI_Cancel"));
  }

  public static func Direction(evt: ref<inkPointerEvent>) -> Int32 {
    if !IsDefined(evt) {
      return 0;
    }
    if evt.IsAction(n"navigate_left")
      || evt.IsAction(n"popup_navigate_left")
      || evt.IsAction(n"left_button")
      || evt.IsAction(n"UI_MoveLeft")
      || evt.IsAction(n"dpad_left") {
      return 1;
    }
    if evt.IsAction(n"navigate_right")
      || evt.IsAction(n"popup_navigate_right")
      || evt.IsAction(n"right_button")
      || evt.IsAction(n"UI_MoveRight")
      || evt.IsAction(n"dpad_right") {
      return 2;
    }
    if evt.IsAction(n"navigate_up")
      || evt.IsAction(n"popup_navigate_up")
      || evt.IsAction(n"up_button")
      || evt.IsAction(n"UI_MoveUp")
      || evt.IsAction(n"dpad_up") {
      return 3;
    }
    if evt.IsAction(n"navigate_down")
      || evt.IsAction(n"popup_navigate_down")
      || evt.IsAction(n"down_button")
      || evt.IsAction(n"UI_MoveDown")
      || evt.IsAction(n"dpad_down") {
      return 4;
    }
    return 0;
  }
}

// Lightweight native picker. The renderer and the inventory icon resolver
// remain independent; these images are only the selectable finish thumbnails.
public abstract class SSPaletteThumb {
  public static func Apply(id: TweakDBID, image: ref<inkImage>, opt attachmentBase: TweakDBID) -> Bool {
    let iconId = SSInventoryIcons.ForVariantTweak(id, attachmentBase);
    if !TDBID.IsValid(iconId) {
      return false;
    }
    let icon = TweakDBInterface.GetUIIconRecord(iconId);
    if !IsDefined(icon)
      || !ResRef.IsValid(icon.AtlasResourcePath())
      || Equals(icon.AtlasPartName(), n"") {
      return false;
    }
    image.SetAtlasResource(icon.AtlasResourcePath());
    image.SetTexturePart(icon.AtlasPartName());
    return true;
  }
}

// Share one async atlas load and one bitmap load per slot for all cells in
// this popup. The actual texture dimensions and UV rectangles are independent
// of Ink layout; keep the resource tokens only for the lifetime of the picker.
public class SSPaletteAtlasSlot extends IScriptable {
  public let parts: array<inkTextureAtlasMapper>;
  public let textureHash: Uint64;
  public let textureToken: ref<ResourceToken>;
  public let requested: Bool;
  public let textureSize: Vector2;
  public let uhd: Bool;

  public func BitmapSize(out pending: Bool) -> Vector2 {
    pending = false;
    if this.textureSize.X > 0.0 && this.textureSize.Y > 0.0 {
      return this.textureSize;
    }
    if !this.requested {
      this.requested = true;
      let depot = GameInstance.GetResourceDepot();
      if IsDefined(depot) && this.textureHash != 0ul {
        this.textureToken = depot.LoadResource(ResRef.FromHash(this.textureHash));
      }
    }
    if !IsDefined(this.textureToken) || this.textureToken.IsFailed() {
      return Vector2(0.0, 0.0);
    }
    if !this.textureToken.IsLoaded() {
      pending = true;
      return Vector2(0.0, 0.0);
    }
    let bitmap = this.textureToken.GetResource() as CBitmapTexture;
    if IsDefined(bitmap) {
      this.textureSize = Vector2(Cast<Float>(bitmap.width), Cast<Float>(bitmap.height));
    }
    return this.textureSize;
  }
}

public class SSPaletteAtlasEntry extends IScriptable {
  public let atlasHash: Uint64;
  public let token: ref<ResourceToken>;
  private let m_slots: array<ref<SSPaletteAtlasSlot>>;
  private let m_initialized: Bool;
  private let m_lastPixels: Vector2;

  private func AddSlot(parts: array<inkTextureAtlasMapper>, hash: Uint64, uhd: Bool) -> Void {
    if ArraySize(parts) == 0 {
      return;
    }
    let slot = new SSPaletteAtlasSlot();
    slot.parts = parts;
    slot.textureHash = hash;
    slot.uhd = uhd;
    ArrayPush(this.m_slots, slot);
  }

  private func ReferenceSize(pixels: Vector2, uhd: Bool) -> Vector2 {
    this.m_lastPixels = pixels;
    // 2160p source pixels map to half as many 1080p reference units.
    if uhd {
      return Vector2(pixels.X * 0.5, pixels.Y * 0.5);
    }
    return pixels;
  }

  public func LastPixels() -> Vector2 {
    return this.m_lastPixels;
  }

  public func Measure(part: CName, out pending: Bool) -> Vector2 {
    pending = false;
    this.m_lastPixels = Vector2(0.0, 0.0);
    if !this.m_initialized {
      if !IsDefined(this.token) || this.token.IsFailed() {
        return Vector2(0.0, 0.0);
      }
      if !this.token.IsLoaded() {
        pending = true;
        return Vector2(0.0, 0.0);
      }
      this.m_initialized = true;
      let atlas = this.token.GetResource() as inkTextureAtlas;
      if !IsDefined(atlas) {
        return Vector2(0.0, 0.0);
      }
      // Slot 0 is UHD (2160p) and slot 1 is the 1080p version, as verified
      // by the native atlas probe. Prefer slot 0 for precise aspect ratio,
      // but express its pixels in the same 1080p model units as the cells.
      // The panel's native transform already maps those units to the screen.
      let i = 0;
      while i < 3 {
        this
          .AddSlot(
            atlas.slots[i].parts,
            ResourceAsyncRef.GetHash(atlas.slots[i].texture),
            i == 0
          );
        i += 1;
      }
      // Root-only atlases declare their resolution explicitly.
      let rootUHD = Equals(atlas.textureResolution, inkETextureResolution.UltraHD_3840_2160);
      this
        .AddSlot(atlas.parts, ResourceAsyncRef.GetHash(atlas.texture), rootUHD);
    }
    let slot: ref<SSPaletteAtlasSlot>;
    let p: inkTextureAtlasMapper;
    for slot in this.m_slots {
      for p in slot.parts {
        if Equals(p.partName, part) {
          let uv = p.clippingRectInUVCoords;
          let w = uv.Right - uv.Left;
          let h = uv.Bottom - uv.Top;
          if w > 0.0 && h > 0.0 {
            let bitmap = slot.BitmapSize(pending);
            if bitmap.X > 0.0 && bitmap.Y > 0.0 {
              return this.ReferenceSize(Vector2(w * bitmap.X, h * bitmap.Y), slot.uhd);
            }
            if pending {
              return Vector2(0.0, 0.0);
            }
          }
          // Some older/modded atlases may specify pixel rectangles instead.
          let rect = p.clippingRectInPixels;
          let pixelW = Cast<Float>(rect.right) - Cast<Float>(rect.left);
          let pixelH = Cast<Float>(rect.bottom) - Cast<Float>(rect.top);
          if pixelW > 0.0 && pixelH > 0.0 {
            return this.ReferenceSize(Vector2(pixelW, pixelH), slot.uhd);
          }
        }
      }
    }
    return Vector2(0.0, 0.0);
  }
}

public class SSPaletteAtlasCache extends IScriptable {
  private let m_entries: array<ref<SSPaletteAtlasEntry>>;

  public func Request(hash: Uint64) -> ref<SSPaletteAtlasEntry> {
    if hash == 0ul {
      return null;
    }
    let entry: ref<SSPaletteAtlasEntry>;
    for entry in this.m_entries {
      if entry.atlasHash == hash {
        return entry;
      }
    }
    let depot = GameInstance.GetResourceDepot();
    if !IsDefined(depot) {
      return null;
    }
    entry = new SSPaletteAtlasEntry();
    entry.atlasHash = hash;
    entry.token = depot.LoadResource(ResRef.FromHash(hash));
    ArrayPush(this.m_entries, entry);
    return entry;
  }
}

// Native inkShape presets are tessellated by Ink. Runtime SetVertexList
// does not initialize its drawing geometry, so register our own collection
// once through Codeware and reuse the named presets for every picker.
public abstract class SSPaletteShapes {
  public static func Rect(
    parent: wref<inkCompoundWidget>,
    x: Float,
    y: Float,
    w: Float,
    h: Float,
    tint: HDRColor
  ) -> ref<inkRectangle> {
    let rect = new inkRectangle();
    rect.SetAnchor(inkEAnchor.TopLeft);
    rect.SetAnchorPoint(Vector2(0.0, 0.0));
    rect.SetSize(Vector2(w, h));
    rect.SetTranslation(x, y);
    rect.SetTintColor(tint);
    rect.SetInteractive(false);
    rect.Reparent(parent);
    return rect;
  }

  public static func Path() -> ResRef {
    return ResRef.FromString("skinshaker_palette_shapes_v7.inkshapecollection");
  }

  private static func BevelName(w: Float, h: Float, leftCut: Float, rightCut: Float) -> CName {
    return StringToName(
      "SSB_"
        + ToString(Cast<Int32>((w * 1000.0 + 0.5)))
        + "_"
        + ToString(Cast<Int32>((h * 1000.0 + 0.5)))
        + "_"
        + ToString(Cast<Int32>((leftCut * 1000.0 + 0.5)))
        + "_"
        + ToString(Cast<Int32>((rightCut * 1000.0 + 0.5)))
    );
  }

  private static func AddPreset(out presets: array<inkShapePreset>, name: CName, points: array<Vector2>) -> Void {
    let existing: inkShapePreset;
    for existing in presets {
      if Equals(existing.name, name) {
        return;
      }
    }
    let preset: inkShapePreset;
    preset.name = name;
    preset.points = points;
    ArrayPush(presets, preset);
  }

  private static func AddBevel(
    out presets: array<inkShapePreset>,
    w: Float,
    h: Float,
    leftCut: Float,
    rightCut: Float
  ) -> Void {
    let points: array<Vector2> = [Vector2(0.0, 0.0), Vector2(w, 0.0)];
    if rightCut > 0.0 {
      ArrayPush(points, Vector2(w, h - rightCut));
    }
    ArrayPush(points, Vector2(w - rightCut, h));
    ArrayPush(points, Vector2(leftCut, h));
    if leftCut > 0.0 {
      ArrayPush(points, Vector2(0.0, h - leftCut));
    }
    SSPaletteShapes
      .AddPreset(presets, SSPaletteShapes.BevelName(w, h, leftCut, rightCut), points);
  }

  // The frame is a true one-unit inset ring, decomposed into six convex
  // vector bands. No full-size red backing, transparent hole, or Ink
  // stroke expansion is needed. The 45-degree miters use sqrt(2)-1.
  private static func FrameName(w: Float, h: Float, edge: Int32) -> CName {
    return StringToName(
      "SSF_"
        + ToString(Cast<Int32>((w * 1000.0 + 0.5)))
        + "_"
        + ToString(Cast<Int32>((h * 1000.0 + 0.5)))
        + "_"
        + ToString(edge)
    );
  }

  private static func AddWindowFrame(out presets: array<inkShapePreset>, w: Float, h: Float) -> Void {
    let m = 0.414214;
    let r = 26.0 + m;
    let l = 7.0 + m;
    let bottom = w - 33.0;
    // Every preset uses its own local bounds, matching the size supplied
    // by DrawWindowFrame. All edges share exact miter endpoints.
    SSPaletteShapes
      .AddPreset(
        presets,
        SSPaletteShapes.FrameName(w, h, 0),
        [
          Vector2(0.0, 0.0),
          Vector2(w, 0.0),
          Vector2(w - 1.0, 1.0),
          Vector2(1.0, 1.0)
        ]
      );
    SSPaletteShapes
      .AddPreset(
        presets,
        SSPaletteShapes.FrameName(w, h, 1),
        [
          Vector2(1.0, 0.0),
          Vector2(1.0, h - 26.0),
          Vector2(0.0, h - r),
          Vector2(0.0, 1.0)
        ]
      );
    SSPaletteShapes
      .AddPreset(
        presets,
        SSPaletteShapes.FrameName(w, h, 2),
        [
          Vector2(r, m),
          Vector2(m, r),
          Vector2(0.0, r - 1.0),
          Vector2(r - 1.0, 0.0)
        ]
      );
    SSPaletteShapes
      .AddPreset(
        presets,
        SSPaletteShapes.FrameName(w, h, 3),
        [
          Vector2(bottom, 1.0),
          Vector2(0.0, 1.0),
          Vector2(m, 0.0),
          Vector2(bottom - m, 0.0)
        ]
      );
    SSPaletteShapes
      .AddPreset(
        presets,
        SSPaletteShapes.FrameName(w, h, 4),
        [Vector2(7.0, l), Vector2(0.0, m), Vector2(1.0, 0.0), Vector2(l, l - 1.0)]
      );
    SSPaletteShapes
      .AddPreset(
        presets,
        SSPaletteShapes.FrameName(w, h, 5),
        [
          Vector2(0.0, h - 7.0),
          Vector2(0.0, 0.0),
          Vector2(1.0, 1.0),
          Vector2(1.0, h - l)
        ]
      );
  }

  private static func DrawWindowFrame(parent: wref<inkCompoundWidget>, w: Float, h: Float, tint: HDRColor) -> Void {
    let m = 0.414214;
    let r = 26.0 + m;
    let l = 7.0 + m;
    SSPaletteShapes
      .Preset(parent, 0.0, 0.0, w, 1.0, SSPaletteShapes.FrameName(w, h, 0), tint)
      .SetName(n"SSFrameTop");
    SSPaletteShapes
      .Preset(
        parent,
        w - 1.0,
        0.0,
        1.0,
        h - 26.0,
        SSPaletteShapes.FrameName(w, h, 1),
        tint
      )
      .SetName(n"SSFrameRight");
    SSPaletteShapes
      .Preset(parent, w - r, h - r, r, r, SSPaletteShapes.FrameName(w, h, 2), tint)
      .SetName(n"SSFrameRightCut");
    SSPaletteShapes
      .Preset(
        parent,
        7.0,
        h - 1.0,
        w - 33.0,
        1.0,
        SSPaletteShapes.FrameName(w, h, 3),
        tint
      )
      .SetName(n"SSFrameBottom");
    SSPaletteShapes
      .Preset(parent, 0.0, h - l, l, l, SSPaletteShapes.FrameName(w, h, 4), tint)
      .SetName(n"SSFrameLeftCut");
    SSPaletteShapes
      .Preset(parent, 0.0, 0.0, 1.0, h - 7.0, SSPaletteShapes.FrameName(w, h, 5), tint)
      .SetName(n"SSFrameLeft");
  }

  public static func Prepare() -> ref<ResourceToken> {
    let depot = GameInstance.GetResourceDepot();
    if !IsDefined(depot) {
      return null;
    }
    let path = SSPaletteShapes.Path();
    if !depot.ResourceExists(path) {
      let resource = new inkShapeCollectionResource();
      let presets: array<inkShapePreset>;
      let mode = 0;
      while mode < 2 {
        let w = mode == 0 ? 313.0 : 96.0;
        let columns = mode == 0 ? 2.0 : 3.0;
        SSPaletteShapes.AddBevel(presets, w, 98.0, 0.0, 26.0);
        SSPaletteShapes.AddBevel(presets, w - 4.0, 93.5, 0.0, 25.12132);
        SSPaletteShapes.AddBevel(presets, w - 3.0, 95.0, 0.0, 25.414213);
        let rows = 1;
        while rows <= 3 {
          let h = Cast<Float>(rows) * 102.0 + 46.0;
          let scroll = 0;
          while scroll < 2 {
            let width = 23.0 + columns * (w + 4.0) - 4.0 + (scroll == 0 ? 7.0 : 17.0);
            SSPaletteShapes.AddBevel(presets, width, h, 7.0, 26.0);
            SSPaletteShapes.AddWindowFrame(presets, width, h);
            scroll += 1;
          }
          SSPaletteShapes.AddBevel(presets, 14.0, h - 2.0, 6.414214, 0.0);
          rows += 1;
        }
        mode += 1;
      }
      // SKIN tabs use host-layout units. Integer heights are cached so
      // resizing a settled tab only changes the named preset, not resources.
      let tabHeight = 64;
      while tabHeight <= 150 {
        let th = Cast<Float>(tabHeight);
        SSPaletteShapes.AddBevel(presets, 42.0, th, 0.0, 20.0);
        SSPaletteShapes.AddBevel(presets, 38.0, th - 4.0, 0.0, 18.828426);
        tabHeight += 1;
      }
      SSPaletteShapes
        .AddPreset(
          presets,
          n"SSDecal",
          [
            Vector2(20.0, 0.0),
            Vector2(20.0, 8.0),
            Vector2(8.0, 20.0),
            Vector2(0.0, 20.0)
          ]
        );
      resource.presets = presets;
      if !depot.WriteFileResource(path, resource) {
        return null;
      }
    }
    return depot.LoadResource(path);
  }

  private static func Preset(
    parent: wref<inkCompoundWidget>,
    x: Float,
    y: Float,
    w: Float,
    h: Float,
    name: CName,
    tint: HDRColor
  ) -> ref<inkShape> {
    let shape = new inkShape();
    shape.SetAnchor(inkEAnchor.TopLeft);
    shape.SetAnchorPoint(Vector2(0.0, 0.0));
    shape.SetFitToContent(false);
    shape.SetSize(Vector2(w, h));
    shape.SetTranslation(x, y);
    shape.SetVariant(inkEShapeVariant.Fill);
    shape.SetBorderOpacity(0.0);
    shape.SetLineThickness(0.0);
    shape.SetFillOpacity(1.0);
    shape.SetResource(SSPaletteShapes.Path());
    shape.ChangeShape(name);
    shape.SetVariant(inkEShapeVariant.Fill);
    shape.SetBorderOpacity(0.0);
    shape.SetLineThickness(0.0);
    shape.SetFillOpacity(1.0);
    shape.SetTintColor(tint);
    shape.SetInteractive(false);
    shape.Reparent(parent);
    return shape;
  }

  public static func Bevel(
    parent: wref<inkCompoundWidget>,
    x: Float,
    y: Float,
    w: Float,
    h: Float,
    leftCut: Float,
    rightCut: Float,
    tint: HDRColor
  ) -> ref<inkWidget> {
    let service = SSPaletteService.Get();
    if IsDefined(service) && service.ShapeResourceReady() {
      return SSPaletteShapes
        .Preset(
          parent,
          x,
          y,
          w,
          h,
          SSPaletteShapes.BevelName(w, h, leftCut, rightCut),
          tint
        );
    }
    // Functional square-corner fallback, not a rasterized polygon.
    return SSPaletteShapes.Rect(parent, x, y, w, h, tint);
  }

  // Explicit back-to-front chrome ordering, independent of the modal
  // content: opaque dark background, margin fill, foreground frame, divider.
  public static func Window(
    parent: wref<inkCompoundWidget>,
    w: Float,
    h: Float,
    edge: HDRColor,
    fill: HDRColor
  ) -> Void {
    parent.SetChildOrder(inkEChildOrder.Forward);
    let margin = new HDRColor(0.282353, 0.109804, 0.141176, 1.0);
    let divider = new HDRColor(0.482353, 0.145098, 0.14902, 1.0);
    let service = SSPaletteService.Get();
    if IsDefined(service) && service.ShapeResourceReady() {
      SSPaletteShapes
        .Bevel(parent, 0.0, 0.0, w, h, 7.0, 26.0, fill)
        .SetName(n"SSChromeBackground");
      SSPaletteShapes
        .Bevel(parent, 1.0, 1.0, 14.0, h - 2.0, 6.414214, 0.0, margin)
        .SetName(n"SSChromeMargin");
      SSPaletteShapes.DrawWindowFrame(parent, w, h, edge);
    } else {
      SSPaletteShapes
        .Rect(parent, 0.0, 0.0, w, h, fill)
        .SetName(n"SSChromeBackground");
      SSPaletteShapes
        .Rect(parent, 1.0, 1.0, 14.0, h - 2.0, margin)
        .SetName(n"SSChromeMargin");
      SSPaletteShapes
        .Rect(parent, 0.0, 0.0, w, 1.0, edge)
        .SetName(n"SSFrameTop");
      SSPaletteShapes
        .Rect(parent, w - 1.0, 0.0, 1.0, h, edge)
        .SetName(n"SSFrameRight");
      SSPaletteShapes
        .Rect(parent, 0.0, h - 1.0, w, 1.0, edge)
        .SetName(n"SSFrameBottom");
      SSPaletteShapes
        .Rect(parent, 0.0, 0.0, 1.0, h, edge)
        .SetName(n"SSFrameLeft");
    }
    // Margin ends at x15; keep one unit of dark space, then a full
    // one-unit divider. Avoid the previous fractional 15.8 / 0.8 pair.
    SSPaletteShapes
      .Rect(parent, 16.0, 1.0, 1.0, h - 2.0, divider)
      .SetName(n"SSChromeDivider");
  }

  public static func Tab(parent: wref<inkCompoundWidget>, height: Float, inner: Bool, tint: HDRColor) -> ref<inkWidget> {
    let inset = inner ? 2.0 : 0.0;
    return SSPaletteShapes
      .Bevel(
        parent,
        inset,
        inset,
        42.0 - inset * 2.0,
        height - inset * 2.0,
        0.0,
        inner ? 18.828426 : 20.0,
        tint
      );
  }

  public static func ResizeTab(widget: wref<inkWidget>, height: Float, inner: Bool) -> Void {
    if !IsDefined(widget) {
      return;
    }
    let inset = inner ? 2.0 : 0.0;
    let w = 42.0 - inset * 2.0;
    let h = height - inset * 2.0;
    widget.SetSize(Vector2(w, h));
    let shape = widget as inkShape;
    if IsDefined(shape) {
      shape
        .ChangeShape(SSPaletteShapes.BevelName(w, h, 0.0, inner ? 18.828426 : 20.0));
    }
  }

  public static func Decal(parent: wref<inkCompoundWidget>, x: Float, y: Float, tint: HDRColor) -> Void {
    let service = SSPaletteService.Get();
    if IsDefined(service) && service.ShapeResourceReady() {
      SSPaletteShapes.Preset(parent, x, y, 20.0, 20.0, n"SSDecal", tint);
    }
  }
}

// A single appearance tile. One focus state is shared by pointer and keyboard;
// the applied state uses its own thicker outline and cyan corner accents.
public class SSPaletteCell extends CustomButton {
  private let m_icon: ref<inkImage>;
  private let m_iconAtlas: ref<SSPaletteAtlasEntry>;
  private let m_equippedTexture: ref<inkImage>;
  private let m_outline: ref<inkWidget>;
  private let m_fill: ref<inkWidget>;
  private let m_applied: Bool;
  private let m_keyFocused: Bool;
  private let m_iconBox: Vector2;
  private let m_iconPending: Bool;
  private let m_iconFitDesired: Vector2;
  private let m_iconSourcePixels: Vector2;
  private let m_iconFitSource: String;
  private let m_iconAge: Float;
  private let m_iconNextMeasure: Float;
  private let m_iconFade: Float;
  private let m_iconFading: Bool;
  private let m_lastId: TweakDBID;

  public static func Build(
    attachmentMode: Bool,
    width: Float,
    height: Float,
    applied: Bool,
    source: String
  ) -> ref<SSPaletteCell> {
    let cell = new SSPaletteCell();
    cell.CreateInstance();
    cell.Configure(attachmentMode, width, height, applied, source);
    return cell;
  }

  protected func CreateWidgets() {
    let root = new inkCanvas();
    root.SetInteractive(true);
    this.m_root = root;
    this.SetRootWidget(root);
  }

  private func Configure(
    attachmentMode: Bool,
    width: Float,
    height: Float,
    applied: Bool,
    source: String
  ) -> Void {
    this.m_applied = applied;
    this.m_root.SetSize(Vector2(width, height));
    // Center the art with at least four reference pixels clear of the inner frame.
    let inset = applied ? 7.0 : 6.0;
    this.m_iconBox = Vector2(width - inset * 2.0, height - inset * 2.0);
    let dark = new HDRColor(0.058824, 0.054902, 0.086275, 1.0);
    let accent = new HDRColor(0.286275, 1.0, 1.0, 1.0);
    this.m_outline = SSPaletteShapes
      .Bevel(this.m_root, 0.0, 0.0, width, height, 0.0, 26.0, dark);
    // Offset inward, keeping the diagonal parallel to the outer 26px cut.
    if applied {
      this.m_fill = SSPaletteShapes
        .Bevel(this.m_root, 2.5, 3.0, width - 4.0, height - 4.5, 0.0, 25.12132, dark);
    } else {
      this.m_fill = SSPaletteShapes
        .Bevel(this.m_root, 2.0, 2.0, width - 3.0, height - 3.0, 0.0, 25.414213, dark);
    }

    if applied {
      // The exact equipped-item pattern identified by the runtime probe.
      // Set the atlas once; focus changes only its tint/opacity.
      this.m_equippedTexture = new inkImage();
      this.m_equippedTexture.SetName(n"SSAppliedPattern");
      this.m_equippedTexture.SetFitToContent(false);
      this.m_equippedTexture.SetAnchor(inkEAnchor.TopLeft);
      this.m_equippedTexture.SetAnchorPoint(Vector2(0.0, 0.0));
      this.m_equippedTexture.SetSize(Vector2(width - 4.0, height - 4.5));
      this.m_equippedTexture.SetTranslation(2.5, 3.0);
      this
        .m_equippedTexture
        .SetAtlasResource(r"base\\gameplay\\gui\\fullscreen\\inventory\\atlas_inventory.inkatlas");
      this
        .m_equippedTexture
        .SetTexturePart(attachmentMode ? n"texture_1slot" : n"texture_2slot");
      this
        .m_equippedTexture
        .SetTintColor(new HDRColor(0.368627, 0.964706, 1.0, 1.0));
      this.m_equippedTexture.SetOpacity(0.03);
      this.m_equippedTexture.SetInteractive(false);
      this.m_equippedTexture.Reparent(this.m_root);
    }

    this.m_icon = new inkImage();
    this.m_icon.SetName(n"SSFinishThumbnail");
    this.m_icon.SetFitToContent(false);
    this.m_icon.SetAnchor(inkEAnchor.Centered);
    this.m_icon.SetAnchorPoint(Vector2(0.5, 0.5));
    this.m_icon.SetRenderTransformPivot(Vector2(0.5, 0.5));
    this.m_icon.SetAffectsLayoutWhenHidden(true);
    this.m_icon.SetInteractive(false);
    this.m_icon.SetVisible(false);
    this.m_icon.Reparent(this.m_root);

    if applied {
      SSPaletteShapes.Rect(this.m_root, width - 7.5, 0.0, 7.5, 4.0, accent);
      SSPaletteShapes.Rect(this.m_root, width - 3.5, 0.0, 3.5, 8.0, accent);
      // Native 20x20 decal, positioned from the outer tile corner.
      SSPaletteShapes.Decal(this.m_root, width - 22.0, height - 23.0, accent);
    }
    // Last child: provenance overlays the thumbnail without resizing it.
    if StrLen(source) > 0 {
      let label = new inkText();
      label.SetName(n"SSFinishSource");
      label.SetFontFamily("base\\gameplay\\gui\\fonts\\raj\\raj.inkfontfamily");
      label.SetFontStyle(n"Medium");
      label.SetFontSize(14);
      label.SetText(source);
      label.SetHorizontalAlignment(textHorizontalAlignment.Left);
      label.SetVerticalAlignment(textVerticalAlignment.Center);
      label.SetAnchor(inkEAnchor.TopLeft);
      label.SetAnchorPoint(Vector2(0.0, 0.0));
      label.SetSize(Vector2(width - 12.0, 14.0));
      label.SetTranslation(6.0, height - 17.0);
      label
        .SetTintColor(
          Equals(source, "native") ? new HDRColor(0.592157, 0.596078, 0.596078, 1.0) : new HDRColor(0.756863, 0.752941, 0.756863, 1.0)
        );
      label.SetInteractive(false);
      label.Reparent(this.m_root);
    }
    this.RefreshFrames();
  }

  public func SetFinish(
    id: TweakDBID,
    applied: Bool,
    cache: ref<SSPaletteAtlasCache>,
    fallback: TweakDBID
  ) -> Void {
    if !Equals(this.m_lastId, id) {
      this.m_lastId = id;
      this.m_icon.SetVisible(false);
      this.m_icon.SetOpacity(0.0);
      this.m_iconFade = 0.0;
      this.m_iconFading = false;
      this.m_icon.SetScale(Vector2(1.0, 1.0));
      this.m_icon.SetFitToContent(true);
      this.m_icon.SetSize(Vector2(0.0, 0.0));
      this.m_iconAge = 0.0;
      this.m_iconNextMeasure = 0.1;
      this.m_iconFitDesired = Vector2(0.0, 0.0);
      this.m_iconSourcePixels = Vector2(0.0, 0.0);
      this.m_iconPending = SSPaletteThumb.Apply(id, this.m_icon, fallback);
      if !this.m_iconPending && TDBID.IsValid(fallback) {
        this.m_iconPending = SSPaletteThumb.Apply(fallback, this.m_icon);
      }
      this.m_iconFitSource = (this.m_iconPending ? "pending" : "missing atlas");
      this.m_iconAtlas = null;
      if this.m_iconPending && IsDefined(cache) {
        this.m_iconAtlas = cache.Request(ResourceAsyncRef.GetHash(this.m_icon.textureAtlas));
      }
      // Keep the unresolved image transparent, rather than hidden, so Ink
      // can lay out its atlas part when it streams in (including after scroll).
      this.m_icon.SetVisible(this.m_iconPending);
    }
    this.m_applied = applied;
    this.RefreshFrames();
  }

  // Prefer the source atlas dimensions even when Ink reports zero.
  // Fit the measured aspect into the available box, using explicit size.
  public func TickIcon(dt: Float) -> Void {
    if this.m_iconFading {
      this.m_iconFade += dt / 0.08;
      if this.m_iconFade >= 1.0 {
        this.m_iconFade = 1.0;
        this.m_iconFading = false;
      }
      this.m_icon.SetOpacity(this.m_iconFade);
    }
    if !this.m_iconPending {
      return;
    }
    this.m_iconAge += dt;
    if this.m_iconAge < this.m_iconNextMeasure {
      return;
    }
    let natural: Vector2;
    let pending: Bool;
    if IsDefined(this.m_iconAtlas) {
      natural = this.m_iconAtlas.Measure(this.m_icon.GetTexturePart(), pending);
      this.m_iconSourcePixels = this.m_iconAtlas.LastPixels();
    }
    if pending {
      this.m_iconNextMeasure = this.m_iconAge + 0.05;
      return;
    }
    this.m_iconFitSource = "atlas";
    if natural.X <= 0.0 || natural.Y <= 0.0 {
      // Only a genuinely reported size is acceptable for an unsupported atlas.
      natural = this.m_icon.GetDesiredSize();
      this.m_iconSourcePixels = natural;
      this.m_iconFitSource = "natural";
      if natural.X <= 0.0 || natural.Y <= 0.0 {
        this.m_iconFitSource = "pending";
        this.m_iconNextMeasure = this.m_iconAge + 0.05;
        return;
      }
    }
    this.m_iconFitDesired = natural;
    // Shrink only. A narrow or short finish must retain its natural reference
    // size, not grow to occupy the empty space around it.
    let scale: Float = 1.0;
    if natural.X > this.m_iconBox.X {
      scale = this.m_iconBox.X / natural.X;
    }
    if natural.Y * scale > this.m_iconBox.Y {
      scale = this.m_iconBox.Y / natural.Y;
    }
    let fitted = Vector2(natural.X * scale, natural.Y * scale);
    // Never mark an image ready at zero size; leave it eligible for retry.
    if fitted.X <= 0.0 || fitted.Y <= 0.0 {
      this.m_iconFitSource = "pending";
      this.m_iconNextMeasure = this.m_iconAge + 0.05;
      return;
    }
    this.m_icon.SetFitToContent(false);
    this.m_icon.SetSize(fitted);
    this.m_icon.SetScale(Vector2(1.0, 1.0));
    this.m_icon.SetOpacity(0.0);
    this.m_icon.SetVisible(true);
    this.m_iconFading = true;
    this.m_iconPending = false;
  }

  // On-demand inspection of the same live image that the picker renders.
  public func IconDiagnostics() -> String {
    if !IsDefined(this.m_icon) {
      return "image unavailable";
    }
    let desired = this.m_icon.GetDesiredSize();
    let size = this.m_icon.GetSize();
    let scale = this.m_icon.GetScale();
    // Fit-to-content images legitimately have zero explicit size in Ink.
    let effective = size;
    if size.X <= 0.0 || size.Y <= 0.0 {
      effective = desired;
    }
    return "part="
      + NameToString(this.m_icon.GetTexturePart())
      + " | atlas="
      + ToString(ResourceAsyncRef.GetHash(this.m_icon.textureAtlas))
      + " | fit="
      + this.m_iconFitSource
      + " @"
      + ToString(this.m_iconAge)
      + " | measured="
      + ToString(this.m_iconSourcePixels.X)
      + "x"
      + ToString(this.m_iconSourcePixels.Y)
      + " | reference="
      + ToString(this.m_iconFitDesired.X)
      + "x"
      + ToString(this.m_iconFitDesired.Y)
      + " | desired now="
      + ToString(desired.X)
      + "x"
      + ToString(desired.Y)
      + " | size="
      + ToString(size.X)
      + "x"
      + ToString(size.Y)
      + " | scale="
      + ToString(scale.X)
      + ","
      + ToString(scale.Y)
      + " | estimated local="
      + ToString(effective.X * scale.X)
      + "x"
      + ToString(effective.Y * scale.Y)
      + " | box="
      + ToString(this.m_iconBox.X)
      + "x"
      + ToString(this.m_iconBox.Y);
  }

  public func SetKeyFocus(focused: Bool) -> Void {
    if Equals(this.m_keyFocused, focused) {
      return;
    }
    this.m_keyFocused = focused;
    this.RefreshFrames();
  }

  private func RefreshFrames() -> Void {
    let border = this.m_applied ? this.m_keyFocused ? new HDRColor(0.286275, 1.0, 1.0, 1.0) : new HDRColor(0.141176, 0.364706, 0.384314, 1.0) : this.m_keyFocused ? new HDRColor(0.87451, 0.27451, 0.25098, 1.0) : new HDRColor(0.34902, 0.105882, 0.101961, 1.0);
    let bg = this.m_applied ? this.m_keyFocused ? new HDRColor(0.078431, 0.121569, 0.145098, 1.0) : new HDRColor(0.058824, 0.054902, 0.086275, 1.0) : this.m_keyFocused ? new HDRColor(0.113725, 0.058824, 0.094118, 1.0) : new HDRColor(0.058824, 0.054902, 0.086275, 1.0);
    if IsDefined(this.m_outline) {
      this.m_outline.SetTintColor(border);
    }
    if IsDefined(this.m_fill) {
      this.m_fill.SetTintColor(bg);
    }
    if IsDefined(this.m_equippedTexture) {
      this.m_equippedTexture.SetOpacity(this.m_keyFocused ? 0.06 : 0.03);
    }
  }
}

public class SSContextFooter extends CustomButton {
  private let m_outline: ref<inkRectangle>;
  private let m_background: ref<inkRectangle>;

  public static func Build(label: String) -> ref<SSContextFooter> {
    let button = new SSContextFooter();
    button.CreateInstance();
    button.SetText(label);
    return button;
  }

  protected func CreateWidgets() {
    let root = new inkCanvas();
    root.SetInteractive(true);
    this.m_outline = new inkRectangle();
    this.m_outline.SetAnchor(inkEAnchor.Fill);
    this.m_outline.SetInteractive(false);
    this.m_outline.Reparent(root);
    this.m_background = new inkRectangle();
    this.m_background.SetAnchor(inkEAnchor.Fill);
    this.m_background.SetMargin(inkMargin(1.0, 1.0, 1.0, 1.0));
    this
      .m_background
      .SetTintColor(new HDRColor(0.113725, 0.058824, 0.094118, 1.0));
    this.m_background.SetInteractive(false);
    this.m_background.Reparent(root);
    let label = new inkText();
    label.SetFontFamily("base\\gameplay\\gui\\fonts\\raj\\raj.inkfontfamily");
    label.SetFontStyle(n"Medium");
    label.SetFontSize(17);
    label.SetLetterCase(textLetterCase.UpperCase);
    label.SetHorizontalAlignment(textHorizontalAlignment.Center);
    label.SetVerticalAlignment(textVerticalAlignment.Center);
    label.SetAnchor(inkEAnchor.Fill);
    label.SetMargin(inkMargin(4.0, 0.0, 4.0, 0.0));
    label.SetTintColor(new HDRColor(0.835294, 0.27451, 0.243137, 1.0));
    label.SetInteractive(false);
    label.Reparent(root);
    this.m_root = root;
    this.m_label = label;
    this.SetRootWidget(root);
    this.ApplyHoveredState();
  }

  protected func ApplyHoveredState() {
    let focused = this.IsHovered() || this.IsPressed();
    this.m_outline.SetTintColor(new HDRColor(0.87451, 0.27451, 0.25098, 1.0));
    this.m_outline.SetVisible(focused);
    this.m_background.SetVisible(focused);
  }
}

public class SSPalettePopup extends InMenuPopup {
  private let m_command: ref<SSPaletteCommand>;
  private let m_options: array<ref<SSVariantOption>>;
  private let m_buttons: array<ref<SSPaletteCell>>;
  private let m_atlasCache: ref<SSPaletteAtlasCache>;
  private let m_origin: Vector2;
  private let m_tabX: Float;
  private let m_screenAnchor: Vector2;
  private let m_screenTileHeight: Float;
  private let m_screenAnchorValid: Bool;
  private let m_alignStep: Int32;
  private let m_alignAge: Float;
  private let m_modelUnit: Float;
  private let m_modelAnchor: Vector2;
  private let m_modelPanelPosition: Vector2;
  private let m_chromeAge: Float;
  private let m_chromeVisible: Bool;
  private let m_chrome: ref<inkCanvas>;
  private let m_chromeReused: Bool;
  private let m_chromeCacheable: Bool;
  private let m_panelAlpha: Float;
  private let m_closeQuietAge: Float;
  private let m_showPending: Bool;
  private let m_hidePending: Bool;
  private let m_orphaned: Bool;
  private let m_tileSize: Vector2;
  private let m_hostSize: Vector2;
  private let m_columns: Int32;
  private let m_rows: Int32;
  private let m_pageSize: Int32;
  private let m_cellWidth: Float;
  private let m_cellHeight: Float;
  private let m_panelWidth: Float;
  private let m_panelHeight: Float;
  private let m_bodyHeight: Float;
  private let m_closeSent: Bool;
  private let m_closeButtonHeld: Bool;
  private let m_closeAge: Float;
  private let m_skinLabel: ref<inkText>;
  private let m_viewport: ref<inkCanvas>;
  private let m_scrollBody: ref<inkCanvas>;
  private let m_scroll: ref<inkScrollController>;
  private let m_track: ref<inkCanvas>;
  private let m_thumb: ref<inkRectangle>;
  private let m_trackPressed: Bool;
  private let m_trackRelease: Bool;
  private let m_gridReady: Bool;
  private let m_scrollTarget: Float;
  private let m_scrollPosition: Float;
  private let m_scrollAnimating: Bool;
  private let m_highlightedIndex: Int32;
  private let m_gridHeight: Float;
  private let m_firstRow: Int32;
  private let m_maxRow: Int32;
  private let m_appliedIndex: Int32;
  private let m_lastHovered: Int32;
  private let m_lastLabel: Int32;
  private let m_lastLabelFocused: Bool;
  private let m_scrollDelta: Int32;
  private let m_current: TweakDBID;
  private let m_closing: Bool;
  private let m_hidden: Bool;
  private let m_apply: Bool;
  private let m_invalidated: Bool;
  private let m_keyFocus: Int32;
  private let m_keyNav: Bool;
  private let m_input: Int32;
  private let m_captureRegistered: Bool;

  public func Setup(
    command: ref<SSPaletteCommand>,
    options: array<ref<SSVariantOption>>,
    position: Vector2,
    tileSize: Vector2,
    hostSize: Vector2,
    tabX: Float,
    screenAnchor: Vector2,
    screenTileHeight: Float,
    screenAnchorValid: Bool
  ) -> Void {
    this.m_command = command;
    this.m_atlasCache = new SSPaletteAtlasCache();
    this.m_origin = position;
    this.m_tabX = tabX;
    this.m_screenAnchor = screenAnchor;
    this.m_screenTileHeight = screenTileHeight;
    this.m_screenAnchorValid = screenAnchorValid;
    this.m_tileSize = tileSize;
    this.m_hostSize = hostSize;
    this.m_columns = (command.isAttachment ? 3 : 2);
    this.m_rows = 3;
    this.m_pageSize = this.m_columns * this.m_rows;
    this.m_cellWidth = (command.isAttachment ? 96.0 : 313.0);
    this.m_cellHeight = 98.0;
    ArrayClear(this.m_options);
    let option: ref<SSVariantOption>;
    let count = ArraySize(options);
    if SSPaletteItems.ValidCount(count, command.isAttachment) {
      for option in options {
        ArrayPush(this.m_options, option);
      }
    }
    if command.isAttachment {
      let scopes = SSRuntimeAttachmentSystem.Get();
      if IsDefined(scopes) {
        this.m_current = scopes.Variant(command.attachment);
      }
    } else {
      let weapons = SSRuntimeWeaponSystem.Get();
      if IsDefined(weapons) {
        this.m_current = weapons.Variant(command.weapon);
      }
    }
    this.m_keyFocus = 0;
    this.m_appliedIndex = -1;
    let i = 0;
    while i < ArraySize(this.m_options) {
      if this.m_options[i].record == this.m_current {
        this.m_keyFocus = i;
        this.m_appliedIndex = i;
        break;
      }
      i += 1;
    }
    this.m_lastHovered = -1;
    this.m_lastLabel = -2;
    this.m_highlightedIndex = -1;
    let totalRows = (ArraySize(this.m_options) + this.m_columns - 1) / this.m_columns;
    this.m_maxRow = totalRows - this.m_rows;
    if this.m_maxRow < 0 {
      this.m_maxRow = 0;
    }
    this.m_firstRow = this.m_keyFocus / this.m_columns - this.m_rows + 1;
    if this.m_firstRow < 0 {
      this.m_firstRow = 0;
    }
  }

  private func Limit(value: Float, low: Float, high: Float) -> Float {
    if value < low {
      return low;
    }
    if value > high {
      return high;
    }
    return value;
  }

  // Keep Codeware's working notification/input isolation, but omit the
  // fullscreen vignette and use a compact panel beside the exact tile.
  protected func CreateVignette() {
    // Restore a full-screen hit-test surface without visible dimming.
    let blocker = new inkCanvas();
    blocker.SetName(n"SSInputShield");
    blocker.SetAnchor(inkEAnchor.Fill);
    blocker.SetSize(this.GetRootCompoundWidget().GetSize());
    blocker.SetInteractive(true);
    blocker.Reparent(this.GetRootCompoundWidget());
  }

  protected func CreateContainer() {
    let root = this.GetRootCompoundWidget();
    // Codeware copies the native notification brackets geometry, including
    // its render scale. Never replace that scale with (1,1).
    let bounds = root.GetSize();
    let unit: Float = 1.0;
    let valid = bounds.X
      > 0.0
      && bounds.Y > 0.0
      && this.m_hostSize.X > 0.0
      && this.m_hostSize.Y > 0.0;
    let sx: Float = 1.0;
    let sy: Float = 1.0;
    if valid {
      sx = bounds.X / this.m_hostSize.X;
      sy = bounds.Y / this.m_hostSize.Y;
      // The equipped native item tile is 98px high at the reference UI.
      unit = this.Limit(this.m_tileSize.Y * sy / 98.0, 0.5, 4.0);
    }
    let visibleRows = (ArraySize(this.m_options) + this.m_columns - 1) / this.m_columns;
    if visibleRows > this.m_rows {
      visibleRows = this.m_rows;
    }
    this.m_gridHeight = Cast<Float>(visibleRows) * (this.m_cellHeight + 4.0) - 4.0;
    this.m_panelWidth = 23.0
      + Cast<Float>(this.m_columns) * (this.m_cellWidth + 4.0)
      - 4.0
      + (this.m_maxRow > 0 ? 17.0 : 7.0);
    this.m_bodyHeight = 6.0 + this.m_gridHeight + 12.0 + 18.0 + 14.0;
    this.m_panelHeight = this.m_bodyHeight;
    let panel = new inkCanvas();
    panel.SetName(n"SSContextPanel");
    panel.SetSize(Vector2(this.m_panelWidth, this.m_panelHeight));
    panel.SetAnchor(inkEAnchor.TopLeft);
    panel.SetAnchorPoint(Vector2(0.0, 0.0));
    panel.SetRenderTransformPivot(Vector2(0.0, 0.0));
    panel.SetScale(Vector2(unit, unit));
    panel.SetInteractive(true);
    this.m_container = panel;
    panel.Reparent(root);
    this.SetContainerWidget(panel);

    let width = this.m_panelWidth * unit;
    let height = this.m_panelHeight * unit;
    let x = this.m_tabX * sx;
    let y = this.m_origin.Y * sy - unit;
    let fits = valid
      && x >= 8.0 * unit
      && y >= 8.0 * unit
      && x + width <= bounds.X - 8.0 * unit
      && y + height <= bounds.Y - 8.0 * unit;
    this.m_modelUnit = unit;
    this.m_modelAnchor = Vector2(x, y);
    if fits {
      this.m_modelPanelPosition = Vector2(x, y);
      panel.SetTranslation(x, y);
    } else {
      this.m_modelPanelPosition = Vector2((bounds.X - width) * 0.5, (bounds.Y - height) * 0.5);
      panel.SetAnchor(inkEAnchor.Centered);
      panel.SetAnchorPoint(Vector2(0.5, 0.5));
      panel.SetRenderTransformPivot(Vector2(0.5, 0.5));
    }
    // Keep the first layout nearly transparent until native screen alignment
    // is measured. The input shield and root lifecycle are unchanged.
    this.m_panelAlpha = 0.001;
    panel.SetOpacity(this.m_panelAlpha);
    if !this.m_screenAnchorValid {
      this.m_alignStep = 3;
    }
  }

  private func RevealAligned() -> Void {
    this.m_alignStep = 3;
  }

  private func AlignScreen(dt: Float) -> Void {
    if this.m_alignStep >= 3 || !IsDefined(this.m_container) {
      return;
    }
    this.m_alignAge += dt;
    let root = this.GetRootCompoundWidget();
    if !IsDefined(root) {
      return;
    }
    let panelRect = GetScreenPosition(this.m_container);
    // A brand new widget can return its unpositioned default size.
    if panelRect.Right
      <= panelRect.Left
      || panelRect.Bottom <= panelRect.Top
      || panelRect.Left == 0.0 && panelRect.Top == 0.0 {
      if this.m_alignAge >= 0.12 {
        this.RevealAligned();
      }
      return;
    }
    let target = Vector2(
      Cast<Float>(Cast<Int32>(this.m_screenAnchor.X + 0.5)),
      Cast<Float>(Cast<Int32>(this.m_screenAnchor.Y + 0.5)) - 1.0
    );
    if this.m_alignStep == 1 {
      // Read back the placed panel once. Do not feed stale coordinates back
      // into a second translation or apply its scale a second time.
      this.RevealAligned();
      return;
    }
    // GlobalToLocal uses the supplied widget's PARENT draw transform.
    // Ask about the panel whose translation we are going to set, not the
    // notification root (which would return one coordinate space higher).
    let targetLocal = WidgetUtils.GlobalToLocal(this.m_container, target);
    let lower = WidgetUtils
      .GlobalToLocal(this.m_container, Vector2(target.X, target.Y + this.m_screenTileHeight));
    let drawnTop = WidgetUtils
      .GlobalToLocal(this.m_container, Vector2(panelRect.Left, panelRect.Top));
    let drawnBottom = WidgetUtils
      .GlobalToLocal(this.m_container, Vector2(panelRect.Right, panelRect.Bottom));
    let nativeUnit = (lower.Y - targetLocal.Y) / 98.0;
    let measuredW = drawnBottom.X - drawnTop.X;
    let measuredH = drawnBottom.Y - drawnTop.Y;
    let modelW = this.m_panelWidth * this.m_modelUnit;
    let modelH = this.m_panelHeight * this.m_modelUnit;
    // Verify that the native converter reproduces dimensions already known
    // in the panel's parent space. Separate Ink windows may not share pixels.
    if AbsF(measuredW - modelW)
      > modelW * 0.05
      || AbsF(measuredH - modelH) > modelH * 0.05 {
      this.RevealAligned();
      return;
    }
    if nativeUnit < this.m_modelUnit * 0.8 || nativeUnit > this.m_modelUnit * 1.2 {
      this.RevealAligned();
      return;
    }
    // Calibrate the parent origin with our known first layout; translate
    // only once even if the notification window has a separate offset.
    let position = Vector2(
      this.m_modelPanelPosition.X + targetLocal.X - drawnTop.X,
      this.m_modelPanelPosition.Y + targetLocal.Y - drawnTop.Y
    );
    let bounds = root.GetSize();
    let width = this.m_panelWidth * nativeUnit;
    let height = this.m_panelHeight * nativeUnit;
    if AbsF(position.X - this.m_modelAnchor.X)
      > 160.0 * this.m_modelUnit
      || AbsF(position.Y - this.m_modelAnchor.Y) > 160.0 * this.m_modelUnit {
      this.RevealAligned();
      return;
    }
    this.m_container.SetScale(Vector2(nativeUnit, nativeUnit));
    if position.X
      < 0.0
      || position.Y < 0.0
      || position.X + width > bounds.X
      || position.Y + height > bounds.Y {
      this.m_container.SetAnchor(inkEAnchor.Centered);
      this.m_container.SetAnchorPoint(Vector2(0.5, 0.5));
      this.m_container.SetRenderTransformPivot(Vector2(0.5, 0.5));
      this.m_container.SetTranslation(0.0, 0.0);
    } else {
      this.m_container.SetAnchor(inkEAnchor.TopLeft);
      this.m_container.SetAnchorPoint(Vector2(0.0, 0.0));
      this.m_container.SetRenderTransformPivot(Vector2(0.0, 0.0));
      this.m_container.SetTranslation(position.X, position.Y);
    }
    this.m_alignStep = 1;
  }

  private func PlaceWidget(widget: wref<inkWidget>, x: Float, y: Float, width: Float, height: Float) -> Void {
    widget.SetAnchor(inkEAnchor.TopLeft);
    widget.SetAnchorPoint(Vector2(0.0, 0.0));
    widget.SetSize(Vector2(width, height));
    widget.SetTranslation(x, y);
  }

  private func Text(label: String, size: Int32) -> ref<inkText> {
    let text = new inkText();
    text.SetFontFamily("base\\gameplay\\gui\\fonts\\raj\\raj.inkfontfamily");
    text.SetFontStyle(n"Medium");
    text.SetFontSize(size);
    text.SetText(label);
    text.SetInteractive(false);
    text.SetStyle(r"base\\gameplay\\gui\\common\\main_colors.inkstyle");
    text.Reparent(this.m_container);
    return text;
  }

  private func FooterButton(label: String, callback: CName, x: Float, width: Float) -> ref<SSContextFooter> {
    let button = SSContextFooter.Build(label);
    button.RegisterToCallback(n"OnBtnClick", this, callback);
    button.Reparent(this.m_container, this.GetGameController());
    this
      .PlaceWidget(button.GetRootWidget(), x, 6.0 + this.m_gridHeight + 12.0, width, 18.0);
    return button;
  }

  private func DrawWindow() -> Void {
    let service = SSPaletteService.Get();
    if IsDefined(service) {
      this.m_chromeCacheable = service.ShapeResourceReady();
      this.m_chrome = service.AcquireChrome(this.m_panelWidth, this.m_bodyHeight);
    }
    if IsDefined(this.m_chrome) {
      this.m_chromeReused = true;
      this.m_chrome.Reparent(this.m_container);
      return;
    }
    this.m_chrome = new inkCanvas();
    this.m_chrome.SetName(n"SSPaletteChrome");
    this.m_chrome.SetSize(Vector2(this.m_panelWidth, this.m_bodyHeight));
    this.m_chrome.SetAnchor(inkEAnchor.TopLeft);
    this.m_chrome.SetAnchorPoint(Vector2(0.0, 0.0));
    this.m_chrome.SetInteractive(false);
    this.m_chrome.Reparent(this.m_container);
    let edge = new HDRColor(0.941176, 0.298039, 0.27451, 1.0);
    let fill = new HDRColor(0.058824, 0.054902, 0.086275, 1.0);
    SSPaletteShapes
      .Window(this.m_chrome, this.m_panelWidth, this.m_bodyHeight, edge, fill);
  }

  // Only decorative Ink widgets survive. No cell/controller/input callbacks
  // or notification state may be cached across modal sessions.
  private func ReleaseChrome() -> Void {
    if !IsDefined(this.m_chrome) {
      return;
    }
    let parent = this.m_chrome.GetParentWidget() as inkCompoundWidget;
    if IsDefined(parent) {
      parent.RemoveChild(this.m_chrome);
    }
    let service = SSPaletteService.Get();
    if IsDefined(service) && this.m_chromeCacheable && this.m_chromeVisible {
      service.ReturnChrome(this.m_chrome, this.m_panelWidth, this.m_bodyHeight);
    }
    this.m_chrome = null;
  }

  // A native clipped viewport with one persistent content canvas. Native
  // slider/controller own pointer capture and drag; no script hover zones.
  private func CreateGrid() -> Void {
    let gridWidth = Cast<Float>(this.m_columns) * (this.m_cellWidth + 4.0) - 4.0;
    this.m_viewport = new inkCanvas();
    this.m_viewport.SetName(n"SSFinishViewport");
    this.m_viewport.SetInteractive(true);
    this.m_viewport.Reparent(this.m_container);
    this
      .PlaceWidget(this.m_viewport, 23.0, 6.0, this.m_panelWidth - 23.0, this.m_gridHeight);

    let area = new inkScrollArea();
    area.SetName(n"SSFinishClip");
    area.fitToContentDirection = inkFitToContentDirection.Horizontal;
    area.useInternalMask = true;
    area.SetConstrainContentPosition(true);
    area.Reparent(this.m_viewport);
    this.PlaceWidget(area, 0.0, 0.0, gridWidth, this.m_gridHeight);

    this.m_scrollBody = new inkCanvas();
    this.m_scrollBody.SetName(n"SSFinishCanvas");
    this.m_scrollBody.SetFitToContent(false);
    this.m_scrollBody.Reparent(area);
    let totalRows = (ArraySize(this.m_options) + this.m_columns - 1) / this.m_columns;
    this
      .PlaceWidget(
        this.m_scrollBody,
        0.0,
        0.0,
        gridWidth,
        Cast<Float>(totalRows) * (this.m_cellHeight + 4.0) - 4.0
      );

    if this.m_maxRow <= 0 {
      return;
    }
    this.m_track = new inkCanvas();
    this.m_track.SetName(n"SSFinishScrollbar");
    this.m_track.SetInteractive(false);
    this.m_track.Reparent(this.m_viewport);
    this
      .PlaceWidget(this.m_track, this.m_panelWidth - 32.0, 0.0, 4.0, this.m_gridHeight);
    let rail = new inkRectangle();
    rail.SetAnchor(inkEAnchor.Fill);
    rail.SetTintColor(new HDRColor(0.223529, 0.066667, 0.078431, 1.0));
    rail.SetInteractive(false);
    rail.Reparent(this.m_track);
    this.m_thumb = new inkRectangle();
    this.m_thumb.SetAnchor(inkEAnchor.TopFillHorizontaly);
    this.m_thumb.SetSize(Vector2(4.0, 40.0));
    this.m_thumb.SetTintColor(new HDRColor(1.0, 0.376471, 0.345098, 1.0));
    this.m_thumb.SetInteractive(false);
    this.m_thumb.Reparent(this.m_track);

    let slider = new inkSliderController();
    slider.slidingAreaRef = inkWidgetRef.Create(this.m_track);
    slider.handleRef = inkWidgetRef.Create(this.m_thumb);
    slider.direction = inkESliderDirection.Vertical;
    slider.autoSizeHandle = true;
    slider.minHandleSize = 14.0;
    slider.Setup(0, 1, 0, 0);
    this.m_track.AttachController(slider);
    this.m_scroll = new inkScrollController();
    this.m_scroll.ScrollArea = inkScrollAreaRef.Create(area);
    this.m_scroll.VerticalScrollBarRef = inkWidgetRef.Create(this.m_track);
    this.m_scroll.autoHideVertical = false;
    this.m_viewport.AttachController(this.m_scroll);
  }

  // Construct all options just once, before enabling interaction. Batching
  // at opening avoids a giant synchronous allocation for large catalogues.
  private func BuildNextCells() -> Void {
    if !IsDefined(this.m_scrollBody) {
      return;
    }
    let i = ArraySize(this.m_buttons);
    let stop = i + 6;
    let count = ArraySize(this.m_options);
    if stop > count {
      stop = count;
    }
    let cell: ref<SSPaletteCell>;
    let option: ref<SSVariantOption>;
    let id: TweakDBID;
    let current: Bool;
    let fallback: TweakDBID;
    let empty: TweakDBID;
    while i < stop {
      option = this.m_options[i];
      id = option.record;
      current = i == this.m_appliedIndex;
      cell = SSPaletteCell
        .Build(
          this.m_command.isAttachment,
          this.m_cellWidth,
          this.m_cellHeight,
          current,
          option.Source()
        );
      cell.RegisterToCallback(n"OnBtnClick", this, n"OnSSChoose");
      cell.Reparent(this.m_scrollBody, this.GetGameController());
      this
        .PlaceWidget(
          cell.GetRootWidget(),
          Cast<Float>(i % this.m_columns) * (this.m_cellWidth + 4.0),
          Cast<Float>(i / this.m_columns) * (this.m_cellHeight + 4.0),
          this.m_cellWidth,
          this.m_cellHeight
        );
      cell.GetRootWidget().SetInteractive(false);
      fallback = empty;
      if this.m_command.isAttachment {
        fallback = ItemID.GetTDBID(this.m_command.attachment);
      }
      cell.SetFinish(id, current, this.m_atlasCache, fallback);
      ArrayPush(this.m_buttons, cell);
      i += 1;
    }
  }

  private func FinishPreload() -> Void {
    if this.m_gridReady
      || !this.m_chromeVisible
      || ArraySize(this.m_buttons) != ArraySize(this.m_options) {
      return;
    }
    let cell: ref<SSPaletteCell>;
    // All cells are constructed once. Atlas readiness is independent of
    // layout and each thumbnail has its own readiness check and fade.
    if IsDefined(this.m_scroll) {
      this.m_scroll.UpdateScrollPositionFromScrollArea();
      this.m_scrollTarget = Cast<Float>(this.m_firstRow) / Cast<Float>(this.m_maxRow);
      this.m_scroll.SetScrollPosition(this.m_scrollTarget);
      this.m_scrollPosition = this.m_scrollTarget;
      this.m_track.SetInteractive(true);
      this.m_thumb.SetInteractive(true);
    }
    for cell in this.m_buttons {
      cell.GetRootWidget().SetInteractive(true);
    }
    this.m_gridReady = true;
  }

  protected cb func OnCreate() {
    super.OnCreate();
    this.DrawWindow();
    this.CreateGrid();
    this.m_skinLabel = this.Text("", 17);
    this
      .m_skinLabel
      .SetStyle(r"base\\gameplay\\gui\\common\\main_colors.inkstyle");
    this.m_skinLabel.SetHorizontalAlignment(textHorizontalAlignment.Left);
    this.m_skinLabel.SetVerticalAlignment(textVerticalAlignment.Center);
    this.m_skinLabel.SetOverflowPolicy(textOverflowPolicy.DotsEnd);
    this
      .PlaceWidget(
        this.m_skinLabel,
        32.0,
        6.0 + this.m_gridHeight + 12.0,
        this.m_panelWidth - 142.0,
        18.0
      );
    this.FooterButton("Close", n"OnSSClose", this.m_panelWidth - 104.0, 70.0);
  }

  // The layered chrome stays opaque when visible. Only the independent
  // thumbnails fade; the native input shield retains its lifecycle.
  protected cb func OnShow() {
    this.GetRootWidget().SetOpacity(1.0);
    this.m_showPending = true;
  }

  // Codeware calls OnHide from Detach. Our content is already transparent.
  // Finish the notification on the following update, outside that call stack.
  protected cb func OnHide() {
    if IsDefined(this.m_container) {
      this.m_container.SetOpacity(0.0);
    }
    this.GetRootWidget().SetOpacity(0.0);
    this.m_hidePending = true;
  }

  private func IsCellVisible(index: Int32) -> Bool {
    let offset = this.m_scrollPosition * Cast<Float>(this.m_maxRow) * (this.m_cellHeight + 4.0);
    let top = Cast<Float>(index / this.m_columns) * (this.m_cellHeight + 4.0);
    return top + this.m_cellHeight > offset && top < offset + this.m_gridHeight;
  }

  public func IconDiagnostics() -> String {
    let report = "Picker thumbnail dimensions (visible cells, local units)";
    let i = 0;
    while i < ArraySize(this.m_buttons) && i < ArraySize(this.m_options) {
      if this.IsCellVisible(i) {
        report
          += "\n"
            + ToString(i)
            + " | "
            + this.m_options[i].label
            + " | "
            + this.m_options[i].id
            + " | "
            + this.m_buttons[i].IconDiagnostics();
      }
      i += 1;
    }
    return report;
  }

  private func RefreshFocus() -> Void {
    if !IsDefined(this.m_skinLabel) {
      return;
    }
    let hovered = -1;
    let i = 0;
    while i < ArraySize(this.m_buttons) {
      if this.m_gridReady && this.IsCellVisible(i) && this.m_buttons[i].IsHovered() {
        hovered = i;
      }
      i += 1;
    }
    if hovered != this.m_lastHovered {
      this.m_lastHovered = hovered;
      if hovered >= 0 && !this.m_scrollAnimating {
        this.m_keyNav = false;
        this.m_keyFocus = hovered;
      }
    }
    let focused = this.m_keyNav ? this.m_keyFocus : hovered;
    if focused != this.m_highlightedIndex {
      if this.m_highlightedIndex
        >= 0
        && this.m_highlightedIndex < ArraySize(this.m_buttons) {
        this.m_buttons[this.m_highlightedIndex].SetKeyFocus(false);
      }
      if focused >= 0 && focused < ArraySize(this.m_buttons) {
        this.m_buttons[focused].SetKeyFocus(true);
      }
      this.m_highlightedIndex = focused;
    }
    let index = focused >= 0 ? focused : this.m_appliedIndex;
    let red = focused >= 0 && index != this.m_appliedIndex;
    if index != this.m_lastLabel || !Equals(red, this.m_lastLabelFocused) {
      this.m_lastLabel = index;
      this.m_lastLabelFocused = red;
      if index >= 0 && index < ArraySize(this.m_options) {
        this.m_skinLabel.SetText(this.m_options[index].label);
      } else {
        this.m_skinLabel.SetText("Original appearance");
      }
      this
        .m_skinLabel
        .SetTintColor(
          red ? new HDRColor(0.835294, 0.27451, 0.243137, 1.0) : new HDRColor(0.333333, 0.862745, 0.898039, 1.0)
        );
    }
  }

  private func ScrollTo(row: Int32, keyboard: Bool) -> Void {
    if !IsDefined(this.m_scroll) || this.m_maxRow <= 0 {
      return;
    }
    if row < 0 {
      row = 0;
    }
    if row > this.m_maxRow {
      row = this.m_maxRow;
    }
    this.m_firstRow = row;
    this.m_scrollTarget = Cast<Float>(row) / Cast<Float>(this.m_maxRow);
    this.m_scrollAnimating = true;
    if !keyboard {
      this.m_keyNav = false;
      let first = row * this.m_columns;
      if this.m_keyFocus < first {
        this.m_keyFocus = first;
      }
      if this.m_keyFocus >= first + this.m_pageSize {
        this.m_keyFocus = first + this.m_pageSize - 1;
      }
    }
  }

  // Native drag can change the normalized scroll position at any time.
  // Read that position instead of competing with the slider's input.
  private func TickScroll(dt: Float) -> Void {
    if !this.m_gridReady || !IsDefined(this.m_scroll) {
      return;
    }
    let nativePosition = this.Limit(this.m_scroll.GetScrollPosition(), 0.0, 1.0);
    if this.m_trackPressed || AbsF(nativePosition - this.m_scrollPosition) > 0.005 {
      this.m_scrollPosition = nativePosition;
      this.m_scrollTarget = nativePosition;
      this.m_scrollAnimating = false;
      this.m_firstRow = Cast<Int32>(nativePosition * Cast<Float>(this.m_maxRow) + 0.5);
      this.m_keyNav = false;
    }
    if this.m_scrollAnimating {
      let remaining = this.m_scrollTarget - this.m_scrollPosition;
      let blend = this.Limit(dt * 18.0, 0.0, 1.0);
      if AbsF(remaining) < 0.002 {
        this.m_scrollPosition = this.m_scrollTarget;
        this.m_scrollAnimating = false;
      } else {
        this.m_scrollPosition += remaining * blend;
      }
      this.m_scroll.SetScrollPosition(this.m_scrollPosition);
    }
  }

  // Register only while this popup exists, before native inventory dispatch.
  // Never construct, destroy or redraw widgets in the input callbacks.
  protected cb func OnAttach() {
    let service = SSPaletteService.Get();
    if IsDefined(service) {
      service.ObserveNativeLayer(this.GetGameController(), this.GetRootWidget());
    }

    super.OnAttach();
    if !this.m_captureRegistered {
      this
        .RegisterToGlobalInputCallback(n"OnPreOnPress", this, n"OnSSPrePress");
      this
        .RegisterToGlobalInputCallback(n"OnPreOnRelease", this, n"OnSSPreRelease");
      this
        .RegisterToGlobalInputCallback(n"OnPreOnHold", this, n"OnSSPreRepeat");
      this
        .RegisterToGlobalInputCallback(n"OnPreOnRepeat", this, n"OnSSPreRepeat");
      this.RegisterToGlobalInputCallback(n"OnPreOnAxis", this, n"OnSSWheel");
      this
        .RegisterToGlobalInputCallback(n"OnPreOnRelative", this, n"OnSSWheel");
      this.m_captureRegistered = true;
    }
    if this.m_closing || this.m_invalidated {
      this.TrySendClose();
    }
  }

  private func UnregisterCapture() -> Void {
    if !this.m_captureRegistered {
      return;
    }
    this.m_captureRegistered = false;
    if IsDefined(this.GetGameController()) {
      this
        .UnregisterFromGlobalInputCallback(n"OnPreOnAxis", this, n"OnSSWheel");
      this
        .UnregisterFromGlobalInputCallback(n"OnPreOnRelative", this, n"OnSSWheel");
      this
        .UnregisterFromGlobalInputCallback(n"OnPreOnPress", this, n"OnSSPrePress");
      this
        .UnregisterFromGlobalInputCallback(n"OnPreOnRelease", this, n"OnSSPreRelease");
      this
        .UnregisterFromGlobalInputCallback(n"OnPreOnHold", this, n"OnSSPreRepeat");
      this
        .UnregisterFromGlobalInputCallback(n"OnPreOnRepeat", this, n"OnSSPreRepeat");
    }
  }

  private func InputAction(evt: ref<inkPointerEvent>) -> Int32 {
    if !IsDefined(evt) || evt.IsAction(n"click") || evt.IsAction(n"mouse_left") {
      return 0;
    }
    let direction = SSPaletteInput.Direction(evt);
    if direction > 0 {
      return direction;
    }
    if evt.IsAction(n"proceed")
      || evt.IsAction(n"select")
      || evt.IsAction(n"proceed_popup")
      || evt.IsAction(n"UI_Apply")
      || evt.IsAction(n"one_click_confirm") {
      return 5;
    }
    if evt.IsAction(n"cancel")
      || evt.IsAction(n"back")
      || evt.IsAction(n"cancel_popup")
      || evt.IsAction(n"UI_Cancel") {
      return 6;
    }
    return 0;
  }

  // phase: 1 = initial press, 2 = release, 3 = hold/repeat.
  public func Capture(evt: ref<inkPointerEvent>, phase: Int32) -> Bool {
    if !IsDefined(evt) || this.m_invalidated || !this.m_closing && !this.IsTopPopup() {
      return false;
    }
    let wheel = SSPaletteInput.Wheel(evt);
    if wheel != 0 {
      this.NoteInputActivity();
      if phase == 1 && !this.m_closing {
        this.m_scrollDelta = wheel;
      }
      evt.Consume();
      evt.Handle();
      return true;
    }
    let action = this.InputAction(evt);
    if action == 0 {
      return false;
    }
    this.NoteInputActivity();
    if action >= 5 {
      if phase == 1 {
        this.m_closeButtonHeld = true;
      }
      if phase == 2 {
        this.m_closeButtonHeld = false;
      }
    }
    if phase == 1 && !this.m_closing && !evt.IsConsumed() {
      this.m_input = action;
    }
    evt.Consume();
    evt.Handle();
    return true;
  }

  protected cb func OnSSPrePress(evt: ref<inkPointerEvent>) -> Bool {
    if evt.IsAction(n"click") || evt.IsAction(n"mouse_left") {
      this.m_trackRelease = false;
      this.m_trackPressed = this.m_trackPressed
        || IsDefined(this.m_track)
          && SSPaletteUI.Contains(this.m_track, evt.GetTarget());
    }
    return this.Capture(evt, 1);
  }

  protected cb func OnSSPreRelease(evt: ref<inkPointerEvent>) -> Bool {
    if this.m_trackPressed && (evt.IsAction(n"click") || evt.IsAction(n"mouse_left")) {
      this.m_trackPressed = false;
      this.m_trackRelease = true;
    }
    return this.Capture(evt, 2);
  }

  protected cb func OnSSPreRepeat(evt: ref<inkPointerEvent>) -> Bool {
    return this.Capture(evt, 3);
  }

  protected cb func OnSSWheel(evt: ref<inkPointerEvent>) -> Bool {
    if this.m_invalidated || !this.IsTopPopup() {
      return false;
    }
    let wheel = SSPaletteInput.Wheel(evt);
    if wheel == 0 {
      return false;
    }
    this.NoteInputActivity();
    if !this.m_closing {
      this.m_scrollDelta = wheel;
    }
    evt.Consume();
    evt.Handle();
    return true;
  }

  protected cb func OnGlobalReleaseInput(evt: ref<inkPointerEvent>) -> Bool {
    // Slider owns its complete press/release sequence, even if the pointer
    // leaves the narrow track before release.
    if (this.m_trackPressed || this.m_trackRelease)
      && (evt.IsAction(n"click") || evt.IsAction(n"mouse_left")) {
      this.m_trackPressed = false;
      this.m_trackRelease = false;
      return false;
    }
    if this.Capture(evt, 2) {
      return true;
    }
    if !this.m_closing
      && !this.m_invalidated
      && this.IsTopPopup()
      && !evt.IsHandled()
      && (evt.IsAction(n"click") || evt.IsAction(n"mouse_left"))
      && !SSPaletteUI.Contains(this.m_container, evt.GetTarget()) {
      this.m_input = 6;
      evt.Consume();
      evt.Handle();
      return true;
    }
    return super.OnGlobalReleaseInput(evt);
  }

  public func QueueRawKey(key: EInputKey) -> Void {
    if this.m_closing
      || this.m_invalidated
      || !IsDefined(this.GetRootWidget())
      || !this.IsTopPopup() {
      return;
    }
    if Equals(key, EInputKey.IK_MouseWheelUp) {
      this.m_scrollDelta = -1;
      return;
    }
    if Equals(key, EInputKey.IK_MouseWheelDown) {
      this.m_scrollDelta = 1;
      return;
    }
    if Equals(key, EInputKey.IK_Left) {
      this.m_input = 1;
    }
    if Equals(key, EInputKey.IK_Right) {
      this.m_input = 2;
    }
    if Equals(key, EInputKey.IK_Up) {
      this.m_input = 3;
    }
    if Equals(key, EInputKey.IK_Down) {
      this.m_input = 4;
    }
    if Equals(key, EInputKey.IK_Enter) {
      this.m_input = 5;
    }
    if SSPaletteInput.IsResetKey(key) {
      this.m_input = 7;
    }
    if Equals(key, EInputKey.IK_C) || Equals(key, EInputKey.IK_Escape) {
      this.m_input = 6;
    }
  }

  public func IsClosing() -> Bool {
    return this.m_closing || this.m_input == 6 || this.m_input == 7;
  }

  public func NoteInputActivity() -> Void {
    if this.m_closing {
      this.m_closeQuietAge = 0.0;
    }
  }

  private func FinishOrphan() -> Void {
    this.m_orphaned = false;
    this.m_hidden = true;
    this.m_apply = false;
    this.m_chrome = null;
    ArrayClear(this.m_buttons);
    this.m_atlasCache = null;
    let service = SSPaletteService.Get();

    // Only the token owned by this exact popup may be released, once.
    if IsDefined(this.m_notificationToken)
      && IsDefined(service)
      && service.NativeOwnTokenMayRemain() {
      super.OnHidden();
    } else {
      this.ResetGameController();
      this.ResetRootWidget();
    }

    if IsDefined(service) {
      service.ClearPopup(this);
    }
  }

  public func TickInput(dt: Float) -> Void {
    if this.m_orphaned {
      this.FinishOrphan();
      return;
    }
    // Native notification callbacks are completed once, outside OnAttach /
    // OnDetach; this also handles closing during the initial reveal.
    if this.m_showPending {
      this.m_showPending = false;

      super.OnShowFinish(null);
    }
    if this.m_hidePending {
      this.m_hidePending = false;

      super.OnHideFinish(null);
      return;
    }
    if this.m_closing {
      this.m_input = 0;
      this.m_scrollDelta = 0;
      this.m_closeAge += dt;
      this.m_closeQuietAge += dt;
      if IsDefined(this.m_container) && this.m_panelAlpha != 0.0 {
        this.m_panelAlpha = 0.0;
        this.m_container.SetOpacity(0.0);
      }
      this.TrySendClose();
      return;
    }
    if !this.m_invalidated && IsDefined(this.m_scrollBody) {
      this.AlignScreen(dt);
      this.m_chromeAge += dt;
      // Cached shapes can still need a new draw pass after reparenting.
      // Fading nested red backing and dark inset separately can also expose
      // the backing. Test a fully assembled, opaque reveal for both paths.
      let warmup = this.m_chromeReused ? 0.04 : 0.1;
      if !this.m_chromeVisible
        && this.m_alignStep >= 3
        && this.m_chromeAge >= warmup {
        this.m_chromeVisible = true;
      }
      if !this.m_gridReady {
        this.BuildNextCells();
      }
      let cell: ref<SSPaletteCell>;
      for cell in this.m_buttons {
        cell.TickIcon(dt);
      }
      this.FinishPreload();
      if this.m_gridReady {
        if this.m_panelAlpha < 1.0 {
          this.m_panelAlpha = 1.0;
          this.m_container.SetOpacity(1.0);
        }
        this.TickScroll(dt);
        if this.m_scrollDelta != 0 {
          this.ScrollTo(this.m_firstRow + this.m_scrollDelta, false);
          if this.m_input == 3 || this.m_input == 4 {
            this.m_input = 0;
          }
        }
      }
      this.m_scrollDelta = 0;
      this.RefreshFocus();
    }
    let action = this.m_input;
    this.m_input = 0;
    if action
      == 0
      || this.m_invalidated
      || !IsDefined(this.GetRootWidget())
      || !this.IsTopPopup() {
      return;
    }
    if action == 6 {
      this.Close();
      return;
    }
    if action == 7 {
      this.m_command.target = "original";
      this.m_apply = true;
      this.Close();
      return;
    }
    if !this.m_gridReady {
      return;
    }
    let count = ArraySize(this.m_options);
    if count <= 0 {
      return;
    }
    let start = this.m_firstRow * this.m_columns;
    if !this.m_keyNav
      && this.m_lastHovered < 0
      && (this.m_keyFocus < start || this.m_keyFocus >= start + this.m_pageSize) {
      this.m_keyFocus = start;
    }
    if action == 5 {
      if !this.m_keyNav && this.m_lastHovered >= 0 {
        this.m_keyFocus = this.m_lastHovered;
      }
      if !this.m_keyNav && this.m_lastHovered < 0 {
        if this.m_appliedIndex
          < start
          || this.m_appliedIndex >= start + this.m_pageSize {
          this.m_keyFocus = start;
          this.m_keyNav = true;
          this.RefreshFocus();
          return;
        }
        this.m_keyFocus = this.m_appliedIndex;
      }
      if this.m_keyFocus >= 0 && this.m_keyFocus < count {
        this.m_command.target = this.m_options[this.m_keyFocus].id;
        this.m_apply = true;
        this.Close();
      }
      return;
    }
    if action == 1 {
      this.m_keyFocus -= 1;
    }
    if action == 2 {
      this.m_keyFocus += 1;
    }
    if action == 3 {
      this.m_keyFocus -= this.m_columns;
    }
    if action == 4 {
      this.m_keyFocus += this.m_columns;
    }
    if this.m_keyFocus < 0 {
      this.m_keyFocus = 0;
    }
    if this.m_keyFocus >= count {
      this.m_keyFocus = count - 1;
    }
    this.m_keyNav = true;
    let focusRow = this.m_keyFocus / this.m_columns;
    if focusRow < this.m_firstRow {
      this.ScrollTo(focusRow, true);
      this.RefreshFocus();
    } else {
      if focusRow >= this.m_firstRow + this.m_rows {
        this.ScrollTo(focusRow - this.m_rows + 1, true);
        this.RefreshFocus();
      } else {
        this.RefreshFocus();
      }
    }
  }

  protected cb func OnSSClose(widget: wref<inkWidget>) {
    this.Close();
  }

  protected cb func OnSSChoose(widget: wref<inkWidget>) {
    if this.m_closing || this.m_invalidated || !this.m_gridReady {
      return;
    }
    let i: Int32 = 0;
    let index: Int32;
    let current: wref<inkWidget>;
    while i < ArraySize(this.m_buttons) {
      current = widget;
      let depth = 0;
      while IsDefined(current) && depth < 64 {
        if Equals(current, this.m_buttons[i].GetRootWidget()) {
          index = i;
          if index < ArraySize(this.m_options) && this.IsCellVisible(index) {
            this.m_command.target = this.m_options[index].id;
            this.m_apply = true;
            this.Close();
          }
          return;
        }
        current = current.GetParentWidget();
        depth += 1;
      }
      i += 1;
    }
  }

  public func Invalidate() -> Void {
    this.m_apply = false;
    this.m_invalidated = true;
    this.m_input = 0;
  }

  public func Cancel() -> Void {
    this.m_apply = false;
    this.m_invalidated = true;
    this.Close();
    this.TrySendClose();
  }

  private func TrySendClose() -> Void {
    if this.m_closeSent || this.m_showPending || !IsDefined(this.GetRootWidget()) {
      return;
    }
    let service = SSPaletteService.Get();
    let held = this.m_closeButtonHeld || IsDefined(service) && service.HasClosingKeyHeld();
    // Wait until the panel is transparent and the modal input stream has
    // settled. Never let a missing release keep the native modal forever.
    if !this.m_invalidated
      && (this.m_closeAge
        < 0.06
        || this.m_panelAlpha > 0.0
        || (held || this.m_closeQuietAge < 0.1) && this.m_closeAge < 0.75) {
      return;
    }
    this.m_closeSent = true;

    super.Close();
  }

  public func Close() {
    if this.m_closing {
      return;
    }
    this.m_closing = true;

    this.m_closeAge = 0.0;
    this.m_closeQuietAge = 0.0;
    this.m_input = 0;
  }

  protected cb func OnHidden() {
    if this.m_hidden {
      return;
    }
    this.m_hidden = true;

    this.UnregisterCapture();
    this.ReleaseChrome();
    super.OnHidden();

    // Drop the complete preloaded list only after notification teardown.
    ArrayClear(this.m_buttons);
    this.m_atlasCache = null;
    this.m_scroll = null;
    this.m_scrollBody = null;
    this.m_viewport = null;
    this.m_track = null;
    this.m_thumb = null;
    let service = SSPaletteService.Get();
    if IsDefined(service) {
      if this.m_apply && !this.m_invalidated {
        service.Queue(this.m_command);
      }
      service.ClearPopup(this);
    }
  }

  protected cb func OnUninitialize() -> Bool {
    // Cancelled popups never enqueue an application.
    this.UnregisterCapture();
    let service = SSPaletteService.Get();

    if !this.m_hidden && IsDefined(service) {
      this.m_orphaned = true;
      service.MarkOrphan(this);
    }
    super.OnUninitialize();
    return true;
  }
}

