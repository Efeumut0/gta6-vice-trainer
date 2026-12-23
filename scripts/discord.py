"""Post the GitHub event that started this workflow to the trainer's Discord server, as its bot.

New releases go to #announcements; commits, pull requests, issues and failed builds go to #dev-log.
Titles and names in an event can come from anyone, so nothing in them can ping people.
"""
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request

ANNOUNCEMENTS = "1585155836152647730"
DEV_LOG = "1585158751529472130"
RELEASE_PINGS = "1585158733367873677"  # the role members pick when they join
TEAL, CORAL, GREEN, RED, GREY, PURPLE = 0x78D5CC, 0xFFAB88, 0x4DDB7A, 0xFF5A4F, 0x8A9BA8, 0xA371F7


def request(url, headers, body=None):
    for _ in range(5):
        call = urllib.request.Request(url, headers=headers, data=json.dumps(body).encode() if body else None)
        try:
            with urllib.request.urlopen(call, timeout=20) as answer:
                return json.load(answer)
        except urllib.error.HTTPError as error:
            if error.code != 429:
                raise SystemExit(f"{url}: {error.code} {error.read().decode(errors='replace')[:300]}")
            time.sleep(float(error.headers.get("Retry-After", 2)))
    raise SystemExit(f"{url}: still rate limited")


def github(path):
    return request(f"https://api.github.com/repos/{os.environ['GITHUB_REPOSITORY']}/{path}",
                   {"Authorization": "Bearer " + os.environ["GH_TOKEN"], "Accept": "application/vnd.github+json"})


def cut(text, limit):
    return text if len(text) <= limit else text[:limit - 3] + "..."


def plain(text):
    """Shown as written: no markdown, links or code from the text itself."""
    return re.sub(r"([\\`*_~|\[\]()<>#])", r"\\\1", text)


def subject(message):
    return message.split("\n", 1)[0]


def embed(color, title, url, description="", author=None):
    out = {"color": color, "title": cut(title, 250), "url": url}
    if description:
        out["description"] = description
    if author:
        out["author"] = {"name": author["login"], "url": author["html_url"], "icon_url": author["avatar_url"]}
    return out


def pushed(event):
    commits = event["commits"]
    if not commits:
        return None
    lines = [f"[`{c['id'][:7]}`]({c['url']}) {plain(cut(subject(c['message']), 150))}" for c in commits[:10]]
    if len(commits) > 10:
        lines.append(f"and {len(commits) - 10} more")
    count = "1 commit" if len(commits) == 1 else f"{len(commits)} commits"
    return DEV_LOG, embed(TEAL, f"{count} pushed", event["compare"], "\n".join(lines), event["sender"])


def pull_request(event):
    pull, action = event["pull_request"], event["action"]
    if action == "closed":
        action, color = ("merged", PURPLE) if pull["merged"] else ("closed", GREY)
    else:
        color = GREEN
    return DEV_LOG, embed(color, f"Pull request #{pull['number']} {action}: {pull['title']}", pull["html_url"],
                          author=event["sender"])


def issue(event):
    item, action = event["issue"], event["action"]
    return DEV_LOG, embed(GREY if action == "closed" else CORAL, f"Issue #{item['number']} {action}: {item['title']}",
                          item["html_url"], author=event["sender"])


def build_finished(event):
    run = event["workflow_run"]
    if run["conclusion"] in ("failure", "timed_out", "startup_failure"):
        what = "Release" if run["event"] == "workflow_dispatch" else "Build"
        return DEV_LOG, embed(RED, f"{what} failed", run["html_url"], plain(cut(run["display_title"], 200)), run["actor"])
    if run["event"] != "workflow_dispatch" or run["conclusion"] != "success":
        return None
    releases = [r for r in github("releases?per_page=5") if not r["draft"] and not r["prerelease"]]
    # A preview, or a run that found its release already published, has nothing to announce.
    if not releases or releases[0]["published_at"] < run["created_at"]:
        return None
    release = releases[0]
    changes = []
    if len(releases) > 1:
        commits = github(f"compare/{releases[1]['tag_name']}...{release['tag_name']}")["commits"]
        changes = [subject(c["commit"]["message"]) for c in commits if len(c["parents"]) == 1]
        changes = [f"- {plain(cut(text, 200))}" for text in changes if not re.fullmatch(r"Release v[\d.]+", text)]
    if len(changes) > 12:
        changes = changes[:12] + [f"- and {len(changes) - 12} more"]
    archive = next((a["browser_download_url"] for a in release["assets"] if a["name"].endswith(".zip")), release["html_url"])
    text = "\n".join((["**What's new**"] + changes + [""] if changes else []) + [
        f"**[Download the ZIP]({archive})**", "With automatic updates on, it installs itself after you close the game."])
    return ANNOUNCEMENTS, embed(CORAL, f"GTA 6 Vice Trainer {release['tag_name']}", release["html_url"], text)


HANDLERS = {"push": pushed, "pull_request_target": pull_request, "issues": issue, "workflow_run": build_finished}


def message(name, event):
    made = HANDLERS[name](event)
    if not made:
        return None
    channel, content = made
    body = {"embeds": [content], "allowed_mentions": {"parse": []}}
    if channel == ANNOUNCEMENTS:
        body["content"] = f"<@&{RELEASE_PINGS}>"
        body["allowed_mentions"] = {"roles": [RELEASE_PINGS]}
    return channel, body


def main():
    with open(os.environ["GITHUB_EVENT_PATH"], encoding="utf-8") as file:
        made = message(os.environ["GITHUB_EVENT_NAME"], json.load(file))
    if not made:
        print("Nothing to post")
        return
    token = os.environ.get("DISCORD_BOT_TOKEN", "").strip()
    if not token:
        print("::warning::The DISCORD_BOT_TOKEN secret is not set, so nothing was posted")
        return
    channel, body = made
    request(f"https://discord.com/api/v10/channels/{channel}/messages",
            {"Authorization": "Bot " + token, "Content-Type": "application/json",
             "User-Agent": "DiscordBot (https://github.com, 1.0)"}, body)
    print("Posted:", body["embeds"][0]["title"])


if __name__ == "__main__":
    sys.exit(main())
