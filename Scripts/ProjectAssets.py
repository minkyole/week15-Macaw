import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import tempfile


Root = Path(__file__).resolve().parent.parent
ManifestPath = Root / "ProjectAssets.json"
WorkPath = Root / ".macaw-assets"
StatePath = WorkPath / "State.json"
HashPattern = re.compile(r"[0-9a-f]{64}")
DriveIdPattern = re.compile(r"[A-Za-z0-9_-]+")
RemotePattern = re.compile(r"[A-Za-z0-9_-]+:")


def ResolveAsset(Relative):
    AssetPath = PurePosixPath(Relative)
    if len(AssetPath.parts) < 3 or AssetPath.parts[1] != "Content" or AssetPath.suffix.lower() != ".masset":
        raise ValueError(f"Expected a project-relative Content path ending in .masset: {Relative}")
    if AssetPath.as_posix() != Relative or AssetPath.is_absolute() or any(Part == ".." or Part.endswith((".", " ")) or re.search(r'[<>:"\\|?*\x00-\x1f]', Part) for Part in AssetPath.parts):
        raise ValueError(f"Invalid asset path: {Relative}")

    Destination = Root.joinpath(*AssetPath.parts)
    if Destination.resolve() != Destination or not Destination.resolve().is_relative_to(Root):
        raise ValueError(f"Asset path traverses a link: {Relative}")

    return Destination


def VerifyIgnored(Paths):
    if not Paths:
        return

    Inputs = "".join(Relative + "\0" for Relative in Paths).encode("utf-8")
    Check = subprocess.run(["git", "check-ignore", "-z", "--stdin"], cwd=Root, input=Inputs, stdout=subprocess.PIPE)
    if Check.returncode not in (0, 1):
        raise ValueError("Could not check Git ignore rules.")

    Ignored = set(Check.stdout.decode("utf-8").split("\0"))
    for Relative in Paths:
        if Relative not in Ignored:
            raise ValueError(f"Add an exact ignore rule for this untracked asset before managing it: {Relative}")


def ReadManifest():
    if not ManifestPath.exists():
        return {}

    Data = json.loads(ManifestPath.read_text(encoding="utf-8"))
    if not isinstance(Data, dict) or Data.get("Version") != 1 or not isinstance(Data.get("Assets"), dict):
        raise ValueError("Unsupported ProjectAssets.json format.")

    Assets = Data["Assets"]
    if len({Relative.casefold() for Relative in Assets}) != len(Assets):
        raise ValueError("Manifest contains paths that differ only by case.")

    for Relative, Entry in Assets.items():
        ResolveAsset(Relative)
        if not isinstance(Entry, dict) or not isinstance(Entry.get("Sha256"), str) or not HashPattern.fullmatch(Entry["Sha256"]) or type(Entry.get("Size")) is not int or Entry["Size"] < 0:
            raise ValueError(f"Invalid manifest entry: {Relative}")
        if "DriveId" in Entry and (not isinstance(Entry["DriveId"], str) or not DriveIdPattern.fullmatch(Entry["DriveId"])):
            raise ValueError(f"Invalid Google Drive file ID: {Relative}")

    return Assets


