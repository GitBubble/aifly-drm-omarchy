#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Apply idempotent Omarchy 4.6.2 QuickShell fast-boot patches inside rootfs."""
import json
import os
import shutil
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else "/opt/omarchy_rootfs"
HERE = os.path.dirname(os.path.abspath(__file__))
SHELL = os.path.join(ROOT, "usr/share/omarchy/shell")


def patch_once(path, old, new, marker):
    text = open(path, "r", encoding="utf-8").read()
    if marker in text:
        return False
    if old not in text:
        print(f"[fastboot] WARN: pattern not found in {path}, skipping", file=sys.stderr)
        return False
    open(path, "w", encoding="utf-8").write(text.replace(old, new, 1))
    return True


def main():
    # 1. Fast chroot D-Bus session config (fcitx5 + dconf only; no systemd portal stall)
    dbus_dst = os.path.join(ROOT, "etc/dbus-1/session-hi3403-fast.conf")
    fast_svc = os.path.join(ROOT, "etc/dbus-1/fast-services")
    os.makedirs(fast_svc, exist_ok=True)
    shutil.copy2(os.path.join(HERE, "dbus-1/session-hi3403-fast.conf"), dbus_dst)
    for svc in ("org.fcitx.Fcitx5.service", "ca.desrt.dconf.service"):
        link = os.path.join(fast_svc, svc)
        if not os.path.lexists(link):
            os.symlink(f"/usr/share/dbus-1/services/{svc}", link)

    # 2. Lazy-popup BarWidget wrappers for omarchy.agents (5,088L) & omarchy.monitor (1,721L)
    shutil.copy2(os.path.join(HERE, "qml/agents-BarWidget.qml"),
                 os.path.join(SHELL, "plugins/agents/BarWidget.qml"))
    shutil.copy2(os.path.join(HERE, "qml/monitor-BarWidget.qml"),
                 os.path.join(SHELL, "plugins/panels/monitor/BarWidget.qml"))

    for rel in ("plugins/agents/manifest.json", "plugins/panels/monitor/manifest.json"):
        mp = os.path.join(SHELL, rel)
        data = json.load(open(mp, "r", encoding="utf-8"))
        if data.get("entryPoints", {}).get("barWidget") != "BarWidget.qml":
            data["entryPoints"]["barWidget"] = "BarWidget.qml"
            open(mp, "w", encoding="utf-8").write(json.dumps(data, indent=2) + "\n")

    patch_once(
        os.path.join(SHELL, "plugins/agents/Panel.qml"),
        '  moduleName: "omarchy.agents"\n  ipcTarget: "omarchy.agents"\n  manageIpc: false',
        '  moduleName: "omarchy.agents"\n  ipcTarget: "omarchy.agents"\n  manageIpc: false\n'
        '  property bool embeddedBarWidget: false\n  property var externalAnchorItem: null\n  property var hostWidget: null',
        "embeddedBarWidget",
    )
    patch_once(
        os.path.join(SHELL, "plugins/agents/Panel.qml"),
        '  ShellIpc {\n    target: root.ipcTarget',
        '  ShellIpc {\n    target: root.embeddedBarWidget ? "" : root.ipcTarget',
        'root.embeddedBarWidget ? "" : root.ipcTarget',
    )
    patch_once(
        os.path.join(SHELL, "plugins/agents/Panel.qml"),
        '  BarIconButton {\n    id: button\n    anchors.fill: parent',
        '  BarIconButton {\n    id: button\n    visible: !root.embeddedBarWidget\n    anchors.fill: parent',
        "visible: !root.embeddedBarWidget",
    )
    patch_once(
        os.path.join(SHELL, "plugins/agents/Panel.qml"),
        '  KeyboardPanel {\n    id: panel\n    anchorItem: button\n    owner: root',
        '  KeyboardPanel {\n    id: panel\n    anchorItem: root.externalAnchorItem || button\n    owner: root.hostWidget || root',
        "root.externalAnchorItem || button",
    )

    patch_once(
        os.path.join(SHELL, "plugins/panels/monitor/Panel.qml"),
        '  moduleName: "omarchy.monitor"\n  ipcTarget: "omarchy.monitor"\n  manageIpc: false',
        '  moduleName: "omarchy.monitor"\n  ipcTarget: "omarchy.monitor"\n  manageIpc: false\n'
        '  property bool embeddedBarWidget: false\n  property var externalAnchorItem: null\n  property var hostWidget: null',
        "embeddedBarWidget",
    )
    patch_once(
        os.path.join(SHELL, "plugins/panels/monitor/Panel.qml"),
        '  ShellIpc {\n    target: "omarchy.monitor"',
        '  ShellIpc {\n    target: root.embeddedBarWidget ? "" : "omarchy.monitor"',
        'root.embeddedBarWidget ? "" : "omarchy.monitor"',
    )
    patch_once(
        os.path.join(SHELL, "plugins/panels/monitor/Panel.qml"),
        '  BarIconButton {\n    id: button\n    anchors.fill: parent',
        '  BarIconButton {\n    id: button\n    visible: !root.embeddedBarWidget\n    anchors.fill: parent',
        "visible: !root.embeddedBarWidget",
    )
    patch_once(
        os.path.join(SHELL, "plugins/panels/monitor/Panel.qml"),
        '  KeyboardPanel {\n    id: panel\n    anchorItem: button\n    owner: root',
        '  KeyboardPanel {\n    id: panel\n    anchorItem: root.externalAnchorItem || button\n    owner: root.hostWidget || root',
        "root.externalAnchorItem || button",
    )

    # 3. Lazy-load calendar popup in omarchy.clock BarWidget.qml
    patch_once(
        os.path.join(SHELL, "plugins/panels/clock/BarWidget.qml"),
        '  Loader {\n    id: panelLoader\n    active: true',
        '  Loader {\n    id: panelLoader\n    active: root.panelRequested\n    asynchronous: true',
        "active: root.panelRequested",
    )

    # 4. Critical-path boot scheduling in shell.qml (visual desktop before overlays)
    shell_qml = os.path.join(SHELL, "shell.qml")
    patch_once(
        shell_qml,
        '  property bool localPluginNeedsReload: false\n  property bool sessionLocked: false',
        '  property bool localPluginNeedsReload: false\n  property bool deferredBootReady: false\n'
        '  property bool sessionLocked: false\n\n'
        '  Timer {\n    id: deferredBootTimer\n    interval: 2200\n    repeat: false\n'
        '    onTriggered: shell.flushDeferredBoot()\n  }\n\n'
        '  function flushDeferredBoot() {\n    if (shell.deferredBootReady) return\n'
        '    deferredBootTimer.stop()\n    shell.deferredBootReady = true\n'
        '    if (shell.pluginReloading) return\n    shell._syncServices()\n    shell.syncPanelEntries()\n  }',
        "deferredBootReady",
    )
    patch_once(
        shell_qml,
        '      if (!pluginRegistry.isEnabled(id)) continue\n      var authenticationService = shell.isAuthenticationService(m, id)',
        '      if (!pluginRegistry.isEnabled(id)) continue\n'
        '      if (!shell.deferredBootReady && id !== "omarchy.background" && id !== "omarchy.dock") continue\n'
        '      var authenticationService = shell.isAuthenticationService(m, id)',
        'id !== "omarchy.background" && id !== "omarchy.dock"',
    )
    patch_once(
        shell_qml,
        '      shell._syncServices()\n      shell.syncPanelEntries()\n      shell.syncPluginWidgets()',
        '      shell._syncServices()\n      shell.syncPluginWidgets()\n'
        '      if (shell.deferredBootReady) shell.syncPanelEntries()\n      else deferredBootTimer.restart()',
        "deferredBootTimer.restart()",
    )
    patch_once(
        shell_qml,
        '  function summon(pluginId, payloadJson) {\n    var id = shell.pluginRegistry.resolveEnabledId(pluginId)',
        '  function summon(pluginId, payloadJson) {\n    if (!shell.deferredBootReady) shell.flushDeferredBoot()\n'
        '    var id = shell.pluginRegistry.resolveEnabledId(pluginId)',
        "shell.flushDeferredBoot()",
    )

    # 5. Defer non-critical /usr/share/icons fallback walk in AppLibrary.qml
    patch_once(
        os.path.join(SHELL, "services/AppLibrary.qml"),
        '  Component.onCompleted: {\n    desktopEntryScan.running = true\n    iconIndexScan.running = true\n  }',
        '  Timer {\n    id: initialIconScanDelay\n    interval: 1500\n    repeat: false\n'
        '    onTriggered: iconIndexScan.running = true\n  }\n\n'
        '  Component.onCompleted: {\n    desktopEntryScan.running = true\n    initialIconScanDelay.start()\n  }',
        "initialIconScanDelay",
    )
    print("[fastboot] Applied Hi3403 Omarchy fast-boot patches cleanly.")


if __name__ == "__main__":
    main()
