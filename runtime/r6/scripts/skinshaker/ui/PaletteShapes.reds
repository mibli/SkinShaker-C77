
// Shared rectangles and the SKIN tab shape presets.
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
  public static func Prepare() -> ref<ResourceToken> {
    let depot = GameInstance.GetResourceDepot();
    if !IsDefined(depot) {
      return null;
    }
    let path = SSPaletteShapes.Path();
    if !depot.ResourceExists(path) {
      let resource = new inkShapeCollectionResource();
      let presets: array<inkShapePreset>;
      // SKIN tabs use host-layout units. Integer heights are cached so
      // resizing a settled tab only changes the named preset, not resources.
      let tabHeight = 64;
      while tabHeight <= 150 {
        let th = Cast<Float>(tabHeight);
        SSPaletteShapes.AddBevel(presets, 42.0, th, 0.0, 20.0);
        SSPaletteShapes.AddBevel(presets, 38.0, th - 4.0, 0.0, 18.828426);
        tabHeight += 1;
      }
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
}
