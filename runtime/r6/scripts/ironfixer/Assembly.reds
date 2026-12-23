
// Passive component operations. The caller supplies all data and resource
// tokens; no equipped item, preference, handler or resource is retained.
public abstract class IronFixerAssembly {
  public static func RecipeRejection(mesh: ref<entSkinnedMeshComponent>, hash: Uint64, appHash: Uint64) -> String {
    if !IsDefined(mesh) {
      return "mesh undefined";
    }
    if hash == Cast<Uint64>(0u) {
      return "mesh resource hash zero";
    }
    if appHash == Cast<Uint64>(0u) {
      return "appearance resource hash zero";
    }
    if CRUIDToHash(mesh.id) == Cast<Uint64>(0u) {
      return "component CRUID zero";
    }
    if !mesh.isEnabled {
      return "component disabled";
    }
    if !Equals(mesh.LODMode, entMeshComponentLODMode.Appearance)
      && !Equals(mesh.LODMode, entMeshComponentLODMode.AlwaysVisible) {
      return "unsupported LODMode (not Appearance or AlwaysVisible)";
    }
    let skin = mesh.skinning as entSkinningBinding;
    let parent = mesh.parentTransform as entHardTransformBinding;
    if IsDefined(mesh.skinning) && !IsDefined(skin) {
      return "unsupported skinning binding type";
    }
    if !IsDefined(parent) {
      return "parent binding missing or wrong type";
    }
    if IsDefined(skin) && !skin.enabled {
      return "skinning binding disabled";
    }
    if !parent.enabled {
      return "parent binding disabled";
    }
    if !Equals(parent.slotName, n"None") && !Equals(parent.slotName, n"") {
      return "parent slot: " + NameToString(parent.slotName);
    }
    let baseline = new entSkinnedMeshComponent();
    if !Equals(mesh.localTransform, baseline.localTransform) {
      return "non-default local transform";
    }
    return "";
  }

  public static func CapturePrototype(mesh: ref<entSkinnedMeshComponent>) -> ref<entSkinnedMeshComponent> {
    if !IsDefined(mesh) {
      return null;
    }
    return mesh.Clone() as entSkinnedMeshComponent;
  }

  // The caller has already checked token readiness and recipe eligibility.
  // Build independent bindings for each extraction request.
  public static func BuildComponent(
    componentName: CName,
    componentHash: Uint64,
    meshHash: Uint64,
    appearanceName: CName,
    meshLook: CName,
    chunkMask: Uint64,
    alwaysVisible: Bool,
    skinBind: CName,
    parentBind: CName,
    meshToken: ref<ResourceToken>,
    appearanceToken: ref<ResourceToken>
  ) -> ref<entSkinnedMeshComponent> {
    let mesh = new entSkinnedMeshComponent();
    mesh.name = componentName;
    mesh.id = ToCRUID(componentHash);
    mesh.mesh *= ResRef.FromHash(meshHash);
    mesh.meshResource = meshToken.GetResource() as CMesh;
    mesh.appearancePath = appearanceToken.GetPath();
    mesh.appearanceName = appearanceName;
    mesh.meshAppearance = meshLook;
    mesh.chunkMask = chunkMask;
    mesh.LODMode = (alwaysVisible ? entMeshComponentLODMode.AlwaysVisible : entMeshComponentLODMode.Appearance);
    mesh.isEnabled = false;
    // A rigid child can be a skinned mesh component with no skinning object.
    if !Equals(skinBind, n"") && !Equals(skinBind, n"None") {
      let skin = new entSkinningBinding();
      skin.bindName = skinBind;
      skin.enabled = true;
      mesh.skinning = skin;
    }
    let parent = new entHardTransformBinding();
    parent.bindName = parentBind;
    parent.enabled = true;
    mesh.parentTransform = parent;
    return mesh;
  }

  // Called only inside the caller's authorized reassembly callback. Keep
  // the existing duplicate-name check and per-prototype outcome text.
  public static func AddPrototypes(
    weapon: ref<WeaponObject>,
    components: array<ref<IComponent>>,
    templates: array<ref<entSkinnedMeshComponent>>,
    line: String
  ) -> String {
    let prototype: ref<entSkinnedMeshComponent>;
    let component: ref<IComponent>;
    for prototype in templates {
      let present = false;
      for component in components {
        if IsDefined(component) && Equals(component.GetName(), prototype.GetName()) {
          present = true;
          break;
        }
      }
      if !present {
        let mesh = prototype.Clone() as entSkinnedMeshComponent;
        if IsDefined(mesh) {
          weapon.AddComponent(mesh);
          line += " | added " + NameToString(mesh.GetName());
        } else {
          line += " | clone failed";
        }
      } else {
        line += " | already present " + NameToString(prototype.GetName());
      }
    }
    return line;
  }
}

