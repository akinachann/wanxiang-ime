#!/usr/bin/env python3
"""Exercise the packaged Wanxiang and distribution Rime addons in one isolated Fcitx process."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

import dbus
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

SERVICE = "org.fcitx.Fcitx5"
CONTROLLER = "org.fcitx.Fcitx.Controller1"
FRONTEND = "org.fcitx.Fcitx.InputMethod1"
CONTEXT = "org.fcitx.Fcitx.InputContext1"
CAPABILITIES = (1 << 1) | (1 << 4) | (1 << 39)


def wait_until(check, message, process, timeout=30):
    loop = GLib.MainContext.default()
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f"Fcitx exited while waiting for {message}")
        while loop.pending():
            loop.iteration(False)
        try:
            if check():
                return
        except dbus.DBusException as error:
            if error.get_dbus_name() not in {
                "org.fcitx.Fcitx.WanxiangIme1.Busy",
                "org.freedesktop.DBus.Error.ServiceUnknown",
                "org.freedesktop.DBus.Error.UnknownObject",
                "org.freedesktop.DBus.Error.UnknownMethod",
            }:
                raise
        time.sleep(0.03)
    raise RuntimeError(f"Timed out waiting for {message}")


def input_method(bus, process, controller, context, name, path, interface, schema, menus, commits,
                 keys="nihao", word="你好"):
    controller.SetCurrentIM(name)
    wait_until(lambda: controller.CurrentInputMethod() == name, f"Fcitx to activate {name}", process)
    service = dbus.Interface(bus.get_object(SERVICE, path, introspect=False), interface)
    def select_schema():
        if schema not in service.ListAllSchemas():
            return False
        if service.GetCurrentSchema() == schema:
            return True
        service.SetSchema(schema)
        return service.GetCurrentSchema() == schema

    wait_until(select_schema, f"{name} to deploy and select {schema}", process, 180)
    service.SetAsciiMode(False)
    context.Reset()
    menus.clear()
    commits.clear()

    def key(keysym):
        accepted = context.ProcessKeyEvent(
            dbus.UInt32(keysym), dbus.UInt32(0), dbus.UInt32(0), False, dbus.UInt32(0)
        )
        if not accepted:
            raise AssertionError(f"{name} rejected key {keysym:#x}")

    for key_char in keys:
        key(ord(key_char))
    wait_until(lambda: word in menus, f"{name} candidate {word}", process)
    key(ord(" "))
    wait_until(lambda: word in commits, f"{name} commit {word}", process)
    print(f"{name} ({schema}) candidate and commit: {word}", flush=True)


def runtime_settings(bus, context, menus, process):
    service = dbus.Interface(
        bus.get_object(SERVICE, "/wanxiang_ime", introspect=False),
        "org.fcitx.Fcitx.WanxiangIme1",
    )
    assert any(schema == "wanxiang" and name for schema, name, _ in service.ListSettingsSchemas())

    def read():
        return {str(group[0]): group for group in service.GetRuntimeSettings("wanxiang")}

    def selected(group):
        return [str(value) for value, _, enabled in group[4] if enabled]

    def apply(name, values):
        updated = service.SetRuntimeSetting("wanxiang", name, dbus.Array(values, signature="s"))
        assert selected(updated) == values
        assert selected(read()[name]) == values

    original = read()
    assert original["enable_correction"][2] == 0
    assert original["page_size"][2] == 1
    assert original["fuzzy_types"][2] == 2
    assert original["direct_aux_mode"][3]

    apply("enable_correction", ["true"])
    apply("enable_correction", selected(original["enable_correction"]))
    apply("fuzzy_types", ["z_zh", "c_ch"])
    apply("fuzzy_types", [])
    apply("page_size", ["3"])
    menus.clear()
    for letter in "ni":
        context.ProcessKeyEvent(
            dbus.UInt32(ord(letter)), dbus.UInt32(0), dbus.UInt32(0), False, dbus.UInt32(0)
        )
    wait_until(lambda: len(menus) == 3, "three candidates after runtime setting change", process)
    context.Reset()

    try:
        apply("direct_aux_mode", ["char"])
    except dbus.DBusException as error:
        assert error.get_dbus_name() == "org.fcitx.Fcitx.WanxiangIme1.Rejected"
    else:
        raise AssertionError("The fixed setting was accepted")
    assert selected(read()["direct_aux_mode"]) == selected(original["direct_aux_mode"])
    apply("page_size", selected(original["page_size"]))
    print("Runtime settings: boolean, single, multiple, fixed and live candidate count", flush=True)


def desktop_settings(bus, process, data, check_english, packaged):
    interface = "org.fcitx.Fcitx.WanxiangIme1"
    service = dbus.Interface(bus.get_object(SERVICE, "/wanxiang_ime", introspect=False), interface)
    chinese, english = "wanxiang", "wanxiang_english"
    done = []
    listener = bus.add_signal_receiver(
        done.append, signal_name="MaintenanceFinished", dbus_interface=interface,
        path="/wanxiang_ime", bus_name=SERVICE,
    )

    def catalog():
        return [(str(key), bool(enabled), bool(deployed))
                for key, label, enabled, deployed in service.ListSchemaCatalog() if label]

    def blocked(method, *args):
        try:
            method(*args)
        except dbus.DBusException as error:
            assert error.get_dbus_name() in {
                interface + ".Rejected", "org.freedesktop.DBus.Error.InvalidArgs",
            }, str(error)
            return
        raise AssertionError(f"Unexpectedly accepted {args!r}")

    def complete(method, *args, success=True):
        done.clear()
        method(*args)
        wait_until(lambda: done, f"maintenance {args}", process, 240)
        assert done == [success], (args, done)
        wait_until(lambda: service.UserDataPaths(), "maintenance to finish", process)

    def read(schema):
        return {str(group[0]): [str(value) for value, _, selected in group[4] if selected]
                for group in service.GetRuntimeSettings(schema)}

    def strings(*values):
        return dbus.Array(values, signature="s")

    assert catalog() == [(chinese, True, True), (english, False, False)], catalog()
    for ids in [strings(), strings(chinese, chinese), strings("not_installed")]:
        blocked(service.DeploySchemas, ids)
    blocked(service.GetRuntimeSettings, english)
    local = data / "personal.schema.yaml"
    local.write_text("schema:\n  schema_id: personal\n  name: 我的方案\n", encoding="utf-8")
    assert ("personal", False, False) in catalog()
    size = read(chinese)["page_size"]
    complete(service.DeploySchemas, strings(english, chinese, "personal"))
    assert catalog() == [(english, True, True), (chinese, True, True), ("personal", True, True)], catalog()
    assert read("personal") == {}
    check_english()
    patch = (data / "default.custom.yaml").read_text(encoding="utf-8")
    assert "menu/page_size" in patch and patch.index(english) < patch.rindex(chinese), patch
    groups = read(english)
    assert "english_user_dict_mode" in groups and "page_size" in groups, groups
    assert not {"enable_correction", "input_types", "aux_types", "fuzzy_types"} & groups.keys()
    other = "3" if size != ["3"] else "4"
    service.SetRuntimeSetting(english, "page_size", strings(other))
    assert read(english)["page_size"] == [other] and read(chinese)["page_size"] == size
    # Re-select without a sleep. An old default.yaml can still report a
    # successful deployment when both patches were saved in the same second.
    complete(service.DeploySchemas, strings(chinese))
    assert [key for key, enabled, built in catalog() if enabled or built] == [chinese], catalog()
    local.unlink()
    assert catalog() == [(chinese, True, True), (english, False, False)], catalog()
    assert read(chinese)["page_size"] == size
    blocked(service.GetRuntimeSettings, english)
    print("Scheme discovery, selection patch, English/Pinyin isolation and disable: OK", flush=True)

    user, sync, device = map(str, service.UserDataPaths())
    assert Path(user) == data and Path(sync) == data / "sync" and device
    new_sync = data.parent / "test-sync"
    new_sync.mkdir()
    blocked(service.ChangeSyncLocation, str(new_sync), "../invalid")
    service.ChangeSyncLocation(str(new_sync), device)
    assert service.UserDataPaths()[1] == str(new_sync)
    action = service.ManageUserDictionary
    name = "zc"
    assert (data / f"{name}.userdb").is_dir(), list(data.glob("*.userdb"))
    external = data.parent / f"{name}.userdb.tsv"
    blocked(action, "backup", "../zc", "")
    blocked(action, "export", name, str(external.with_name("other.userdb.tsv")))
    complete(action, "export", name, str(external))
    assert external.stat().st_size > 0
    blocked(action, "export", name, str(external))
    blocked(action, "restore", name, str(external))
    # Exercise a genuine five-field entry, even with manual learning enabled.
    row = "cè shì\t侧室\t2,1.5,8,2,5\n"
    incoming = data.parent / "incoming" / external.name
    incoming.parent.mkdir()
    incoming.write_text(
        "#@/value_fields\tcommits,dynamic,last_tick,position,manual_stamp\n"
        "#@/db_name\tzc\n#@/db_type\tuserdb\n#@/manual_clock\t5\n"
        "#@/rime_version\t1.18.0\n#@/tick\t10\n#@/user_id\ttest\n"
        "#@/userdb_format\tuserdb-v1\n#@/record_count\t1\n" + row, encoding="utf-8"
    )
    complete(action, "import", name, str(incoming))
    incoming.write_text("incomplete snapshot\n", encoding="utf-8")
    complete(action, "import", name, str(incoming), success=False)
    complete(action, "backup", name, "")
    assert (new_sync / device / external.name).is_file()
    (new_sync / "occupied").mkdir()
    blocked(service.ChangeSyncLocation, str(new_sync), "occupied")
    service.ChangeSyncLocation(str(new_sync), "pc-test")
    assert list(service.UserDataPaths())[1:] == [str(new_sync), "pc-test"]
    snapshot = new_sync / "pc-test" / external.name
    assert snapshot.is_file() and not (new_sync / device).exists()
    complete(action, "restore", name, str(snapshot))
    complete(action, "sync", "", "")
    assert service.UserDataPaths()[2] == "pc-test" and snapshot.is_file()
    entries = snapshot.read_text(encoding="utf-8").splitlines()
    assert "#@/user_id\tpc-test" in entries
    matched = [line for line in entries if line.startswith("cè shì\t侧室\t")]
    assert len(matched) == 1 and matched[0].endswith(",2,5"), matched
    library = json.loads(str(service.ResourceCatalog()))
    target = next(t for t in library["targets"] if t["symbol"] == "$abbrev" and t["scheme"] == chinese)
    incoming = data.parent / "check-rewrite.txt"
    incoming.write_text("wxcs\t万象测试\n", encoding="utf-8")
    imported = data / "resource_imports/rewrite" / incoming.name
    custom = data / f"{chinese}.custom.yaml"
    for op in ("import", "disable", "enable", "remove", "attach", "remove", "delete"):
        req = dict(target, action=op, file=incoming.name, paths=[str(incoming)])
        complete(service.ApplyResource, json.dumps(req))
        reply = json.loads(str(service.LastResourceResult()))
        assert "updated" in reply, reply
        current = json.loads(str(service.ResourceCatalog()))
        assert imported.exists() == (op != "delete") and incoming.exists()
        assert bool(current["bindings"]) == (op not in {"remove", "delete"})
        assert (incoming.name in custom.read_text()) == (op in {"import", "enable", "attach"})
    print("Resource patches: import, suspend, resume, detach, attach, delete: OK", flush=True)

    # The deployed table must actually change. An older SDK can accept a
    # custom patch while ignoring its source and rebuilding the bundled data.
    target = next(t for t in library["targets"] if t["symbol"] == "$aux_code" and t["scheme"] == chinese)
    original = packaged / "aux_code.yaml"
    raw = original.read_bytes()
    local = data / original.name
    assert not local.exists()
    table = data / "build/aux_wanxiang.aux.bin"
    baseline = table.read_bytes()
    incoming = data.parent / "check-aux.yaml"
    incoming.write_bytes(raw + "\n测\tzz;zz;zz;zz;zz;zz;zz;zz;zz\n".encode())
    imported = data / "resource_imports/auxiliary" / incoming.name
    for op in ("import", "remove", "delete"):
        req = dict(target, action=op, file=incoming.name, paths=[str(incoming)])
        complete(service.ApplyResource, json.dumps(req))
        assert incoming.exists() and not local.exists() and original.read_bytes() == raw
        assert imported.exists() == (op != "delete")
        patch = custom.read_text()
        assert "runtime_settings/direct_aux_mode/fixed: off" in patch
        assert ("build/$aux_code/source" in patch) == (op == "import")
        assert (table.read_bytes() != baseline) == (op == "import")
    print("Auxiliary source: patch, table rebuild and original table restoration: OK", flush=True)
    listener.remove()
    print("User dictionaries: export/import, backup/restore, sync path and device ID: OK", flush=True)


def check(prefix, addon_dir, root, log, standalone):
    packaged = prefix / "usr/share/wanxiang-ime/rime-data"
    assert {p.name for p in packaged.glob("*.schema.yaml")} == {
        "wanxiang.schema.yaml", "wanxiang_english.schema.yaml",
    }

    profile = root / "config/fcitx5/profile"
    profile.parent.mkdir(parents=True)
    profile.write_text(
        "[Groups/0]\nName=Coexistence\nDefault Layout=us\nDefaultIM=wanxiang-ime\n"
        "[Groups/0/Items/0]\nName=keyboard-us\nLayout=\n"
        "[Groups/0/Items/1]\nName=wanxiang-ime\nLayout=\n"
        "[Groups/0/Items/2]\nName=rime\nLayout=\n"
        "[GroupOrder]\n0=Coexistence\n",
        encoding="utf-8",
    )
    data_root = root / "data/fcitx5"
    wanxiang_data = data_root / "wanxiang"
    wanxiang_data.mkdir(parents=True)
    (wanxiang_data / "wanxiang.custom.yaml").write_text(
        "patch:\n  runtime_settings/direct_aux_mode/fixed: off\n", encoding="utf-8"
    )
    (wanxiang_data / "default.custom.yaml").write_text(
        "patch:\n  menu/page_size: 6\n", encoding="utf-8"
    )
    stock_data = data_root / "rime"
    stock_data.mkdir(parents=True)
    (stock_data / "default.custom.yaml").write_text(
        "patch:\n  schema_list:\n    - schema: luna_pinyin\n", encoding="utf-8"
    )
    env = {k: v for k, v in os.environ.items()
           if k not in {"DISPLAY", "WAYLAND_DISPLAY", "FCITX_ADDON_DIRS"}}
    env.update(
        XDG_CONFIG_HOME=str(root / "config"),
        XDG_DATA_HOME=str(root / "data"),
        XDG_CACHE_HOME=str(root / "cache"),
        XDG_DATA_DIRS="/usr/share",
    )
    if prefix != Path("/"):
        env["XDG_DATA_DIRS"] = f"{prefix}/usr/share:/usr/share"
        system_addon_dir = Path("/") / addon_dir.relative_to(prefix)
        env["FCITX_ADDON_DIRS"] = f"{addon_dir}:{system_addon_dir}"

    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    if bus.name_has_owner(SERVICE):
        raise RuntimeError("Run this test under a fresh dbus-run-session")

    process = subprocess.Popen(
        ["fcitx5", "-D", "-s", "0", "--disable=all",
         "--enable=dbus,dbusfrontend,keyboard,rime,wanxiang-ime"],
        env=env, stdout=log, stderr=subprocess.STDOUT,
    )
    try:
        wait_until(lambda: bus.name_has_owner(SERVICE), "headless Fcitx", process)
        controller = dbus.Interface(bus.get_object(SERVICE, "/controller"), CONTROLLER)
        methods = {str(entry[0]): str(entry[1]) for entry in controller.AvailableInputMethods()}
        expected = {"wanxiang-ime"} if standalone else {"wanxiang-ime", "rime"}
        missing = expected - methods.keys()
        if missing:
            raise AssertionError(f"Missing Fcitx input methods: {sorted(missing)}")
        for method in expected:
            if controller.AddonForIM(method) != method:
                raise AssertionError(f"Unexpected addon for {method}")
        print("Available in Fcitx settings:", [methods[key] for key in sorted(expected)], flush=True)

        frontend = dbus.Interface(bus.get_object(SERVICE, "/org/freedesktop/portal/inputmethod"), FRONTEND)
        path, _ = frontend.CreateInputContext(
            dbus.Array([("program", "wanxiang-coexist-test")], signature="(ss)")
        )
        menus, commits = [], []
        def update_candidates(_preedit, _cursor, _aux_up, _aux_down, candidates, *_):
            menus[:] = [str(word) for _label, word in candidates]

        bus.add_signal_receiver(
            update_candidates, signal_name="UpdateClientSideUI",
            dbus_interface=CONTEXT, path=path, bus_name=SERVICE,
        )
        bus.add_signal_receiver(
            lambda text: commits.append(str(text)), signal_name="CommitString",
            dbus_interface=CONTEXT, path=path, bus_name=SERVICE,
        )
        context = dbus.Interface(bus.get_object(SERVICE, path), CONTEXT)
        context.SetCapability(dbus.UInt64(CAPABILITIES))
        context.FocusIn()
        controller.Activate()
        input_method(bus, process, controller, context, "wanxiang-ime", "/wanxiang_ime",
                     "org.fcitx.Fcitx.WanxiangIme1", "wanxiang", menus, commits)
        runtime_settings(bus, context, menus, process)

        def check_english():
            input_method(bus, process, controller, context, "wanxiang-ime", "/wanxiang_ime",
                         "org.fcitx.Fcitx.WanxiangIme1", "wanxiang_english", menus, commits,
                         "hello", "hello")

        desktop_settings(bus, process, wanxiang_data, check_english, packaged)
        worker = subprocess.run([str(prefix / "usr/bin/wanxiang-settings"), "--sync"],
                                env=env, text=True, capture_output=True, timeout=240)
        assert worker.returncode == 0, (worker.stdout, worker.stderr)
        print("Manual sync via the headless worker: OK", flush=True)
        if not standalone:
            input_method(bus, process, controller, context, "rime", "/rime",
                         "org.fcitx.Fcitx.Rime1", "luna_pinyin", menus, commits)
        input_method(bus, process, controller, context, "wanxiang-ime", "/wanxiang_ime",
                     "org.fcitx.Fcitx.WanxiangIme1", "wanxiang", menus, commits)
        assert (wanxiang_data / "build/wanxiang.schema.yaml").is_file()
        if not standalone:
            assert (stock_data / "build/luna_pinyin.schema.yaml").is_file()
            print("Separate data directories: fcitx5/wanxiang and fcitx5/rime", flush=True)
    finally:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path, help="extracted package root or / after installation")
    parser.add_argument("--standalone", action="store_true", help="Skip the stock Rime coexistence check")
    args = parser.parse_args()
    prefix = args.prefix.resolve()
    addon_dirs = {p.parent.resolve() for p in
                  (prefix / "usr").glob("lib*/**/fcitx5/libwanxiang-ime.so")}
    if len(addon_dirs) != 1:
        parser.error("Expected one Wanxiang addon in the supplied package root")
    addon_dir = addon_dirs.pop()
    with tempfile.TemporaryDirectory(prefix="fcitx5-wanxiang-test-") as directory:
        root = Path(directory)
        with (root / "fcitx.log").open("w+") as log:
            try:
                check(prefix, addon_dir, root, log, args.standalone)
            except (AssertionError, RuntimeError, dbus.DBusException):
                log.seek(0, 2)
                log.seek(max(log.tell() - 7000, 0))
                print(log.read(), flush=True)
                raise


if __name__ == "__main__":
    main()
