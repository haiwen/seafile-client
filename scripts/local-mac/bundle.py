#!/usr/bin/env python3
"""Assemble a relocatable Seafile Client.app from locally built binaries.

Layout follows upstream scripts/build.py + macdeployqt:
  Contents/MacOS/seafile-applet
  Contents/Resources/{seaf-daemon, seafile.icns, qt.conf, translations/}
  Contents/Frameworks/{*.dylib, Qt*.framework}
  Contents/PlugIns/<qt plugin dirs>

Subcommands:
  build  APPLET DAEMON OUT.app   copy everything, rewrite install names
  verify OUT.app                 static check: every non-system dep resolves inside the bundle
"""
import logging
import os
import plistlib
import re
import shutil
import subprocess
import sys

log = logging.getLogger("bundle")

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SYSTEM_PREFIXES = ("/usr/lib/", "/System/")
EXE_RPATH = "@executable_path/../Frameworks"
# Qt plugins macdeployqt ships for a QtWidgets + QtNetwork app. platforms is mandatory.
REQUIRED_PLUGINS = ["platforms/libqcocoa.dylib", "platforms/libqoffscreen.dylib"]
OPTIONAL_PLUGIN_DIRS = ["styles", "imageformats", "iconengines", "tls", "networkinformation"]
# libqpdf drags in QtPdf/QtQml/QtQuick, which the client never uses.
SKIP_PLUGINS = {"imageformats/libqpdf.dylib"}


def run(*cmd):
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout


def is_macho(path):
    if os.path.islink(path) or not os.path.isfile(path):
        return False
    with open(path, "rb") as f:
        magic = f.read(4)
    return magic in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca")


def install_id(path):
    out = run("otool", "-D", path).splitlines()
    return out[1].strip() if len(out) > 1 else None


def deps(path):
    own = install_id(path)
    result = []
    for line in run("otool", "-L", path).splitlines()[1:]:
        name = line.strip().split(" (compatibility")[0]
        if name and name != own:
            result.append(name)
    return result


def rpaths(path):
    return re.findall(r"cmd LC_RPATH\n\s+cmdsize \d+\n\s+path (.+?) \(offset", run("otool", "-l", path))


def expand(token_path, loader_dir, exe_dir):
    return token_path.replace("@loader_path", loader_dir).replace("@executable_path", exe_dir)


def resolve(dep, loader, rpath_chain, exe_dir):
    """Return the real source file a load command points at, or raise."""
    loader_dir = os.path.dirname(loader)
    if dep.startswith("@rpath/"):
        tail = dep[len("@rpath/"):]
        for rp in rpath_chain:
            cand = os.path.join(expand(rp, loader_dir, exe_dir), tail)
            if os.path.exists(cand):
                return os.path.realpath(cand)
        raise SystemExit(f"cannot resolve {dep} from {loader} (rpaths: {rpath_chain})")
    cand = expand(dep, loader_dir, exe_dir)
    if not os.path.exists(cand):
        raise SystemExit(f"missing dependency {dep} of {loader}")
    return os.path.realpath(cand)


def framework_parts(real):
    """/x/QtCore.framework/Versions/A/QtCore -> (/x/QtCore.framework, 'QtCore', 'A')."""
    m = re.match(r"(.*/([^/]+)\.framework)/Versions/([^/]+)/\2$", real)
    return (m.group(1), m.group(2), m.group(3)) if m else None


