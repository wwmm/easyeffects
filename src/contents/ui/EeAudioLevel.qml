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
import ee.ui
import org.kde.kirigami as Kirigami

Rectangle {
    id: root

    property real from: Common.minimumDecibelLevel
    property real to: 0
    property int decimals: 2
    property string unit: ""
    property bool convertDecibelToLinear: false
    property bool topToBottom: false
    property real value: root.from
    property real clampedValue: 0
    readonly property real liFrom: Common.dbToLinear(from)
    readonly property real liTo: Common.dbToLinear(to)
    readonly property real invRange: to !== from ? 1.0 / (to - from) : 0
    readonly property real invReverseRange: from !== to ? 1.0 / (from - to) : 0
    readonly property real invLiRange: liTo !== liFrom ? 1.0 / (liTo - liFrom) : 0
    readonly property real invLiReverseRange: liFrom !== liTo ? 1.0 / (liFrom - liTo) : 0
    readonly property real decimalFactor: Math.pow(10, -decimals)

    Kirigami.Theme.colorSet: Kirigami.Theme.View
    implicitWidth: valueLabel.implicitWidth + Kirigami.Units.largeSpacing
    implicitHeight: valueLabel.implicitWidth + Kirigami.Units.largeSpacing
    radius: Kirigami.Units.cornerRadius
    border.width: 1
    clip: true
    color: Kirigami.Theme.neutralBackgroundColor
    border.color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)

    Connections {
        target: EeMetersReset // qmllint disable

        function onReset() {
            root.setValue(root.from);

            sampleTimer.value = root.from;
            valueLabel.updateLabel(root.from);
        }
    }

    function normalizedValue(value: real): real {
        return (value - root.from) * root.invRange;
    }
    function normalizedValueLinear(value: real): real {
        return (Common.dbToLinear(value) - root.liFrom) * root.invLiRange;
    }
    function reversedNormalizedValue(value: real): real {
        return (value - root.to) * root.invReverseRange;
    }
    function reversedNormalizedValueLinear(value: real): real {
        return (Common.dbToLinear(value) - root.liTo) * root.invLiReverseRange;
    }

    function setValue(value: real) {
        // Only update if meaningfully different
        if (!Number.isFinite(value) || Math.abs(value - root.value) < root.decimalFactor) {
            return;
        }

        root.value = value;
        root.clampedValue = Common.clamp(value, root.from, root.to);

        const newDisplayValue = root.topToBottom === false ? Math.max(value, sampleTimer.value) : Math.min(value, sampleTimer.value);

        valueLabel.updateLabel(newDisplayValue);

        // level rect

        let newYScale;

        if (root.convertDecibelToLinear) {
            newYScale = root.topToBottom === false ? normalizedValueLinear(root.clampedValue) : reversedNormalizedValueLinear(root.clampedValue);
        } else {
            newYScale = root.topToBottom === false ? normalizedValue(root.clampedValue) : reversedNormalizedValue(root.clampedValue);
        }

        if (Math.abs(levelScale.yScale - newYScale) >= 1.0e-3) {
            levelScale.yScale = newYScale;
        }

        // hist rect

        const clampedNewDisplayValue = Common.clamp(newDisplayValue, root.from, root.to);

        if (root.convertDecibelToLinear) {
            const liFrac = (Common.dbToLinear(clampedNewDisplayValue) - root.liFrom) * root.invLiRange;
            histScale.y = root.height * (1.0 - liFrac);
        } else {
            const frac = (clampedNewDisplayValue - root.from) * root.invRange;
            histScale.y = root.height * (1.0 - frac);
        }
    }

    Rectangle {
        id: levelRect

        anchors.fill: parent
        radius: Kirigami.Units.cornerRadius
        border.width: 1
        color: Kirigami.ColorUtils.tintWithAlpha(Kirigami.Theme.backgroundColor, Kirigami.Theme.highlightColor, 0.3)
        border.color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)

        transform: Scale {
            id: levelScale

            origin.y: root.topToBottom === false ? root.height : 0

            Behavior on yScale {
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

        height: Kirigami.Units.smallSpacing * 0.5
        radius: Kirigami.Units.cornerRadius
        color: levelScale.yScale < 0.85 ? Kirigami.Theme.neutralTextColor : Kirigami.Theme.negativeTextColor

        transform: Translate {
            id: histScale

            Behavior on y {
                enabled: DbMain.enableLevelMetersAnimation

                NumberAnimation {
                    duration: DbMain.levelMetersAnimationDuration
                    easing.type: Easing.OutCubic
                }
            }
        }

        anchors {
            left: parent.left
            right: parent.right
        }
    }

    Label {
        id: valueLabel

        readonly property real initialValue: root.from
        property string localeValue: initialValue.toLocaleString(Qt.locale(), 'f', root.decimals)
        property bool showUnit: root.unit.length !== 0

        function updateLabel(newValue: real) {
            const newLocaleValue = newValue.toLocaleString(Qt.locale(), 'f', root.decimals);

            // Cache the locale string and update the text property only if
            // the new string is different.
            if (newLocaleValue !== localeValue) {
                localeValue = newLocaleValue;
            }
        }

        // Fill horizontal space and center vertically.
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter

        textFormat: Text.RichText
        text: showUnit ? `<div align="center">${localeValue}</div><div align="center" style="font-size:small">${root.unit}</div>` : `<div align="center">${localeValue}</div>`
        wrapMode: Text.Wrap
        color: Kirigami.Theme.textColor
    }

    Timer {
        id: sampleTimer

        property real value: root.from

        interval: DbMain.levelMetersLabelTimer
        repeat: true
        running: root.visible

        onTriggered: function (): void {
            value = root.value;
            valueLabel.updateLabel(value);
        }
    }
}
