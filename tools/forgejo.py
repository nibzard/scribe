#!/usr/bin/env python3
"""The issues, the pull requests and the releases of this repository on Forgejo.

Forgejo is the host of the repository. GitHub is a read-only mirror: the `gh`
CLI can read that mirror, but it cannot open or change anything on the host.

The token comes from the environment variable FORGEJO_TOKEN. Make one in
Forgejo under Settings > Applications > Generate token, with the scopes
`write:issue` and `write:repository`. Do not put a token in a file of the
repository.

Run the commands from the root of the repository:

    python3 tools/forgejo.py issue list [--state open|closed|all] [--limit N]
    python3 tools/forgejo.py issue show <number>
    python3 tools/forgejo.py issue create --title "<title>" [--body-file <file>]
    python3 tools/forgejo.py issue comment <number> --body-file <file>
    python3 tools/forgejo.py issue edit <number> [--title "<title>"] [--body-file <file>]
    python3 tools/forgejo.py issue close <number> [--body-file <file>]
    python3 tools/forgejo.py label list
    python3 tools/forgejo.py pr list [--state open|closed|all] [--limit N]
    python3 tools/forgejo.py pr show <number>
    python3 tools/forgejo.py pr create --head <branch> [--base <branch>] --title "<title>" [--body-file <file>]
    python3 tools/forgejo.py pr merge <number> [--delete-branch]
    python3 tools/forgejo.py release list
    python3 tools/forgejo.py release create --tag <tag> --title "<title>" [--notes-file <file>] [--target <branch>]
    python3 tools/forgejo.py version

Every command accepts `--json` for the complete answer of the API.

The file of `--body-file` and `--notes-file` is text in UTF-8. `-` reads the
standard input.

Environment:
    FORGEJO_TOKEN  The token of the API. The commands need it.
    FORGEJO_URL    The host. The default is https://git.aor.fyi.
    FORGEJO_REPO   The repository as `owner/name`. The default comes from the
                   remote `origin`.

Exit status: 0 when the command succeeds, 1 for a refusal of the host, 2 for a
problem of the configuration (no token, or an origin on another host).
"""

import argparse
import json
import os
import re
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request

DEFAULT_URL = "https://git.aor.fyi"
TOKEN_SCOPES = ("write:issue", "write:repository")
TOKEN_HELP = (
    "Make a token in Forgejo: Settings > Applications > Generate token,\n"
    "with the scopes " + " and ".join(TOKEN_SCOPES) + "."
)


class ForgejoError(Exception):
    """A failure with one message for the user."""


class ConfigurationError(ForgejoError):
    """The machine is not ready: no token, or the origin is on another host."""


class Api:
    """The REST API of one repository."""

    def __init__(self, base_url, token, owner, repo, timeout=30.0):
        self.base_url = base_url.rstrip("/")
        self.token = token
        self.owner = owner
        self.repo = repo
        self.timeout = timeout

    @property
    def repo_path(self):
        return f"/repos/{urllib.parse.quote(self.owner)}/{urllib.parse.quote(self.repo)}"

    def request(self, method, path, query=None, body=None):
        """Send one request.

        The result is the JSON of the answer. The result is None when the
        answer is empty.
        """
        url = f"{self.base_url}/api/v1{path}"
        if query:
            url += "?" + urllib.parse.urlencode(query)
        headers = {"Accept": "application/json", "Authorization": f"token {self.token}"}
        data = None
        if body is not None:
            data = json.dumps(body, ensure_ascii=False).encode("utf-8")
            headers["Content-Type"] = "application/json"
        request = urllib.request.Request(url, data=data, headers=headers, method=method)
        try:
            with urllib.request.urlopen(request, timeout=self.timeout) as answer:
                raw = answer.read()
        except urllib.error.HTTPError as error:
            raise ForgejoError(describe_error(error, method, self.token)) from None
        except urllib.error.URLError as error:
            raise ForgejoError(f"{method} {url} did not reach the host: {error.reason}") from None
        if not raw:
            return None
        try:
            return json.loads(raw.decode("utf-8"))
        except ValueError:
            raise ForgejoError(f"{method} {url}: the answer of the host is not JSON") from None


def describe_error(error, method, token=""):
    """The message for one error of HTTP. The token is never in the message."""
    try:
        payload = json.loads(error.read().decode("utf-8"))
        message = payload.get("message") or payload.get("error") or ""
    except (ValueError, AttributeError, UnicodeDecodeError):
        message = ""
    if token:
        message = message.replace(token, "<token>")
    url = error.url.split("?")[0]
    text = f"The host refused the request: HTTP {error.code} for {method} {url}"
    if message:
        text += f"\n{message}"
    if error.code in (401, 403):
        text += "\nThe token is missing, expired, or it has no scope for this request.\n" + TOKEN_HELP
    elif error.code == 404:
        text += "\nThe repository, the number, or the branch does not exist, or the token cannot see it."
    elif error.code == 409:
        text += "\nThe pull request has a conflict, or the host cannot merge it now."
    return text