class Bundler:
    def __init__(self, app):
        self.app = os.path.abspath(app)
        self.contents = os.path.join(self.app, "Contents")
        self.fw_dir = os.path.join(self.contents, "Frameworks")
        os.makedirs(self.fw_dir)
        self.copied = {}  # real source path -> (bundle path, new install name)

    def process(self, dst, src, is_exe, inherited=(), exe_dir=None, new_id=None):
        """Relink dst (a copy of src): bundle its deps, point load commands into Frameworks."""
        src_rpaths = rpaths(src)
        chain = list(src_rpaths) + list(inherited)
        exe_dir = exe_dir or os.path.dirname(src)
        args = []
        for dep in deps(src):
            if dep.startswith(SYSTEM_PREFIXES):
                continue
            real = resolve(dep, src, chain, exe_dir)
            new = self.place(real, chain, exe_dir)
            if new != dep:
                args += ["-change", dep, new]
        for rp in src_rpaths:
            args += ["-delete_rpath", rp]
        if is_exe:
            args += ["-add_rpath", EXE_RPATH]
        elif new_id:
            args += ["-id", new_id]
        if args:
            run("install_name_tool", *args, dst)

    def place(self, real, chain, exe_dir):
        """Copy one dependency into Frameworks once and return its new install name."""
        if real in self.copied:
            return self.copied[real][1]
        fw = framework_parts(real)
        if fw:
            root, name, ver = fw
            dst_root = os.path.join(self.fw_dir, name + ".framework")
            if os.path.exists(dst_root):
                raise SystemExit(f"two different frameworks named {name}: {real}")
            dst = os.path.join(dst_root, "Versions", ver, name)
            os.makedirs(os.path.dirname(dst))
            shutil.copy2(real, dst)
            res = os.path.join(root, "Versions", ver, "Resources")
            if os.path.isdir(res):
                shutil.copytree(res, os.path.join(dst_root, "Versions", ver, "Resources"), symlinks=True)
                os.symlink("Versions/Current/Resources", os.path.join(dst_root, "Resources"))
            os.symlink(ver, os.path.join(dst_root, "Versions", "Current"))
            os.symlink(f"Versions/Current/{name}", os.path.join(dst_root, name))
            new_id = f"@rpath/{name}.framework/Versions/{ver}/{name}"
        else:
            dst = os.path.join(self.fw_dir, os.path.basename(real))
            if os.path.exists(dst):
                raise SystemExit(f"two different libraries named {os.path.basename(real)}: {real}")
            shutil.copy2(real, dst)
            new_id = "@rpath/" + os.path.basename(real)
        os.chmod(dst, 0o755)
        self.copied[real] = (dst, new_id)
        log.info("bundled %s", real)
        # dyld searches the whole loader chain's rpaths, so pass ours down.
        self.process(dst, real, is_exe=False, inherited=chain, exe_dir=exe_dir, new_id=new_id)
        return new_id

    def add_binary(self, src, dst, is_exe=True, inherited=(), exe_dir=None):
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(src, dst)
        os.chmod(dst, 0o755)
        new_id = None
        if not is_exe and install_id(src):  # plugin: give it a neutral id
            new_id = "@rpath/" + os.path.basename(src)  # never loaded by id; just drops the Homebrew path
        self.process(dst, src, is_exe=is_exe, inherited=inherited, exe_dir=exe_dir, new_id=new_id)


def qt_root_of(bundler):
    for real in bundler.copied:
        fw = framework_parts(real)
        if fw and fw[1] == "QtCore":
            return os.path.dirname(os.path.dirname(fw[0]))  # .../lib/QtCore.framework -> qt root
    raise SystemExit("applet does not link QtCore; is this the right binary?")


def first_dir(*cands):
    return next((c for c in cands if c and os.path.isdir(c)), None)


