# SPDX-License-Identifier: MPL-2.0
"""Random passwords for local tests, kept outside the repository."""

import json
import os
import secrets

CONFIG_DIR = os.path.expanduser("~/.config/esp-thread-router")
PATH = os.path.join(CONFIG_DIR, "dev-secrets.json")


def load():
    try:
        with open(PATH, encoding="utf-8") as file:
            return json.load(file)
    except FileNotFoundError:
        return {}


def save(data):
    os.makedirs(CONFIG_DIR, mode=0o700, exist_ok=True)
    with open(os.open(PATH, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w", encoding="utf-8") as file:
        json.dump(data, file)


def get(name, make=lambda: secrets.token_urlsafe(18)):
    """Returns the stored value, creating it on first use."""
    data = load()
    if name not in data:
        data[name] = make()
        save(data)
    return data[name]
