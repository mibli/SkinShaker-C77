"""Read and write WolvenKit resource documents and depot references."""

import copy
import hashlib
import json
from pathlib import Path


def require(ok, message):
    """Raise a build error with the supplied message when a resource expectation fails."""
    if not ok:
        raise ValueError(message)


def depot(path):
    """Convert a relative path to the game's backslash-separated form."""
    return str(path).replace("/", "\\")


def relative(path):
    relative_path = Path(path.replace("\\", "/"))
    require(
        not relative_path.is_absolute()
        and ".." not in relative_path.parts
        and ":" not in str(relative_path),
        f"Invalid depot path: {path}",
    )
    return relative_path


def cname(name):
    """Build the WolvenKit JSON object for a named REDengine CName."""
    return {"$type": "CName", "$storage": "string", "$value": name}


def value(obj):
    """Read the value of a typed WolvenKit JSON object."""
    return obj["$value"]


def ref(path):
    """Build a non-embedded WolvenKit resource reference to the depot path."""
    return {
        "DepotPath": {"$type": "ResourcePath", "$storage": "string", "$value": depot(path)},
        "Flags": "Default",
    }


def resource(obj):
    """Resolve the depot path of a resource reference; fail on a bare hash."""
    path = obj["DepotPath"]
    require(path["$storage"] == "string", f"Unresolved depot hash: {path}")
    return relative(value(path))


def root(doc):
    """Return the root resource chunk of a WolvenKit JSON document."""
    return doc["Data"]["RootChunk"]


def read_json(path):
    """Load a JSON file that may have a UTF-8 byte-order mark."""
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write_doc(source, path, original, chunk, data=None):
    """Write a standalone resource at its new depot path under source; return the JSON path."""
    doc = {
        "Header": copy.deepcopy(original["Header"]),
        "Data": copy.deepcopy(original["Data"] if data is None else data),
    }
    doc["Header"]["ArchiveFileName"] = depot(path)
    doc["Data"]["RootChunk"] = chunk
    require(not doc["Data"].get("EmbeddedFiles"), f"Embedded resources not supported: {path}")
    out = source / Path(str(path) + ".json")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(doc, indent=2), encoding="utf-8")
    return out


def shared_resource(source, namespace, origin, original, chunk, extension, data=None):
    """Deduplicate identical generated content with the same native origin.

    Include the full serialized Data and header, not just RGB or preset names:
    masks, texture refs, material flags and embedded handles must not alias
    dissimilar resources. Never overwrite a different payload at a shared path.
    """
    payload = copy.deepcopy(original["Data"] if data is None else data)
    payload["RootChunk"] = chunk
    key = json.dumps(
        {"origin": str(origin), "header": original["Header"], "data": payload},
        sort_keys=True,
        separators=(",", ":"),
        ensure_ascii=False,
    )
    digest = hashlib.sha256(key.encode("utf-8")).hexdigest()
    path = namespace / "shared" / (digest + extension)
    target = source / (str(path) + ".json")
    if target.exists():
        existing = read_json(target)
        header = {**original["Header"], "ArchiveFileName": depot(path)}
        require(
            existing == {"Header": header, "Data": payload}, f"Shared resource collision: {path}"
        )
    else:
        write_doc(source, path, original, chunk, data)
    return path, target


def find_look(chunk, name):
    """Copy the uniquely named appearance from an app or mesh chunk."""
    hits = [a for a in chunk["appearances"] if value(a["Data"]["name"]) == name]
    require(len(hits) == 1, f"Expected one appearance named {name}")
    return copy.deepcopy(hits[0])


def mesh_components(appearance):
    """Return authored appearance components with a named mesh reference."""
    return [
        c
        for c in appearance["Data"]["components"]
        if "meshAppearance" in c
        and "mesh" in c
        and c["mesh"]["DepotPath"].get("$storage") == "string"
    ]
