# SPDX-License-Identifier: MPL-2.0
"""Talks to a router's local API, for the tests."""

import json
import urllib.error
import urllib.request


class Router:
    def __init__(self, url, timeout=20):
        self.url = url.rstrip("/")
        self.timeout = timeout
        self.cookie = None
        self.csrf = None

    def request(self, method, path, body=None, headers=None, raw=None):
        """Returns (status, parsed body or text, headers)."""
        headers = dict(headers or {})
        data = raw
        if body is not None:
            data = json.dumps(body).encode()
            headers.setdefault("Content-Type", "application/json")
        if self.cookie and "Cookie" not in headers:
            headers["Cookie"] = self.cookie
        if self.csrf and method != "GET" and "X-CSRF-Token" not in headers:
            headers["X-CSRF-Token"] = self.csrf
        req = urllib.request.Request(self.url + path, data=data, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=self.timeout) as response:
                status, text, out = response.status, response.read().decode(), response.headers
        except urllib.error.HTTPError as error:
            status, text, out = error.code, error.read().decode(), error.headers
        if text[:1] in ("{", "[", '"'):
            try:
                text = json.loads(text)
            except ValueError:
                pass
        return status, text, out

    def api(self, method, name, body=None, **kwargs):
        return self.request(method, "/router/v1/" + name, body, **kwargs)

    def log_in(self, password):
        """Sets the password on a fresh router, otherwise logs in."""
        info = self.api("GET", "info")[1]
        action = "setup" if not info["password_set"] else "login"
        status, body, headers = self.api("POST", action, {"password": password})
        if status != 200:
            raise RuntimeError(f"{action} failed: {status} {body}")
        self.cookie = headers["Set-Cookie"].split(";")[0]
        self.csrf = body["csrf"]
