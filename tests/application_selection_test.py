#!/usr/bin/env python3
"""Selection, isolated builds and atomic publication in disposable trees."""
import importlib.util
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.dont_write_bytecode = True
from build_support import (
    APP_SOURCES, add_fixture, build_dir, kernel_dir, user_dir)

ROOT = Path(__file__).resolve().parents[1]


def main():
  env = dict(os.environ)
  for name in ("MAKEFLAGS", "MFLAGS", "APP"):
    env.pop(name, None)
  with tempfile.TemporaryDirectory(prefix="orgos-selection-") as temporary:
    work = Path(temporary)
    for name in ("Makefile", "link.ld"):
      shutil.copyfile(ROOT / name, work / name)
    for name in ("src", "tools", "userspace", "common"):
      shutil.copytree(ROOT / name, work / name)
    fixture = add_fixture(work)
    top = work / "kernel8.img"

    def make(*args, ok=True):
      result = subprocess.run(["make", "-j4", *args], cwd=work, env=env,
                              text=True, capture_output=True)
      log = result.stdout + result.stderr
      assert (result.returncode == 0) == ok, log[-14000:]
      if ok:
        assert "warning:" not in log.lower(), log
      return log

    def snapshot(app):
      directory = work / build_dir(app)
      return {str(p.relative_to(directory)):
              (p.stat().st_mtime_ns, p.read_bytes())
              for p in directory.rglob("*") if p.is_file()}

    def cached(app):
      before = snapshot(app)
      make("APP=" + app)
      assert snapshot(app) == before
      assert top.read_bytes() == (work / build_dir(app) / "kernel8.img").read_bytes()
      stamp = top.stat().st_mtime_ns
      make("APP=" + app, "all", "userspace")
      assert snapshot(app) == before and top.stat().st_mtime_ns == stamp

    for value in ("", "unknown", "runtime-test", "console", "%", "*",
                  "acceptance fixture", "../acceptance", "/acceptance",
                  "acceptance/../fixture", "acceptance;touch bad", "a'b",
                  "acceptance\nfixture", "acceptance`touchbad`", "acceptance ",
                  "$(shell touch bad)", "$(APP_ALIAS)"):
      log = make("APP=" + value, ok=False)
      assert "APP" in log and not (work / "obj").exists(), log
      assert not top.exists() and not (work / "bad").exists()
    print("PASS: exact allowlist rejects 17 empty/unknown/malformed selections")

    make("all", "userspace")
    initial = snapshot("acceptance")
    make("APP=acceptance")
    assert snapshot("acceptance") == initial
    assert top.read_bytes() == (work / build_dir() / "kernel8.img").read_bytes()
    # Entry, source and diagnostic lists are trusted configuration, not
    # additional public selection knobs.
    make("APP=acceptance", "USER_ENTRY=wrong", "USER_DIAGNOSTICS=none",
         "USER_SOURCES=missing.c")
    assert snapshot("acceptance") == initial
    make("APP=fixture", "all", "userspace")
    assert snapshot("acceptance") == initial
    assert top.read_bytes() != (work / build_dir() / "kernel8.img").read_bytes()
    for app in ("acceptance", "fixture"):
      user = work / user_dir(app)
      assert (work / kernel_dir(app) / "main.o").exists()
      assert ('"' + app + '"') in (user / "application.identity.h").read_text()
      assert b"Embedded application: %s" in (work / build_dir(app) / "kernel8.elf").read_bytes()
    generic = work / user_dir("fixture")
    assert not (generic / "application.acceptance.h").exists()
    assert not (generic / "application.acceptance.json").exists()
    meta = json.loads((generic / "application.json").read_text())
    assert meta["entry_symbol"] == "fixture_entry"
    assert "acceptance_symbols" not in meta
    assert b"Application execution: UNAVAILABLE" in (
        work / build_dir("fixture") / "kernel8.elf").read_bytes()
    print("PASS: default/explicit acceptance, trusted settings, independent generic products")

    assert (work / build_dir() / "kernel8.img").stat().st_mtime_ns < top.stat().st_mtime_ns
    for app in ("acceptance", "fixture", "acceptance", "fixture"):
      cached(app)
    print("PASS: older cached images switch both ways without compilation, relink or needless publication")

    # Separate different-application invocations may share read-only sources
    # and build profile targets, while the shared top-level file stays pinned.
    before_top = (top.stat().st_mtime_ns, top.read_bytes())
    for app in ("acceptance", "fixture"):
      shutil.rmtree(work / build_dir(app))
    processes = [subprocess.Popen(["make", "-j2", "APP=" + app, "profile"],
                                 cwd=work, env=env, text=True,
                                 stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT)
                 for app in ("acceptance", "fixture")]
    for process in processes:
      log = process.communicate()[0]
      assert process.returncode == 0 and "warning:" not in log.lower(), log
    assert before_top == (top.stat().st_mtime_ns, top.read_bytes())
    print("PASS: concurrent different-application profile-only builds avoid top-level publication")

    acceptance = snapshot("acceptance")
    old_fixture = snapshot("fixture")
    (fixture / "fixture.h").write_text("#define FIXTURE_TRAP 0x124\n")
    make("APP=fixture", "profile")
    assert snapshot("acceptance") == acceptance
    assert snapshot("fixture") != old_fixture
    assert before_top == (top.stat().st_mtime_ns, top.read_bytes())
    print("PASS: private header/source dependencies rebuild only the selected application")

    def shared_probe(path, affected):
      source = work / path
      original = source.read_text()
      comment = "#" if source.suffix == ".py" else "//"
      source.write_text(original + "\n" + comment + " Shared dependency probe.\n")
      stamps = {app: [(work / build_dir(app) / p).stat().st_mtime_ns
                      for p in affected] for app in ("acceptance", "fixture")}
      peer = snapshot("fixture")
      make("APP=acceptance", "profile")
      assert snapshot("fixture") == peer
      make("APP=fixture", "profile")
      for app in stamps:
        assert all((work / build_dir(app) / p).stat().st_mtime_ns != stamp
                   for p, stamp in zip(affected, stamps[app])), path
      source.write_text(original)
      for app in stamps:
        make("APP=" + app, "profile")
      print("PASS: shared dependency independently rebuilt:", path)

    shared_probe("src/main.c", ("kernel/main.o", "kernel8.elf"))
    shared_probe("userspace/image_layout.S", (
        "userspace/image_layout.S.o", "userspace/application.elf", "kernel8.elf"))
    shared_probe("userspace/application.ld.S", (
        "userspace/application.ld", "userspace/application.elf", "kernel8.elf"))
    shared_probe("src/ipc_abi.h", (
        "userspace/include/ipc_abi.h", "userspace/application.elf", "kernel8.elf"))
    shared_probe("tools/user_image.py", (
        "userspace/application.json", "kernel/application.embed.o", "kernel8.elf"))
    shared_probe("link.ld", ("kernel.ld", "kernel8.elf"))
    shared_probe("src/kernel_image_layout.h", (
        "kernel.ld", "kernel/boot.S.o", "kernel8.elf"))

    # A private source edit changes bytes, unlike the comment-only probes.
    acceptance = snapshot("acceptance")
    source = fixture / "entry.S"
    original = source.read_text()
    source.write_text(original.replace("#FIXTURE_TRAP", "#0x125"))
    make("APP=fixture")
    assert snapshot("acceptance") == acceptance
    source.write_text(original)
    make("APP=fixture")

    # Configuration is content-tracked. Change only the trusted entry to
    # another legitimate symbol already present in the independently linked ELF.
    source.write_text(original + '\n.global fixture_alternate\n'
                      '.type fixture_alternate,%function\n'
                      '.set fixture_alternate,fixture_entry\n'
                      '.size fixture_alternate,4\n')
    make("APP=fixture")
    config = fixture / "application.mk"
    original_config = config.read_text()
    old_config_time = config.stat().st_mtime_ns
    config.write_text(original_config.replace("fixture_entry", "fixture_alternate"))
    os.utime(config, ns=(old_config_time, old_config_time))
    previous = (generic / "application.elf").stat().st_mtime_ns
    make("APP=fixture")
    assert (generic / "application.elf").stat().st_mtime_ns != previous
    assert json.loads((generic / "application.json").read_text())["entry_symbol"] == "fixture_alternate"
    print("PASS: entry configuration changes are observed without clean")

    acceptance = snapshot("acceptance")
    retained = (top.stat().st_mtime_ns, top.read_bytes())
    config.write_text(original_config.replace("none", "acceptance"))
    log = make("APP=fixture", ok=False)
    assert "acceptance entry selection" in log
    assert retained == (top.stat().st_mtime_ns, top.read_bytes())
    assert snapshot("acceptance") == acceptance
    config.write_text(original_config)
    make("APP=fixture")
    print("PASS: diagnostic contract changes invalidate selected products and retain published firmware on failure")

    for suffix in ("bin", "json"):
      (generic / ("application." + suffix)).write_text("corrupt")
      retained = (top.stat().st_mtime_ns, top.read_bytes())
      log = make("APP=fixture", ok=False)
      assert "Userspace image rejected" in log and "publish_image.py" not in log
      assert retained == (top.stat().st_mtime_ns, top.read_bytes())
      assert snapshot("acceptance") == acceptance
      assert not (generic / "application.image.inc").exists()
      assert not (work / kernel_dir("fixture") / "application.embed.o").exists()
      assert not (work / kernel_dir("fixture") / "application_image.o").exists()
      make("APP=fixture")
    source.write_text(original + "\nnot an instruction!\n")
    retained = (top.stat().st_mtime_ns, top.read_bytes())
    assert "Error" in make("APP=fixture", ok=False)
    assert retained == (top.stat().st_mtime_ns, top.read_bytes())
    assert snapshot("acceptance") == acceptance
    source.write_text(original)
    make("APP=fixture")
    print("PASS: malformed products and compile failures invalidate only selected embedding and never publish")

    command = next(line for line in make("APP=fixture", "-n", "userspace-check").splitlines()
                   if "tools/user_image.py check " in line)
    args = shlex.split(command)
    args[args.index("--kernel-output") + 1] = str(kernel_dir("acceptance"))
    selected = snapshot("fixture")
    result = subprocess.run(args, cwd=work, env=env, capture_output=True, text=True)
    assert result.returncode != 0 and "artifact directories" in result.stderr
    assert snapshot("fixture") == selected and snapshot("acceptance") == acceptance
    print("PASS: explicit artifact-path contract rejects cross-application invalidation before mutation")

    for app, name in (("fixture", "userspace/application.json"),
                      ("acceptance", "userspace/application.acceptance.json")):
      (work / build_dir(app) / name).unlink()
      retained = (top.stat().st_mtime_ns, top.read_bytes())
      assert "Userspace image rejected" in make("APP=" + app, "userspace-check", ok=False)
      assert not (work / build_dir(app) / name).exists()
      assert retained == (top.stat().st_mtime_ns, top.read_bytes())
      make("APP=" + app)
    for app in ("acceptance", "fixture"):
      for name in ("userspace/application.embed.S", "userspace/application.image.inc",
                   "userspace/application.identity.h", "kernel/application.embed.o",
                   "kernel/application_image.o"):
        (work / build_dir(app) / name).unlink()
        make("APP=" + app)
        assert (work / build_dir(app) / name).exists()
      cached(app)
    print("PASS: missing metadata fails validation-only; ordinary builds regenerate metadata, sources, headers and objects")

    # Exercise the real publisher with a failed atomic replacement. The old
    # bytes/timestamp survive and its private temporary file is cleaned up.
    spec = importlib.util.spec_from_file_location("publisher", ROOT / "tools/publish_image.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    cached("acceptance")
    retained = (top.stat().st_mtime_ns, top.read_bytes())
    with patch.object(Path, "replace", side_effect=OSError("injected rename failure")):
      try:
        module.publish(work / build_dir("fixture") / "kernel8.img", top)
      except OSError:
        pass
      else:
        raise AssertionError("publication failure hidden")
    assert retained == (top.stat().st_mtime_ns, top.read_bytes())
    assert not list(work.glob("kernel8.img.*"))
    failure = subprocess.run([sys.executable, "tools/publish_image.py",
                              "missing.img", "kernel8.img"], cwd=work,
                             text=True, capture_output=True)
    assert failure.returncode != 0 and "no replacement published" in failure.stderr
    assert not failure.stdout
    assert retained == (top.stat().st_mtime_ns, top.read_bytes())
    print("PASS: failed atomic publication preserves old firmware and cleans temporary storage")

    # Simulate obsolete outputs from the prior flat layout as well.
    (work / "obj/legacy.o").write_bytes(b"old")
    make("clean")
    assert not top.exists() and not (work / "obj").exists()
    assert (work / APP_SOURCES / "entry.S").exists()
    assert (fixture / "entry.S").exists()
    print("PASS: clean removes both application trees, obsolete artifacts and published firmware")


if __name__ == "__main__":
  main()
