# PlatformIO pre-build script: sets FIRMWARE_VERSION to the short git commit hash, with "-dirty" when the
# working tree has uncommitted changes, so every build reports exactly what it was built from.
import subprocess

Import("env")


def git_version():
    try:
        return subprocess.check_output(
            ["git", "describe", "--always", "--dirty", "--abbrev=7"],
            cwd=env.subst("$PROJECT_DIR"),
            stderr=subprocess.DEVNULL,
        ).decode().strip()
    except Exception:
        return "unknown"


env.Append(CPPDEFINES=[("FIRMWARE_VERSION", env.StringifyMacro(git_version()))])
