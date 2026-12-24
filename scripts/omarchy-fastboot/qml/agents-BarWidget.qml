// SPDX-License-Identifier: MIT
import QtQuick
import qs.Commons
import qs.Ui

// Lightweight bar button for omarchy.agents: renders the bar icon immediately
// at boot and lazily compiles the 4,083-line Agents Control Center Panel.qml
// on first click or IPC summon.
BarWidget {
  id: root
  moduleName: "omarchy.agents"

  property bool panelRequested: false
  property string pendingAction: ""
  property string pendingShowId: ""
  property bool pendingShowVal: true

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

  function refreshNow() {
    if (panelLoader.item) { panelLoader.item.refreshNow(); return }
    pendingAction = "refresh"
    panelRequested = true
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
        else if (act === "refresh") panelLoader.item.refreshNow()
        else if (act === "showAgent") panelLoader.item.setProviderShown(root.pendingShowId, root.pendingShowVal)
      })
    }
  }

  ShellIpc {
    target: "omarchy.agents"
    function open(): void { root.open() }
    function close(): void { root.close() }
    function show(): void { root.open() }
    function hide(): void { root.close() }
    function toggle(): void { root.toggle() }
    function refresh(): string { root.refreshNow(); return "ok" }
    function showAgent(id: string, shown: string): string {
      if (panelLoader.item) { panelLoader.item.setProviderShown(id, shown === "true"); return "ok" }
      root.pendingShowId = id
      root.pendingShowVal = (shown === "true")
      root.pendingAction = "showAgent"
      root.panelRequested = true
      return "ok"
    }
  }

  BarIconButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: "󱚣"
    active: panelLoader.item ? panelLoader.item.alarming === true : false
    onPressed: function(buttonCode) {
      if (buttonCode === Qt.RightButton) {
        if (panelLoader.item) panelLoader.item.launchAgent()
        else if (root.bar) root.bar.run("omarchy-launch-or-focus-tui omarchy-agent")
      } else if (buttonCode === Qt.MiddleButton) {
        root.refreshNow()
      } else {
        root.toggle()
      }
    }
  }
}
