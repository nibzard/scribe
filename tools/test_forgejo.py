#!/usr/bin/env python3
"""The tests of `tools/forgejo.py`.

The tests run the commands against a small server on this computer. The server
keeps each request and gives the answers that the API of the host gives. Thus
the tests cover the path, the headers and the JSON body of each command. The
real host is not in the tests.

Run the tests from the root of the repository:

    python3 -m unittest tools/test_forgejo.py
"""

import contextlib
import io
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import forgejo  # noqa: E402

REPO = "nibzard/scribe"
TOKEN = "token-for-the-tests"
TOOL = pathlib.Path(__file__).resolve().with_name("forgejo.py")


class Record:
    def __init__(self, method, target, headers, body):
        self.method = method
        self.path = target.split("?")[0]
        self.query = target.split("?")[1] if "?" in target else ""
        self.authorization = headers.get("Authorization")
        self.content_type = headers.get("Content-Type")
        self.raw = body
        try:
            self.json = json.loads(body.decode("utf-8")) if body else None
        except ValueError:
            self.json = "<not JSON>"


class FakeForgejo(BaseHTTPRequestHandler):
    """The API of the host, with canned answers."""

    records = []
    answers = {}

    def log_message(self, format, *args):  # noqa: A002 - the name is from the base class
        pass

    def answer(self, method):
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length) if length else b""
        type(self).records.append(Record(method, self.path, self.headers, body))
        status, payload = type(self).answers.get((method, self.path.split("?")[0]), (404, {"message": "Not Found"}))
        data = b"" if payload is None else json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        self.answer("GET")

    def do_POST(self):
        self.answer("POST")

    def do_PATCH(self):
        self.answer("PATCH")


ISSUE = {"number": 12, "state": "open", "title": "Arrow key repeat", "html_url": f"https://host/{REPO}/issues/12",
         "labels": [{"name": "bug"}], "body": "The body."}
PULL = {"number": 48, "state": "open", "title": "Wi-Fi policy", "html_url": f"https://host/{REPO}/pulls/48",
        "labels": [], "body": ""}
COMMENT = {"id": 7, "html_url": f"https://host/{REPO}/issues/12#comment-7", "body": "Done."}
LABEL = {"id": 3, "name": "bug", "color": "e11d21"}
RELEASE = {"tag_name": "v0.3.0", "name": "Release 0.3.0", "html_url": f"https://host/{REPO}/releases/tag/v0.3.0"}
CLOSED_ISSUE = dict(ISSUE, state="closed")
ROOT = f"/repos/{REPO}"


class ForgejoTestCase(unittest.TestCase):
    def setUp(self):
        FakeForgejo.records = []
        FakeForgejo.answers = {}
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), FakeForgejo)
        self.url = f"http://127.0.0.1:{self.server.server_address[1]}"
        threading.Thread(target=self.server.serve_forever, args=(0.02,), daemon=True).start()
        self.environment = {"FORGEJO_URL": self.url, "FORGEJO_REPO": REPO, "FORGEJO_TOKEN": TOKEN}
        self.origin = "git@git.aor.fyi:nibzard/scribe"

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()

    def call(self, *arguments, stdin=b"", environment=None):
        """Run one command in this process. The result is (status, output, errors, records)."""
        env = dict(self.environment if environment is None else environment)
        out, err = io.StringIO(), io.StringIO()
        with mock.patch.dict(os.environ, env, clear=True), \
                mock.patch.object(forgejo, "origin_url", lambda: self.origin), \
                mock.patch.object(sys, "stdin", io.TextIOWrapper(io.BytesIO(stdin))), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            status = forgejo.main(list(arguments))
        return status, out.getvalue(), err.getvalue(), list(FakeForgejo.records)

    def answer(self, method, path, status, payload):
        FakeForgejo.answers[(method, "/api/v1" + path)] = (status, payload)

    def write_file(self, data):
        """A file with these bytes. The file goes away with the test."""
        folder = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, folder, ignore_errors=True)
        path = pathlib.Path(folder) / "text.md"
        path.write_bytes(data)
        return str(path)

    def setUpStandardAnswers(self):
        self.answer("GET", "/version", 200, {"version": "15.0.14"})
        self.answer("GET", f"{ROOT}/issues", 200, [ISSUE, CLOSED_ISSUE])
        self.answer("GET", f"{ROOT}/issues/12", 200, ISSUE)
        self.answer("POST", f"{ROOT}/issues", 201, ISSUE)
        self.answer("POST", f"{ROOT}/issues/12/comments", 201, COMMENT)
        self.answer("PATCH", f"{ROOT}/issues/12", 201, CLOSED_ISSUE)
        self.answer("GET", f"{ROOT}/labels", 200, [LABEL])
        self.answer("GET", f"{ROOT}", 200, {"default_branch": "main"})
        self.answer("GET", f"{ROOT}/pulls", 200, [PULL])
        self.answer("GET", f"{ROOT}/pulls/48", 200, PULL)
        self.answer("POST", f"{ROOT}/pulls", 201, PULL)
        self.answer("POST", f"{ROOT}/pulls/48/merge", 200, None)
        self.answer("GET", f"{ROOT}/releases", 200, [RELEASE])
        self.answer("POST", f"{ROOT}/releases", 201, RELEASE)


