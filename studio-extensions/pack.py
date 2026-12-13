"""Build the two data-only skin tools without installing or publishing them."""
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

root = Path(__file__).resolve().parent
plugins = [
    ("studio", dict(id="nova-skin-studio", type="studio", version="1.1.1", name="星语皮肤工坊",
                    description="在插件中心编辑九宫格、装饰和配色，实时预览并导出原生图片皮肤。")),
    ("ssf", dict(id="ssf-static", type="importer", version="1.1.0", name="SSF 本地皮肤导入器",
                 description="将本机静态横排 SSF 转换成可继续编辑的 Nova 皮肤。依赖星语皮肤工坊。",
                 requires="nova-skin-studio", min_studio="1.1.0")),
]


def pack(folder, entry, dest):
    meta = dict(**entry, api_version="1", min_nova="1.0.6",
                author="Violet by Codex" if entry["type"] == "studio" else "Nova Skin Lab",
                license="GPL-3.0")
    files = {name: (root / folder / name).read_bytes()
             for name in ("README.md", meta["type"] + ".yaml")}
    manifest = "".join(f"{key}: {value}\n" for key, value in meta.items())
    manifest += "files:\n" + "".join(f"  {k}: {sha256(v).hexdigest()}\n" for k, v in files.items())
    files["manifest.yaml"] = manifest.encode()
    package = dest / (meta["id"] + ".novaplugin")
    with ZipFile(package, "w") as archive:
        for name, data in files.items():
            archive.writestr(ZipInfo(name), data, compress_type=ZIP_DEFLATED)
    return dict(**meta, package=package.name, size=package.stat().st_size,
                sha256=sha256(package.read_bytes()).hexdigest(), readme=files["README.md"].decode())


if __name__ == "__main__":
    dest = root.parent / "build" / "plugins"
    dest.mkdir(parents=True, exist_ok=True)
    for folder, entry in plugins:
        item = pack(folder, entry, dest)
        print(item["package"], item["size"], item["sha256"])
