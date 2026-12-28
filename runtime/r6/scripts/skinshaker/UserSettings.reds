
// The configuration is independent of per-save cosmetic preferences.
enum SSReassemblyAnimation {
  Instant = 0,
  Normal = 1,
  FirstEquip = 2,
}

public class SSUserSettings extends IScriptable {
  @runtimeProperty("ModSettings.mod", "Skin Shaker")
  @runtimeProperty("ModSettings.displayName", "Show SKIN buttons")
  @runtimeProperty("ModSettings.description", "Show tabs beside supported equipped weapons and attachments. Keyboard and controller shortcuts remain available when hidden.")
  public let showSkinButtons: Bool = true;

  @runtimeProperty("ModSettings.mod", "Skin Shaker")
  @runtimeProperty("ModSettings.displayName", "Overlay packs over native")
  @runtimeProperty("ModSettings.description", "Prefer matching resource-pack finishes for weapons and attachments. Disable to show both native and modded versions.")
  public let hideCoveredNativeLooks: Bool = true;

  @runtimeProperty("ModSettings.mod", "Skin Shaker")
  @runtimeProperty("ModSettings.displayName", "Reassembly animation")
  @runtimeProperty("ModSettings.description", "Choose the draw animation after an intentional weapon appearance change.")
  @runtimeProperty("ModSettings.displayValues.FirstEquip", "First equip")
  public let reassemblyAnimation: SSReassemblyAnimation = SSReassemblyAnimation.Instant;

  @runtimeProperty("ModSettings.mod", "Skin Shaker")
  @runtimeProperty("ModSettings.displayName", "Debug logging")
  @runtimeProperty("ModSettings.description", "Enable all Skin Shaker debug log categories in the CET log.")
  public let debugLogging: Bool = false;

  private let m_revision: Int32;

  public cb func OnModSettingsChange() -> Void {
    this.m_revision += 1;
  }

  public func AnimationMode() -> String {
    switch this.reassemblyAnimation {
      case SSReassemblyAnimation.Normal:
        return "normal";
      case SSReassemblyAnimation.FirstEquip:
        return "first_equip";
    }
    return "instant";
  }
}

// Mod Settings is optional: without its module, the defaults and existing
// console overrides continue to work without a missing-class error.
@if(ModuleExists("ModSettingsModule"))
public func SSRegisterUserSettings(settings: ref<SSUserSettings>) -> Bool {
  ModSettings.RegisterListenerToClass(settings);
  return true;
}

@if(!ModuleExists("ModSettingsModule"))
public func SSRegisterUserSettings(settings: ref<SSUserSettings>) -> Bool {
  return false;
}

@if(ModuleExists("ModSettingsModule"))
public func SSUnregisterUserSettings(settings: ref<SSUserSettings>) -> Void {
  ModSettings.UnregisterListenerToClass(settings);
}

@if(!ModuleExists("ModSettingsModule"))
public func SSUnregisterUserSettings(settings: ref<SSUserSettings>) -> Void {
}

