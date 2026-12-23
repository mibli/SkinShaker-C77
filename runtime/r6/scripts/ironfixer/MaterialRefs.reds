
// CET cannot reliably assign CMesh.externalMaterials (array:raRef:IMaterial).
// Keep only typed reference operations here; the caller owns material loading,
// private entry/appearance names, tokens, and visual reconciliation.
public class IronFixerMaterialRefs extends IScriptable {
  // Construct an exact resource hash from Lua-safe 32-bit limbs.
  public static func HashParts(high: Uint32, low: Uint32) -> Uint64 {
    return Cast<Uint64>(high) * 4294967296ul + Cast<Uint64>(low);
  }

  // Resolve a depot path without crossing the Lua numeric boundary.
  public static func HashPath(path: String) -> Uint64 {
    return ResRef.GetHash(ResRef.FromString(path));
  }

  public static func Count(mesh: ref<CMesh>) -> Int32 {
    if !IsDefined(mesh) {
      return -1;
    }
    return ArraySize(mesh.externalMaterials);
  }

  public static func HashAt(mesh: ref<CMesh>, index: Int32) -> Uint64 {
    let reference: ResourceAsyncRef;
    if !IsDefined(mesh) || index < 0 || index >= ArraySize(mesh.externalMaterials) {
      return 0ul;
    }
    reference = mesh.externalMaterials[index];
    return ResourceAsyncRef.GetHash(reference);
  }

  // Zero-based index into the native array; -1 means rejected. Never replace
  // a reference or remove an entry, as material indices may already use it.
  // Caller must supply a verified material resource path (not a mesh path).
  public static func Ensure(mesh: ref<CMesh>, path: ResRef) -> Int32 {
    let reference: ResourceAsyncRef;
    let hash: Uint64 = ResRef.GetHash(path);
    let count: Int32 = IronFixerMaterialRefs.Count(mesh);
    let i: Int32 = 0;
    if hash == 0ul || count < 0 {
      return -1;
    }
    while i < count {
      if IronFixerMaterialRefs.HashAt(mesh, i) == hash {
        if i > 65535 {
          return -1;
        }
        return i;
      }
      i += 1;
    }
    if count > 65535 {
      return -1;
    }
    ResourceAsyncRef.SetPath(reference, path);
    if ResourceAsyncRef.GetHash(reference) != hash {
      return -1;
    }
    ArrayPush(mesh.externalMaterials, reference);
    if IronFixerMaterialRefs.Count(mesh)
      != count + 1
      || IronFixerMaterialRefs.HashAt(mesh, count) != hash {
      return -1;
    }
    return count;
  }
}

