"""Resolve editable checkout paths without depending on the caller's directory."""

from pathlib import Path

import typer

ROOT = Path(__file__).resolve().parents[4]
USD = ROOT / "isaac_ws/usd"
MODELS = ROOT / "packages/lemodel/so101_description/usd"
EXTENSIONS = {".usd", ".usda", ".usdc"}


def files(folder, prefix=""):
    base = USD / folder
    for path in sorted(base.rglob("*")):
        name = path.relative_to(base).as_posix()
        if (
            name.startswith(prefix)
            and path.suffix in EXTENSIONS
            and path.is_file()
            and path.resolve().is_relative_to(base)
            and not path.name.startswith(".")
        ):
            yield name


def environment_completion(incomplete: str):
    return list(files("environments", incomplete))


def task_completion(incomplete: str):
    return list(files("tasks", incomplete))


def asset(folder, name, create=False):
    base = USD / folder
    path = (base / name).resolve()
    if not path.is_relative_to(base) or path.suffix not in EXTENSIONS:
        raise typer.BadParameter(f"Use a .usd, .usda or .usdc file under usd/{folder}")
    if create:
        if path.exists():
            raise typer.BadParameter(f"Task already exists: {name}")
    elif not path.is_file():
        raise typer.BadParameter(f"File not found in usd/{folder}: {name}")
    return path.relative_to(base).as_posix()