def repo_from_origin(url):
    """`owner/name` of one address of a remote, and the name of its host.

    The function accepts the forms `git@host:owner/name`, `ssh://git@host:port/owner/name`
    and `https://host/owner/name`, with or without `.git`.
    """
    url = url.strip()
    forms = (
        re.compile(r"^(?:ssh://)?git@([^:/]+)(?::\d+)?[:/]([^/]+)/([^/]+?)(?:\.git)?/?$"),
        re.compile(r"^https?://(?:[^@/]+@)?([^/:]+)(?::\d+)?/([^/]+)/([^/]+?)(?:\.git)?/?$"),
    )
    for form in forms:
        match = form.match(url)
        if match:
            return match.group(1).lower(), f"{match.group(2)}/{match.group(3)}"
    return None, None


def origin_url():
    """The address of the remote `origin` after the rules of rewrite of git."""
    try:
        result = subprocess.run(["git", "ls-remote", "--get-url", "origin"],
                                capture_output=True, text=True, timeout=10, check=False)
    except (OSError, subprocess.SubprocessError):
        return ""
    return result.stdout.strip() if result.returncode == 0 else ""


def resolve_repo(base_url):
    """The repository as `owner/name` and its pages on the host."""
    configured = os.environ.get("FORGEJO_REPO", "").strip()
    host = urllib.parse.urlparse(base_url).hostname or ""
    if configured:
        owner, _, name = configured.partition("/")
        if not owner or not name:
            raise ConfigurationError(
                f"FORGEJO_REPO is `{configured}`. The format is `owner/name`.")
        return f"{owner}/{name}", f"{base_url.rstrip('/')}/{owner}/{name}"
    origin = origin_url()
    origin_host, repo = repo_from_origin(origin)
    if not repo:
        # `origin` is empty or a path: a clone of a folder has no remote on a host.
        raise ConfigurationError(
            f"The repository has no remote `origin` on `{host}`.\n"
            "Set FORGEJO_REPO to `owner/name`, or run the command in the repository.")
    if origin_host != host:
        raise ConfigurationError(
            f"The remote `origin` is on `{origin_host}`, not on `{host}`.\n"
            "This machine is not configured for the host. Do not work around it:\n"
            "follow the setup of the host, or set FORGEJO_REPO and FORGEJO_URL with care.")
    return repo, f"{base_url.rstrip('/')}/{repo}"


def resolve_url():
    """The host of the API, without a user name or a password."""
    base_url = (os.environ.get("FORGEJO_URL") or DEFAULT_URL).strip().rstrip("/")
    parts = urllib.parse.urlparse(base_url)
    if parts.scheme not in ("http", "https") or not parts.hostname:
        raise ConfigurationError(f"FORGEJO_URL is `{base_url}`. The format is `https://host`.")
    if parts.username or parts.password:
        raise ConfigurationError("Do not put a token in FORGEJO_URL. Use FORGEJO_TOKEN.")
    return base_url


def read_text(path):
    """The text of a file, or None when no file is given.

    The file is text in UTF-8. A byte order mark and the line ends of Windows
    go away.
    """
    if not path:
        return None
    if path == "-":
        raw = sys.stdin.buffer.read()
    else:
        try:
            with open(path, "rb") as source:
                raw = source.read()
        except OSError as error:
            raise ForgejoError(f"Cannot read {path}: {error.strerror}") from None
    try:
        text = raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        raise ForgejoError(f"{path} is not text in UTF-8. Save the file as UTF-8.") from None
    return text.replace("\r\n", "\n")


# The commands. Each one gets the API and the arguments, and gives the JSON
# answer of the host.


def cmd_version(api, args):
    return api.request("GET", "/version")


def cmd_issue_list(api, args):
    return api.request("GET", f"{api.repo_path}/issues",
                       {"state": args.state, "type": "issues", "limit": args.limit})


def cmd_issue_show(api, args):
    return api.request("GET", f"{api.repo_path}/issues/{args.number}")


def cmd_issue_create(api, args):
    body = {"title": args.title}
    text = read_text(args.body_file)
    if text is not None:
        body["body"] = text
    if args.label:
        body["labels"] = args.label
    return api.request("POST", f"{api.repo_path}/issues", body=body)


def cmd_issue_comment(api, args):
    text = read_text(args.body_file)
    if not text or not text.strip():
        raise ForgejoError("The comment has no text. Give the text with --body-file.")
    return api.request("POST", f"{api.repo_path}/issues/{args.number}/comments",
                       body={"body": text})