class CommandTests(ForgejoTestCase):
    def setUp(self):
        super().setUp()
        self.setUpStandardAnswers()

    def test_version_prints_the_version_of_the_host(self):
        status, out, err, records = self.call("version")
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(out.strip(), "Forgejo 15.0.14")
        self.assertEqual((records[0].method, records[0].path), ("GET", "/api/v1/version"))

    def test_every_request_has_the_token_in_the_header(self):
        self.call("issue", "list")
        self.assertEqual(FakeForgejo.records[0].authorization, f"token {TOKEN}")

    def test_issue_list_asks_for_issues_without_pull_requests(self):
        status, out, err, records = self.call("issue", "list")
        self.assertEqual((status, err), (0, ""))
        record = records[0]
        self.assertEqual((record.method, record.path), ("GET", f"/api/v1{ROOT}/issues"))
        self.assertEqual(record.query, "state=open&type=issues&limit=50")
        self.assertEqual(out.splitlines(), [
            "#12 [open] Arrow key repeat (https://host/nibzard/scribe/issues/12)",
            "#12 [closed] Arrow key repeat (https://host/nibzard/scribe/issues/12)",
        ])

    def test_issue_list_passes_the_state_and_the_limit(self):
        self.call("issue", "list", "--state", "closed", "--limit", "5")
        self.assertEqual(FakeForgejo.records[0].query, "state=closed&type=issues&limit=5")

    def test_issue_list_gives_json(self):
        for arguments in (("issue", "list", "--json"), ("--json", "issue", "list")):
            with self.subTest(arguments=arguments):
                status, out, err, _ = self.call(*arguments)
                self.assertEqual((status, err), (0, ""))
                self.assertEqual(json.loads(out), [ISSUE, CLOSED_ISSUE])

    def test_issue_list_is_empty(self):
        self.answer("GET", f"{ROOT}/issues", 200, [])
        status, out, err, _ = self.call("issue", "list")
        self.assertEqual((status, out.strip(), err), (0, "None.", ""))

    def test_issue_create_sends_the_title_and_the_body_as_json(self):
        path = self.write_file(b"\xef\xbb\xbf## Summary\r\nA \xe2\x80\x9cquoted\xe2\x80\x9d \xc5\xa0\xc4\x90\xc4\x8c\xc4\x86\xc5\xbd.\r\n")
        status, out, err, records = self.call(
            "issue", "create", "--title", 'FIX — "Boot" loop: capture \\ the reason', "--body-file", path,
            "--label", "3", "--label", "4")
        self.assertEqual((status, err), (0, ""))
        record = records[0]
        self.assertEqual((record.method, record.path), ("POST", f"/api/v1{ROOT}/issues"))
        self.assertEqual(record.content_type, "application/json")
        self.assertEqual(record.json, {
            "title": 'FIX — "Boot" loop: capture \\ the reason',
            "body": "## Summary\nA “quoted” ŠĐČĆŽ.\n",
            "labels": [3, 4],
        })
        self.assertIn("#12 [open] Arrow key repeat", out)

    def test_issue_create_without_a_body(self):
        self.call("issue", "create", "--title", "Title")
        self.assertEqual(FakeForgejo.records[0].json, {"title": "Title"})

    def test_issue_create_reads_the_body_from_the_input(self):
        status, _, err, records = self.call(
            "issue", "create", "--title", "T", "--body-file", "-", stdin="Ünïcode\n".encode("utf-8"))
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(records[0].json, {"title": "T", "body": "Ünïcode\n"})

    def test_issue_create_refuses_a_file_that_is_not_utf8(self):
        # Five bytes of Windows-1252 (for example the text of an old editor). They are not UTF-8.
        path = self.write_file(bytes([0x80, 0xA0, 0xA1, 0xDE, 0xFF]))
        status, out, err, records = self.call("issue", "create", "--title", "T", "--body-file", path)
        self.assertEqual((status, records), (1, []))
        self.assertIn("not text in UTF-8", err)

    def test_issue_comment_sends_the_body(self):
        status, out, err, records = self.call("issue", "comment", "12", "--body-file", "-", stdin=b"Done.")
        self.assertEqual((status, err), (0, ""))
        record = records[0]
        self.assertEqual((record.method, record.path), ("POST", f"/api/v1{ROOT}/issues/12/comments"))
        self.assertEqual(record.json, {"body": "Done."})
        self.assertIn(COMMENT["html_url"], out)

    def test_issue_comment_with_blank_text_sends_nothing(self):
        status, _, err, records = self.call("issue", "comment", "12", "--body-file", "-", stdin=b"  \n")
        self.assertEqual((status, records), (1, []))
        self.assertIn("no text", err)

    def test_issue_close_comments_then_closes(self):
        status, out, err, records = self.call("issue", "close", "12", "--body-file", "-", stdin=b"Merged.")
        self.assertEqual((status, err), (0, ""))
        self.assertEqual([(r.method, r.path, r.json) for r in records], [
            ("POST", f"/api/v1{ROOT}/issues/12/comments", {"body": "Merged."}),
            ("PATCH", f"/api/v1{ROOT}/issues/12", {"state": "closed"}),
        ])
        self.assertIn("#12 is closed", out)

    def test_issue_close_without_a_comment(self):
        self.call("issue", "close", "12")
        self.assertEqual([(r.method, r.json) for r in FakeForgejo.records], [("PATCH", {"state": "closed"})])

    def test_issue_edit_sends_only_the_changes(self):
        edited = dict(ISSUE, title="Arrow key repeat and word skipping")
        self.answer("PATCH", f"{ROOT}/issues/12", 201, edited)
        status, out, err, records = self.call(
            "issue", "edit", "12", "--title", "Arrow key repeat and word skipping", "--body-file", "-",
            stdin="## Summary\nNew body.\n".encode("utf-8"))
        self.assertEqual((status, err), (0, ""))
        self.assertEqual([(r.method, r.path, r.json) for r in records], [
            ("PATCH", f"/api/v1{ROOT}/issues/12",
             {"title": "Arrow key repeat and word skipping", "body": "## Summary\nNew body.\n"}),
        ])
        self.assertEqual(out.strip(), "#12 [open] Arrow key repeat and word skipping (https://host/nibzard/scribe/issues/12)")

    def test_issue_edit_without_a_change_sends_nothing(self):
        status, _, err, records = self.call("issue", "edit", "12")
        self.assertEqual((status, records), (1, []))
        self.assertIn("Nothing to change", err)

    def test_label_list_gives_the_ids(self):
        status, out, err, records = self.call("label", "list")
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(records[0].path, f"/api/v1{ROOT}/labels")
        self.assertEqual(out.strip(), "3  bug  #e11d21")

    def test_pr_list_does_not_ask_for_issues(self):
        status, out, err, records = self.call("pr", "list")
        self.assertEqual((status, err), (0, ""))
        self.assertEqual((records[0].path, records[0].query), (f"/api/v1{ROOT}/pulls", "state=open&limit=50"))
        self.assertEqual(out.strip(), "#48 [open] Wi-Fi policy (https://host/nibzard/scribe/pulls/48)")

    def test_pr_create_sends_head_base_title_and_body(self):
        status, out, err, records = self.call(
            "pr", "create", "--head", "feat/wifi-policy", "--base", "main", "--title", "Wi-Fi policy",
            "--body-file", "-", stdin=b"Fixes #34.")
        self.assertEqual((status, err), (0, ""))
        record = records[0]
        self.assertEqual((record.method, record.path), ("POST", f"/api/v1{ROOT}/pulls"))
        self.assertEqual(record.json, {"head": "feat/wifi-policy", "base": "main",
                                       "title": "Wi-Fi policy", "body": "Fixes #34."})
        self.assertIn("#48 [open] Wi-Fi policy", out)

    def test_pr_create_asks_the_host_for_the_default_branch(self):
        self.call("pr", "create", "--head", "feat/x", "--title", "T")
        self.assertEqual([(r.method, r.path) for r in FakeForgejo.records],
                         [("GET", f"/api/v1{ROOT}"), ("POST", f"/api/v1{ROOT}/pulls")])
        self.assertEqual(FakeForgejo.records[1].json["base"], "main")

    def test_pr_merge_merges_with_a_merge_commit(self):
        status, out, err, records = self.call("pr", "merge", "48")
        self.assertEqual((status, err), (0, ""))
        self.assertEqual((records[0].path, records[0].json),
                         (f"/api/v1{ROOT}/pulls/48/merge", {"Do": "merge", "delete_branch_after_merge": False}))
        self.assertIn("is merged", out)
        self.assertNotIn("mirror", out)

    def test_pr_merge_with_the_branch_deleted_reminds_the_mirror(self):
        status, out, _, records = self.call("pr", "merge", "48", "--delete-branch")
        self.assertEqual(status, 0)
        self.assertTrue(records[0].json["delete_branch_after_merge"])
        self.assertIn("GitHub mirror keeps it", out)

    def test_release_create_sends_the_tag_the_title_and_the_notes(self):
        status, out, err, records = self.call(
            "release", "create", "--tag", "v0.3.0", "--title", "Release 0.3.0",
            "--notes-file", "-", "--target", "main", stdin=b"- Notes\n")
        self.assertEqual((status, err), (0, ""))
        record = records[0]
        self.assertEqual((record.method, record.path), ("POST", f"/api/v1{ROOT}/releases"))
        self.assertEqual(record.json, {"tag_name": "v0.3.0", "name": "Release 0.3.0",
                                       "body": "- Notes\n", "target_commitish": "main"})
        self.assertIn("v0.3.0", out)

    def test_release_list(self):
        status, out, err, _ = self.call("release", "list")
        self.assertEqual((status, err), (0, ""))
        self.assertIn("v0.3.0  Release 0.3.0", out)

    def test_show_prints_the_detail(self):
        status, out, err, _ = self.call("issue", "show", "12")
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(out.splitlines()[:3], ["#12 [open] Arrow key repeat", ISSUE["html_url"], "Labels: bug"])


