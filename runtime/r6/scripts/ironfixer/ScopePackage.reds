module IronFixer

// [Temporary] AXL6. Identify one scope provider from the mounted component stamp.
// [Verified update] Returns false if the anchor is missing, ambiguous or unstamped.
public func MountedScope(weapon: ref<WeaponObject>, out path: ResRef, out finish: CName) -> Bool {
  let found = false;

  for component in weapon.GetComponents() {
    if IsDefined(component) && Equals(component.GetName(), n"Scope") {
      if found {
        return false;
      }

      path = component.appearancePath;
      finish = component.appearanceName;
      found = true;
    }
  }

  return found && ResRef.GetHash(path) != 0ul && NotEquals(finish, n"None");
}

// [Temporary] [Verified update] Select a unique definition in an already loaded provider.
public func UniqueDefinition(provider: ref<appearanceAppearanceResource>, name: CName) -> ref<appearanceAppearanceDefinition> {
  let match: ref<appearanceAppearanceDefinition>;

  for entry in provider.appearances {
    if IsDefined(entry) && Equals(entry.name, name) {
      if IsDefined(match) {
        return null;
      }

      match = entry;
    }
  }

  return match;
}

// [Temporary] AXL6. Decode fresh components only. Never serialize attached live objects.
public class ScopePackage extends IScriptable {
  private let body: ref<EntityPackageLoader>;
  private let scope: ref<EntityPackageLoader>;
  private let attachment: ref<PackageBuffer>;
  private let source: ref<PackageBuffer>;

  // [Temporary] Compare array lengths and defined handles separately on both public views.
  private func Inspect(loader: ref<EntityPackageLoader>, label: String, out report: String) -> array<ref<IComponent>> {
    let bulk = loader.GetComponents();
    let entries: array<ref<IComponent>>;
    let total = loader.GetNumObjects();
    let bulkDefined = 0;
    let objects = 0;
    let missing = "";
    let index = 0;

    while index < ArraySize(bulk) {
      if IsDefined(bulk[index]) {
        bulkDefined += 1;
      }

      index += 1;
    }

    index = 0;

    while index < total {
      let object = loader.GetObject(index);

      if IsDefined(object) {
        objects += 1;
        if object.IsA(n"entIComponent") {
          let component = ToScriptable(object) as IComponent;

          if IsDefined(component) {
            ArrayPush(entries, component);
          }
        } else {
          missing += " other=" + NameToString(object.GetClassName());
        }
      } else {
        missing += " null=" + ToString(index);
      }

      index += 1;
    }

    report = " " + label + " bulk=" + ToString(bulkDefined) + "/" + ToString(ArraySize(bulk))
      + " objects=" + ToString(objects) + "/" + ToString(total) + " components=" + ToString(ArraySize(entries)) + missing;

    if ArraySize(entries) != total || total != ArraySize(bulk) {
      ArrayClear(entries);
    }

    return entries;
  }

  private func Describe(component: ref<IComponent>) -> String {
    if !IsDefined(component) {
      return " null";
    }

    let text = " " + NameToString(component.GetName()) + "/" + ToString(CRUIDToHash(component.id))
      + "/" + NameToString(component.GetClassName());
    let mesh = component as entSkinnedMeshComponent;

    if IsDefined(mesh) {
      text += " mesh=" + ToString(ResourceAsyncRef.GetHash(mesh.mesh))
        + "/" + NameToString(mesh.meshAppearance) + "/" + ToString(mesh.chunkMask);
    }

    return text;
  }

  private func SameComponent(left: ref<IComponent>, right: ref<IComponent>) -> Bool {
    if !IsDefined(left) || !IsDefined(right) || NotEquals(left.GetName(), right.GetName())
      || NotEquals(left.GetClassName(), right.GetClassName()) || CRUIDToHash(left.id) != CRUIDToHash(right.id) {
      return false;
    }

    let a = left as entSkinnedMeshComponent;
    let b = right as entSkinnedMeshComponent;
    return !IsDefined(a) || (IsDefined(b) && ResourceAsyncRef.GetHash(a.mesh) == ResourceAsyncRef.GetHash(b.mesh)
      && Equals(a.meshAppearance, b.meshAppearance) && a.chunkMask == b.chunkMask);
  }

