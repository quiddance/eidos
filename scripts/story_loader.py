"""Generate the development host's typed forwarding functions from its C ABI."""

import re
from pathlib import Path


def generate(source: Path) -> None:
    header = source / "eidos_ui.h"
    api = header.read_text()
    fields, bindings, wrappers = [], [], []
    for result, name, params in re.findall(
        r"^(\w+\s+\*?)(eidos_\w+)\(([^()]*)\);", api, re.M
    ):
        if name == "eidos_story_poll":
            continue
        fields.append(f"    {result}(*{name})({params});")
        bindings.append(f"    BIND({name});")
        if name in ("eidos_app_create", "eidos_ui_destroy", "eidos_window_claim"):
            continue
        args = [] if params == "void" else [
            re.search(r"\w+$", param.strip()).group() for param in params.split(",")
        ]
        target = "active->"
        if args and args[0] == "app":
            target = "app->owner."
            args[0] = "app->inner"
        prefix = "" if result.strip() == "void" else "return "
        wrappers.append(
            f"{result}{name}({params}) {{\n"
            f"    {prefix}{target}{name}({', '.join(args)});\n}}"
        )
    template = Path(__file__).with_suffix(".c").read_text()
    for marker, lines in (("FIELDS", fields), ("BINDINGS", bindings), ("WRAPPERS", wrappers)):
        template = template.replace(f"/* {marker} */", "\n".join(lines))
    (source / "StoryLoader.c").write_text(template)
    if "#define EIDOS_STORY_WATCH" not in api:
        header.write_text(api + """
#define EIDOS_STORY_WATCH 1
#ifdef __cplusplus
extern "C"
#endif
EidosUi *eidos_story_poll(void);
""")
