#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Prepare the bundled English scheme for desktop without modifying user schemes."""

from pathlib import Path
import sys

import yaml


def desktop_english(source: str) -> str:
    # Rime interprets scalars itself. Preserve its spelling rules, quoting and
    # comments verbatim; only edit the three nodes owned by the keyboard choice.
    doc = yaml.compose(source, Loader=yaml.BaseLoader)

    def fields(node):
        return {key.value: (key, value) for key, value in node.value}

    root = fields(doc)
    runtime = fields(root["runtime_settings"][1])
    dictionary = fields(fields(root["build"][1])["$wanxiang_english"][1])
    prisms = fields(dictionary["prism"][1])
    target = fields(root["wanxiang_english"][1])["prism"][1]
    if "$key26" not in prisms:
        raise ValueError("English scheme has no desktop prism")
    if target.value == "$key26" and set(prisms) == {"$key26"} and "input_types" not in runtime:
        return source
    mobile = {"$key9", "$key14", "$key17", "$key18"}
    choices = fields(runtime["input_types"][1])["values"][1]
    keys = {fields(choice)["value"][1].value for choice in choices.value}
    if target.value != "${input_types}" or keys != set(prisms) or keys - mobile != {"$key26"}:
        raise ValueError("Review new English keyboard choices before packaging")
    lines = source.splitlines(keepends=True)
    for key, _ in [runtime["input_types"], *(prisms[k] for k in keys & mobile)]:
        # YAML block end marks can point at the next sibling or a later
        # section. Stop before the next nonempty line at this indentation.
        start = key.start_mark.line
        end = start + 1
        while end < len(lines) and lines[end].startswith(" " * (key.start_mark.column + 1)):
            end += 1
        for i in range(start, end):
            lines[i] = ""
    i = target.start_mark.line
    lines[i] = lines[i][:target.start_mark.column] + "$key26" + lines[i][target.end_mark.column:]
    result = "".join(lines)
    expected = yaml.load(source, Loader=yaml.BaseLoader)
    del expected["runtime_settings"]["input_types"]
    expected["wanxiang_english"]["prism"] = "$key26"
    for key in keys & mobile:
        del expected["build"]["$wanxiang_english"]["prism"][key]
    if yaml.load(result, Loader=yaml.BaseLoader) != expected:
        raise ValueError("Unexpected change to the English scheme")
    return result


if __name__ == "__main__":
    Path(sys.argv[2]).write_text(desktop_english(Path(sys.argv[1]).read_text(encoding="utf-8")),
                                encoding="utf-8")
