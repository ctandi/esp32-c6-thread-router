#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Tells search engines that pages changed (IndexNow: Bing and others, not Google).

  tools/indexnow.py SITE_FOLDER

Sends only the public page addresses from the sitemap. The key is public by design:
it is the name of a text file on the site, which proves that the site asked.
"""

import json
import pathlib
import re
import sys
import urllib.request

import site_pages


def request_body(site):
    keys = [p for p in pathlib.Path(site).glob("*.txt") if re.fullmatch(r"[0-9a-f]{32}", p.stem)]
    if len(keys) != 1:
        raise SystemExit("expected exactly one key file")
    urls = re.findall(r"<loc>([^<]+)</loc>", (pathlib.Path(site) / "sitemap.xml").read_text(encoding="utf-8"))
    return {"host": site_pages.BASE.split("/")[2], "key": keys[0].stem,
            "keyLocation": site_pages.BASE + keys[0].name, "urlList": urls}


def main():
    body = request_body(sys.argv[1])
    request = urllib.request.Request("https://api.indexnow.org/indexnow", json.dumps(body).encode(),
                                     {"Content-Type": "application/json; charset=utf-8"})
    with urllib.request.urlopen(request, timeout=30) as response:
        print(f"IndexNow: {response.status} for {len(body['urlList'])} pages")


if __name__ == "__main__":
    main()