  private func ContainsAll(actual: array<ref<IComponent>>, expected: array<ref<IComponent>>) -> Bool {
    for source in expected {
      let matches = 0;

      for candidate in actual {
        if this.SameComponent(source, candidate) {
          matches += 1;
        }
      }

      if matches != 1 {
        return false;
      }
    }

    return true;
  }

  // [Temporary, verified update] Pin stock packages, decode only ready buffers and compare
  // with the mounted scope. Return 0 pending, 1 verified or negative on failure.
  public func Advance(weapon: ref<WeaponObject>, body: ref<appearanceAppearanceDefinition>,
    scope: ref<appearanceAppearanceDefinition>,
    out counts: String) -> Int32 {
    if !IsDefined(this.source) {
      this.source = appearanceAppearanceDefinition.GetCompiledData(body);
      this.attachment = appearanceAppearanceDefinition.GetCompiledData(scope);
    }

    if !IsDefined(this.source) || !this.source.IsValid()
      || !IsDefined(this.attachment) || !this.attachment.IsValid() {
      return -31;
    }

    // Codeware Load waits internally for an unfinished buffer. Only decode after all are ready.
    if !this.source.IsLoaded() || !this.attachment.IsLoaded() {
      return 0;
    }

    if !IsDefined(this.body) {
      // [Temporary] AXL6d. The body is only a comparison. Resolve imports for the
      // injected scope while keeping post-load disabled for both groups.
      this.body = new EntityPackageLoader();
      this.body.Load(this.source, true, true);
      this.scope = new EntityPackageLoader();
      this.scope.Load(this.attachment, true, false);
    }

    let report: String;
    counts = " probe=AXL6d scopeImports=true postLoad=false";
    let base = this.Inspect(this.body, "body", report);
    counts += report;
    let parts = this.Inspect(this.scope, "scope", report);
    counts += report;

    if ArraySize(parts) == 0 || ArraySize(base) == 0 {
      return -36;
    }

    let path: ResRef;
    let finish: CName;

    if !MountedScope(weapon, path, finish) || NotEquals(scope.name, finish) {
      return -32;
    }

    let mounted: array<ref<IComponent>>;

    for component in weapon.GetComponents() {
      if IsDefined(component) && ResRef.GetHash(component.appearancePath) == ResRef.GetHash(path)
        && Equals(component.appearanceName, finish) {
        ArrayPush(mounted, component);
      }
    }

    counts += " mounted=" + ToString(ArraySize(mounted));

    if ArraySize(mounted) != ArraySize(parts) || !this.ContainsAll(parts, mounted) {
      for decoded in parts {
        counts += " decoded=" + this.Describe(decoded);
      }

      return -33;
    }

    if !SeparateGroups(base, parts) {
      return -34;
    }

    return 1;
  }

  // [Temporary, verified update] Transfer detached scope components after a successful check.
  public func Detach() -> ref<ExtractedScope> {
    let report: String;
    let prepared = new ExtractedScope();
    prepared.components = this.Inspect(this.scope, "scope", report);
    prepared.bodyCount = this.body.GetNumObjects();
    this.scope = null;
    return prepared;
  }
}

// [Temporary] Reject a partial group or a collision before the first append.
private func SeparateGroups(base: array<ref<IComponent>>, parts: array<ref<IComponent>>) -> Bool {
  for original in base {
    for part in parts {
      if !IsDefined(original) || !IsDefined(part) || Equals(original.GetName(), part.GetName())
        || CRUIDToHash(original.id) == CRUIDToHash(part.id) {
        return false;
      }
    }
  }

  return true;
}

// [Temporary] AXL6. Detached scope for a single extraction, with no live weapon references.
public class ExtractedScope extends IScriptable {
  public let components: array<ref<IComponent>>;
  public let bodyCount: Int32;

  // [Entity/Extract] Verify the actual main group, append once and report wrapper counts.
  public func Append(group: ref<EntityBuilderAppearanceWrapper>) -> String {
    let base = group.GetComponents();
    let report = " before=" + ToString(ArraySize(base)) + " scope=" + ToString(ArraySize(this.components));

    if ArraySize(base) != this.bodyCount || ArraySize(this.components) == 0
      || !SeparateGroups(base, this.components) {
      return report + " rejected";
    }

    for component in this.components {
      group.AddComponent(component);
    }

    let combined = group.GetComponents();
    return report + " after=" + ToString(ArraySize(combined));
  }
}
