"""Load finish presets and resolve per-model material and layer overrides."""

import re

from .redjson import require

MATERIAL_FIELDS = ("color", "roughness", "metalness")


def _validate_material(spec):
    require(
        isinstance(spec, dict) and set(spec) == set(MATERIAL_FIELDS),
        "Material requires color, roughness, metalness",
    )
    require(
        isinstance(spec["color"], str) and re.fullmatch(r"#[0-9a-fA-F]{6}", spec["color"]),
        "Color must be #RRGGBB",
    )
    for prop in ("roughness", "metalness"):
        require(type(spec[prop]) in (int, float) and 0 <= spec[prop] <= 1, f"{prop} must be 0..1")


def select_models(models, supported):
    """Resolve `all` or an ordered list of unique, supported model names."""
    if models == "all":
        return list(supported)

    require(
        isinstance(models, list)
        and models
        and all(isinstance(model, str) and model in supported for model in models)
        and len(set(models)) == len(models),
        "Unknown or duplicate model",
    )
    return models


def load_config(path, supported, model_override=None, *, default_model):
    """Resolve YAML presets to an ordered mapping of model and visual tag to finish."""
    try:
        import yaml
    except ImportError as exc:
        raise ValueError(
            "Install PyYAML to build attachment packs (python3 -m pip install PyYAML or your distro package)"
        ) from exc
    data = yaml.safe_load(path.read_text(encoding="utf-8"))
    require(
        isinstance(data, dict)
        and set(data) <= {"models", "materials", "presets", "model_layers", "overrides"},
        "Expected models, materials, presets, model_layers, overrides",
    )
    models = select_models(
        model_override if model_override is not None else data.get("models", [default_model]),
        supported,
    )
    presets = data.get("presets", {})
    require(isinstance(presets, dict) and presets, "At least one preset is required")
    materials = data.get("materials", {})
    require(isinstance(materials, dict), "materials must be a mapping")
    for name, material in materials.items():
        require(
            isinstance(name, str) and re.fullmatch(r"[a-z][a-z0-9_]{0,30}", name),
            f"Invalid material name: {name}",
        )
        _validate_material(material)
    model_layers = data.get("model_layers", {})
    require(
        isinstance(model_layers, dict) and set(model_layers) <= set(supported),
        "Invalid model_layers",
    )
    overrides = data.get("overrides", {})
    require(
        isinstance(overrides, dict) and set(overrides) <= set(supported), "Invalid model overrides"
    )
    for model, entries in overrides.items():
        require(
            isinstance(entries, dict) and set(entries) <= set(presets),
            f"Unknown preset override for {model}",
        )
        require(all(isinstance(v, dict) for v in entries.values()), f"Invalid override for {model}")
    resolved = {}
    for model in models:
        resolved[model] = {}
        for name, cfg in presets.items():
            require(
                isinstance(name, str) and re.fullmatch(r"[a-z][a-z0-9_]{0,30}", name),
                f"Invalid stable preset ID: {name}",
            )
            require(isinstance(cfg, dict), f"Invalid preset {name}")
            extra = overrides.get(model, {}).get(name, {})
            require("label" not in extra, "Labels must be shared across models")
            spec = {
                "label": name.replace("_", " ").title(),
                "layers": model_layers.get(model, "auto"),
                **cfg,
                **extra,
            }
            # Inline values refine a reusable material's parameters.
            material_name = spec.pop("material", None)
            if material_name is not None:
                require(
                    isinstance(material_name, str) and material_name in materials,
                    f"Unknown material: {material_name}",
                )
                spec = {**materials[material_name], **spec}
            assignments = {}
            for part in (cfg.get("layer_materials", {}), extra.get("layer_materials", {})):
                require(
                    isinstance(part, dict),
                    "layer_materials must map layer indexes to material names",
                )
                assignments.update(part)
            spec.pop("layer_materials", None)
            require(
                set(spec) == {"label", "layers", *MATERIAL_FIELDS},
                f"Invalid settings in {model}/{name}",
            )
            require(
                isinstance(spec["label"], str)
                and re.fullmatch(r"[A-Za-z0-9 _-]{1,60}", spec["label"]),
                "Invalid label",
            )
            _validate_material({prop: spec[prop] for prop in MATERIAL_FIELDS})
            for index, material in assignments.items():
                require(
                    type(index) is int
                    and index >= 0
                    and isinstance(material, str)
                    and material in materials,
                    f"Invalid layer material assignment: {index}={material}",
                )
            layers = spec["layers"]
            require(
                layers == "auto"
                or (
                    isinstance(layers, list)
                    and (layers or assignments)
                    and all(type(i) is int and i >= 0 for i in layers)
                    and len(set(layers)) == len(layers)
                ),
                "layers must be auto or unique nonnegative indexes",
            )
            spec["layer_materials"] = {
                index: dict(materials[material]) for index, material in assignments.items()
            }
            resolved[model]["sss_custom_" + name] = spec
    return resolved
