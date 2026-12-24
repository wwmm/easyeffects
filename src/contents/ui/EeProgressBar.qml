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
import QtQuick.Controls
import QtQuick.Layouts
import ee.ui
import org.kde.kirigami as Kirigami

Rectangle {
    id: control

    property real from: Common.minimumDecibelLevel
    property real to: 0
    property int decimals: 2
    property string label: ""
    property string unit: ""
    property bool separateUnit: true
    property int elide: Text.ElideRight
    property int wrapMode: Text.Wrap
    property bool rightToLeft: false
    property bool convertDecibelToLinear: false
    property real value: control.from
    property real clampedValue: 0
    readonly property real liFrom: Common.dbToLinear(from)
    readonly property real liTo: Common.dbToLinear(to)
    readonly property real invRange: to !== from ? 1.0 / (to - from) : 0
    readonly property real invReverseRange: from !== to ? 1.0 / (from - to) : 0
    readonly property real invLiRange: liTo !== liFrom ? 1.0 / (liTo - liFrom) : 0
    readonly property real invLiReverseRange: liFrom !== liTo ? 1.0 / (liFrom - liTo) : 0
    readonly property real decimalFactor: Math.pow(10, -decimals)

    readonly property string unitSuffix: {
        if (control.unit.length === 0) {
            return "";
        }

        const split = control.separateUnit ? ' ' : '';
        return `${split}${control.unit}`;
    }

    Layout.fillWidth: true
    Layout.margins: Kirigami.Units.smallSpacing
    Kirigami.Theme.colorSet: Kirigami.Theme.View
    implicitHeight: labelsItem.implicitHeight
    color: Kirigami.Theme.neutralBackgroundColor
    radius: 0
    clip: true

    Connections {
        target: EeMetersReset // qmllint disable

        function onReset() {
            control.setValue(control.from);

            sampleTimer.value = control.from;
            valueLabel.updateLabel(control.from);
        }
    }

    function normalizedValue(value: real): real {
        return (value - control.from) * control.invRange;
    }
    function normalizedValueLinear(value: real): real {
        return (Common.dbToLinear(value) - control.liFrom) * control.invLiRange;
    }
    function rlNormalizedValue(value: real): real {
        return (value - control.to) * control.invReverseRange;
    }
    function rlNormalizedValueLinear(value: real): real {
        return (Common.dbToLinear(value) - control.liTo) * control.invLiReverseRange;
    }

    function setValue(value: real) {
        // Only update if meaningfully different
        if (!Number.isFinite(value) || Math.abs(value - control.value) < control.decimalFactor) {
            return;
        }

        control.value = value;
        control.clampedValue = Common.clamp(value, control.from, control.to);

        const newDisplayValue = control.rightToLeft === false ? Math.max(value, sampleTimer.value) : Math.min(value, sampleTimer.value);

        valueLabel.updateLabel(newDisplayValue);

        // level rect

        let newXScale;

        if (control.convertDecibelToLinear) {
            newXScale = control.rightToLeft === false ? normalizedValueLinear(control.clampedValue) : rlNormalizedValueLinear(control.clampedValue);
        } else {
            newXScale = control.rightToLeft === false ? normalizedValue(control.clampedValue) : rlNormalizedValue(control.clampedValue);
        }

        if (Math.abs(levelScale.xScale - newXScale) >= 1.0e-3) {
            levelScale.xScale = newXScale;
        }

        const clampedNewDisplayValue = Common.clamp(newDisplayValue, control.from, control.to);

        // hist rect

        let newHistPosition;

        if (control.convertDecibelToLinear) {
            if (control.rightToLeft === false) {
                const normalizedDisplayValueLinear = (Common.dbToLinear(clampedNewDisplayValue) - control.liFrom) * control.invLiRange;

                newHistPosition = normalizedDisplayValueLinear * control.width;
            } else {
                const rlNormalizedDisplayValueLinear = (Common.dbToLinear(clampedNewDisplayValue) - control.liTo) * control.invLiReverseRange;

                newHistPosition = control.width - rlNormalizedDisplayValueLinear * control.width;
            }
        } else {
            if (control.rightToLeft === false) {
                const normalizedDisplayValue = (clampedNewDisplayValue - control.from) * control.invRange;

                newHistPosition = normalizedDisplayValue * control.width;
            } else {
                const rlNormalizedDisplayValue = (clampedNewDisplayValue - control.to) * control.invReverseRange;

                newHistPosition = control.width - rlNormalizedDisplayValue * control.width;
            }
        }

        if (newHistPosition >= control.width) {
            newHistPosition -= histRect.width;
        }

        if (histScale.x !== newHistPosition) {
            histScale.x = newHistPosition;
        }
    }

    Rectangle {
        id: levelRect

        anchors.fill: parent
        color: Kirigami.ColorUtils.tintWithAlpha(Kirigami.Theme.backgroundColor, Kirigami.Theme.highlightColor, 0.3)

        transform: Scale {
            id: levelScale

            origin.x: control.rightToLeft === false ? 0 : control.width

            Behavior on xScale {
                enabled: DbMain.enableLevelMetersAnimation

                NumberAnimation {
                    duration: DbMain.levelMetersAnimationDuration
                    easing.type: Easing.OutCubic
                }
            }
        }
    }

    Rectangle {
        id: histRect

        width: Kirigami.Units.smallSpacing * 0.5
        radius: Kirigami.Units.cornerRadius
        color: levelScale.xScale < 0.85 ? Kirigami.Theme.neutralTextColor : Kirigami.Theme.negativeTextColor

        transform: Translate {
            id: histScale

            Behavior on x {
                enabled: DbMain.enableLevelMetersAnimation

                NumberAnimation {
                    duration: DbMain.levelMetersAnimationDuration
                    easing.type: Easing.OutCubic
                }
            }
        }

        anchors {
            bottom: parent.bottom
            top: parent.top
        }
    }

    Item {
        id: labelsItem

        anchors.fill: parent
        implicitHeight: valueLabel.implicitHeight

        Label {
            horizontalAlignment: Qt.AlignLeft
            verticalAlignment: Qt.AlignVCenter
            text: control.label
            elide: control.elide
            color: control.enabled ? Kirigami.Theme.textColor : Kirigami.Theme.disabledTextColor
            wrapMode: control.wrapMode
            maximumLineCount: 1

            anchors {
                left: parent.left
                verticalCenter: parent.verticalCenter
                leftMargin: Kirigami.Units.smallSpacing
            }
        }

        Label {
            id: valueLabel

            readonly property real initialValue: control.from
            property string localeValue: initialValue.toLocaleString(Qt.locale(), 'f', control.decimals)

            function updateLabel(newValue: real) {
                const newLocaleValue = newValue.toLocaleString(Qt.locale(), 'f', control.decimals);

                // Cache the locale string and update the text property only if
                // the new string is different.
                if (newLocaleValue !== localeValue) {
                    localeValue = newLocaleValue;
                }
            }

            horizontalAlignment: Qt.AlignRight
            verticalAlignment: Qt.AlignVCenter
            text: localeValue + control.unitSuffix
            elide: control.elide
            color: control.enabled ? Kirigami.Theme.textColor : Kirigami.Theme.disabledTextColor
            wrapMode: control.wrapMode
            maximumLineCount: 1

            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
                rightMargin: Kirigami.Units.smallSpacing
            }
        }
    }

    Timer {
        id: sampleTimer

        property real value: control.from

        interval: DbMain.levelMetersLabelTimer
        repeat: true
        running: control.visible

        onTriggered: function (): void {
            value = control.value;
            valueLabel.updateLabel(value);
        }
    }
}
