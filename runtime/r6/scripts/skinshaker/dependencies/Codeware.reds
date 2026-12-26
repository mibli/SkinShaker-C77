module SkinShaker.Dependencies

// Never instantiated. Compile the calls IronFixer makes through RTTI in MaterialApplication.cpp.
class CodewareContract extends IScriptable {
  private func CheckMesh(component: ref<MeshComponent>, force: Bool) -> Bool {
    return component.LoadAppearance(force);
  }

  private func CheckSkinnedMesh(component: ref<entSkinnedMeshComponent>, force: Bool) -> Bool {
    return component.LoadAppearance(force);
  }
}
