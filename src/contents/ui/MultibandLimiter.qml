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
import org.kde.kirigamiaddons.delegates as Delegates
import org.kde.kirigamiaddons.formcard as FormCard

Kirigami.ScrollablePage {
    id: multibandLimiterPage

    required property string name
    required property DbMultibandLimiter pluginDB
    required property EffectsBase pipelineInstance
    property BackendMultibandLimiter pluginBackend
    readonly property string bandId: `band${bandsListview.currentIndex}`

    property list<real> bandFrequencyEnd: [0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
    property list<real> bandInputGain: [0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
    property list<real> bandReductionLevelLeft: [0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
    property list<real> bandReductionLevelRight: [0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]

    function updateMeters() {
        if (!pluginBackend)
            return;

        inputOutputLevels.setInputLevelLeft(pluginBackend.getInputLevelLeft());
        inputOutputLevels.setInputLevelRight(pluginBackend.getInputLevelRight());
        inputOutputLevels.setOutputLevelLeft(pluginBackend.getOutputLevelLeft());
        inputOutputLevels.setOutputLevelRight(pluginBackend.getOutputLevelRight());

        bandFrequencyEnd = pluginBackend.getFrequencyRangeEnd();
        bandInputGain = pluginBackend.getBandInputGain();
        bandReductionLevelLeft = pluginBackend.getBandReductionLeft();
        bandReductionLevelRight = pluginBackend.getBandReductionRight();

        bandInputGainMeter.setValue(bandInputGain[bandsListview.currentIndex] ?? 0);
        bandReductionLevelLeftMeter.setValue(bandReductionLevelLeft[bandsListview.currentIndex] ?? 0);
        bandReductionLevelRightMeter.setValue(bandReductionLevelRight[bandsListview.currentIndex] ?? 0);

        mainReductionLeverLeft.setValue(pluginBackend.getMainReductionLeft());
        mainReductionLeverRight.setValue(pluginBackend.getMainReductionRight());
    }

    Component.onCompleted: {
        pluginBackend = pipelineInstance.getPluginInstance(name);
    }

    ColumnLayout {
        Kirigami.CardsLayout {
            maximumColumns: 4
            minimumColumnWidth: Kirigami.Units.gridUnit * 16
            uniformCellWidths: true

            Kirigami.Card {
                header: Kirigami.Heading {
                    text: i18n("Limiter Modes") // qmllint disable
                    level: 2
                }

                contentItem: ColumnLayout {
                    anchors.fill: parent
                    FormCard.FormComboBoxDelegate {
                        text: i18n("Operating mode") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: multibandLimiterPage.pluginDB.operatingMode
                        editable: false
                        model: [i18nc("Compressor mode", "Classic"), i18nc("Compressor mode", "Linear phase")] // qmllint disable
                        onActivated: idx => {
                            multibandLimiterPage.pluginDB.operatingMode = idx;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        text: i18n("Limiter mode") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: multibandLimiterPage.pluginDB.limiterMode
                        editable: false
                        model: [i18nc("Limiter mode", "Herm thin"), i18nc("Limiter mode", "Herm wide"), i18nc("Limiter mode", "Herm tail"), i18nc("Limiter mode", "Herm duck"), i18nc("Limiter mode", "Exp thin"), i18nc("Limiter mode", "Exp wide"), i18nc("Limiter mode", "Exp tail"), i18nc("Limiter mode", "Exp duck"), i18nc("Limiter mode", "Line thin"), i18nc("Limiter mode", "Line wide"), i18nc("Limiter mode", "Line tail"), i18nc("Limiter mode", "Line duck")] // qmllint disable
                        onActivated: idx => {
                            multibandLimiterPage.pluginDB.limiterMode = idx;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        text: i18n("Oversampling") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: multibandLimiterPage.pluginDB.oversampling
                        editable: false
                        model: [i18n("None"), i18n("Half x2/16 bits"), i18n("Half x2/24 bits"), i18n("Half x3/16 bits"), i18n("Half x3/24 bits"), i18n("Half x4/16 bits"), i18n("Half x4/24 bits"), i18n("Half x6/16 bits"), i18n("Half x6/24 bits"), i18n("Half x8/16 bits"), i18n("Half x8/24 bits"), i18n("Full x2/16 bits"), i18n("Full x2/24 bits"), i18n("Full x3/16 bits"), i18n("Full x3/24 bits"), i18n("Full x4/16 bits"), i18n("Full x4/24 bits"), i18n("Full x6/16 bits"), i18n("Full x6/24 bits"), i18n("Full x8/16 bits"), i18n("Full x8/24 bits"), i18n("True peak/16 bits"), i18n("True peak/24 bits")] // qmllint disable
                        onActivated: idx => {
                            multibandLimiterPage.pluginDB.oversampling = idx;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        text: i18n("Dithering") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: multibandLimiterPage.pluginDB.dithering
                        editable: false
                        model: [i18n("None"), `7 ${Units.bits}`, `8 ${Units.bits}`, `11 ${Units.bits}`, `12 ${Units.bits}`, `15 ${Units.bits}`, `16 ${Units.bits}`, `23 ${Units.bits}`, `24 ${Units.bits}`] // qmllint disable
                        onActivated: idx => {
                            multibandLimiterPage.pluginDB.dithering = idx;
                        }
                    }
                }
            }

            Kirigami.Card {
                enabled: multibandLimiterPage.pluginDB.outputLimiter

                header: Kirigami.Heading {
                    text: i18n("Output Limiter") // qmllint disable
                    level: 2
                }

                contentItem: ColumnLayout {
                    anchors.fill: parent
                    EeSpinBox {
                        Layout.alignment: Qt.AlignTop
                        label: i18nc("Compressor control", "Lookahead") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: multibandLimiterPage.pluginDB.getMinValue("lookahead")
                        to: multibandLimiterPage.pluginDB.getMaxValue("lookahead")
                        value: multibandLimiterPage.pluginDB.lookahead
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.ms
                        onValueModified: v => {
                            multibandLimiterPage.pluginDB.lookahead = v;
                        }
                    }

                    EeSpinBox {
                        Layout.alignment: Qt.AlignTop
                        label: i18nc("Compressor control", "Attack") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: multibandLimiterPage.pluginDB.getMinValue("attack")
                        to: multibandLimiterPage.pluginDB.getMaxValue("attack")
                        value: multibandLimiterPage.pluginDB.attack
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.ms
                        onValueModified: v => {
                            multibandLimiterPage.pluginDB.attack = v;
                        }
                    }

                    EeSpinBox {
                        Layout.alignment: Qt.AlignTop
                        label: i18nc("Compressor control", "Release") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: multibandLimiterPage.pluginDB.getMinValue("release")
                        to: multibandLimiterPage.pluginDB.getMaxValue("release")
                        value: multibandLimiterPage.pluginDB.release
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.ms
                        onValueModified: v => {
                            multibandLimiterPage.pluginDB.release = v;
                        }
                    }

                    EeSpinBox {
                        Layout.alignment: Qt.AlignTop
                        label: i18n("Threshold") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: multibandLimiterPage.pluginDB.getMinValue("threshold")
                        to: multibandLimiterPage.pluginDB.getMaxValue("threshold")
                        value: multibandLimiterPage.pluginDB.threshold
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        onValueModified: v => {
                            multibandLimiterPage.pluginDB.threshold = v;
                        }
                    }

                    EeSpinBox {
                        Layout.alignment: Qt.AlignTop
                        label: i18n("Stereo Link") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: multibandLimiterPage.pluginDB.getMinValue("stereoLink")
                        to: multibandLimiterPage.pluginDB.getMaxValue("stereoLink")
                        value: multibandLimiterPage.pluginDB.stereoLink
                        decimals: 1
                        stepSize: 0.1
                        unit: Units.percent
                        onValueModified: v => {
                            multibandLimiterPage.pluginDB.stereoLink = v;
                        }
                    }
                }
            }

            Kirigami.Card {
                enabled: multibandLimiterPage.pluginDB.outputLimiter && multibandLimiterPage.pluginDB.alr

                header: Kirigami.Heading {
                    text: i18n("Automatic Level") // qmllint disable
                    level: 2
                }

                contentItem: ColumnLayout {
                    anchors.fill: parent

                    EeSpinBox {
                        Layout.alignment: Qt.AlignTop
                        label: i18nc("Compressor control", "Attack") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: multibandLimiterPage.pluginDB.getMinValue("alrAttack")
                        to: multibandLimiterPage.pluginDB.getMaxValue("alrAttack")
                        value: multibandLimiterPage.pluginDB.alrAttack
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.ms
                        onValueModified: v => {
                            multibandLimiterPage.pluginDB.alrAttack = v;
                        }
                    }

                    EeSpinBox {
                        Layout.alignment: Qt.AlignTop
                        label: i18nc("Compressor control", "Release") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: multibandLimiterPage.pluginDB.getMinValue("alrRelease")
                        to: multibandLimiterPage.pluginDB.getMaxValue("alrRelease")
                        value: multibandLimiterPage.pluginDB.alrRelease
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.ms
                        onValueModified: v => {
                            multibandLimiterPage.pluginDB.alrRelease = v;
                        }
                    }

                    EeSpinBox {
                        Layout.alignment: Qt.AlignTop
                        label: i18nc("Compressor control", "Knee") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: multibandLimiterPage.pluginDB.getMinValue("alrKnee")
                        to: multibandLimiterPage.pluginDB.getMaxValue("alrKnee")
                        value: multibandLimiterPage.pluginDB.alrKnee
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        onValueModified: v => {
                            multibandLimiterPage.pluginDB.alrKnee = v;
                        }
                    }

                    EeSpinBox {
                        Layout.alignment: Qt.AlignTop
                        label: i18n("Smooth") // qmllint disable
                        labelAbove: true
                        spinboxLayoutFillWidth: true
                        from: multibandLimiterPage.pluginDB.getMinValue("alrKneeSmooth")
                        to: multibandLimiterPage.pluginDB.getMaxValue("alrKneeSmooth")
                        value: multibandLimiterPage.pluginDB.alrKneeSmooth
                        decimals: 2
                        stepSize: 0.01
                        unit: Units.dB
                        onValueModified: v => {
                            multibandLimiterPage.pluginDB.alrKneeSmooth = v;
                        }
                    }
                }
            }

            Kirigami.Card {
                header: Kirigami.Heading {
                    text: i18n("Sidechain") // qmllint disable
                    level: 2
                }

                contentItem: ColumnLayout {
                    anchors.fill: parent
                    FormCard.FormComboBoxDelegate {
                        id: sidechainType

                        text: i18n("Type") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: multibandLimiterPage.pluginDB.sidechainSource
                        editable: false
                        model: [i18nc("Sidchain type", "Internal"), i18nc("Sidchain type", "External"), i18nc("Sidchain type", "Link")] // qmllint disable
                        onActivated: idx => {
                            multibandLimiterPage.pluginDB.sidechainSource = idx;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        text: i18n("Input device") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        editable: false
                        model: ModelNodes
                        textRole: "description"
                        enabled: sidechainType.currentIndex === 1
                        currentIndex: {
                            for (let n = 0; n < ModelNodes.rowCount(); n++) {
                                if (ModelNodes.getNodeName(n) === multibandLimiterPage.pluginDB.sidechainInputDevice)
                                    return n;
                            }
                            return 0;
                        }
                        onActivated: idx => {
                            let selectedName = ModelNodes.getNodeName(idx);
                            if (selectedName !== multibandLimiterPage.pluginDB.sidechainInputDevice)
                                multibandLimiterPage.pluginDB.sidechainInputDevice = selectedName;
                        }
                    }

                    FormCard.FormComboBoxDelegate {
                        text: i18n("Sidechain boost") // qmllint disable
                        displayMode: FormCard.FormComboBoxDelegate.ComboBox
                        currentIndex: multibandLimiterPage.pluginDB.envelopeBoost
                        editable: false
                        model: [i18nc("Sidechain boost", "None"), i18nc("Sidechain boost", "Pink BT"), i18nc("Sidechain boost", "Pink MT"), i18nc("Sidechain boost", "Brown BT"), i18nc("Sidechain boost", "Brown MT")] // qmllint disable
                        onActivated: idx => {
                            multibandLimiterPage.pluginDB.envelopeBoost = idx;
                        }
                    }
                }
            }
        }

        RowLayout {
            Kirigami.Card {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.alignment: Qt.AlignTop

                header: Kirigami.Heading {
                    text: i18n("Band Limiter") // qmllint disable
                    level: 2
                }

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.gridUnit

                    GridLayout {
                        columns: bandControlsLayout.columns === 1 ? 1 : 2
                        uniformCellWidths: true
                        Layout.alignment: Qt.AlignHCenter

                        FormCard.FormComboBoxDelegate {
                            Layout.fillWidth: bandControlsLayout.columns === 1 ? true : false
                            text: i18n("Limiter mode") // qmllint disable
                            displayMode: FormCard.FormComboBoxDelegate.ComboBox
                            currentIndex: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "LimiterMode"]
                            editable: false
                            model: [i18nc("Limiter mode", "Herm thin"), i18nc("Limiter mode", "Herm wide"), i18nc("Limiter mode", "Herm tail"), i18nc("Limiter mode", "Herm duck"), i18nc("Limiter mode", "Exp thin"), i18nc("Limiter mode", "Exp wide"), i18nc("Limiter mode", "Exp tail"), i18nc("Limiter mode", "Exp duck"), i18nc("Limiter mode", "Line thin"), i18nc("Limiter mode", "Line wide"), i18nc("Limiter mode", "Line tail"), i18nc("Limiter mode", "Line duck")] // qmllint disable
                            onActivated: idx => {
                                multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "LimiterMode"] = idx;
                            }
                        }
                    }

                    Kirigami.ActionToolBar {
                        Layout.margins: Kirigami.Units.smallSpacing
                        alignment: Qt.AlignHCenter
                        position: Controls.ToolBar.Header
                        flat: false

                        actions: [
                            Kirigami.Action {
                                text: i18n("Threshold boost") // qmllint disable
                                checkable: true
                                checked: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "GainBoost"]
                                onTriggered: {
                                    if (multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "GainBoost"] !== checked)
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "GainBoost"] = checked;
                                }
                            },
                            Kirigami.Action {
                                text: i18n("Automatic level") // qmllint disable
                                checkable: true
                                checked: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Alr"]
                                onTriggered: {
                                    if (multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Alr"] !== checked)
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Alr"] = checked;
                                }
                            },
                            Kirigami.Action {
                                text: i18n("Mute") // qmllint disable
                                checkable: true
                                checked: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Mute"]
                                onTriggered: {
                                    if (multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Mute"] !== checked)
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Mute"] = checked;
                                }
                            },
                            Kirigami.Action {
                                text: i18nc("Audio isolation", "Solo") // qmllint disable
                                checkable: true
                                checked: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Solo"]
                                onTriggered: {
                                    if (multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Solo"] !== checked)
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Solo"] = checked;
                                }
                            },
                            Kirigami.Action {
                                text: i18n("Bypass") // qmllint disable
                                checkable: true
                                checked: !multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "LimiterEnable"]
                                onTriggered: {
                                    multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "LimiterEnable"] = !checked;
                                }
                            }
                        ]
                    }

                    Kirigami.CardsLayout {
                        id: bandControlsLayout

                        maximumColumns: 4
                        minimumColumnWidth: Kirigami.Units.gridUnit * 20
                        uniformCellWidths: true

                        Controls.Frame {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true

                            GridLayout {
                                columns: 1
                                uniformCellWidths: true
                                anchors.fill: parent

                                Controls.Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.fillWidth: false
                                    text: i18n("Frequency Range") // qmllint disable
                                }

                                /**
                                 * This option is missing in band 0.
                                 * We left it disabled, but some users were
                                 * confused thinking the first band had an
                                 * issue.
                                 * The ideal solution would be to make it not
                                 * visible, but this messes the position and
                                 * the vertical alignment of the
                                 * bandEndFrequency label.
                                 * So the best and simple solution is setting
                                 * the opacity to 0 in order to make the
                                 * EeSpinBox fully transparent when the first
                                 * band is selected.
                                 */
                                EeSpinBox {
                                    label: i18n("Start") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    from: bandsListview.currentIndex > 0 ? multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "SplitFrequency") : from
                                    to: bandsListview.currentIndex > 0 ? multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "SplitFrequency") : to
                                    value: bandsListview.currentIndex > 0 ? multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "SplitFrequency"] : 0
                                    decimals: 0
                                    stepSize: 1
                                    unit: Units.hz
                                    enabled: bandsListview.currentIndex > 0
                                    opacity: bandsListview.currentIndex > 0 ? 1 : 0
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "SplitFrequency"] = v;
                                    }
                                }

                                ColumnLayout {
                                    Layout.leftMargin: Kirigami.Units.smallSpacing * 3
                                    Layout.bottomMargin: Kirigami.Units.smallSpacing * 3

                                    Controls.Label {
                                        Layout.fillWidth: true
                                        text: i18n("End") // qmllint disable
                                    }

                                    Controls.Label {
                                        id: bandEndFrequency
                                        Layout.fillWidth: true
                                        text: Common.toLocaleLabel(multibandLimiterPage.bandFrequencyEnd[bandsListview.currentIndex], 0, Units.hz)
                                    }
                                }
                            }
                        }

                        Controls.Frame {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true

                            GridLayout {
                                columns: 1
                                uniformCellWidths: true
                                anchors.fill: parent

                                Controls.Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.fillWidth: false
                                    text: i18n("Time and Threshold") // qmllint disable
                                }

                                EeSpinBox {
                                    label: i18nc("Compressor control", "Attack") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "Attack")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "Attack")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Attack"]
                                    decimals: 2
                                    stepSize: 0.01
                                    unit: Units.ms
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Attack"] = v;
                                    }
                                }

                                EeSpinBox {
                                    label: i18nc("Compressor control", "Release") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "Release")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "Release")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Release"]
                                    decimals: 2
                                    stepSize: 0.01
                                    unit: Units.ms
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Release"] = v;
                                    }
                                }

                                EeSpinBox {
                                    label: i18n("Threshold") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "Threshold")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "Threshold")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Threshold"]
                                    decimals: 2
                                    stepSize: 0.01
                                    unit: Units.dB
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Threshold"] = v;
                                    }
                                }
                            }
                        }

                        Controls.Frame {
                            id: gainFrame

                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true

                            GridLayout {
                                columns: 1
                                uniformCellWidths: true
                                anchors.fill: parent

                                Controls.Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.fillWidth: false
                                    text: i18n("Level") // qmllint disable
                                }

                                EeSpinBox {
                                    label: i18n("Preamp") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    Layout.minimumWidth: Kirigami.Units.gridUnit * 6
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "Preamp")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "Preamp")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Preamp"]
                                    decimals: 2 // Required to show "-inf"
                                    stepSize: 0.01
                                    unit: Units.dB
                                    minusInfinityMode: true
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Preamp"] = v;
                                    }
                                }

                                EeSpinBox {
                                    label: i18n("Stereo Link") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    Layout.minimumWidth: Kirigami.Units.gridUnit * 6
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "StereoLink")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "StereoLink")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "StereoLink"]
                                    decimals: 1
                                    stepSize: 0.1
                                    unit: Units.percent
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "StereoLink"] = v;
                                    }
                                }

                                EeSpinBox {
                                    label: i18nc("Gain level", "Makeup") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    Layout.minimumWidth: Kirigami.Units.gridUnit * 6
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "Makeup")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "Makeup")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Makeup"]
                                    decimals: 2
                                    stepSize: 0.01
                                    unit: Units.dB
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Makeup"] = v;
                                    }
                                }
                            }
                        }

                        Controls.Frame {
                            enabled: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "Alr"]

                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true

                            GridLayout {
                                columns: 1
                                uniformCellWidths: true
                                anchors.fill: parent

                                Controls.Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.fillWidth: false
                                    text: i18n("Automatic level") // qmllint disable
                                }

                                EeSpinBox {
                                    label: i18nc("Compressor control", "Attack") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "AlrAttack")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "AlrAttack")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "AlrAttack"]
                                    decimals: 2
                                    stepSize: 0.01
                                    unit: Units.ms
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "AlrAttack"] = v;
                                    }
                                }

                                EeSpinBox {
                                    label: i18nc("Compressor control", "Release") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "AlrRelease")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "AlrRelease")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "AlrRelease"]
                                    decimals: 2
                                    stepSize: 0.01
                                    unit: Units.ms
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "AlrRelease"] = v;
                                    }
                                }

                                EeSpinBox {
                                    label: i18nc("Compressor control", "Knee") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    Layout.minimumWidth: Kirigami.Units.gridUnit * 6
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "AlrKnee")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "AlrKnee")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "AlrKnee"]
                                    decimals: 2
                                    stepSize: 0.01
                                    unit: Units.dB
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "AlrKnee"] = v;
                                    }
                                }

                                EeSpinBox {
                                    label: i18n("Smooth") // qmllint disable
                                    labelAbove: true
                                    spinboxLayoutFillWidth: true
                                    Layout.minimumWidth: Kirigami.Units.gridUnit * 6
                                    from: multibandLimiterPage.pluginDB.getMinValue(multibandLimiterPage.bandId + "AlrKneeSmooth")
                                    to: multibandLimiterPage.pluginDB.getMaxValue(multibandLimiterPage.bandId + "AlrKneeSmooth")
                                    value: multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "AlrKneeSmooth"]
                                    decimals: 2
                                    stepSize: 0.01
                                    unit: Units.dB
                                    onValueModified: v => {
                                        multibandLimiterPage.pluginDB[multibandLimiterPage.bandId + "AlrKneeSmooth"] = v;
                                    }
                                }
                            }
                        }
                    }

                    Kirigami.Card {
                        id: bandCardLevels

                        Layout.fillWidth: false
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: Kirigami.Units.largeSpacing

                        contentItem: GridLayout {
                            id: bandLevelGridLayout

                            readonly property real radius: 2.5 * Kirigami.Units.gridUnit

                            columnSpacing: Kirigami.Units.largeSpacing
                            rowSpacing: Kirigami.Units.largeSpacing
                            columns: 3
                            rows: 3

                            Controls.Label {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.rightMargin: Kirigami.Units.gridUnit
                                topPadding: Kirigami.Units.smallSpacing
                                horizontalAlignment: Text.AlignHCenter
                                text: i18n("Input Gain") // qmllint disable
                            }

                            Controls.Label {
                                Layout.columnSpan: 2
                                Layout.alignment: Qt.AlignHCenter
                                topPadding: Kirigami.Units.smallSpacing
                                horizontalAlignment: Text.AlignHCenter
                                text: i18n("Reduction") // qmllint disable
                            }

                            EeAudioLevel {
                                id: bandInputGainMeter

                                Layout.alignment: Qt.AlignBottom | Qt.AlignHCenter
                                Layout.rightMargin: Kirigami.Units.gridUnit
                                implicitWidth: bandLevelGridLayout.radius
                                implicitHeight: bandLevelGridLayout.radius
                                from: Common.minimumDecibelLevel
                                to: 0
                                decimals: 0
                                unit: Units.dB
                                convertDecibelToLinear: true
                            }

                            EeAudioLevel {
                                id: bandReductionLevelLeftMeter

                                Layout.alignment: Qt.AlignBottom | Qt.AlignHCenter
                                implicitWidth: bandLevelGridLayout.radius
                                implicitHeight: bandLevelGridLayout.radius
                                from: Common.minimumDecibelLevel
                                to: 0
                                decimals: 0
                                unit: Units.dB
                                topToBottom: true
                            }

                            EeAudioLevel {
                                id: bandReductionLevelRightMeter

                                Layout.alignment: Qt.AlignBottom | Qt.AlignHCenter
                                implicitWidth: bandLevelGridLayout.radius
                                implicitHeight: bandLevelGridLayout.radius
                                from: Common.minimumDecibelLevel
                                to: 0
                                decimals: 0
                                unit: Units.dB
                                topToBottom: true
                            }

                            Controls.Label {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.rightMargin: Kirigami.Units.gridUnit
                                horizontalAlignment: Text.AlignHCenter
                                text: i18nc("Number of the band", "Band %1", bandsListview.currentIndex + 1)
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
                        }
                    }
                }
            }

            Kirigami.Card {
                Layout.fillHeight: true
                Layout.fillWidth: false
                Layout.preferredHeight: contentItem.childrenRect.height + 2 * padding
                contentItem: ListView {
                    id: bandsListview

                    Layout.fillHeight: false
                    Layout.fillWidth: false
                    Layout.preferredHeight: contentItem.childrenRect.height
                    implicitHeight: contentItem.childrenRect.height

                    model: 8
                    implicitWidth: contentItem.childrenRect.width
                    clip: true
                    delegate: Delegates.RoundedItemDelegate {
                        id: listItemDelegate

                        required property int index

                        width: implicitWidth
                        hoverEnabled: true
                        highlighted: ListView.isCurrentItem
                        onClicked: {
                            ListView.view.currentIndex = index;
                        }

                        contentItem: RowLayout {
                            Controls.CheckBox {
                                readonly property string bandName: "band" + listItemDelegate.index + "Enable"
                                Layout.alignment: Qt.AlignHCenter
                                enabled: listItemDelegate.index > 0
                                checked: listItemDelegate.index > 0 ? multibandLimiterPage.pluginDB[bandName] : true
                                onCheckedChanged: {
                                    if (checked !== multibandLimiterPage.pluginDB[bandName]) {
                                        multibandLimiterPage.pluginDB[bandName] = checked;
                                    }
                                }
                            }

                            Controls.Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: i18nc("Number of the band", "Band %1", listItemDelegate.index + 1) // qmllint disable
                            }
                        }
                    }
                }
            }
        }

        Kirigami.Card {
            id: cardLevels

            Layout.fillWidth: false
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Kirigami.Units.largeSpacing

            contentItem: GridLayout {
                id: levelGridLayout

                readonly property real radius: 2.5 * Kirigami.Units.gridUnit

                columnSpacing: Kirigami.Units.largeSpacing
                rowSpacing: Kirigami.Units.largeSpacing
                columns: 2
                rows: 3

                Controls.Label {
                    Layout.columnSpan: 2
                    Layout.alignment: Qt.AlignHCenter
                    topPadding: Kirigami.Units.smallSpacing
                    horizontalAlignment: Text.AlignHCenter
                    text: i18n("Gain") // qmllint disable
                }

                EeAudioLevel {
                    id: mainReductionLeverLeft

                    Layout.alignment: Qt.AlignBottom
                    implicitWidth: levelGridLayout.radius
                    implicitHeight: levelGridLayout.radius
                    from: Common.minimumDecibelLevel
                    to: 0
                    decimals: 0
                    unit: Units.dB
                    convertDecibelToLinear: true
                    topToBottom: true
                }

                EeAudioLevel {
                    id: mainReductionLeverRight

                    Layout.alignment: Qt.AlignBottom
                    implicitWidth: levelGridLayout.radius
                    implicitHeight: levelGridLayout.radius
                    from: Common.minimumDecibelLevel
                    to: 0
                    decimals: 0
                    unit: Units.dB
                    convertDecibelToLinear: true
                    topToBottom: true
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
            }
        }
    }

    LspPreMixDialog {
        id: preMixDialog

        pluginDB: multibandLimiterPage.pluginDB
    }

    EeInputOutputGain {
        id: inputOutputLevels

        pluginDB: multibandLimiterPage.pluginDB
    }

    header: inputOutputLevels

    footer: RowLayout {
        Controls.Label {
            text: i18nc("Library in use (plugin credit)", "Using %1", `<strong>${PluginsPackage.lsp}</b>`) // qmllint disable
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
                    checked: multibandLimiterPage.pluginBackend ? multibandLimiterPage.pluginBackend.hasNativeUi() : false
                    onTriggered: {
                        if (checked)
                            multibandLimiterPage.pluginBackend.showNativeUi();
                        else
                            multibandLimiterPage.pluginBackend.closeNativeUi();
                    }
                },
                Kirigami.Action {
                    text: i18n("Output limiter") // qmllint disable
                    icon.name: "waveform-symbolic"
                    checkable: true
                    checked: multibandLimiterPage.pluginDB.outputLimiter
                    onTriggered: {
                        if (multibandLimiterPage.pluginDB.outputLimiter !== checked)
                            multibandLimiterPage.pluginDB.outputLimiter = checked;
                    }
                },
                Kirigami.Action {
                    text: i18n("Threshold boost") // qmllint disable
                    icon.name: "adjustlevels-symbolic"
                    checkable: true
                    checked: multibandLimiterPage.pluginDB.gainBoost
                    onTriggered: {
                        if (multibandLimiterPage.pluginDB.gainBoost !== checked)
                            multibandLimiterPage.pluginDB.gainBoost = checked;
                    }
                },
                Kirigami.Action {
                    text: i18n("Automatic level") // qmllint disable
                    icon.name: "adjustlevels-symbolic"
                    checkable: true
                    checked: multibandLimiterPage.pluginDB.alr
                    onTriggered: {
                        if (multibandLimiterPage.pluginDB.alr !== checked)
                            multibandLimiterPage.pluginDB.alr = checked;
                    }
                },
                Kirigami.Action {
                    text: i18n("Pre-Mix") // qmllint disable
                    icon.name: "channelmixer-symbolic"
                    onTriggered: {
                        preMixDialog.open();
                    }
                },
                Kirigami.Action {
                    displayHint: Kirigami.DisplayHint.KeepVisible
                    text: i18n("Reset") // qmllint disable
                    icon.name: "edit-reset-symbolic"
                    onTriggered: {
                        multibandLimiterPage.pluginBackend.reset();
                    }
                }
            ]
        }
    }
}
