import hashlib
import io
import json
import os
import sys
import tempfile
import unittest
import urllib.error
from unittest import mock

from tools import deploy_defaults


class Response:
    def __init__(self, status, body):
        self.status = status
        self.body = body

    def __enter__(self):
        return self

    def __exit__(self, *args):
        pass

    def read(self):
        return self.body


class DeployDefaultsTests(unittest.TestCase):
    def run_deploy(self, stage_status=200, checksum=None, commit_status=200):
        calls = []
        payload = b'{"widgets": {}}'

        def urlopen(request, timeout):
            path = request.full_url.split("/api/eez-device/", 1)[1]
            calls.append(path)
            if path == "deploy/begin":
                return Response(200, b'{"deploy_id":"test"}')
            if "/file?" in path:
                body = json.dumps({"sha256": checksum or hashlib.sha256(payload).hexdigest()}).encode()
                if stage_status != 200:
                    raise urllib.error.HTTPError(request.full_url, stage_status, "error", {}, io.BytesIO(body))
                return Response(200, body)
            if path.endswith("/commit") and commit_status != 200:
                raise urllib.error.HTTPError(request.full_url, commit_status, "error", {}, io.BytesIO(b"rejected"))
            return Response(200, b"{}")

        with tempfile.TemporaryDirectory() as root:
            for directory in ("DefaultScreens", "DefaultImages"):
                os.mkdir(os.path.join(root, directory))
            with open(os.path.join(root, "DefaultScreens", "start_up_screen.json"), "wb") as f:
                f.write(payload)
            with mock.patch.object(deploy_defaults, "ROOT", root), \
                 mock.patch.object(sys, "argv", ["deploy_defaults.py"]), \
                 mock.patch("urllib.request.urlopen", side_effect=urlopen):
                result = deploy_defaults.main()
        return result, calls

    def test_staging_failure_aborts_without_commit(self):
        result, calls = self.run_deploy(stage_status=400)
        self.assertEqual(result, 2)
        self.assertIn("deploy/test/abort", calls)
        self.assertNotIn("deploy/test/commit", calls)

    def test_checksum_mismatch_aborts_without_commit(self):
        result, calls = self.run_deploy(checksum="wrong")
        self.assertEqual(result, 2)
        self.assertIn("deploy/test/abort", calls)
        self.assertNotIn("deploy/test/commit", calls)

    def test_commit_failure_returns_error_and_aborts(self):
        result, calls = self.run_deploy(commit_status=422)
        self.assertEqual(result, 2)
        self.assertIn("deploy/test/commit", calls)
        self.assertIn("deploy/test/abort", calls)

    def test_success_commits_without_abort(self):
        result, calls = self.run_deploy()
        self.assertEqual(result, 0)
        self.assertIn("deploy/test/commit", calls)
        self.assertNotIn("deploy/test/abort", calls)


if __name__ == "__main__":
    unittest.main()
