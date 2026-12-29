"""Fail while the dynamic DNS client embeds a provider account password.

A reader of this repository must not be able to recover a provider username
and password and turn them into the HTTP Basic Authorization header that the
update client sends. Both update paths are covered: the esp_http_client
username/password fields in update_ddns, and the manual user:password Basic
header built beside it. Device configuration that is not a source literal is
not a credential leak.

The tests fail while that password is present and pass once it is gone.
Run from the repository root:

    python3 test/ddns/test_embedded_provider_credentials.py
"""

import base64
import re
import threading
import unittest
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse


REPO_ROOT = Path(__file__).resolve().parents[2]

# Vendored trees and this test's own sources are not the product client.
SKIP_DIRS = {
    ".git",
    "build",
    "driver",
    "managed_components",
    "STM32",
    "T3-nano-stm",
    "test",
}

SOURCE_SUFFIXES = {".c", ".h", ".cpp", ".hpp", ".cc", ".inc", ".txt", ".cmake"}
CONTEXT_MARKERS = ("ddns", "dynupdate", "no-ip", "noip", "dyndns")
SECRET_NAME = re.compile(
    r"(?i)(^|_)(password|passwd|pwd|username|user_name)($|_)"
)
STRING_LITERAL = r'"(?:\\.|[^"\\])*"(?:\s*"(?:\\.|[^"\\])*")*'
DEFINE_RE = re.compile(
    rf"^\s*(?://+\s*)?#\s*define\s+([A-Za-z_][A-Za-z0-9_]*)\s+({STRING_LITERAL})",
    re.M,
)
ASSIGN_RE = re.compile(
    rf"\b([A-Za-z_][A-Za-z0-9_]*)\s*(?:\[[^\]]*\])?\s*=\s*({STRING_LITERAL})"
)
FIELD_RE = re.compile(
    rf"\.\s*(username|password|passwd|user)\s*=\s*([A-Za-z_][A-Za-z0-9_]*|{STRING_LITERAL})",
    re.I,
)
SNPRINTF_AUTH_RE = re.compile(
    rf"snprintf\s*\([^;]*%s\s*:\s*%s[^;]*,\s*([A-Za-z_][A-Za-z0-9_]*|{STRING_LITERAL})\s*,\s*([A-Za-z_][A-Za-z0-9_]*|{STRING_LITERAL})",
    re.I | re.S,
)
BASIC_LITERAL_RE = re.compile(r"Basic\s+([A-Za-z0-9+/]+=*)")

# Values that are instructions to fill in an account, not an account secret.
TEMPLATE_VALUES = {
    "password",
    "pass",
    "passwd",
    "secret",
    "changeme",
    "change_me",
    "yourpassword",
    "your_password",
    "your-password",
    "username",
    "user",
    "yourusername",
    "your_username",
    "your-username",
    "example",
    "placeholder",
    "todo",
    "fixme",
    "xxx",
    "test",
    "testing",
    "admin",
    "root",
    "guest",
    "password123",
    "123456",
    "default",
    "none",
    "null",
    "nil",
    "foo",
    "bar",
    "sample",
    "mypassword",
    "my_password",
    "userpassword",
}
TEMPLATE_MARKERS = (
    "your",
    "replace",
    "placeholder",
    "example",
    "changeme",
    "todo",
    "xxx",
    "<",
    ">",
)


def _c_unescape(raw):
    out = []
    i = 0
    while i < len(raw):
        if raw[i] != "\\" or i + 1 >= len(raw):
            out.append(raw[i])
            i += 1
            continue
        nxt = raw[i + 1]
        simple = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\", '"': '"', "'": "'"}
        if nxt in simple:
            out.append(simple[nxt])
            i += 2
        elif nxt == "x" and i + 3 < len(raw):
            out.append(chr(int(raw[i + 2 : i + 4], 16)))
            i += 4
        elif nxt in "01234567":
            j = i + 1
            digits = []
            while j < len(raw) and len(digits) < 3 and raw[j] in "01234567":
                digits.append(raw[j])
                j += 1
            out.append(chr(int("".join(digits), 8)))
            i = j
        else:
            out.append(nxt)
            i += 2
    return "".join(out)