class ErrorTests(ForgejoTestCase):
    def test_no_token_sends_nothing_and_explains(self):
        status, out, err, records = self.call("issue", "list", environment={"FORGEJO_REPO": REPO})
        self.assertEqual((status, records), (2, []))
        self.assertEqual(out, "")
        self.assertIn("FORGEJO_TOKEN is empty", err)
        self.assertIn("write:issue", err)
        self.assertIn(f"https://git.aor.fyi/{REPO}/issues", err)

    def test_no_token_gives_the_address_to_make_a_pull_request(self):
        status, _, err, records = self.call("pr", "create", "--head", "feat/x y", "--title", "T",
                                            environment={"FORGEJO_REPO": REPO})
        self.assertEqual((status, records), (2, []))
        self.assertIn(f"https://git.aor.fyi/{REPO}/compare/main...feat/x%20y", err)

    def test_an_origin_on_another_host_stops_the_command(self):
        self.origin = "git@github.com:nibzard/scribe"
        status, out, err, records = self.call("issue", "list", environment={
            "FORGEJO_TOKEN": TOKEN, "FORGEJO_URL": self.url})
        self.assertEqual((status, records, out), (2, [], ""))
        # The message names the host of the remote and the host of the command.
        self.assertIn("The remote `origin` is on `github.com`, not on `127.0.0.1`.\n"
                      "This machine is not configured for the host.", err)

    def test_no_remote_on_the_host_stops_the_command_and_names_the_host(self):
        # A repository without a remote, and a clone of a folder: its remote is a path.
        for origin in ("", "/home/user/scribe"):
            with self.subTest(origin=origin):
                self.origin = origin
                status, out, err, records = self.call("issue", "list", environment={
                    "FORGEJO_TOKEN": TOKEN, "FORGEJO_URL": self.url})
                self.assertEqual((status, records, out), (2, [], ""))
                self.assertIn("The repository has no remote `origin` on `127.0.0.1`.\n"
                              "Set FORGEJO_REPO to `owner/name`, or run the command in the repository.", err)

    def test_a_refused_request_prints_the_message_of_the_host(self):
        self.answer("POST", f"{ROOT}/issues", 422, {"message": "Title cannot be empty."})
        status, out, err, _ = self.call("issue", "create", "--title", " ")
        self.assertEqual((status, out), (1, ""))
        self.assertIn("HTTP 422", err)
        self.assertIn("Title cannot be empty.", err)

    def test_a_request_without_a_scope_prints_the_help_of_the_token(self):
        self.answer("GET", f"{ROOT}/issues", 403, {"message": "token does not have at least one of required scope(s)"})
        status, _, err, _ = self.call("issue", "list")
        self.assertEqual(status, 1)
        self.assertIn("required scope", err)
        self.assertIn("Settings > Applications", err)

    def test_a_missing_number_is_a_404(self):
        status, _, err, _ = self.call("issue", "show", "999")
        self.assertEqual(status, 1)
        self.assertIn("HTTP 404", err)
        self.assertIn("does not exist", err)

    def test_an_answer_that_is_not_json_is_an_error(self):
        class Broken(FakeForgejo):
            def answer(self, method):
                type(self).records.append(Record(method, self.path, self.headers, b""))
                self.send_response(200)
                self.send_header("Content-Length", "9")
                self.end_headers()
                self.wfile.write(b"<html>...")

        self.server.RequestHandlerClass = Broken
        status, _, err, _ = self.call("issue", "list")
        self.assertEqual(status, 1)
        self.assertIn("not JSON", err)

    def test_the_token_is_never_in_the_output(self):
        self.answer("GET", f"{ROOT}/issues", 500, {"message": f"server error with {TOKEN}"})
        status, out, err, _ = self.call("issue", "list")
        self.assertNotIn(TOKEN, out)
        self.assertEqual(status, 1)
        # The message of the host can hold anything. The token goes out of it.
        self.assertNotIn(TOKEN, err)

    def test_a_token_in_the_url_is_refused(self):
        status, _, err, records = self.call(
            "issue", "list", environment={"FORGEJO_TOKEN": TOKEN, "FORGEJO_URL": f"https://user:{TOKEN}@host"})
        self.assertEqual((status, records), (2, []))
        self.assertIn("FORGEJO_URL", err)
        self.assertNotIn(TOKEN, err)


