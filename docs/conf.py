# Configuration file for the Sphinx documentation builder.
# Build from the repository root:
#   sphinx-build -W --keep-going -b html docs build-docs

import importlib.util

project = "MoteOS"
copyright = "2026, Lioyae"
author = "Lioyae"
release = "2.0"
version = "2.0"

language = "zh_CN"
primary_domain = "c"
highlight_language = "c"

extensions = []
if importlib.util.find_spec("sphinx_copybutton") is not None:
    extensions.append("sphinx_copybutton")

templates_path = []
html_static_path = []
exclude_patterns = [
    "_build",
    "Thumbs.db",
    ".DS_Store",
    "usage.md",
    "architecture.md",
    "porting.md",
    "test.md",
]

if importlib.util.find_spec("furo") is not None:
    html_theme = "furo"
else:
    html_theme = "alabaster"

html_title = "MoteOS v2 文档与教程"
html_logo = "../brand/moteos-icon.svg"

nitpicky = True
nitpick_ignore = [
    ("c:identifier", "bool"),
    ("c:identifier", "size_t"),
    ("c:identifier", "uint8_t"),
    ("c:identifier", "uint16_t"),
    ("c:identifier", "uint32_t"),
    ("c:identifier", "int32_t"),
    ("c:identifier", "NULL"),
]

copybutton_prompt_text = r"\$ |PS> "
copybutton_prompt_is_regexp = True
copybutton_line_continuation_character = "\\"