def cmd_issue_close(api, args):
    text = read_text(args.body_file)
    if text and text.strip():
        api.request("POST", f"{api.repo_path}/issues/{args.number}/comments", body={"body": text})
    return api.request("PATCH", f"{api.repo_path}/issues/{args.number}", body={"state": "closed"})


def cmd_issue_edit(api, args):
    body = {}
    if args.title:
        body["title"] = args.title
    text = read_text(args.body_file)
    if text is not None:
        body["body"] = text
    if not body:
        raise ForgejoError("Nothing to change. Give --title or --body-file.")
    return api.request("PATCH", f"{api.repo_path}/issues/{args.number}", body=body)


def cmd_label_list(api, args):
    return api.request("GET", f"{api.repo_path}/labels", {"limit": args.limit})


def cmd_pr_list(api, args):
    return api.request("GET", f"{api.repo_path}/pulls", {"state": args.state, "limit": args.limit})


def cmd_pr_show(api, args):
    return api.request("GET", f"{api.repo_path}/pulls/{args.number}")


def cmd_pr_create(api, args):
    base = args.base
    if not base:
        base = api.request("GET", api.repo_path)["default_branch"]
    body = {"head": args.head, "base": base, "title": args.title}
    text = read_text(args.body_file)
    if text is not None:
        body["body"] = text
    return api.request("POST", f"{api.repo_path}/pulls", body=body)


def cmd_pr_merge(api, args):
    delete = bool(args.delete_branch)
    api.request("POST", f"{api.repo_path}/pulls/{args.number}/merge",
                body={"Do": "merge", "delete_branch_after_merge": delete})
    return {"number": args.number, "merged": True, "branch_deleted": delete}


def cmd_release_list(api, args):
    return api.request("GET", f"{api.repo_path}/releases", {"limit": args.limit})


def cmd_release_create(api, args):
    body = {"tag_name": args.tag, "name": args.title}
    text = read_text(args.notes_file)
    if text is not None:
        body["body"] = text
    if args.target:
        body["target_commitish"] = args.target
    return api.request("POST", f"{api.repo_path}/releases", body=body)


# The text of the answers.


def one_line(item):
    return f"#{item['number']} [{item['state']}] {item['title']} ({item['html_url']})"


def detail(item):
    lines = [f"#{item['number']} [{item['state']}] {item['title']}", item["html_url"]]
    labels = [label["name"] for label in item.get("labels") or []]
    if labels:
        lines.append("Labels: " + ", ".join(labels))
    if item.get("body"):
        lines.extend(("", item["body"]))
    return "\n".join(lines)


def format_result(command, result):
    if command == "version":
        return f"Forgejo {result['version']}"
    if command in ("issue.list", "pr.list"):
        if not result:
            return "None."
        return "\n".join(one_line(item) for item in result)
    if command in ("issue.show", "pr.show"):
        return detail(result)
    if command == "issue.comment":
        return f"The comment is at {result['html_url']}"
    if command in ("issue.create", "pr.create"):
        return one_line(result)
    if command == "issue.edit":
        return one_line(result)
    if command == "issue.close":

        return f"#{result['number']} is {result['state']} ({result['html_url']})"
    if command == "label.list":
        if not result:
            return "None."
        return "\n".join(f"{label['id']}  {label['name']}  #{label['color']}" for label in result)
    if command == "pr.merge":
        text = f"Pull request #{result['number']} is merged."
        if result["branch_deleted"]:
            text += "\nThe branch is deleted on the host. The GitHub mirror keeps it: delete it there too."
        return text
    if command == "release.list":
        if not result:
            return "None."
        return "\n".join(f"{release['tag_name']}  {release['name']}  ({release['html_url']})" for release in result)
    if command == "release.create":
        return f"{result['tag_name']}  {result['name']}  ({result['html_url']})"
    return json.dumps(result, ensure_ascii=False, indent=2)


def no_token_message(command, args, web):
    """What to do when the machine has no token."""
    pages = {
        "pr.list": f"The pull requests are at {web}/pulls.",
        "release.list": f"The releases are at {web}/releases.",
    }
    if command == "pr.create":
        base = args.base or "main"
        return (f"The environment variable FORGEJO_TOKEN is empty.\n"
                f"Push the branch, then open this address in a browser to make the pull request:\n"
                f"{web}/compare/{urllib.parse.quote(base)}...{urllib.parse.quote(args.head)}\n"
                f"For the commands of the API: {TOKEN_HELP}")
    page = pages.get(command, f"The issues are at {web}/issues.")
    return (f"The environment variable FORGEJO_TOKEN is empty.\n{page}\n"
            f"For the commands of the API: {TOKEN_HELP}")