class AddressTests(unittest.TestCase):
    def test_the_forms_of_the_address_of_a_remote(self):
        cases = {
            "git@git.aor.fyi:nibzard/scribe": ("git.aor.fyi", "nibzard/scribe"),
            "git@git.aor.fyi:nibzard/scribe.git": ("git.aor.fyi", "nibzard/scribe"),
            "ssh://git@git.aor.fyi:2222/nibzard/scribe.git": ("git.aor.fyi", "nibzard/scribe"),
            "https://git.aor.fyi/nibzard/scribe": ("git.aor.fyi", "nibzard/scribe"),
            "https://user:secret@git.aor.fyi/nibzard/scribe.git": ("git.aor.fyi", "nibzard/scribe"),
            "https://git.aor.fyi:443/nibzard/scribe": ("git.aor.fyi", "nibzard/scribe"),
        }
        for url, expected in cases.items():
            with self.subTest(url=url):
                self.assertEqual(forgejo.repo_from_origin(url), expected)

    def test_an_address_without_a_repository(self):
        for url in ("", "git@git.aor.fyi:nibzard", "https://git.aor.fyi/", "C:\\code\\scribe"):
            with self.subTest(url=url):
                self.assertEqual(forgejo.repo_from_origin(url), (None, None))


@contextlib.contextmanager
def temporary_repository(origin=None):
    """An empty repository on the disk, with `origin` at `origin` when `origin` is given.

    The rules of git of the user and of the system have no effect in the repository and in the
    command of the test: a rule can change the address of a remote to the address of the host.
    """
    folder = tempfile.mkdtemp()
    environment = dict(os.environ, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")
    try:
        subprocess.run(["git", "init", "--quiet"], cwd=folder, env=environment,
                       capture_output=True, check=True)
        if origin is not None:
            subprocess.run(["git", "remote", "add", "origin", origin], cwd=folder, env=environment,
                           capture_output=True, check=True)
        yield folder, environment
    finally:
        shutil.rmtree(folder, ignore_errors=True)


@unittest.skipUnless(shutil.which("git"), "the tool reads the remote of a repository with git")
class RepositoryTests(unittest.TestCase):
    """The command in a repository on the disk, with the git of the machine. There is no token:
    nothing goes out. The tests read the remote through git, where the other tests give it."""

    @staticmethod
    def command_in(folder, environment, *arguments):
        """Run the tool in `folder`. The three variables of the configuration have no value."""
        environment = {name: value for name, value in environment.items()
                       if not name.startswith("FORGEJO_")}
        return subprocess.run([sys.executable, TOOL, *arguments], cwd=folder, env=environment,
                              capture_output=True, text=True, check=False)

    def test_the_remote_of_the_repository_names_the_pages_of_the_repository(self):
        with temporary_repository("git@git.aor.fyi:nibzard/scribe") as (folder, environment):
            result = self.command_in(folder, environment, "issue", "list")
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertEqual(result.stdout, "")
        self.assertIn("FORGEJO_TOKEN is empty", result.stderr)
        self.assertIn(f"https://git.aor.fyi/{REPO}/issues", result.stderr)

    def test_a_remote_on_another_host_stops_the_command(self):
        # A checkout that a service of a different host made: its remote is not on the host.
        with temporary_repository("https://github.com/nibzard/scribe") as (folder, environment):
            result = self.command_in(folder, environment, "issue", "list")
        self.assertEqual((result.returncode, result.stdout), (2, ""), result.stderr)
        self.assertIn("The remote `origin` is on `github.com`, not on `git.aor.fyi`.", result.stderr)
        self.assertNotIn("FORGEJO_TOKEN is empty", result.stderr)

    def test_no_remote_on_the_host_stops_the_command(self):
        # A clone of a folder on this computer, and a repository without a remote.
        for origin in (None, "/home/user/scribe"):
            with self.subTest(origin=origin), temporary_repository(origin) as (folder, environment):
                result = self.command_in(folder, environment, "issue", "list")
            self.assertEqual((result.returncode, result.stdout), (2, ""), result.stderr)
            self.assertIn("The repository has no remote `origin` on `git.aor.fyi`.", result.stderr)
            self.assertNotIn("FORGEJO_TOKEN is empty", result.stderr)

    def test_the_usage_names_each_command(self):
        root = pathlib.Path(__file__).resolve().parent.parent
        # With --help and without a command, the tool prints the same list.
        for arguments in (["--help"], []):
            with self.subTest(arguments=arguments):
                result = subprocess.run([sys.executable, str(root / "tools" / "forgejo.py"), *arguments],
                                        capture_output=True, text=True, check=False)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stderr, "")
                for command in ("issue", "label", "pr", "release", "version"):
                    self.assertIn(command, result.stdout)


if __name__ == "__main__":
    unittest.main()
