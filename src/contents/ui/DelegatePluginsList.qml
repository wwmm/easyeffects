/**
 * Copyright © 2025-2027 Wellington Wallace
 *
 * This file is part of Easy Effects.
 *
 * Easy Effects is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Easy Effects is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Easy Effects. If not, see <https://www.gnu.org/licenses/>.
 */

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.delegates as Delegates

// The ItemDelegate must be inside an Item for Kirigami.ListItemDragHandle
// to work. The item being dragged cannot be the direct child.
Item {
    id: delegateItem

    required property var listModel
    required property var listView
    required property int index
    required property string name
    required property string baseName
    required property string translatedName
    required property string customName
    required property var pluginDB
    required property var streamDB

    readonly property bool bypass: delegateItem.pluginDB?.bypass ?? false
    readonly property string displayName: customName || translatedName
    readonly property string manualUrl: {
        // Effects that have no page in the manual yet.
        if ([PluginsBaseName.levelMeter, PluginsBaseName.multibandLimiter, PluginsBaseName.preamp].includes(baseName))
            return "";

        // The manual pages are named after the effects, without the underscores. This one keeps it.
        const page = baseName === PluginsBaseName.midsideEqualizer ? baseName : baseName.replace(/_/g, "");

        return `https://wwmm.github.io/easyeffects/plugins/${page}.html`;
    }

    signal selectedChanged(string name)
    signal renameRequested
    signal duplicateRequested(int index, string translatedName)

    width: ListView.view.width

    height: listItemDelegate.height

    Delegates.RoundedItemDelegate {
        id: listItemDelegate

        anchors {
            left: parent.left
            right: parent.right
        }

        hoverEnabled: true
        highlighted: delegateItem.ListView.isCurrentItem
        onClicked: {
            delegateItem.ListView.view.currentIndex = delegateItem.index;

            delegateItem.selectedChanged(delegateItem.name);
        }

        contentItem: GridLayout {
            id: pluginRowItem

            columns: 4
            rows: 1
            columnSpacing: Kirigami.Units.smallSpacing

            function toggledEffect(checked: bool) {
                if (checked === !delegateItem.bypass) {
                    return;
                }

                delegateItem.pluginDB.bypass = !checked;
            }

            function removedEffect() {
                // If the selected item is removed we set the one before
                // it as the visible plugin.

                if (delegateItem.listModel.count > 1 && delegateItem.index > 0 && delegateItem.ListView.view.currentIndex === delegateItem.index) {
                    delegateItem.streamDB.visiblePlugin = delegateItem.listModel.get(delegateItem.index - 1).name;
                }

                delegateItem.listModel.remove(delegateItem.index, 1);

                const indexStart = delegateItem.listModel.index(0, 0);
                const indexEnd = delegateItem.listModel.index(delegateItem.listModel.count - 1, 0);

                delegateItem.listModel.dataChanged(indexStart, indexEnd, []);
            }

            Kirigami.Icon {
                source: bypass === true ? "media-playback-pause-symbolic" : "composition-symbolic"
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                Layout.alignment: Qt.AlignLeft
            }

            Controls.Label {
                Layout.fillWidth: true
                text: DbMain.collapsePluginsList === false ? delegateItem.displayName : delegateItem.displayName.charAt(0)
                textFormat: Text.PlainText
                color: bypass ? Kirigami.Theme.disabledTextColor : Kirigami.Theme.textColor
                elide: Text.ElideRight
            }

            Kirigami.ActionToolBar {
                id: pluginActionButtonControls

                alignment: Qt.AlignRight
                visible: !DbMain.collapsePluginsList
                Layout.preferredWidth: !DbMain.reducePluginsListControls ? maximumContentWidth + Kirigami.Units.smallSpacing : -1
                actions: [
                    Kirigami.Action {
                        text: i18n("Toggle this effect") // qmllint disable
                        icon.name: "system-shutdown-symbolic"
                        displayHint: DbMain.reducePluginsListControls ? Kirigami.DisplayHint.AlwaysHide : (Kirigami.DisplayHint.IconOnly | Kirigami.DisplayHint.KeepVisible)
                        checkable: true
                        checked: !bypass
                        onTriggered: pluginRowItem.toggledEffect(checked)
                    },
                    Kirigami.Action {
                        text: i18n("Rename this effect") // qmllint disable
                        icon.name: "edit-rename"
                        displayHint: Kirigami.DisplayHint.AlwaysHide
                        onTriggered: delegateItem.renameRequested()
                    },
                    Kirigami.Action {
                        text: i18n("Duplicate this effect") // qmllint disable
                        icon.name: "edit-copy"
                        displayHint: Kirigami.DisplayHint.AlwaysHide
                        onTriggered: delegateItem.duplicateRequested(index, translatedName)
                    },
                    Kirigami.Action {
                        text: i18n("Open the manual page") // qmllint disable
                        icon.name: "help-contents-symbolic"
                        displayHint: Kirigami.DisplayHint.AlwaysHide
                        visible: delegateItem.manualUrl !== ""
                        onTriggered: Qt.openUrlExternally(delegateItem.manualUrl)
                    },
                    Kirigami.Action {
                        text: i18n("Remove this effect") // qmllint disable
                        icon.name: "delete"
                        displayHint: DbMain.reducePluginsListControls ? Kirigami.DisplayHint.AlwaysHide : (Kirigami.DisplayHint.IconOnly | Kirigami.DisplayHint.KeepVisible)
                        onTriggered: pluginRowItem.removedEffect()
                    }
                ]
            }

            Kirigami.ListItemDragHandle {
                id: dragHandle

                listItem: listItemDelegate
                listView: delegateItem.listView
                visible: !DbMain.collapsePluginsList
                Component.onCompleted: {
                    /**
                    * From Kirigami 6.33 the ListItemDragHandle widget has a
                    * default "Reorder" text label on Gnome. See issue #5566.
                    * To workaround this issue which shows en allipsized label
                    * below the default drag handle icon, we need to specify an
                    * empty string for text property.
                    */

                    if ("text" in dragHandle) { //
                        // This should avoid errors on platforms with Kirigami
                        // < 6.33 where the text property does not exist.
                        dragHandle["text"] = "";
                    }
                }
                onMoveRequested: function (oldIndex: int, newIndex: int) {
                    if (oldIndex === newIndex)
                        return;

                    delegateItem.listModel.move(oldIndex, newIndex, 1);
                }
                onDragActiveChanged: {
                    if (dragActive === false) {
                        const indexStart = delegateItem.listModel.index(0, 0);
                        const indexEnd = delegateItem.listModel.index(delegateItem.listModel.count - 1, 0);

                        delegateItem.listModel.dataChanged(indexStart, indexEnd, []);
                    }
                }
            }
        }
    }
}
