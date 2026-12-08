#!/usr/bin/env python3
"""Make a GP4 rootdir match every directory used by its file entries.

OpenOrbis create-gp4 emits a sample rootdir (assets/audio, fonts, images,
misc, videos), but PkgTool.Core throws "Sequence contains no elements" when
a packaged file lives under a directory that is not declared in rootdir.
"""
import sys
import xml.etree.ElementTree as ET


def add_dirs(parent, paths):
    by_name = {child.get("targ_name"): child for child in parent.findall("dir")}
    for name in sorted(paths):
        node = by_name.get(name)
        if node is None:
            node = ET.SubElement(parent, "dir", targ_name=name)
            by_name[name] = node
        rest = paths[name]
        if rest:
            add_dirs(node, rest)


def main():
    path = sys.argv[1]
    tree = ET.parse(path)
    root = tree.getroot()

    tree_of_dirs = {}
    for f in root.findall("./files/file"):
        parts = f.get("targ_path", "").split("/")[:-1]
        node = tree_of_dirs
        for part in parts:
            node = node.setdefault(part, {})

    rootdir = root.find("rootdir")
    if rootdir is None:
        rootdir = ET.SubElement(root, "rootdir")
    for child in list(rootdir):
        rootdir.remove(child)
    add_dirs(rootdir, tree_of_dirs)

    ET.indent(tree, space="\t")
    tree.write(path, encoding="unicode", xml_declaration=True)


if __name__ == "__main__":
    main()