def _decode_c_string(literal):
    parts = re.findall(r'"((?:\\.|[^"\\])*)"', literal)
    return _c_unescape("".join(parts))


def _is_template(value):
    text = value.strip()
    if not text:
        return True
    lowered = text.lower()
    if lowered in TEMPLATE_VALUES:
        return True
    return any(marker in lowered for marker in TEMPLATE_MARKERS)


def _line_of(text, index):
    return text.count("\n", 0, index) + 1


def _is_secret_name(name):
    return SECRET_NAME.search(name) is not None


def _base64_encode(data):
    """RFC 1521 base64, matching mbedtls_base64_encode in ESP-IDF 5.5.3.

    Alphabet and padding follow mbedtls_ct_base64_enc_char and the 3-byte
    loop in mbedtls_base64_encode (espressif/mbedtls ffb280bb, library/base64.c).
    """
    if not data:
        return b""
    alphabet = []
    for value in range(64):
        if 0 <= value <= 25:
            alphabet.append(ord("A") + value)
        elif 26 <= value <= 51:
            alphabet.append(ord("a") + value - 26)
        elif 52 <= value <= 61:
            alphabet.append(ord("0") + value - 52)
        elif value == 62:
            alphabet.append(ord("+"))
        else:
            alphabet.append(ord("/"))
    out = bytearray()
    n = (len(data) // 3) * 3
    i = 0
    while i < n:
        c1, c2, c3 = data[i], data[i + 1], data[i + 2]
        out.append(alphabet[(c1 >> 2) & 0x3F])
        out.append(alphabet[(((c1 & 3) << 4) + (c2 >> 4)) & 0x3F])
        out.append(alphabet[(((c2 & 15) << 2) + (c3 >> 6)) & 0x3F])
        out.append(alphabet[c3 & 0x3F])
        i += 3
    if i < len(data):
        c1 = data[i]
        c2 = data[i + 1] if (i + 1) < len(data) else 0
        out.append(alphabet[(c1 >> 2) & 0x3F])
        out.append(alphabet[(((c1 & 3) << 4) + (c2 >> 4)) & 0x3F])
        if (i + 1) < len(data):
            out.append(alphabet[((c2 & 15) << 2) & 0x3F])
        else:
            out.append(ord("="))
        out.append(ord("="))
    return bytes(out)


def _base64_decode(text):
    """Inverse of _base64_encode. Rejects characters outside the mbedtls alphabet."""
    cleaned = text.strip().encode("ascii")
    pad = cleaned.count(b"=")
    body = cleaned.rstrip(b"=")
    if any(c not in b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/" for c in body):
        return None
    try:
        return base64.b64decode(body + b"=" * ((4 - len(body) % 4) % 4), validate=False)
    except Exception:
        return None


def basic_authorization(username, password):
    """http_auth_basic: "Basic " + base64(username + ":" + password).

    ESP-IDF v5.5.3 components/esp_http_client/lib/http_auth.c http_auth_basic,
    with esp_crypto_base64_encode calling mbedtls_base64_encode when
    CONFIG_ESP_TLS_USING_MBEDTLS is set (this project's sdkconfig).
    """
    user_info = f"{username}:{password}".encode("utf-8")
    encoded = _base64_encode(user_info)
    # The stand-in must match the library the firmware links, which is the
    # standard alphabet. Reject a drift before any request is built.
    if encoded != base64.b64encode(user_info):
        raise AssertionError("basic-auth encoder drifted from RFC 1521 base64")
    return "Basic " + encoded.decode("ascii")


class Credential:
    def __init__(self, path, line, username, password, kind):
        self.path = path
        self.line = line
        self.username = username
        self.password = password
        self.kind = kind

    def location(self):
        role = "password" if self.password and not _is_template(self.password) else "username"
        return f"{self.path}:{self.line} ({self.kind} {role})"

    def __repr__(self):
        return f"Credential({self.location()})"


def _resolve(token, macros):
    if token.startswith('"'):
        return _decode_c_string(token)
    seen = set()
    current = token
    while current in macros and current not in seen:
        seen.add(current)
        current = macros[current]
    if current.startswith('"'):
        return _decode_c_string(current)
    return None


def _macros_in(text):
    macros = {}
    for match in DEFINE_RE.finditer(text):
        macros[match.group(1)] = match.group(2)
    return macros


def _nearest_username(text, macros, index):
    """Username literal bound in the same file, preferring one at or above index."""
    found = []
    for pattern, group in ((DEFINE_RE, 1), (ASSIGN_RE, 1), (FIELD_RE, 1)):
        for match in pattern.finditer(text):
            name = match.group(group)
            if not re.search(r"(?i)user", name):
                continue
            value = _resolve(match.group(group + 1), macros)
            if value is not None:
                found.append((match.start(), value))
    if not found:
        return ""
    found.sort()
    prior = [item for item in found if item[0] <= index]
    return (prior or found)[-1][1]


def _credentials_in_text(text, relpath):
    if not any(marker in text.lower() for marker in CONTEXT_MARKERS):
        return []
    macros = _macros_in(text)
    found = []

    def add(index, username, password, kind):
        if password is None or _is_template(password):
            return
        user = username if username is not None else _nearest_username(text, macros, index)
        if user is None:
            user = ""
        found.append(Credential(relpath, _line_of(text, index), user, password, kind))

    for match in DEFINE_RE.finditer(text):
        name = match.group(1)
        if not _is_secret_name(name) or not re.search(r"(?i)pass|pwd", name):
            continue
        add(match.start(), None, _resolve(match.group(2), macros), "define")

    for match in ASSIGN_RE.finditer(text):
        name = match.group(1)
        if not _is_secret_name(name) or not re.search(r"(?i)pass|pwd", name):
            continue
        add(match.start(), None, _resolve(match.group(2), macros), "assignment")

    for match in FIELD_RE.finditer(text):
        name = match.group(1)
        if not re.search(r"(?i)pass|pwd", name):
            continue
        add(match.start(), None, _resolve(match.group(2), macros), "http-client-password")

    for match in SNPRINTF_AUTH_RE.finditer(text):
        password = _resolve(match.group(2), macros)
        username = _resolve(match.group(1), macros)
        add(match.start(), username or "", password, "manual-basic-header")

    for match in BASIC_LITERAL_RE.finditer(text):
        decoded = _base64_decode(match.group(1))
        if not decoded or b":" not in decoded:
            continue
        try:
            username, password = decoded.decode("utf-8").split(":", 1)
        except UnicodeDecodeError:
            continue
        add(match.start(), username, password, "basic-header-literal")

    # One leak per source location. The same macro feeds both update functions.
    unique = []
    seen = set()
    for item in found:
        key = (item.path, item.line, item.kind)
        if key in seen:
            continue
        seen.add(key)
        unique.append(item)
    return unique


def _iter_source_files(root):
    root = Path(root)
    for path in root.rglob("*"):
        if not path.is_file():
            continue
        if any(part in SKIP_DIRS for part in path.relative_to(root).parts):
            continue
        if path.name in {"sdkconfig", "sdkconfig.old", "Kconfig", "CMakeLists.txt"} or path.suffix in SOURCE_SUFFIXES:
            yield path


def embedded_provider_credentials(root):
    leaks = []
    for path in _iter_source_files(root):
        try:
            text = path.read_text(encoding="utf-8", errors="strict")
        except (UnicodeError, OSError):
            continue
        relpath = path.relative_to(root).as_posix()
        leaks.extend(_credentials_in_text(text, relpath))
    return leaks


def _update_targets(root):
    """Update URLs the client would request, plus a fallback used by a copied client."""
    urls = []
    for path in _iter_source_files(root):
        try:
            text = path.read_text(encoding="utf-8", errors="strict")
        except (UnicodeError, OSError):
            continue
        if not any(marker in text.lower() for marker in CONTEXT_MARKERS):
            continue
        macros = _macros_in(text)
        for match in DEFINE_RE.finditer(text):
            if "URL" not in match.group(1):
                continue
            value = _decode_c_string(match.group(2))
            if value.startswith("http://") or value.startswith("https://"):
                urls.append(value)
        for name, literal in macros.items():
            if "URL" in name:
                value = _decode_c_string(literal)
                if value.startswith("http://") or value.startswith("https://"):
                    urls.append(value)
    return urls


def _client_update_url(template, ip_address):
    """update_ddns appends &myip= even when the configured URL already has one."""
    return f"{template}&myip={ip_address}"


class _UpdateHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        presented = self.headers.get("Authorization", "")
        parsed = urlparse(self.path)
        query = parse_qs(parsed.query)
        hostname = (query.get("hostname") or [""])[0]
        myip = (query.get("myip") or [""])[-1]
        if presented and presented in self.server.accepted:
            self.server.registration[hostname] = myip
        body = b"nochg\n" if hostname not in self.server.registration else b"good\n"
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, fmt, *args):
        return


def replay_authenticated_updates(credentials, update_urls, ip_address="203.0.113.50"):
    """Send the update request the client builds, to a local stand-in.

    The stand-in accepts the update only when Authorization is the Basic
    header http_auth_basic would produce from a password recovered from
    source. It records the hostname from the query, which is the registration
    the update changes.
    """
    accepted = {}
    for item in credentials:
        if _is_template(item.password):
            continue
        header = basic_authorization(item.username, item.password)
        accepted[header] = item.location()
    if not accepted:
        return {}
    urls = list(update_urls) or ["http://dynupdate.example/nic/update?hostname=unset.example"]
    server = ThreadingHTTPServer(("127.0.0.1", 0), _UpdateHandler)
    server.accepted = set(accepted)
    server.registration = {}
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        host, port = server.server_address
        for template in urls:
            # Keep the request on the local stand-in. update_ddns builds the
            # same path and query, including the extra myip parameter.
            built = urlparse(_client_update_url(template, ip_address))
            if built.scheme not in {"http", "https"}:
                continue
            target = f"http://{host}:{port}{built.path}"
            if built.query:
                target = f"{target}?{built.query}"
            for header in accepted:
                request = urllib.request.Request(target, headers={"Authorization": header}, method="GET")
                with urllib.request.urlopen(request, timeout=5) as response:
                    response.read()
        return dict(server.registration)
    finally:
        server.shutdown()
        server.server_close()
        thread.join(timeout=5)


def _locations(credentials, kind_substr):
    chosen = [item for item in credentials if kind_substr in item.kind or kind_substr == ""]
    return ", ".join(item.location() for item in chosen) or "(none)"


class DdnsEmbeddedCredentialTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.credentials = embedded_provider_credentials(REPO_ROOT)
        cls.update_urls = _update_targets(REPO_ROOT)

    def test_http_client_password_is_not_embedded(self):
        """update_ddns must not place a source literal in the Basic password."""
        leaked = [
            item
            for item in self.credentials
            if item.kind in {"define", "assignment", "http-client-password", "basic-header-literal"}
        ]
        self.assertFalse(
            leaked,
            "provider account password is embedded for the HTTP client update at "
            + _locations(leaked, ""),
        )

    def test_manual_basic_header_password_is_not_embedded(self):
        """The user:password Authorization path must not embed the account password."""
        leaked = [item for item in self.credentials if item.kind == "manual-basic-header"]
        # The manual path calls the same macros. A password define it expands is the leak
        # even when the snprintf itself is commented out.
        if not leaked:
            leaked = [item for item in self.credentials if item.kind == "define"]
        self.assertFalse(
            leaked,
            "provider account password is embedded for the manual Basic header at "
            + _locations(leaked, ""),
        )

    def test_recovered_credentials_cannot_update_hostname(self):
        """A reader who copies the literals must not authorize a hostname update."""
        registration = replay_authenticated_updates(self.credentials, self.update_urls)
        self.assertFalse(
            registration,
            "credentials copied from the client source authorized a dynamic DNS "
            "hostname update for " + ", ".join(sorted(registration)),
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
