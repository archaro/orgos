"""Shared paths and trusted disposable application configuration for tests."""
from pathlib import Path

DEFAULT_APP = "acceptance"
APP_SOURCES = Path("userspace/applications/acceptance")


def build_dir(app=DEFAULT_APP):
  return Path("obj") / app


def kernel_dir(app=DEFAULT_APP):
  return build_dir(app) / "kernel"


def user_dir(app=DEFAULT_APP):
  return build_dir(app) / "userspace"


def application_config(name, entry, diagnostics, sources=("entry.S",)):
  directory = "userspace/applications/" + name + "/"
  return ("override USER_NAME := " + name + "\n" +
          "override USER_SOURCES := " +
          " ".join(directory + source for source in sources) + "\n" +
          "override USER_ENTRY := " + entry + "\n" +
          "override USER_DIAGNOSTICS := " + diagnostics + "\n" +
          "override USER_SHARED_SOURCES := userspace/image_layout.S\n" +
          "override USER_RUNTIME_SOURCES :=\n")


def add_fixture(work, name="fixture"):
  makefile = work / "Makefile"
  text = makefile.read_text()
  assert "SUPPORTED_APPS := acceptance runtime_test\n" in text
  makefile.write_text(text.replace("SUPPORTED_APPS := acceptance runtime_test\n",
                                  "SUPPORTED_APPS := acceptance runtime_test " +
                                  name + "\n"))
  directory = work / "userspace/applications" / name
  directory.mkdir(parents=True)
  (directory / "application.mk").write_text(application_config(
      name, "fixture_entry", "none"))
  (directory / "fixture.h").write_text("#define FIXTURE_TRAP 0x123\n")
  (directory / "entry.S").write_text(
      '#include "fixture.h"\n.text\n.global fixture_entry\n'
      '.type fixture_entry,%function\nfixture_entry: brk #FIXTURE_TRAP\n'
      '.size fixture_entry,.-fixture_entry\n'
      '.section .note.GNU-stack,"",%progbits\n')
  return directory
