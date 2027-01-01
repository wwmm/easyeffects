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
import ee.ui
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard

Kirigami.ScrollablePage {
    id: autogainPage

    required property string name
    required property DbAutogain pluginDB
    required property EffectsBase pipelineInstance
    property BackendAutogain pluginBackend

    function updateMeters() {
        if (!pluginBackend)
            return;

        momentary.setValue(pluginBackend.getMomentaryLevel());
        shortterm.setValue(pluginBackend.getShorttermLevel());
        integrated.setValue(pluginBackend.getIntegratedLevel());
        relative.setValue(pluginBackend.getRelativeLevel());
        range.setValue(pluginBackend.getRangeLevel());
        loudness.setValue(pluginBackend.getLoudnessLevel());
        outputGain.setValue(pluginBackend.getOutputGainLevel());
        inputOutputLevels.setInputLevelLeft(pluginBackend.getInputLevelLeft());
        inputOutputLevels.setInputLevelRight(pluginBackend.getInputLevelRight());
        inputOutputLevels.setOutputLevelLeft(pluginBackend.getOutputLevelLeft());
        inputOutputLevels.setOutputLevelRight(pluginBackend.getOutputLevelRight());
    }

    Component.onCompleted: {
        pluginBackend = pipelineInstance.getPluginInstance(name);
    }

    ColumnLayout {
        Kirigami.CardsLayout {
            id: cardLayout

            minimumColumnWidth: Kirigami.Units.gridUnit * 17
            uniformCellWidths: true

            EeCard {
                id: cardControls

                implicitWidth: cardLayout.maximumColumnWidth

                title: i18n("Controls") // qmllint disable

                FormCard.FormComboBoxDelegate {
                    id: reference

                    text: i18n("Reference") // qmllint disable
                    displayMode: FormCard.FormComboBoxDelegate.ComboBox
                    verticalPadding: 0
                    currentIndex: autogainPage.pluginDB.reference
                    editable: false
                    model: [i18nc("EBU R 128 loudness measure", "Momentary"), i18nc("EBU R 128 loudness measure", "Short-term"), i18nc("EBU R 128 loudness measure", "Integrated"), i18nc("Autogain: mean of Momentary, Short-term and Integrated", "Geometric mean (MSI)"), i18nc("Autogain: mean of Momentary and Short-term", "Geometric mean (MS)"), i18nc("Autogain: mean of Momentary and Integrated", "Geometric mean (MI)"), i18nc("Autogain: mean of Short-term and Integrated", "Geometric mean (SI)")] // qmllint disable
                    onActivated: idx => {
                        autogainPage.pluginDB.reference = idx;
                    }
                }

                EeSpinBox {
                    id: target

                    label: i18n("Target") // qmllint disable
                    spinboxMaximumWidth: Kirigami.Units.gridUnit * 7
                    from: autogainPage.pluginDB.getMinValue("target")
                    to: autogainPage.pluginDB.getMaxValue("target")
                    value: autogainPage.pluginDB.target
                    decimals: 2
                    stepSize: 0.1
                    unit: Units.dB
                    onValueModified: v => {
                        autogainPage.pluginDB.target = v;
                    }
                }

                EeSpinBox {
                    id: silenceThreshold

                    label: i18n("Silence") // qmllint disable
                    spinboxMaximumWidth: Kirigami.Units.gridUnit * 7
                    from: autogainPage.pluginDB.getMinValue("silenceThreshold")
                    to: autogainPage.pluginDB.getMaxValue("silenceThreshold")
                    value: autogainPage.pluginDB.silenceThreshold
                    decimals: 2
                    stepSize: 0.1
                    unit: Units.dB
                    onValueModified: v => {
                        autogainPage.pluginDB.silenceThreshold = v;
                    }
                }

                EeSpinBox {
                    id: maximumHistory

                    label: i18n("Maximum history") // qmllint disable
                    spinboxMaximumWidth: Kirigami.Units.gridUnit * 7
                    from: autogainPage.pluginDB.getMinValue("maximumHistory")
                    to: autogainPage.pluginDB.getMaxValue("maximumHistory")
                    value: autogainPage.pluginDB.maximumHistory
                    decimals: 0
                    stepSize: 1
                    unit: Units.s
                    onValueModified: v => {
                        autogainPage.pluginDB.maximumHistory = v;
                    }
                }

                EeSpinBox {
                    id: minimumHistory

                    label: i18n("Minimum history") // qmllint disable
                    spinboxMaximumWidth: Kirigami.Units.gridUnit * 7
                    from: autogainPage.pluginDB.getMinValue("minimumHistory")
                    to: autogainPage.pluginDB.getMaxValue("minimumHistory")
                    value: autogainPage.pluginDB.minimumHistory
                    decimals: 0
                    stepSize: 1
                    unit: Units.s
                    onValueModified: v => {
                        autogainPage.pluginDB.minimumHistory = v;
                    }
                }

                EeSwitch {
                    id: enableMaximumGain

                    label: i18n("Limit maximum gain") // qmllint disable
                    isChecked: autogainPage.pluginDB.enableMaximumGain
                    onCheckedChanged: {
                        if (isChecked !== autogainPage.pluginDB.enableMaximumGain)
                            autogainPage.pluginDB.enableMaximumGain = isChecked;
                    }
                }

                EeSpinBox {
                    id: maximumGain

                    label: i18n("Maximum gain") // qmllint disable
                    spinboxMaximumWidth: Kirigami.Units.gridUnit * 7
                    from: autogainPage.pluginDB.getMinValue("maximumGain")
                    to: autogainPage.pluginDB.getMaxValue("maximumGain")
                    value: autogainPage.pluginDB.maximumGain
                    decimals: 2
                    stepSize: 0.1
                    unit: Units.dB
                    enabled: enableMaximumGain.isChecked
                    onValueModified: v => {
                        autogainPage.pluginDB.maximumGain = v;
                    }
                }

                EeSpinBox {
                    id: resetAfterSilence

                    label: i18n("Reset after silence") // qmllint disable
                    spinboxMaximumWidth: Kirigami.Units.gridUnit * 7
                    from: autogainPage.pluginDB.getMinValue("resetAfterSilence")
                    to: autogainPage.pluginDB.getMaxValue("resetAfterSilence")
                    value: autogainPage.pluginDB.resetAfterSilence
                    decimals: 0
                    stepSize: 1
                    unit: Units.s
                    onValueModified: v => {
                        autogainPage.pluginDB.resetAfterSilence = v;
                    }
                }

                Item {
                    Layout.fillHeight: true
                }
            }

            EeCard {
                id: cardLevels

                implicitWidth: cardLayout.maximumColumnWidth
                contentSpacing: Kirigami.Units.smallSpacing

                title: i18n("Loudness") // qmllint disable

                EeProgressBar {
                    id: momentary

                    label: i18nc("EBU R 128 loudness measure", "Momentary") // qmllint disable
                    unit: Units.lufs
                    from: Common.minimumDecibelLevel
                    to: 10
                    decimals: 1
                }

                EeProgressBar {
                    id: shortterm

                    label: i18nc("EBU R 128 loudness measure", "Short-term") // qmllint disable
                    unit: Units.lufs
                    from: Common.minimumDecibelLevel
                    to: 10
                    decimals: 1
                }

                EeProgressBar {
                    id: integrated

                    label: i18nc("EBU R 128 loudness measure", "Integrated") // qmllint disable
                    unit: Units.lufs
                    from: Common.minimumDecibelLevel
                    to: 10
                    decimals: 1
                }

                EeProgressBar {
                    id: relative

                    label: i18n("Relative") // qmllint disable
                    unit: Units.lufs
                    from: Common.minimumDecibelLevel
                    to: 10
                    decimals: 1
                }

                EeProgressBar {
                    id: range

                    label: i18n("Range") // qmllint disable
                    unit: Units.lu
                    from: 0
                    to: 50
                    decimals: 1
                }

                EeProgressBar {
                    id: loudness

                    label: i18n("Loudness") // qmllint disable
                    unit: Units.lufs
                    from: Common.minimumDecibelLevel
                    to: 10
                    decimals: 1
                }

                EeProgressBar {
                    id: outputGain

                    label: i18n("Output gain") // qmllint disable
                    unit: Units.dB
                    from: Common.minimumDecibelLevel
                    to: 20
                    decimals: 1
                    convertDecibelToLinear: true
                }

                Item {
                    Layout.fillHeight: true
                }
            }
        }
    }

    EeInputOutputGain {
        id: inputOutputLevels

        pluginDB: autogainPage.pluginDB
    }

    header: inputOutputLevels

    footer: RowLayout {
        Controls.Label {
            text: i18nc("Library in use (plugin credit)", "Using %1", `<strong>${PluginsPackage.ebur128}</strong>`) // qmllint disable
            textFormat: Text.RichText
            horizontalAlignment: Qt.AlignLeft
            verticalAlignment: Qt.AlignVCenter
            Layout.fillWidth: false
            Layout.leftMargin: Kirigami.Units.mediumSpacing * 2
            Layout.rightMargin: Kirigami.Units.largeSpacing * 8
            color: Kirigami.Theme.disabledTextColor
        }

        Kirigami.ActionToolBar {
            Layout.margins: Kirigami.Units.smallSpacing
            alignment: Qt.AlignRight
            position: Controls.ToolBar.Footer
            flat: true
            actions: [
                Kirigami.Action {
                    text: i18n("Reset history") // qmllint disable
                    icon.name: "edit-clear-history-symbolic"
                    onTriggered: {
                        autogainPage.pluginBackend.resetHistory();
                    }
                },
                Kirigami.Action {
                    text: i18n("Force silence") // qmllint disable
                    tooltip: i18n("Force silence when the level is below the silence threshold") // qmllint disable
                    icon.name: "audio-volume-muted-symbolic"
                    checkable: true
                    checked: autogainPage.pluginDB.forceSilence
                    onTriggered: {
                        if (checked !== autogainPage.pluginDB.forceSilence) {
                            autogainPage.pluginDB.forceSilence = checked;
                        }
                    }
                },
                Kirigami.Action {
                    displayHint: Kirigami.DisplayHint.KeepVisible
                    text: i18n("Reset settings") // qmllint disable
                    icon.name: "edit-reset-symbolic"
                    onTriggered: {
                        autogainPage.pluginBackend.reset();
                    }
                }
            ]
        }
    }
}