def build_parser():
    parser = argparse.ArgumentParser(
        description="The issues, the pull requests and the releases of this repository on Forgejo.")
    parser.add_argument("--json", action="store_true", help="print the complete answer of the API")
    objects = parser.add_subparsers(dest="object", required=True, metavar="command")

    def group(name, help_text):
        parent = objects.add_parser(name, help=help_text, description=help_text)
        return parent.add_subparsers(dest="action", required=True, metavar="action")

    def add(name, actions, action, function, help_text):
        command = actions.add_parser(action, help=help_text, description=help_text)
        # `--json` is valid before or after the command.
        command.add_argument("--json", action="store_true", default=argparse.SUPPRESS,
                             help="print the complete answer of the API")
        command.set_defaults(command=f"{name}.{action}" if name else action, run=function)
        return command

    def add_body(command, option, required=False):
        command.add_argument(option, metavar="FILE", required=required,
                             help="the text in UTF-8; `-` reads the standard input")

    def add_list(command):
        command.add_argument("--state", choices=("open", "closed", "all"), default="open")
        command.add_argument("--limit", type=int, default=50)

    issue = group("issue", "The issues.")
    add_list(add("issue", issue, "list", cmd_issue_list,
                 "List the issues. Pull requests are not in the list."))
    add("issue", issue, "show", cmd_issue_show, "Show one issue.").add_argument("number", type=int)
    create = add("issue", issue, "create", cmd_issue_create, "Make an issue.")
    create.add_argument("--title", required=True)
    create.add_argument("--label", type=int, action="append",
                        help="the id of a label; `label list` gives the ids")
    add_body(create, "--body-file")
    comment = add("issue", issue, "comment", cmd_issue_comment, "Add a comment to an issue.")
    comment.add_argument("number", type=int)
    add_body(comment, "--body-file", required=True)
    edit = add("issue", issue, "edit", cmd_issue_edit, "Change the title or the body of an issue.")
    edit.add_argument("number", type=int)
    edit.add_argument("--title")
    add_body(edit, "--body-file")
    close = add("issue", issue, "close", cmd_issue_close,
                "Close an issue, with a last comment when a file is given.")
    close.add_argument("number", type=int)
    add_body(close, "--body-file")

    label = group("label", "The labels.")
    add_list(add("label", label, "list", cmd_label_list, "List the labels with their ids."))

    pull = group("pr", "The pull requests.")
    add_list(add("pr", pull, "list", cmd_pr_list, "List the pull requests."))
    add("pr", pull, "show", cmd_pr_show, "Show one pull request.").add_argument("number", type=int)
    create = add("pr", pull, "create", cmd_pr_create,
                 "Make a pull request from a branch that is on the host.")
    create.add_argument("--head", required=True, metavar="BRANCH")
    create.add_argument("--base", metavar="BRANCH",
                        help="the default is the default branch of the repository")
    create.add_argument("--title", required=True)
    add_body(create, "--body-file")
    merge = add("pr", pull, "merge", cmd_pr_merge, "Merge one pull request with a merge commit.")
    merge.add_argument("number", type=int)
    merge.add_argument("--delete-branch", action="store_true",
                       help="delete the branch on the host. The GitHub mirror keeps it.")

    release = group("release", "The releases.")
    add_list(add("release", release, "list", cmd_release_list, "List the releases."))
    create = add("release", release, "create", cmd_release_create, "Make a release for a tag.")
    create.add_argument("--tag", required=True, metavar="TAG")
    create.add_argument("--title", required=True)
    add_body(create, "--notes-file")
    create.add_argument("--target", metavar="BRANCH", help="the branch of the tag when the tag is new")

    add(None, objects, "version", cmd_version,
        "Print the version of the host. This checks the address and the token.")
    return parser


def run(args):
    """Do one command. The result is the text for the user."""
    base_url = resolve_url()
    repo, web = resolve_repo(base_url)
    token = os.environ.get("FORGEJO_TOKEN", "").strip()
    if not token:
        raise ConfigurationError(no_token_message(args.command, args, web))
    api = Api(base_url, token, *repo.split("/", 1))
    result = args.run(api, args)
    if args.json:
        return json.dumps(result, ensure_ascii=False, indent=2)
    return format_result(args.command, result)


def main(argv=None):
    for stream in (sys.stdout, sys.stderr):
        # A console of Windows cannot show each character of a title.
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="replace")
    parser = build_parser()
    if not (argv if argv is not None else sys.argv[1:]):
        # Without a command, the tool prints the list of the commands. It sends nothing.
        parser.print_help()
        return 0
    args = parser.parse_args(argv)
    try:
        text = run(args)
    except ConfigurationError as error:
        print(error, file=sys.stderr)
        return 2
    except ForgejoError as error:
        print(error, file=sys.stderr)
        return 1
    if text is not None:
        print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