def WriteJson(Destination, Data):
    with tempfile.TemporaryDirectory(dir=Destination.parent) as Temporary:
        Pending = Path(Temporary) / Destination.name
        Pending.write_text(json.dumps(Data, ensure_ascii=False, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        Pending.replace(Destination)


def ReadState():
    if not StatePath.exists():
        return {}

    State = json.loads(StatePath.read_text(encoding="utf-8"))
    if not isinstance(State, dict) or any(not isinstance(Digest, str) or not HashPattern.fullmatch(Digest) for Digest in State.values()):
        raise ValueError("Invalid local asset state.")

    return State


@contextlib.contextmanager
def LockWorktree():
    WorkPath.mkdir(exist_ok=True)
    if WorkPath.resolve() != WorkPath:
        raise ValueError("Local asset state directory traverses a link.")

    with (WorkPath / "Lock").open("a+b") as Lock:
        try:
            if os.name == "nt":
                import msvcrt

                Lock.seek(0)
                msvcrt.locking(Lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl

                fcntl.flock(Lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as Error:
            raise ValueError("Another asset operation is running in this worktree.") from Error

        yield


def GetDigest(FilePath):
    with FilePath.open("rb") as Input:
        return hashlib.file_digest(Input, "sha256").hexdigest()


def VerifyObject(FilePath, Entry):
    if FilePath.stat().st_size != Entry["Size"] or GetDigest(FilePath) != Entry["Sha256"]:
        raise ValueError(f"Asset bytes do not match the manifest: {Entry['Sha256']}")


def RunRclone(*Arguments, Capture=False):
    return subprocess.run(["rclone", *map(str, Arguments)], check=True, text=True, encoding="utf-8", stdout=subprocess.PIPE if Capture else None).stdout


def UploadObject(Store, Source, Entry):
    ObjectName = Entry["Sha256"]
    if RemotePattern.fullmatch(Store):
        RemotePath = Store + ObjectName
        RunRclone("copyto", "--checksum", "--immutable", Source, RemotePath)
        Metadata = json.loads(RunRclone("lsjson", "--stat", RemotePath, Capture=True))
        DriveId = Metadata.get("ID")
        if not isinstance(DriveId, str) or not DriveIdPattern.fullmatch(DriveId) or Metadata.get("Size") != Entry["Size"]:
            raise ValueError(f"Could not verify the published Google Drive object: {ObjectName}")
        Entry["DriveId"] = DriveId
        return

    StorePath = Path(Store).resolve(strict=True)
    Destination = StorePath / ObjectName
    if not Destination.exists():
        with tempfile.TemporaryDirectory(dir=StorePath) as Temporary:
            Pending = Path(Temporary) / ObjectName
            shutil.copyfile(Source, Pending)
            try:
                os.link(Pending, Destination)
            except FileExistsError:
                pass

    VerifyObject(Destination, Entry)


def DownloadObject(Store, Entry, Destination):
    ObjectName = Entry["Sha256"]
    if RemotePattern.fullmatch(Store):
        if "DriveId" in Entry:
            RunRclone("backend", "copyid", Store, Entry["DriveId"], Destination)
        else:
            RunRclone("copyto", Store + ObjectName, Destination)
    else:
        shutil.copyfile(Path(Store) / ObjectName, Destination)

    VerifyObject(Destination, Entry)


def Publish(Store, Relatives, Assets, State):
    VerifyIgnored(Relatives)
    PathCases = {Relative.casefold(): Relative for Relative in [*Assets, *Relatives]}
    if any(PathCases[Relative.casefold()] != Relative for Relative in [*Assets, *Relatives]):
        raise ValueError("Cannot publish paths that differ only by case.")

    for Relative in Relatives:
        Source = ResolveAsset(Relative)
        with tempfile.TemporaryDirectory(dir=WorkPath) as Temporary:
            Pending = Path(Temporary) / Source.name
            shutil.copyfile(Source, Pending)
            Entry = {"Sha256": GetDigest(Pending), "Size": Pending.stat().st_size}
            UploadObject(Store, Pending, Entry)

        Assets[Relative] = Entry
        State[Relative] = Entry["Sha256"]
        print(f"Published {Relative} {Entry['Sha256']}")

    WriteJson(ManifestPath, {"Version": 1, "Assets": Assets})
    WriteJson(StatePath, State)


def Sync(Store, Assets, State):
    if not ManifestPath.exists():
        raise ValueError("This checkout has no ProjectAssets.json.")

    Paths = sorted(Assets)
    VerifyIgnored(Paths)
    Changes = []
    for Relative in Paths:
        Destination = ResolveAsset(Relative)
        Expected = Assets[Relative]["Sha256"]
        Current = GetDigest(Destination) if Destination.exists() else None
        if Current == Expected:
            State[Relative] = Expected
            continue
        if Current is not None and Current != State.get(Relative):
            raise ValueError(f"Local changes would be overwritten: {Relative}")

        Changes.append((Relative, Destination, Current))

    WriteJson(StatePath, State)
    for Relative, Destination, Previous in Changes:
        Entry = Assets[Relative]
        Destination.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=Destination.parent) as Temporary:
            Pending = Path(Temporary) / Destination.name
            DownloadObject(Store, Entry, Pending)
            Current = GetDigest(Destination) if Destination.exists() else None
            if Current != Previous:
                raise ValueError(f"Local asset changed during download: {Relative}")

            Pending.replace(Destination)

        State[Relative] = Entry["Sha256"]
        WriteJson(StatePath, State)
        print(f"Restored {Relative} {Entry['Sha256']}")

    if not Changes:
        print("All assets in this checkout already match the manifest.")


def Main():
    Parser = argparse.ArgumentParser(description="Publish or restore Macaw assets versioned by the current checkout.")
    Parser.add_argument("--store", dest="Store", default="macaw-drive:", help="Configured rclone Drive remote or local object directory.")
    Actions = Parser.add_subparsers(dest="Action", required=True)
    Publisher = Actions.add_parser("publish")
    Publisher.add_argument("Paths", nargs="+", help="Untracked, ignored project-relative .masset paths.")
    Actions.add_parser("sync")
    Options = Parser.parse_args()

    try:
        with LockWorktree():
            Assets = ReadManifest()
            State = ReadState()
            if Options.Action == "publish":
                Publish(Options.Store, Options.Paths, Assets, State)
            else:
                Sync(Options.Store, Assets, State)
    except (OSError, ValueError, subprocess.CalledProcessError) as Error:
        print(f"Asset sync failed: {Error}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(Main())
