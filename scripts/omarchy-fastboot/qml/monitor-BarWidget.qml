// SPDX-License-Identifier: MIT
import QtQuick
import Quickshell
import qs.Commons
import qs.Ui

// Lightweight bar button for omarchy.monitor: renders immediately at boot and
// lazily compiles the 1,721-line display settings Panel.qml on first click or IPC.
BarWidget {
  id: root
  moduleName: "omarchy.monitor"

  property bool panelRequested: false
  property string pendingAction: ""

  readonly property bool opened: panelLoader.item ? panelLoader.item.opened === true : false
  readonly property bool popoutSwitchClosing: panelLoader.item ? panelLoader.item.popoutSwitchClosing === true : false

  function open() {
    if (panelLoader.item) { panelLoader.item.open(); return }
    pendingAction = "open"
    panelRequested = true
  }

  function close() {
    pendingAction = ""
    if (panelLoader.item) panelLoader.item.close()
  }

  function toggle() {
    if (panelLoader.item) { panelLoader.item.toggle(); return }
    pendingAction = "toggle"
    panelRequested = true
  }

  function closeForPopoutSwitch() {
    if (panelLoader.item) panelLoader.item.closeForPopoutSwitch()
  }

  function injectPanel() {
    var target = panelLoader.item
    if (!target) return
    if ("embeddedBarWidget" in target) target.embeddedBarWidget = true
    if ("bar" in target) target.bar = root.bar
    if ("settings" in target) target.settings = root.settings
    if ("externalAnchorItem" in target) target.externalAnchorItem = button
    if ("hostWidget" in target) target.hostWidget = root
  }

  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  onBarChanged: injectPanel()
  onSettingsChanged: injectPanel()

  Loader {
    id: panelLoader
    active: root.panelRequested
    asynchronous: true
    source: Qt.resolvedUrl("Panel.qml")
    visible: false
    onLoaded: {
      root.injectPanel()
      Qt.callLater(function() {
        root.injectPanel()
        var act = root.pendingAction
        root.pendingAction = ""
        if (!panelLoader.item) return
        if (act === "open") panelLoader.item.open()
        else if (act === "toggle") panelLoader.item.toggle()
      })
    }
  }

  ShellIpc {
    target: "omarchy.monitor"
    function brightness(percent: string): string {
      if (panelLoader.item) return panelLoader.item.brightnessIpc(percent)
      root.panelRequested = true
      return "ok"
    }
    function state(): string {
      if (panelLoader.item) return panelLoader.item.stateIpc()
      return JSON.stringify({ brightnessAvailable: false, displays: [] })
    }
    function open() { root.open() }
    function close() { root.close() }
    function toggle() { root.toggle() }
    function show() { root.open() }
    function hide() { root.close() }
  }

  BarIconButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: Quickshell.screens.length > 1 ? "󰍺" : "󰍹"
    onPressed: function(b) { root.toggle() }
  }
}
