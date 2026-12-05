import json
import os
from pathlib import Path
import shutil
import subprocess
import sys


Directories = [Entry.strip('"') for Entry in os.get_exec_path()]
SearchPath = os.pathsep.join(Entry for Entry in Directories if Path(Entry).is_absolute())
os.environ["NoDefaultCurrentDirectoryInExePath"] = "1"
GitExecutable = shutil.which("git", path=SearchPath)
Environment = {**os.environ, "GIT_TERMINAL_PROMPT": "0", "GIT_EDITOR": "true", "LC_ALL": "C"}


def Run(Arguments, Root):
    return subprocess.run(Arguments, cwd=Root, env=Environment, stdin=subprocess.DEVNULL, capture_output=True, encoding="utf-8", errors="replace")


def Git(Root, *Arguments):
    return Run([GitExecutable, "--no-pager", "--literal-pathspecs", "-c", "color.ui=false", *Arguments], Root)


def Output(Result):
    return "\n".join(Part.strip() for Part in (Result.stdout, Result.stderr) if Part.strip())[:48000]


def GitValue(Root, *Arguments):
    Result = Git(Root, *Arguments)
    return Result.stdout.strip() if Result.returncode == 0 else ""


def Snapshot(Root):
    Status = Git(Root, "status", "--porcelain=v1", "-z", "--no-renames", "--untracked-files=all")
    if Status.returncode:
        return {"Root": str(Root), "Error": Output(Status)}

    Changes = []
    for Record in Status.stdout.split("\0"):
        if len(Record) < 4:
            continue
        Code = Record[:2]
        Conflict = "U" in Code or Code in ("AA", "DD")
        Changes.append({"Path": Record[3:], "Code": Code, "Conflict": Conflict, "Staged": not Conflict and Code[0] not in " ?"})

    Branch = GitValue(Root, "symbolic-ref", "--quiet", "HEAD").removeprefix("refs/heads/")
    References = GitValue(Root, "for-each-ref", "--format=%(refname)", "refs/heads", "refs/remotes").splitlines()
    return {
        "Root": str(Root),
        "Branch": Branch or "(detached HEAD)",
        "Upstream": GitValue(Root, "rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{upstream}"),
        "Branches": [Ref for Ref in References if not (Ref.startswith("refs/remotes/") and Ref.endswith("/HEAD"))],
        "Changes": Changes,
        "History": GitValue(Root, "log", "-20", "--format=%h  %s"),
        "Merging": bool(GitValue(Root, "rev-parse", "--verify", "--quiet", "MERGE_HEAD")),
        "HasOrigin": bool(GitValue(Root, "remote", "get-url", "origin")),
        "HasDriveTool": (Root / "Scripts/ProjectAssets.py").is_file(),
        "HasManifest": (Root / "ProjectAssets.json").is_file(),
    }


