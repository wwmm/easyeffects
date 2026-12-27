/**
 * Copyright © 2025-2026 Wellington Wallace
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
import ee.ui
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard

Kirigami.ScrollablePage {
    id: preampPage

    required property string name
    required property DbPreamp pluginDB
    required property EffectsBase pipelineInstance
    property BackendPreamp pluginBackend

    function updateMeters() {
        if (!pluginBackend)
            return;

        inputLeftBar.setValue(pluginBackend.getInputLevelLeft());
        inputRightBar.setValue(pluginBackend.getInputLevelRight());
        outputLeftBar.setValue(pluginBackend.getOutputLevelLeft());
        outputRightBar.setValue(pluginBackend.getOutputLevelRight());
    }

    Component.onCompleted: {
        pluginBackend = pipelineInstance.getPluginInstance(name);
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true

        ColumnLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: Kirigami.Units.gridUnit * 36

            EeProgressBar {
                id: inputLeftBar

                label: i18n("Input left") // qmllint disable
                unit: Units.dB
                from: Common.minimumDecibelLevel
                to: 10
                decimals: 1
            }

            EeProgressBar {
                id: inputRightBar

                Layout.bottomMargin: Kirigami.Units.mediumSpacing * 3

                label: i18n("Input right") // qmllint disable
                unit: Units.dB
                from: Common.minimumDecibelLevel
                to: 10
                decimals: 1
            }

            EeSpinBox {
                enabled: !preampPage.pluginDB.muteLeft
                labelAbove: true
                spinboxLayoutFillWidth: true
                label: preampPage.pluginDB.splitChannels ? i18n("Left gain") : i18n("Gain") // qmllint disable
                from: preampPage.pluginDB.getMinValue("leftGain")
                to: preampPage.pluginDB.getMaxValue("leftGain")
                value: preampPage.pluginDB.leftGain
                decimals: 2
                stepSize: 0.1
                unit: Units.dB
                onValueModified: v => {
                    preampPage.pluginDB.leftGain = v;
                }
            }

            EeSpinBox {
                visible: preampPage.pluginDB.splitChannels
                enabled: !preampPage.pluginDB.muteRight
                labelAbove: true
                spinboxLayoutFillWidth: true
                label: i18n("Right gain") // qmllint disable
                from: preampPage.pluginDB.getMinValue("rightGain")
                to: preampPage.pluginDB.getMaxValue("rightGain")
                value: preampPage.pluginDB.splitChannels ? preampPage.pluginDB.rightGain : preampPage.pluginDB.leftGain
                decimals: 2
                stepSize: 0.1
                unit: Units.dB
                onValueModified: v => {
                    preampPage.pluginDB.rightGain = v;
                }
            }

            EeProgressBar {
                id: outputLeftBar

                Layout.topMargin: Kirigami.Units.mediumSpacing * 3

                label: i18n("Output left") // qmllint disable
                unit: Units.dB
                from: Common.minimumDecibelLevel
                to: 10
                decimals: 1
            }

            EeProgressBar {
                id: outputRightBar

                label: i18n("Output right") // qmllint disable
                unit: Units.dB
                from: Common.minimumDecibelLevel
                to: 10
                decimals: 1
            }
        }
    }

    footer: RowLayout {
        Kirigami.ActionToolBar {
            Layout.margins: Kirigami.Units.smallSpacing
            alignment: Qt.AlignRight
            position: Controls.ToolBar.Footer
            flat: true
            actions: [
                Kirigami.Action {
                    text: preampPage.pluginDB.splitChannels ? i18n("Mute left") : i18n("Mute") // qmllint disable
                    icon.name: "audio-volume-muted-symbolic"
                    checkable: true
                    checked: preampPage.pluginDB.muteLeft
                    onTriggered: {
                        if (checked !== preampPage.pluginDB.muteLeft) {
                            preampPage.pluginDB.muteLeft = checked;
                        }
                    }
                },
                Kirigami.Action {
                    text: i18n("Mute right") // qmllint disable
                    icon.name: "audio-volume-muted-symbolic"
                    visible: preampPage.pluginDB.splitChannels
                    checkable: true
                    checked: preampPage.pluginDB.splitChannels ? preampPage.pluginDB.muteRight : preampPage.pluginDB.muteLeft
                    onTriggered: {
                        if (checked !== preampPage.pluginDB.muteRight) {
                            preampPage.pluginDB.muteRight = checked;
                        }
                    }
                },
                Kirigami.Action {
                    text: i18n("Split channels") // qmllint disable
                    icon.name: "split-symbolic"
                    checkable: true
                    checked: preampPage.pluginDB.splitChannels
                    onTriggered: {
                        if (preampPage.pluginDB.splitChannels !== checked) {
                            preampPage.pluginDB.splitChannels = checked;

                            if (preampPage.pluginDB.splitChannels) {
                                preampPage.pluginDB.muteRight = preampPage.pluginDB.muteLeft;
                                preampPage.pluginDB.rightGain = preampPage.pluginDB.leftGain;
                            }
                        }
                    }
                },
                Kirigami.Action {
                    displayHint: Kirigami.DisplayHint.KeepVisible
                    text: i18n("Reset") // qmllint disable
                    icon.name: "edit-reset-symbolic"
                    onTriggered: {
                        preampPage.pluginBackend.reset();
                    }
                }
            ]
        }
    }
}
