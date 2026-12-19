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
    id: expanderPage

    required property string name
    required property DbExpander pluginDB
    required property EffectsBase pipelineInstance
    property BackendExpander pluginBackend

    function updateMeters() {
        if (!pluginBackend)
            return;

        inputOutputLevels.setInputLevelLeft(pluginBackend.getInputLevelLeft());
        inputOutputLevels.setInputLevelRight(pluginBackend.getInputLevelRight());
        inputOutputLevels.setOutputLevelLeft(pluginBackend.getOutputLevelLeft());
        inputOutputLevels.setOutputLevelRight(pluginBackend.getOutputLevelRight());
        reductionLevelLeft.setValue(pluginBackend.getReductionLevelLeft());
        reductionLevelRight.setValue(pluginBackend.getReductionLevelRight());
        sideChainLevelLeft.setValue(pluginBackend.getSideChainLevelLeft());
        sideChainLevelRight.setValue(pluginBackend.getSideChainLevelRight());
        curveLevelLeft.setValue(pluginBackend.getCurveLevelLeft());
        curveLevelRight.setValue(pluginBackend.getCurveLevelRight());
        envelopeLevelLeft.setValue(pluginBackend.getEnvelopeLevelLeft());
        envelopeLevelRight.setValue(pluginBackend.getEnvelopeLevelRight());
    }

    Component.onCompleted: {
        pluginBackend = pipelineInstance.getPluginInstance(name);
    }

    ColumnLayout {
        Kirigami.CardsLayout {
            id: cardLayout

            minimumColumnWidth: Kirigami.Units.gridUnit * 17
            maximumColumns: 6
            uniformCellWidths: true

            EeCard {
                title: i18n("Expander") // qmllint disable

                GridLayout {
                    columns: 2
                    uniformCellWidths: true
                    Layout.alignment: Qt.AlignTop

                    FormCard.FormComboBoxDelegate {
                        id: mode

                        Layout.columnSpan: 2
                        verticalPadding: Kirigami.Units.smallSpacing
                        text: i18n("Mode") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: expanderPage.pluginDB.mode
                        editable: false
                        model: [i18nc("Compressor mode", "Downward"), i18nc("Compressor mode", "Upward")] // qmllint disable
                        onActivated: idx => {
                            expanderPage.pluginDB.mode = idx;
                        }
                    }

                    EeSpinBox {
                        id: ratio

                        label: i18nc("Compressor control", "Ratio") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("ratio")
                        to: expanderPage.pluginDB.getMaxValue("ratio")
                        value: expanderPage.pluginDB.ratio
                        decimals: 2
                        stepSize: 0.01
                        onValueModified: v => {
                            expanderPage.pluginDB.ratio = v;
                        }
                    }

                    EeSpinBox {
                        id: knee

                        label: i18nc("Compressor control", "Knee") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("knee")
                        to: expanderPage.pluginDB.getMaxValue("knee")
                        value: expanderPage.pluginDB.knee
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        onValueModified: v => {
                            expanderPage.pluginDB.knee = v;
                        }
                    }

                    Item {
                        Layout.fillHeight: true
                    }
                }
            }

            EeCard {
                title: i18n("Time and Threshold") // qmllint disable

                GridLayout {
                    columns: 2
                    uniformCellWidths: true
                    rowSpacing: 0

                    EeSpinBox {
                        id: attack

                        label: i18nc("Compressor control", "Attack") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("attack")
                        to: expanderPage.pluginDB.getMaxValue("attack")
                        value: expanderPage.pluginDB.attack
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.ms
                        onValueModified: v => {
                            expanderPage.pluginDB.attack = v;
                        }
                    }

                    EeSpinBox {
                        id: threshold

                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("threshold")
                        to: expanderPage.pluginDB.getMaxValue("threshold")
                        value: expanderPage.pluginDB.threshold
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        onValueModified: v => {
                            expanderPage.pluginDB.threshold = v;
                        }
                    }

                    EeSpinBox {
                        id: release

                        label: i18nc("Compressor control", "Release") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("release")
                        to: expanderPage.pluginDB.getMaxValue("release")
                        value: expanderPage.pluginDB.release
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.ms
                        onValueModified: v => {
                            expanderPage.pluginDB.release = v;
                        }
                    }

                    EeSpinBox {
                        id: releaseThreshold

                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("releaseThreshold")
                        to: expanderPage.pluginDB.getMaxValue("releaseThreshold")
                        value: expanderPage.pluginDB.releaseThreshold
                        decimals: 2 // Required to show "-inf"
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.releaseThreshold = v;
                        }
                    }

                    EeSpinBox {
                        id: hold

                        label: i18nc("Compressor control", "Hold") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("hold")
                        to: expanderPage.pluginDB.getMaxValue("hold")
                        value: expanderPage.pluginDB.hold
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.ms
                        onValueModified: v => {
                            expanderPage.pluginDB.hold = v;
                        }
                    }

                    Item {
                        Layout.fillHeight: true
                    }
                }
            }

            EeCard {
                title: i18n("Sidechain") // qmllint disable

                GridLayout {
                    columns: 2
                    uniformCellWidths: true
                    rowSpacing: 0

                    FormCard.FormComboBoxDelegate {
                        id: sidechainType

                        Layout.columnSpan: 2
                        verticalPadding: Kirigami.Units.smallSpacing
                        text: i18n("Type") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: expanderPage.pluginDB.sidechainType
                        editable: false
                        model: [i18nc("Sidchain type", "Internal"), i18nc("Sidchain type", "External"), i18nc("Sidchain type", "Link")] // qmllint disable
                        onActivated: idx => {
                            expanderPage.pluginDB.sidechainType = idx;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        id: comboSideChainInputDevice

                        Layout.columnSpan: 2
                        verticalPadding: Kirigami.Units.smallSpacing
                        text: i18n("Input device") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        editable: false
                        model: ModelNodes
                        textRole: "description"
                        enabled: sidechainType.currentIndex === 1
                        currentIndex: {
                            for (let n = 0; n < ModelNodes.rowCount(); n++) {
                                if (ModelNodes.getNodeName(n) === expanderPage.pluginDB.sidechainInputDevice)
                                    return n;
                            }
                            return 0;
                        }
                        onActivated: idx => {
                            const selectedName = ModelNodes.getNodeName(idx);
                            if (selectedName !== expanderPage.pluginDB.sidechainInputDevice)
                                expanderPage.pluginDB.sidechainInputDevice = selectedName;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        id: sidechainMode

                        verticalPadding: Kirigami.Units.smallSpacing
                        text: i18n("Mode") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: expanderPage.pluginDB.sidechainMode
                        editable: false
                        model: [i18nc("Sidechain mode", "Peak"), i18nc("Sidechain mode", "RMS"), i18nc("Sidechain mode", "Low-pass"), i18nc("Sidechain mode", "SMA")] // qmllint disable
                        onActivated: idx => {
                            expanderPage.pluginDB.sidechainMode = idx;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        id: sidechainSource

                        verticalPadding: Kirigami.Units.smallSpacing
                        text: i18n("Source") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: expanderPage.pluginDB.sidechainSource
                        editable: false
                        model: [i18nc("Sidechain source", "Middle"), i18nc("Sidechain source", "Side"), i18nc("Sidechain source", "Left"), i18nc("Sidechain source", "Right"), i18nc("Sidechain source", "Min"), i18nc("Sidechain source", "Max")] // qmllint disable
                        visible: !expanderPage.pluginDB.stereoSplit
                        onActivated: idx => {
                            expanderPage.pluginDB.sidechainSource = idx;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        id: stereoSplitSource

                        verticalPadding: Kirigami.Units.smallSpacing
                        text: i18n("Source") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: expanderPage.pluginDB.stereoSplitSource
                        editable: false
                        model: [i18nc("Stereo source", "Left/Right"), i18nc("Stereo source", "Right/Left"), i18nc("Stereo source", "Mid/Side"), i18nc("Stereo source", "Side/Mid"), i18nc("Stereo source", "Min"), i18nc("Stereo source", "Max")] // qmllint disable
                        visible: expanderPage.pluginDB.stereoSplit
                        onActivated: idx => {
                            expanderPage.pluginDB.stereoSplitSource = idx;
                        }
                    }
                }
            }

            EeCard {
                title: i18n("Sidechain") // qmllint disable

                GridLayout {
                    columns: 2
                    uniformCellWidths: true
                    rowSpacing: 0

                    EeSpinBox {
                        id: sidechainPreamp

                        label: i18n("Preamp") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("sidechainPreamp")
                        to: expanderPage.pluginDB.getMaxValue("sidechainPreamp")
                        value: expanderPage.pluginDB.sidechainPreamp
                        decimals: 2 // Required to show "-inf"
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.sidechainPreamp = v;
                        }
                    }

                    EeSpinBox {
                        id: sidechainReactivity

                        label: i18n("Reactivity") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("sidechainReactivity")
                        to: expanderPage.pluginDB.getMaxValue("sidechainReactivity")
                        value: expanderPage.pluginDB.sidechainReactivity
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.ms
                        onValueModified: v => {
                            expanderPage.pluginDB.sidechainReactivity = v;
                        }
                    }

                    EeSpinBox {
                        id: sidechainLookahead

                        Layout.columnSpan: 2
                        label: i18nc("Compressor control", "Lookahead") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("sidechainLookahead")
                        to: expanderPage.pluginDB.getMaxValue("sidechainLookahead")
                        value: expanderPage.pluginDB.sidechainLookahead
                        decimals: 3
                        stepSize: 0.001
                        unit: Units.ms
                        onValueModified: v => {
                            expanderPage.pluginDB.sidechainLookahead = v;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        id: hpfMode

                        verticalPadding: 0
                        text: i18nc("Filter type", "High-pass") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: expanderPage.pluginDB.hpfMode
                        editable: false
                        model: [i18n("Off"), `12 ${Units.dBoct}`, `24 ${Units.dBoct}`, `36 ${Units.dBoct}`] // qmllint disable
                        onActivated: idx => {
                            expanderPage.pluginDB.hpfMode = idx;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        id: lpfMode

                        verticalPadding: 0
                        text: i18nc("Filter type", "Low-pass") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: expanderPage.pluginDB.lpfMode
                        editable: false
                        model: [i18n("Off"), `12 ${Units.dBoct}`, `24 ${Units.dBoct}`, `36 ${Units.dBoct}`] // qmllint disable
                        onActivated: idx => {
                            expanderPage.pluginDB.lpfMode = idx;
                        }
                    }

                    EeSpinBox {
                        id: hpfFrequency

                        verticalPadding: 0
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("hpfFrequency")
                        to: expanderPage.pluginDB.getMaxValue("hpfFrequency")
                        value: expanderPage.pluginDB.hpfFrequency
                        decimals: 0
                        stepSize: 1
                        unit: Units.hz
                        visible: hpfMode.currentIndex !== 0
                        onValueModified: v => {
                            expanderPage.pluginDB.hpfFrequency = v;
                        }
                    }

                    EeSpinBox {
                        id: lpfFrequency

                        Layout.column: 1
                        Layout.row: 3
                        verticalPadding: 0
                        labelFillWidth: false
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("lpfFrequency")
                        to: expanderPage.pluginDB.getMaxValue("lpfFrequency")
                        value: expanderPage.pluginDB.lpfFrequency
                        decimals: 0
                        stepSize: 1
                        unit: Units.hz
                        visible: lpfMode.currentIndex !== 0
                        onValueModified: v => {
                            expanderPage.pluginDB.lpfFrequency = v;
                        }
                    }

                    Item {
                        Layout.fillHeight: true
                    }
                }
            }

            EeCard {
                title: i18n("Output") // qmllint disable

                GridLayout {
                    columns: 2
                    rowSpacing: 0
                    uniformCellWidths: true

                    EeSpinBox {
                        id: dry

                        label: i18nc("Signal type", "Dry") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("dry")
                        to: expanderPage.pluginDB.getMaxValue("dry")
                        value: expanderPage.pluginDB.dry
                        decimals: 2 // Required to show "-inf"
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.dry = v;
                        }
                    }

                    EeSpinBox {
                        id: wet

                        label: i18nc("Signal type", "Wet") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("wet")
                        to: expanderPage.pluginDB.getMaxValue("wet")
                        value: expanderPage.pluginDB.wet
                        decimals: 2 // Required to show "-inf"
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.wet = v;
                        }
                    }

                    EeSpinBox {
                        id: dryWetBalance

                        Layout.columnSpan: 2
                        label: i18n("Dry/Wet balance") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("dryWetBalance")
                        to: expanderPage.pluginDB.getMaxValue("dryWetBalance")
                        value: expanderPage.pluginDB.dryWetBalance
                        decimals: 1
                        stepSize: 0.1
                        unit: Units.percent
                        onValueModified: v => {
                            expanderPage.pluginDB.dryWetBalance = v;
                        }
                    }

                    EeSpinBox {
                        id: makeup

                        Layout.columnSpan: 2
                        label: i18nc("Gain level", "Makeup") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("makeup")
                        to: expanderPage.pluginDB.getMaxValue("makeup")
                        value: expanderPage.pluginDB.makeup
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        onValueModified: v => {
                            expanderPage.pluginDB.makeup = v;
                        }
                    }
                }
            }

            EeCard {
                title: i18n("Pre-Mix") // qmllint disable

                GridLayout {
                    columns: 2
                    uniformCellWidths: true
                    rowSpacing: 0

                    EeSpinBox {
                        label: i18n("Input to sidechain") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("inputToSidechain")
                        to: expanderPage.pluginDB.getMaxValue("inputToSidechain")
                        value: expanderPage.pluginDB.inputToSidechain
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.inputToSidechain = v;
                        }
                    }

                    EeSpinBox {
                        label: i18n("Input to link") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("inputToLink")
                        to: expanderPage.pluginDB.getMaxValue("inputToLink")
                        value: expanderPage.pluginDB.inputToLink
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.inputToLink = v;
                        }
                    }

                    EeSpinBox {
                        label: i18n("Sidechain to input") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("sidechainToInput")
                        to: expanderPage.pluginDB.getMaxValue("sidechainToInput")
                        value: expanderPage.pluginDB.sidechainToInput
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.sidechainToInput = v;
                        }
                    }

                    EeSpinBox {
                        label: i18n("Sidechain to link") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("sidechainToLink")
                        to: expanderPage.pluginDB.getMaxValue("sidechainToLink")
                        value: expanderPage.pluginDB.sidechainToLink
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.sidechainToLink = v;
                        }
                    }

                    EeSpinBox {
                        label: i18n("Link to sidechain") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("linkToSidechain")
                        to: expanderPage.pluginDB.getMaxValue("linkToSidechain")
                        value: expanderPage.pluginDB.linkToSidechain
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.linkToSidechain = v;
                        }
                    }

                    EeSpinBox {
                        label: i18n("Link to input") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: expanderPage.pluginDB.getMinValue("linkToInput")
                        to: expanderPage.pluginDB.getMaxValue("linkToInput")
                        value: expanderPage.pluginDB.linkToInput
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        minusInfinityMode: true
                        onValueModified: v => {
                            expanderPage.pluginDB.linkToInput = v;
                        }
                    }
                }
            }
        }

        Kirigami.CardsLayout {
            maximumColumns: 2
            uniformCellWidths: true
            Layout.topMargin: Kirigami.Units.largeSpacing

            Kirigami.Card {
                Layout.fillWidth: false
                Layout.alignment: Qt.AlignHCenter

                contentItem: GridLayout {
                    readonly property real radius: 2.5 * Kirigami.Units.gridUnit

                    columnSpacing: Kirigami.Units.largeSpacing
                    rowSpacing: Kirigami.Units.largeSpacing
                    columns: 4
                    rows: 3

                    Controls.Label {
                        Layout.columnSpan: 2
                        Layout.alignment: Qt.AlignHCenter
                        topPadding: Kirigami.Units.smallSpacing
                        horizontalAlignment: Text.AlignHCenter
                        text: i18n("Gain") // qmllint disable
                    }

                    Controls.Label {
                        Layout.columnSpan: 2
                        Layout.alignment: Qt.AlignHCenter
                        Layout.leftMargin: Kirigami.Units.gridUnit
                        topPadding: Kirigami.Units.smallSpacing
                        horizontalAlignment: Text.AlignHCenter
                        text: i18n("Sidechain") // qmllint disable
                    }

                    EeAudioLevel {
                        id: reductionLevelLeft

                        Layout.alignment: Qt.AlignBottom
                        implicitWidth: parent.radius
                        implicitHeight: parent.radius
                        from: Common.minimumDecibelLevel
                        to: 60
                        decimals: 0
                        unit: Units.dB
                    }

                    EeAudioLevel {
                        id: reductionLevelRight

                        Layout.alignment: Qt.AlignBottom
                        implicitWidth: parent.radius
                        implicitHeight: parent.radius
                        from: Common.minimumDecibelLevel
                        to: 60
                        decimals: 0
                        unit: Units.dB
                    }

                    EeAudioLevel {
                        id: sideChainLevelLeft

                        Layout.alignment: Qt.AlignBottom
                        Layout.leftMargin: Kirigami.Units.gridUnit
                        implicitWidth: parent.radius
                        implicitHeight: parent.radius
                        from: Common.minimumDecibelLevel
                        to: 36
                        decimals: 0
                        unit: Units.dB
                    }

                    EeAudioLevel {
                        id: sideChainLevelRight

                        Layout.alignment: Qt.AlignBottom
                        implicitWidth: parent.radius
                        implicitHeight: parent.radius
                        from: Common.minimumDecibelLevel
                        to: 36
                        decimals: 0
                        unit: Units.dB
                    }

                    Controls.Label {
                        Layout.alignment: Qt.AlignHCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: Units.leftCh
                    }

                    Controls.Label {
                        Layout.alignment: Qt.AlignHCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: Units.rightCh
                    }

                    Controls.Label {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.leftMargin: Kirigami.Units.gridUnit
                        horizontalAlignment: Text.AlignHCenter
                        text: Units.leftCh
                    }

                    Controls.Label {
                        Layout.alignment: Qt.AlignHCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: Units.rightCh
                    }
                }
            }

            Kirigami.Card {
                Layout.fillWidth: false
                Layout.alignment: Qt.AlignHCenter

                contentItem: GridLayout {
                    readonly property real radius: 2.5 * Kirigami.Units.gridUnit

                    columnSpacing: Kirigami.Units.largeSpacing
                    rowSpacing: Kirigami.Units.largeSpacing
                    columns: 4
                    rows: 3

                    Controls.Label {
                        Layout.columnSpan: 2
                        Layout.alignment: Qt.AlignHCenter
                        topPadding: Kirigami.Units.smallSpacing
                        horizontalAlignment: Text.AlignHCenter
                        text: i18nc("Compressor parameter", "Curve") // qmllint disable
                    }

                    Controls.Label {
                        Layout.columnSpan: 2
                        Layout.alignment: Qt.AlignHCenter
                        Layout.leftMargin: Kirigami.Units.gridUnit
                        topPadding: Kirigami.Units.smallSpacing
                        horizontalAlignment: Text.AlignHCenter
                        text: i18nc("Compressor parameter", "Envelope") // qmllint disable
                    }

                    EeAudioLevel {
                        id: curveLevelLeft

                        Layout.alignment: Qt.AlignBottom
                        implicitWidth: parent.radius
                        implicitHeight: parent.radius
                        from: Common.minimumDecibelLevel
                        to: 36
                        decimals: 0
                        unit: Units.dB
                    }

                    EeAudioLevel {
                        id: curveLevelRight

                        Layout.alignment: Qt.AlignBottom
                        implicitWidth: parent.radius
                        implicitHeight: parent.radius
                        from: Common.minimumDecibelLevel
                        to: 36
                        decimals: 0
                        unit: Units.dB
                    }

                    EeAudioLevel {
                        id: envelopeLevelLeft

                        Layout.alignment: Qt.AlignBottom
                        Layout.leftMargin: Kirigami.Units.gridUnit
                        implicitWidth: parent.radius
                        implicitHeight: parent.radius
                        from: Common.minimumDecibelLevel
                        to: 36
                        decimals: 0
                        unit: Units.dB
                    }

                    EeAudioLevel {
                        id: envelopeLevelRight

                        Layout.alignment: Qt.AlignBottom
                        implicitWidth: parent.radius
                        implicitHeight: parent.radius
                        from: Common.minimumDecibelLevel
                        to: 36
                        decimals: 0
                        unit: Units.dB
                    }

                    Controls.Label {
                        Layout.alignment: Qt.AlignHCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: Units.leftCh
                    }

                    Controls.Label {
                        Layout.alignment: Qt.AlignHCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: Units.rightCh
                    }

                    Controls.Label {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.leftMargin: Kirigami.Units.gridUnit
                        horizontalAlignment: Text.AlignHCenter
                        text: Units.leftCh
                    }

                    Controls.Label {
                        Layout.alignment: Qt.AlignHCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: Units.rightCh
                    }
                }
            }
        }
    }

    EeInputOutputGain {
        id: inputOutputLevels

        pluginDB: expanderPage.pluginDB
    }

    header: inputOutputLevels

    footer: RowLayout {
        Controls.Label {
            text: i18nc("Library in use (plugin credit)", "Using %1", `<strong>${PluginsPackage.lsp}</strong>`) // qmllint disable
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
                    displayHint: Kirigami.DisplayHint.KeepVisible
                    text: i18n("Show native window") // qmllint disable
                    icon.name: "window-duplicate-symbolic"
                    enabled: DbMain.showNativePluginUi
                    checkable: true
                    checked: expanderPage.pluginBackend ? expanderPage.pluginBackend.hasNativeUi() : false
                    onTriggered: {
                        if (checked)
                            expanderPage.pluginBackend.showNativeUi();
                        else
                            expanderPage.pluginBackend.closeNativeUi();
                    }
                },
                Kirigami.Action {
                    text: i18n("Listen") // qmllint disable
                    icon.name: "audio-headset-symbolic"
                    checkable: true
                    checked: expanderPage.pluginDB.sidechainListen
                    onTriggered: {
                        if (expanderPage.pluginDB.sidechainListen !== checked)
                            expanderPage.pluginDB.sidechainListen = checked;
                    }
                },
                Kirigami.Action {
                    text: i18n("Stereo split") // qmllint disable
                    icon.name: "view-split-left-right-symbolic"
                    checkable: true
                    checked: expanderPage.pluginDB.stereoSplit
                    onTriggered: {
                        if (expanderPage.pluginDB.stereoSplit !== checked)
                            expanderPage.pluginDB.stereoSplit = checked;
                    }
                },
                Kirigami.Action {
                    displayHint: Kirigami.DisplayHint.KeepVisible
                    text: i18n("Reset") // qmllint disable
                    icon.name: "edit-reset-symbolic"
                    onTriggered: {
                        expanderPage.pluginBackend.reset();
                    }
                }
            ]
        }
    }
}
