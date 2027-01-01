module IronFixer

// [Temporary] AXL7c. Identify one attachment provider from the mounted component stamp.
// [Verified update] Returns false if the anchor is missing, ambiguous or unstamped.
public func MountedPart(weapon: ref<WeaponObject>, anchor: CName, out path: ResRef, out finish: CName) -> Bool {
  let found = false;

  for component in weapon.GetComponents() {
    if IsDefined(component) && Equals(component.GetName(), anchor) {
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

// [Temporary] AXL7c. A single detached definition, held only while reading its package.
public class PackageSample extends IScriptable {
  private let token: ref<ResourceToken>;
  private let buffer: ref<PackageBuffer>;
  private let loader: ref<EntityPackageLoader>;
  private let path: ResRef;
  private let finish: CName;
  private let part: CName;
  public let rows: array<ref<IComponent>>;

  // [Verified update] Request the selected provider without waiting.
  public func Begin(path: ResRef, finish: CName, part: CName) -> Void {
    this.path = path;
    this.finish = finish;
    this.part = part;
    this.token = GameInstance.GetResourceDepot().LoadResource(path);
  }

  // [Verified update] Check that the selected mounted definition is unchanged.
  public func Matches(path: ResRef, finish: CName) -> Bool {
    return ResRef.GetHash(path) == ResRef.GetHash(this.path) && Equals(finish, this.finish);
  }

  // [Verified update] Resolve imports only for attachments, skip post-load. Zero means pending, negative is terminal.
  public func Read(out report: String) -> Int32 {
    report = " part=" + NameToString(this.part) + " provider=" + ToString(ResRef.GetHash(this.path))
      + " finish=" + NameToString(this.finish);

    if !IsDefined(this.token) || this.token.IsFailed() {
      return -21;
    }

    if !this.token.IsLoaded() {
      return 0;
    }

    let resource = this.token.GetResource() as appearanceAppearanceResource;

    if !IsDefined(resource) || ResRef.GetHash(resource.path) != ResRef.GetHash(this.path)
      || NotEquals(resource.partType, this.part) {
      return -22;
    }

    if !IsDefined(this.buffer) {
      let definition = UniqueDefinition(resource, this.finish);

      if !IsDefined(definition) {
        return -23;
      }

      this.buffer = appearanceAppearanceDefinition.GetCompiledData(definition);
    }

    if !IsDefined(this.buffer) || !this.buffer.IsValid() {
      return -31;
    }

    if !this.buffer.IsLoaded() {
      return 0;
    }

    if !IsDefined(this.loader) {
      this.loader = new EntityPackageLoader();
      this.loader.Load(this.buffer, true, Equals(this.part, n"None"));
    }

    let details: String;
    this.rows = this.Inspect(this.loader, "decoded", details);
    report += details;
    return ArraySize(this.rows) > 0 ? 1 : -36;
  }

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

  // [Verified update] Describe identity and binding targets without resolving references.
  public func Describe(component: ref<IComponent>) -> String {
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

    let placed = component as IPlacedComponent;

    if IsDefined(placed) && IsDefined(placed.parentTransform) {
      text += " parent=" + NameToString(placed.parentTransform.bindName);
      let hard = placed.parentTransform as entHardTransformBinding;

      if IsDefined(hard) {
        text += " slot=" + NameToString(hard.slotName);
      }
    }

    if IsDefined(mesh) && IsDefined(mesh.skinning) {
      text += " skin=" + NameToString(mesh.skinning.bindName);
    }

    let animated = component as AnimatedComponent;
    let controller = component as AnimationControllerComponent;

    if IsDefined(animated) && IsDefined(animated.controlBinding) {
      text += " control=" + NameToString(animated.controlBinding.bindName);
    }

    if IsDefined(controller) && IsDefined(controller.controlBinding) {
      text += " control=" + NameToString(controller.controlBinding.bindName);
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

  // [Verified update] Compare stamped live members with decoded identities and skinned mesh values.
  public func MatchesMounted(weapon: ref<WeaponObject>) -> Bool {
    let mounted: array<ref<IComponent>>;

    for component in weapon.GetComponents() {
      if IsDefined(component) && this.Matches(component.appearancePath, component.appearanceName) {
        ArrayPush(mounted, component);
      }
    }

    return ArraySize(mounted) == ArraySize(this.rows) && this.ContainsAll(this.rows, mounted)
      && this.ContainsAll(mounted, this.rows);
  }
}

// [Temporary] AXL7c. Names and CRUIDs can each repeat on a stock Nue.
private struct Member {
  public let name: CName;
  public let kind: CName;
  public let id: Uint64;
}

private func IdentityOf(component: ref<IComponent>) -> Member {
  let key: Member;
  key.name = component.GetName();
  key.kind = component.GetClassName();
  key.id = CRUIDToHash(component.id);
  return key;
}

private func SameMember(left: Member, right: Member) -> Bool {
  return left.id == right.id && Equals(left.name, right.name) && Equals(left.kind, right.kind);
}

// [Temporary] AXL7c. Only detached attachments and value identities cross into extraction.
public class FittedAttachments extends IScriptable {
  private let body: array<Member>;
  private let attachments: array<ref<IComponent>>;

  // [Verified update] Project the three groups plus unstamped members. Every participant
  // in a duplicate name or ID must already exist on the original weapon.
  public func Prepare(weapon: ref<WeaponObject>, samples: array<ref<PackageSample>>, out report: String) -> Bool {
    let original: array<Member>;
    let projected: array<Member>;

    for component in weapon.GetComponents() {
      if !IsDefined(component) {
        return false;
      }

      let key = IdentityOf(component);
      ArrayPush(original, key);

      if ResRef.GetHash(component.appearancePath) == 0ul {
        ArrayPush(projected, key);
      }
    }

    report = " core=" + ToString(ArraySize(projected));
    let index = 0;

    for sample in samples {
      for row in sample.rows {
        let member = IdentityOf(row);
        ArrayPush(projected, member);

        if index == 0 {
          ArrayPush(this.body, member);
        } else {
          ArrayPush(this.attachments, row);
        }
      }

      index += 1;
    }

    report += " projected=" + ToString(ArraySize(projected));
    index = 0;

    for target in projected {
      let duplicate = false;
      let other = 0;

      while other < ArraySize(projected) {
        if other != index && (Equals(target.name, projected[other].name) || target.id == projected[other].id) {
          if SameMember(target, projected[other]) {
            report += " repeated=" + NameToString(target.name);
            return false;
          }

          duplicate = true;
        }

        other += 1;
      }

      if duplicate {
        let found = 0;

        for existing in original {
          if SameMember(existing, target) {
            found += 1;
          }
        }

        if found != 1 {
          report += " unexpected=" + NameToString(target.name) + "/" + ToString(target.id);
          return false;
        }
      }

      index += 1;
    }

    return ArraySize(this.body) > 0 && ArraySize(this.attachments) > 0;
  }

  // [Entity/Extract] Require the verified body identities before the first append.
  public func Append(group: ref<EntityBuilderAppearanceWrapper>) -> String {
    let base = group.GetComponents();
    let report = " before=" + ToString(ArraySize(base)) + " attachments=" + ToString(ArraySize(this.attachments));

    if ArraySize(base) != ArraySize(this.body) {
      return report + " unexpected count";
    }

    for component in base {
      if !IsDefined(component) {
        return report + " missing component";
      }

      let key = IdentityOf(component);
      let index = 0;

      while index < ArraySize(this.body) && !SameMember(key, this.body[index]) {
        index += 1;
      }

      if index == ArraySize(this.body) {
        return report + " unexpected=" + NameToString(key.name);
      }

      ArrayErase(this.body, index);
    }

    for part in this.attachments {
      group.AddComponent(part);
    }

    let combined = group.GetComponents();
    return report + " after=" + ToString(ArraySize(combined));
  }
}

// [Temporary] AXL7c. [Verified update] Report authored scope visibility tracks.
// This reads descriptor names only, not evaluated animation values.
public func ScopeVisibility(weapon: ref<WeaponObject>) -> String {
  let report = "";
  let count = 0;

  for component in weapon.GetComponents() {
    let mesh = component as entSkinnedMeshComponent;

    if IsDefined(mesh) && Equals(mesh.visibilityAnimationParam, n"visibleWithScope") {
      report += " visibleWithScope=" + NameToString(mesh.GetName()) + "/" + ToString(CRUIDToHash(mesh.id));
      count += 1;
    }
  }

  return " tracks=" + ToString(count) + report;
}

// [Temporary] AXL7c. [Verified update] Replay only the scope-present case on the
// existing controller. The return value reports submission, not evaluated visibility.
public func ReplayScopeData(weapon: ref<WeaponObject>, out report: String) -> Int32 {
  let controller: ref<AnimationControllerComponent>;

  for component in weapon.GetComponents() {
    let candidate = component as AnimationControllerComponent;

    if IsDefined(candidate) {
      if IsDefined(controller) {
        return -41;
      }

      controller = candidate;
    }
  }

  if !IsDefined(controller) || !weapon.HasScope() {
    return -42;
  }

  let feature = new AnimFeature_WeaponScopeData();
  feature.hasScope = true;
  controller.ApplyFeature(n"ScopeData", feature);
  report += " controller=" + NameToString(controller.GetName()) + " id=" + ToString(CRUIDToHash(controller.id))
    + " hasScope=" + ToString(feature.hasScope) + " callReturned=true";
  return 1;
}