def build(applet, daemon, app):
    for p in (applet, daemon):
        if not is_macho(p):
            raise SystemExit(f"not a Mach-O executable: {p}")
        if "arm64" not in run("lipo", "-archs", p).split():
            raise SystemExit(f"{p} has no arm64 slice")
    if os.path.lexists(app):
        raise SystemExit(f"refusing to overwrite existing {app}")
    info_plist = os.path.join(REPO, "Info.plist")
    with open(info_plist, "rb") as f:
        info = plistlib.load(f)
        exe_name = info["CFBundleExecutable"]

    b = Bundler(app)
    c = b.contents
    os.makedirs(os.path.join(c, "Resources"))
    # A local build must not claim the official app's URL handler or updater.
    info["CFBundleIdentifier"] = "local.hanzhi227.seafile-client"
    info["CFBundleName"] = "Seafile Local"
    info["LSMinimumSystemVersion"] = "27.2"
    for key in ("LSMinimumSystemVersionByArchitecture", "SUFeedURL", "CFBundleURLTypes"):
        info.pop(key, None)
    with open(os.path.join(c, "Info.plist"), "wb") as f:
        plistlib.dump(info, f)
    with open(os.path.join(c, "PkgInfo"), "w") as f:
        f.write("APPL????")

    applet_chain = rpaths(applet)
    b.add_binary(applet, os.path.join(c, "MacOS", exe_name))
    b.add_binary(daemon, os.path.join(c, "Resources", "seaf-daemon"))

    qt_root = qt_root_of(b)
    plugins = first_dir(os.environ.get("QT_PLUGINS_DIR"), os.path.join(qt_root, "share/qt/plugins"),
                        os.path.join(qt_root, "plugins"))
    if not plugins:
        raise SystemExit(f"Qt plugin dir not found under {qt_root}; set QT_PLUGINS_DIR")
    wanted = list(REQUIRED_PLUGINS)
    for d in OPTIONAL_PLUGIN_DIRS:
        full = os.path.join(plugins, d)
        if not os.path.isdir(full):
            log.warning("optional Qt plugin dir missing, skipped: %s", full)
            continue
        wanted += [f"{d}/{n}" for n in sorted(os.listdir(full)) if n.endswith(".dylib") and f"{d}/{n}" not in wanted]
    for rel in wanted:
        if rel in SKIP_PLUGINS:
            continue
        src = os.path.join(plugins, rel)
        if not os.path.isfile(src):
            raise SystemExit(f"required Qt plugin missing: {src}")
        # Plugins are dlopen'ed by the applet, so they inherit its rpath chain.
        b.add_binary(src, os.path.join(c, "PlugIns", rel), is_exe=False, inherited=applet_chain,
                     exe_dir=os.path.dirname(applet))

    res = os.path.join(c, "Resources")
    with open(os.path.join(res, "qt.conf"), "w") as f:
        f.write("[Paths]\nPlugins = PlugIns\nTranslations = Resources/translations\n")

    icns = os.path.join(REPO, "seafile.icns")
    if os.path.isfile(icns):
        shutil.copy2(icns, res)
    else:
        log.warning("optional icon missing, app will use the generic icon: %s", icns)

    # Seafile's own .qm files are compiled into the binary via qrc; only Qt's own ship as files.
    trans = first_dir(os.environ.get("QT_TRANSLATIONS_DIR"), os.path.join(qt_root, "share/qt/translations"),
                      os.path.join(qt_root, "translations"))
    if trans:
        qms = [n for n in sorted(os.listdir(trans)) if re.match(r"qt(base)?_[A-Za-z_]+\.qm$", n)
               and not n.startswith("qt_help_")]
        os.makedirs(os.path.join(res, "translations"))
        for n in qms:
            shutil.copy2(os.path.join(trans, n), os.path.join(res, "translations", n))
        log.info("copied %d Qt translations", len(qms))
    else:
        log.warning("optional Qt translations dir missing, Qt dialogs stay English")
    log.info("bundled %d libraries/frameworks into %s", len(b.copied), app)


def machos(app):
    for root, _, files in os.walk(app):
        for n in files:
            p = os.path.join(root, n)
            if is_macho(p):
                yield p


def verify(app, forbidden):
    app = os.path.abspath(app)
    exe_dirs = [os.path.join(app, "Contents", "MacOS"), os.path.join(app, "Contents", "Resources")]
    bad = []
    count = 0
    for p in machos(app):
        count += 1
        archs = run("lipo", "-archs", p).split()
        if "arm64" not in archs:
            bad.append(f"{p}: no arm64 slice ({archs})")
        rps = rpaths(p)
        is_exe = os.path.dirname(p) in exe_dirs
        if is_exe and rps != [EXE_RPATH]:
            bad.append(f"{p}: unexpected rpaths {rps}")
        if not is_exe and rps:
            bad.append(f"{p}: library keeps rpaths {rps}")
        for dep in deps(p):
            if dep.startswith(SYSTEM_PREFIXES):
                continue
            if not dep.startswith("@rpath/"):
                bad.append(f"{p}: non-relocatable dep {dep}")
            elif not os.path.exists(os.path.join(app, "Contents", "Frameworks", dep[len("@rpath/"):])):
                bad.append(f"{p}: {dep} not in Contents/Frameworks")
        for line in run("otool", "-L", p).splitlines()[1:] + rps:
            for f in forbidden:
                if f and f in line:
                    bad.append(f"{p}: references {f}: {line.strip()}")
    for rel in ["Info.plist", "MacOS/seafile-applet", "Resources/seaf-daemon", "Resources/qt.conf",
                "PlugIns/platforms/libqcocoa.dylib"]:
        if not os.path.exists(os.path.join(app, "Contents", rel)):
            bad.append(f"missing Contents/{rel}")
    for msg in bad:
        log.error("%s", msg)
    if bad:
        raise SystemExit(f"verify failed: {len(bad)} problem(s)")
    log.info("verify ok: %d Mach-O files, all deps relocatable", count)


def main():
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(message)s")
    if len(sys.argv) == 5 and sys.argv[1] == "build":
        build(*map(os.path.abspath, sys.argv[2:]))
    elif len(sys.argv) >= 3 and sys.argv[1] == "verify":
        verify(sys.argv[2], ["/opt/homebrew", "/usr/local", *sys.argv[3:]])
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