def Apply(Root, Action, Value, Store):
    if Action == "ResolveWorking" or Action in ("ResolveOurs", "ResolveTheirs"):
        Stages = Git(Root, "ls-files", "-u", "-z", "--", Value)
        if Stages.returncode or not Stages.stdout:
            raise ValueError("The selected path has no unresolved conflict.")
        if Action == "ResolveWorking":
            Check = Git(Root, "diff", "--check", "--", Value)
            if "leftover conflict marker" in Check.stdout:
                raise ValueError("Remove the conflict markers before staging the working file.")
            return Git(Root, "add", "--", Value)

        Side = "2" if Action == "ResolveOurs" else "3"
        HasSide = any(Record.split("\t", 1)[0].endswith(" " + Side) for Record in Stages.stdout.split("\0"))
        if not HasSide:
            return Git(Root, "rm", "-f", "--", Value)
        Result = Git(Root, "restore", "--worktree", "--ours" if Side == "2" else "--theirs", "--", Value)
        return Result if Result.returncode else Git(Root, "add", "--", Value)

    if Action == "CreateBranch":
        if not Value or Value.startswith("-") or Git(Root, "check-ref-format", "refs/heads/" + Value).returncode:
            raise ValueError("Enter a valid branch name.")
        return Git(Root, "switch", "--no-overwrite-ignore", "-c", Value)

    if Action in ("SwitchBranch", "Merge"):
        if not Value.startswith(("refs/heads/", "refs/remotes/")) or Git(Root, "show-ref", "--verify", "--quiet", "--", Value).returncode:
            raise ValueError("The selected branch does not exist.")
        if Action == "Merge":
            return Git(Root, "merge", "--no-edit", "--no-commit", "--no-autostash", "--no-overwrite-ignore", "--no-rerere-autoupdate", "--", Value)
        if Value.startswith("refs/remotes/"):
            return Git(Root, "switch", "--no-overwrite-ignore", "--track", "--", Value)
        return Git(Root, "switch", "--no-overwrite-ignore", "--no-guess", "--", Value.removeprefix("refs/heads/"))

    if Action in ("PublishAsset", "RestoreAssets", "PlanAssets", "PublishTree"):
        Tool = Root / "Scripts/ProjectAssets.py"
        if not Tool.is_file():
            raise ValueError("This checkout does not contain Scripts/ProjectAssets.py.")
        Arguments = {
            "PublishAsset": ["publish", "--register", "--", Value],
            "RestoreAssets": ["sync"],
            "PlanAssets": ["plan-tree", "--", Value],
            "PublishTree": ["publish-tree", "--", Value],
        }[Action]
        return Run([sys.executable, "-X", "utf8", str(Tool), "--store", Store, *Arguments], Root)

    if Action == "Commit" and not Value.strip():
        raise ValueError("Enter a commit message.")
    if Action == "Unstage" and not GitValue(Root, "rev-parse", "--verify", "--quiet", "HEAD"):
        return Git(Root, "rm", "--cached", "-f", "--", Value)
    if Action == "Pull":
        if not GitValue(Root, "rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{upstream}"):
            raise ValueError("This branch has no upstream.")
        Fetch = Git(Root, "fetch")
        return Fetch if Fetch.returncode else Git(Root, "merge", "--ff-only", "--no-overwrite-ignore", "--", "@{upstream}")

    Commands = {
        "Stage": ("add", "--", Value),
        "Unstage": ("restore", "--staged", "--", Value),
        "Commit": ("commit", "-m", Value),
        "Abort": ("merge", "--abort"),
        "Diff": ("diff", "--no-ext-diff", "--no-textconv", "--", Value),
        "DiffStaged": ("diff", "--cached", "--no-ext-diff", "--no-textconv", "--", Value),
        "Fetch": ("fetch",),
        "Push": ("push",),
        "PublishBranch": ("push", "--set-upstream", "origin", "HEAD"),
    }
    if Action not in Commands:
        raise ValueError("Unknown version control command.")
    return Git(Root, *Commands[Action])


def Main(Action, Value, Store):
    if GitExecutable is None:
        return {"Error": "Git for Windows was not found on PATH."}

    RootResult = Git(Path.cwd(), "rev-parse", "--show-toplevel")
    CanInit = RootResult.returncode != 0 and "not a git repository" in RootResult.stderr
    if Action == "Initialize" and CanInit:
        Result = Git(Path.cwd(), "init", "--initial-branch=main")
        if Result.returncode:
            return {"Error": Output(Result), "CanInit": True}
        RootResult = Git(Path.cwd(), "rev-parse", "--show-toplevel")
        Action = "Refresh"
    if RootResult.returncode:
        return {"Error": Output(RootResult), "CanInit": CanInit}

    Root = Path(RootResult.stdout.rstrip("\r\n"))
    if Action in ("Refresh", "Initialize"):
        return Snapshot(Root)

    try:
        Result = Apply(Root, Action, Value, Store)
    except (OSError, ValueError) as Error:
        return {**Snapshot(Root), "Message": str(Error), "Failed": True}

    if Action in ("Diff", "DiffStaged"):
        return {"Diff": Output(Result) or "No tracked changes in this diff.", "Failed": bool(Result.returncode)}

    State = Snapshot(Root)
    FilesChanged = (
        Action in ("SwitchBranch", "Abort", "Pull") and Result.returncode == 0
        or Action == "Merge" and (Result.returncode == 0 or State.get("Merging"))
        or Action in ("ResolveOurs", "ResolveTheirs")
        or Action == "RestoreAssets" and "Restored " in Result.stdout
    )
    return {**State, "Message": Output(Result) or ("Operation failed." if Result.returncode else "Done."), "Failed": bool(Result.returncode), "FilesChanged": bool(FilesChanged)}


if __name__ == "__main__":
    try:
        print(json.dumps(Main(*sys.argv[1:]), ensure_ascii=True))
    except (OSError, ValueError, TypeError) as Error:
        print(json.dumps({"Error": str(Error)}, ensure_ascii=True))
