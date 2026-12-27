# SPDX-License-Identifier: MPL-2.0
"""Turns the guides in docs/ into pages of the web site. The Markdown files stay the only source.

Used by build_site.py, which also gets the sitemap from here.
"""

import html
import posixpath
import re
import subprocess

import markdown

BASE = "https://ctandi.github.io/esp32-c6-thread-router/"
REPO = "https://github.com/ctandi/esp32-c6-thread-router"
NAME = "ESP32-C6 Thread Border Router"

# source in docs/, page, title, description, name in the navigation
PAGES = (
    ("manual.md", "manual.html", f"Manual · {NAME}",
     "How to install the ESP32-C6 Thread border router, connect it to Home Assistant or MQTT, "
     "and what its button, light and web pages do.", "Manual"),
    ("boards.md", "boards.html", f"ESP32-C6 boards · {NAME}",
     "Which ESP32-C6 boards can run the Thread border router firmware, which one has been tested, "
     "and where the pin information comes from.", "Boards"),
    ("troubleshooting.md", "troubleshooting.html", f"Troubleshooting · {NAME}",
     "What to do when the installer finds no port, Wi-Fi setup fails, the web page does not open "
     "or Thread devices are unreliable.", "Troubleshooting"),
    ("faq.md", "faq.html", f"Questions and answers · {NAME}",
     "Can one ESP32-C6 be a Thread border router? Does it work with Home Assistant and Matter? "
     "Why do messages get lost with one radio?", "Questions"),
)


def navigation(current):
    links = [("index.html", "./", "Install")] + [(page, page, name) for _, page, _, _, name in PAGES]
    items = [f'<a href="{url}"' + (' aria-current="page"' if page == current else "") + f">{name}</a>"
             for page, url, name in links]
    items.append(f'<a href="{REPO}">Source code</a>')
    return "<nav>" + "\n".join(items) + "</nav>"


def link(target):
    """Links between the guides stay on the site, everything else leads to GitHub."""
    if re.match(r"[a-z]+:|#", target):
        return target
    path, _, anchor = target.partition("#")
    anchor = "#" + anchor if anchor else ""
    published = {source: page for source, page, *_ in PAGES}
    if path in published:
        return published[path] + anchor
    return f"{REPO}/blob/main/{posixpath.normpath(posixpath.join('docs', path))}{anchor}"


def render(text):
    body = markdown.markdown(text, extensions=["tables", "toc"], output_format="html")
    # Nothing is loaded from other sites, so pictures such as badges become their description.
    body = re.sub(r'<img [^>]*?alt="([^"]*)"[^>]*>', r"\1", body)
    return re.sub(r'href="([^"]*)"', lambda m: f'href="{link(html.unescape(m[1]))}"'.replace("&", "&amp;"), body)


def page(file, title, description, body):
    attr = {key: html.escape(value) for key, value in (("title", title), ("description", description))}
    url = BASE + file
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{attr['title']}</title>
<meta name="description" content="{attr['description']}">
<link rel="canonical" href="{url}">
<meta property="og:type" content="website">
<meta property="og:title" content="{attr['title']}">
<meta property="og:description" content="{attr['description']}">
<meta property="og:url" content="{url}">
<meta property="og:image" content="{BASE}preview.png">
<meta name="twitter:card" content="summary_large_image">
<link rel="icon" href="icon.svg">
<link rel="stylesheet" href="style.css">
</head>
<body>
<main class="doc">
{navigation(file)}
{body}
</main>
</body>
</html>
"""


def last_change(root, *paths):
    """The day of the last commit that touched these files, or None outside a repository."""
    result = subprocess.run(["git", "-C", str(root), "log", "-1", "--format=%cs", "--", *paths],
                            capture_output=True, text=True)
    return result.stdout.strip() or None


def sitemap(root):
    entries = [("", last_change(root, "site/index.html", "site/install.js"))]
    entries += [(file, last_change(root, f"docs/{source}")) for source, file, *_ in PAGES]
    lines = ['<?xml version="1.0" encoding="UTF-8"?>',
             '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">']
    for file, day in entries:
        changed = f"<lastmod>{day}</lastmod>" if day else ""
        lines.append(f"<url><loc>{BASE}{file}</loc>{changed}</url>")
    lines.append("</urlset>")
    return "\n".join(lines) + "\n"


def build(root, out):
    index = out / "index.html"
    index.write_text(index.read_text(encoding="utf-8").replace("<!-- navigation -->", navigation("index.html")),
                     encoding="utf-8")
    for source, file, title, description, _ in PAGES:
        body = render((root / "docs" / source).read_text(encoding="utf-8"))
        (out / file).write_text(page(file, title, description, body), encoding="utf-8")
    (out / "sitemap.xml").write_text(sitemap(root), encoding="utf-8")
