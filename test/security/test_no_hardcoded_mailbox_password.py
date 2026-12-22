"""Mailbox passwords must not be recoverable from the published source tree.

Alarm mail reads the sender password from device configuration at runtime.
The same tree also stores mailbox password literals in comments and in
preprocessor-disabled blocks. A reader of the repository sees those literals
without compiling the firmware, so stripping comments or leaving the code
under `#if 0` does not remove the exposure.

This test fails while any such literal remains, and passes once mailbox
password sinks no longer carry one. It never prints a literal it finds.
"""

import re
import unittest
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[2]
SOURCE_SUFFIXES = {".c", ".h", ".cpp", ".hpp", ".inc", ".md", ".txt"}
SKIP_DIRS = {".git", "build", "managed_components"}

# Mailbox credential sinks. Generic password fields (Wi-Fi, BACnet device
# communication control) are a different store and are not this check.
SINK = re.compile(
    r"(?<![A-Za-z0-9_])"
    r"(?:SENDER_PASSWORD\d*|sender_password|Email_Setting\s*\.\s*reg\s*\.\s*password)"
    r"(?![A-Za-z0-9_])"
)
STRING_LITERAL = re.compile(r'"((?:\\.|[^"\\])*)"')
FORMAT_ONLY = re.compile(
    r"(?:%%|%[-+ #0]*\d*(?:\.\d+)?[diuoxXfFeEgGaAcspn]|\s)+"
)


def decode_c_string(body):
    """Decode a C string body. The result is never written to the assertion."""
    out = []
    i = 0
    while i < len(body):
        if body[i] != "\\":
            out.append(body[i])
            i += 1
            continue
        if i + 1 >= len(body):
            break
        nxt = body[i + 1]
        simple = {"n": "\n", "r": "\r", "t": "\t", '"': '"', "\\": "\\", "'": "'"}
        if nxt in simple:
            out.append(simple[nxt])
            i += 2
            continue
        if nxt == "x":
            j = i + 2
            hex_digits = []
            while j < len(body) and body[j] in "0123456789abcdefABCDEF" and len(hex_digits) < 2:
                hex_digits.append(body[j])
                j += 1
            if hex_digits:
                out.append(chr(int("".join(hex_digits), 16)))
                i = j
                continue
        if nxt in "01234567":
            j = i + 1
            oct_digits = []
            while j < len(body) and body[j] in "01234567" and len(oct_digits) < 3:
                oct_digits.append(body[j])
                j += 1
            out.append(chr(int("".join(oct_digits), 8)))
            i = j
            continue
        out.append(nxt)
        i += 2
    return "".join(out)


def is_credential_literal(decoded):
    if decoded == "":
        return False
    return FORMAT_ONLY.fullmatch(decoded) is None


def credential_literals(region):
    """Return decoded mailbox password literals in one source region.

    Adjacent C string literals are concatenated, so splitting a password
    across quoted pieces is still a credential. Format-only strings such as
    "%s" are how the live client copies the configured password and are not
    credentials. The decoded text is not included in assertion messages.
    """
    parts = [decode_c_string(match.group(1)) for match in STRING_LITERAL.finditer(region)]
    found = [part for part in parts if is_credential_literal(part)]
    if len(parts) > 1:
        joined = "".join(parts)
        if is_credential_literal(joined) and not found:
            found.append(joined)
    return found


def _continues_statement(line):
    """True when the password assignment is split onto the next physical line."""
    stripped = line.strip()
    if stripped.startswith("//"):
        return False
    if stripped.endswith("\\") or stripped.endswith(","):
        return True
    if "/*" in line and "*/" not in line.split("/*", 1)[1]:
        return True
    return line.count("(") > line.count(")")


def sink_regions(text):
    """Yield (line_number, region) for each mailbox password sink.

    Regions are raw source, including comments and disabled preprocessor
    blocks. A reader of the file does not run the preprocessor first.
    Comment lines are not joined with the following line, so a neighboring
    mailbox address is not treated as the password.
    """
    lines = text.splitlines()
    index = 0
    while index < len(lines):
        if not SINK.search(lines[index]):
            index += 1
            continue
        end = index
        while _continues_statement(lines[end]) and end + 1 < len(lines) and end - index < 8:
            end += 1
        region = "\n".join(lines[index : end + 1])
        yield index + 1, region
        index = end + 1


def recoverable_mailbox_passwords(root):
    """Locations where a repo reader can copy a mailbox password literal."""
    hits = []
    for path in sorted(root.rglob("*")):
        if not path.is_file():
            continue
        if any(part in SKIP_DIRS for part in path.relative_to(root).parts):
            continue
        if path.suffix.lower() not in SOURCE_SUFFIXES:
            continue
        if path.resolve() == Path(__file__).resolve():
            continue
        try:
            text = path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        relative = path.relative_to(root).as_posix()
        for line_number, region in sink_regions(text):
            literals = credential_literals(region)
            if literals:
                hits.append(f"{relative}:{line_number}")
    return hits


class MailboxPasswordSourceTests(unittest.TestCase):
    def test_scanner_sees_comments_and_disabled_blocks(self):
        """A later edit that only comments the password out must still fail."""
        sample = "\n".join(
            [
                "#if 0",
                '#define SENDER_PASSWORD1 "placeholder-secret"',
                "#endif",
                '//#define SENDER_PASSWORD "placeholder-secret"//"placeholder-other"',
                '/* memcpy(Email_Setting.reg.password, "placeholder-secret", 18); */',
                'snprintf(sender_password, 60, "%s", Email_Setting.reg.password);',
                "char sender_password[20];",
            ]
        )
        regions = list(sink_regions(sample))
        recovered = [region for _, region in regions if credential_literals(region)]
        self.assertEqual(len(recovered), 3)

        split = "\n".join(
            [
                '//#define SENDER_PASSWORD "placeholder-secret"',
                '//#define RECIPIENT_MAIL "mailbox@example.com"',
                "memcpy(Email_Setting.reg.password,",
                '    "placeholder-secret", 18);',
            ]
        )
        recovered_lines = [
            line for line, region in sink_regions(split) if credential_literals(region)
        ]
        self.assertEqual(recovered_lines, [1, 3])

    def test_published_tree_has_no_recoverable_mailbox_password(self):
        hits = recoverable_mailbox_passwords(REPO_ROOT)
        self.assertEqual(
            hits,
            [],
            "A reader of this repository can still copy a mailbox password "
            "literal from comments or disabled code at: " + ", ".join(hits),
        )


if __name__ == "__main__":
    unittest.main()
